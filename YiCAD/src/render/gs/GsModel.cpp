/*
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This file is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

/// @file GsModel.cpp
/// @brief GsModel 实现

#include "GsModel.h"

#include <algorithm>
#include <optional>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

#include "Datamodel.h"
#include "DmBlock.h"
#include "DmChangeSet.h"
#include "DmDocument.h"
#include "DmEntity.h"
#include "DmEntityGroup.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLineType.h"
#include "DmLineTypeTable.h"
#include "EntityTable.h"
#include "GsDevice.h"
#include "GsGlyphCache.h"
#include "GsParallel.h"
#include "IGiFont.h"
#include "ISelectionSource.h"
#include "ScopedTimer.h"
#include "YiCadLog.h"

#define GS_WARNING YICAD_LOG(yicad::log::render(), yicad::LogLevel::Warning) << "GS："

namespace
{

constexpr std::size_t kCellBudget = 64u * 1024u;  ///< 一个分块里节点的 GI 流总字节数的上限，超过就分裂（约 2 千条记录；改一个实体要重编所在分块，按基准图纸定）
constexpr int kMaxDepth = 40;
constexpr int kMaxExpandDepth = 32;                ///< 嵌套块展开的最大深度（防止块自己引用自己）
constexpr double kHugeExtent = DM_MAXDOUBLE * 0.5; ///< 射线、构造线使用 DM_MINDOUBLE/DM_MAXDOUBLE，跨度超过此值即放进总是可见的分块
constexpr std::uint32_t kVerifyBatch = 64;
constexpr std::size_t kSparseStateUploads = 256;     ///< 对象状态的改动不超过这么多个时逐段上传，否则按范围
constexpr std::size_t kMinParallelNodes = 256;       ///< 要记录的节点不少于这么多个时多线程记录（第 4.3.11 节）
constexpr std::size_t kMinParallelCells = 4;         ///< 要编译的分块不少于这么多个时多线程编译

std::uint32_t floatBits(float f)
{
    return std::bit_cast<std::uint32_t>(f);
}

float bitsFloat(std::uint32_t b)
{
    return std::bit_cast<float>(b);
}

template <typename T>
std::vector<std::byte> asBytes(const std::vector<T>& v)
{
    std::vector<std::byte> bytes(v.size() * sizeof(T));
    if (!v.empty())
    {
        std::memcpy(bytes.data(), v.data(), bytes.size());
    }
    return bytes;
}

bool validBounds(const GePoint3d& minCorner, const GePoint3d& maxCorner)
{
    return std::isfinite(minCorner.x) && std::isfinite(minCorner.y)
        && std::isfinite(maxCorner.x) && std::isfinite(maxCorner.y)
        && minCorner.x > DM_MINDOUBLE && maxCorner.x < DM_MAXDOUBLE
        && minCorner.y > DM_MINDOUBLE && maxCorner.y < DM_MAXDOUBLE
        && maxCorner.x >= minCorner.x && maxCorner.y >= minCorner.y
        && maxCorner.x - minCorner.x < kHugeExtent
        && maxCorner.y - minCorner.y < kHugeExtent;
}

/// @brief 记录里存图元记录序号的纹素（每条记录的最后一个纹素的 w）
std::size_t primTexelOffset(GsClass c)
{
    return gsTexelsPerRecord(c) - 1;
}

/// @brief 把一个管线类的记录里的图元记录序号加上 base（线段的点保留断开位）
void rebasePrims(GsClass c, std::vector<GsTexel>& records, std::size_t first, std::uint32_t base)
{
    if (base == 0)
    {
        return;
    }
    const std::size_t stride = gsTexelsPerRecord(c);
    for (std::size_t i = first + primTexelOffset(c); i < records.size(); i += stride)
    {
        const std::uint32_t bits = floatBits(records[i].w);
        const std::uint32_t flag = bits & kGsPointBreak;
        records[i].w = bitsFloat(((bits & ~kGsPointBreak) + base) | flag);
    }
}

/// @brief 线型是否画成连续线：没有图案（Continuous 与随层、随块的保留记录都没有图案）
bool isContinuous(DmTypedId<DmLineType> lineTypeId)
{
    DmLineType* lineType = lineTypeId.get();
    return !lineType || lineType->getNum() == 0;
}

/// @brief 随层、随块的保留记录：图层不该以它们为线型（读入的图纸里可能有），图层表里当作连续线
bool isByLayerOrByBlock(DmTypedId<DmLineType> lineTypeId)
{
    return DmLineTypeTable::isByLayer(lineTypeId) || DmLineTypeTable::isByBlock(lineTypeId);
}

/// @brief 线型表的一项：图案（最多 12 个元素）、周期与第一段划线的起止
GsLineTypeRecord lineTypeRecord(const std::vector<double>& data)
{
    GsLineTypeRecord record;
    const std::size_t count = std::min<std::size_t>(data.size(), record.elements.size());
    double period = 0.0;
    bool haveDash = false;
    for (std::size_t i = 0; i < count; ++i)
    {
        const double v = data[i];
        record.elements[i] = static_cast<float>(v);
        if (v > 1.0e-8 && !haveDash)
        {
            record.firstDashStart = static_cast<float>(period);
            record.firstDashEnd = static_cast<float>(period + v);
            haveDash = true;
        }
        period += std::abs(v);
    }
    record.count = static_cast<float>(count);
    record.period = static_cast<float>(period);
    return record;
}

/// @brief 样条离散结果的缓存（与原先旧渲染器的 GLCacheWorldDraw::NurbsSamples 相同：按曲线内容查找，
///        整图重建时标记—清除：这一轮用到的留下，没用到的丢掉）
/// @details 离散一条样条要递归求 B 样条基函数，比其余实体的编译贵得多（中图纸 2 千条样条约 0.6 秒，阶段 2 的记录），
///          整图重建（REGEN、进出块编辑）不应每次重来。可以在多个线程上同时用：查找、插入加锁，离散在锁外做
///          （两个线程同时离散同一条曲线时都算一遍，只留先插进去的）；结果按共享指针交出，之后的插入不会让它失效
class NurbsCache
{
public:
    std::shared_ptr<const std::vector<GePoint3d>> sample(const GiNurbs& curve, double tolerance)
    {
        std::size_t hash = hashOf(curve);
        hashBytes(hash, &tolerance, sizeof(tolerance));
        {
            const std::lock_guard<std::mutex> lock(m_mutex);
            if (auto found = find(hash, curve, tolerance))
            {
                return found;
            }
        }
        auto points = std::make_shared<std::vector<GePoint3d>>();
        curve.sample(*points, tolerance);
        const std::lock_guard<std::mutex> lock(m_mutex);
        if (auto found = find(hash, curve, tolerance))
        {
            return found;
        }
        Entry entry;
        entry.curve = curve;
        entry.tolerance = tolerance;
        entry.generation = m_generation;
        entry.points = std::move(points);
        m_entries[hash].push_back(entry);
        return entry.points;
    }

    /// @brief 开始一轮整图重建：之后用到的条目记上这一轮
    void beginSweep() { ++m_generation; }

    /// @brief 结束一轮整图重建：丢掉这一轮没用到的条目
    void endSweep()
    {
        for (auto it = m_entries.begin(); it != m_entries.end();)
        {
            std::vector<Entry>& bucket = it->second;
            bucket.erase(std::remove_if(bucket.begin(), bucket.end(),
                                        [this](const Entry& e) { return e.generation != m_generation; }),
                         bucket.end());
            it = bucket.empty() ? m_entries.erase(it) : std::next(it);
        }
    }

private:
    struct Entry
    {
        GiNurbs curve;
        double tolerance = 0.0;
        std::shared_ptr<const std::vector<GePoint3d>> points;
        std::uint64_t generation = 0;  ///< 最近一次用到它的整图重建
    };

    /// @brief 找到时记上这一轮并返回（调用方持锁）
    std::shared_ptr<const std::vector<GePoint3d>> find(std::size_t hash, const GiNurbs& curve, double tolerance)
    {
        auto it = m_entries.find(hash);
        if (it == m_entries.end())
        {
            return nullptr;
        }
        for (Entry& entry : it->second)
        {
            if (entry.tolerance == tolerance && same(entry.curve, curve))
            {
                entry.generation = m_generation;
                return entry.points;
            }
        }
        return nullptr;
    }

    static void hashBytes(std::size_t& h, const void* data, std::size_t size)
    {
        const auto* bytes = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < size; ++i)
        {
            h ^= bytes[i];
            h *= 1099511628211ull;
        }
    }

    static std::size_t hashOf(const GiNurbs& curve)
    {
        std::size_t h = 14695981039346656037ull;
        hashBytes(h, &curve.degree, sizeof(curve.degree));
        hashBytes(h, &curve.closed, sizeof(curve.closed));
        for (double k : curve.knots)
        {
            hashBytes(h, &k, sizeof(k));
        }
        for (const GePoint3d& p : curve.controlPoints)
        {
            hashBytes(h, &p.x, sizeof(p.x));
            hashBytes(h, &p.y, sizeof(p.y));
        }
        for (double w : curve.weights)
        {
            hashBytes(h, &w, sizeof(w));
        }
        return h;
    }

    static bool same(const GiNurbs& a, const GiNurbs& b)
    {
        if (a.degree != b.degree || a.closed != b.closed || a.knots != b.knots || a.weights != b.weights
            || a.controlPoints.size() != b.controlPoints.size())
        {
            return false;
        }
        for (std::size_t i = 0; i < a.controlPoints.size(); ++i)
        {
            if (a.controlPoints[i].x != b.controlPoints[i].x || a.controlPoints[i].y != b.controlPoints[i].y)
            {
                return false;
            }
        }
        return true;
    }

    std::mutex m_mutex;
    std::unordered_map<std::size_t, std::vector<Entry>> m_entries;
    std::uint64_t m_generation = 0;
};

/// @brief 字体的字形查询加的锁：IGiFont::glyph 首次查某个字形时要生成它，要求调用方串行化（字体全进程共用）
std::mutex g_fontMutex;

}  // namespace

// ---------------------------------------------------------------------------
// 内部结构
// ---------------------------------------------------------------------------

/// @brief 共享几何的一组实例在某个分块（或节点）里的位置
struct GsInstanceGroup
{
    void* shared = nullptr;
    std::uint32_t firstInstance = 0;
    std::uint32_t count = 0;
};

struct GsModel::Node
{
    DmEntity* entity = nullptr;
    GiStream stream;
    std::uint64_t revision = 0;
    std::uint32_t slot = kGsNoSlot;
    Cell* cell = nullptr;
    GePoint3d minCorner;
    GePoint3d maxCorner;
    bool global = false;
    std::size_t weight = 0;
    // 编译分块时填写
    std::array<GsRange, kGsClassCount> ranges{};   ///< 在各数据区里的绝对位置
    std::vector<GsInstanceGroup> groups;           ///< 块参照、字形的实例
    std::vector<std::uint32_t> images;             ///< 分块图片列表里属于本节点的下标
    std::vector<Shared*> uses;                     ///< 直接用到的共享几何（依赖索引）
    bool nonUniform = false;
    // 曲线的离散（第 4.3.10 节）
    double curveTolerance = 0.0;                   ///< 上次编译时离散曲线用的最大弦高容差；没有曲线为 0
    double defaultCurveTolerance = 0.0;            ///< 不加密时的最大弦高容差
    bool hasNurbs = false;
    double tolerance = 0.0;                        ///< 加密后的弦高容差（世界长度）；0 为默认
    bool refining = false;                         ///< 样条正在后台离散
};

struct GsModel::QuadNode
{
    GePoint3d center;
    double half = 0.0;
    int depth = 0;
    QuadNode* parent = nullptr;
    std::array<std::unique_ptr<QuadNode>, 4> children;
    bool split = false;
    Cell* cell = nullptr;
};

struct GsModel::Cell
{
    std::uint32_t index = 0;
    QuadNode* quad = nullptr;          ///< 为空：总是可见的分块（序号 0）
    GePoint3d origin;
    std::vector<Node*> nodes;
    std::size_t weight = 0;
    GePoint3d minCorner;
    GePoint3d maxCorner;
    bool hasBounds = false;
    bool dirty = false;
    // 编译结果
    std::array<GsRange, kGsClassCount> ranges{};
    GsRange prims;
    GsRange instances;                 ///< 第一条是顶层几何的恒等实例
    std::vector<GsInstanceGroup> groups;
    std::vector<GsRunSummary> runs;    ///< 按线型画的线的长度摘要（LTSCALE、线型改了据此判断要不要重新分段）
    bool hasPieces = false;            ///< 有按线型分了段的线
    struct Image
    {
        std::uint32_t record = 0;          ///< Image 数据区里的记录序号
        std::uint32_t firstInstance = 0;
        std::uint32_t instanceCount = 1;
        bool local = false;                ///< 顶层几何的图片：记录序号与实例序号相对分块的区段
        RhiTexturePtr texture;
        RhiBindGroupPtr group;
        GsImageSource source;
    };
    std::vector<Image> images;
    std::array<std::vector<RhiDrawIndirectArgs>, kGsClassCount> commands;  ///< 编译时备好的绘制命令（不含图片），总是发出
    /// @brief 按屏幕尺寸决定怎么发出的命令（第 4.3.10 节）：字形实例组（字高的上界）与圆弧区段（屏幕半径的上界，世界长度）
    struct LodCommand
    {
        GsClass cls = GsClass::Segment;
        RhiDrawIndirectArgs args;
        float textHeight = 0.0f;   ///< 大于 0：一组字形实例，字高都不超过它
        float arcRadius = 0.0f;    ///< 圆弧：半径乘实例变换的最大伸缩都不超过它
    };
    std::vector<LodCommand> lodCommands;
    float maxArcRadius = 0.0f;             ///< 顶层几何里圆弧的最大半径（分块坐标，未乘整体变换）
    float maxGlyphHeight = 0.0f;           ///< 顶层几何里 Outline Slug 字形的最大视在字高（未乘整体变换）
    double maxCurveTolerance = 0.0;        ///< 节点里离散曲线的最大弦高容差（重新离散时据此跳过整个分块）
    std::vector<GsInfiniteLine> infinite;  ///< 世界坐标，图元记录为绝对序号
    /// @brief 实例记录的来源，整体变换改了据此重写实例记录
    struct InstanceSource
    {
        Shared* shared = nullptr;          ///< 为空：恒等实例
        GiTransform transform;
        GsAttributes byBlock;
        std::uint32_t slot = kGsNoSlot;
        double lineTypeScale = 1.0;        ///< 外层的线型比例（drawShared 调用方的）
    };
    std::vector<InstanceSource> instanceSources;
};

struct GsModel::Shared
{
    const IGiDrawable* drawable = nullptr;
    GePoint3d origin;
    std::array<GsRange, kGsClassCount> ranges{};
    GsRange prims;
    std::vector<GsPrimRecord> primRecords;     ///< CPU 副本（展开无限线时复制）
    std::vector<GsSharedUse> children;
    std::vector<Shared*> childShared;          ///< children 各自的共享几何（编译时解析好，展开时只读）
    std::vector<GsInfiniteLine> infinite;      ///< 定义坐标
    std::vector<GsImageSource> images;
    bool explicitDashed = false;               ///< 有指定了非连续线型的图元
    bool byBlockLineType = false;              ///< 有线型随块的图元
    std::vector<std::uint16_t> byLayerLineTypeLayers;  ///< 线型随层的图元用到的图层（可含实例图层）
    bool compiled = false;
    bool dirty = true;
    bool glyph = false;                        ///< 字形（字形串用到它）：实例记录带字高（第 4.3.10 节）
    float maxArcRadius = 0.0f;                 ///< 圆弧记录的最大半径（定义坐标）
    float maxGlyphHeight = 0.0f;               ///< Outline Slug 字形的最大视在字高（定义坐标）
    bool hasExtent = false;                    ///< 有几何；minX、maxX 是定义坐标里的横向范围（小字的细条用）
    double minX = 0.0;
    double maxX = 0.0;
    std::unordered_set<Node*> users;
    std::unordered_set<Shared*> parents;
};

/// @brief 编译器向模型要的东西
class GsModel::CompileContext final : public GsCompileContext
{
public:
    explicit CompileContext(GsModel& model) : m_model(model) {}

    std::uint16_t layerIndex(DmTypedId<DmLayer> layerId) override { return m_model.layerIndexOf(layerId); }
    std::uint16_t lineTypeIndex(DmTypedId<DmLineType> lineTypeId) override { return m_model.lineTypeIndexOf(lineTypeId); }
    std::shared_ptr<const std::vector<GePoint3d>> sampleNurbs(const GiNurbs& curve, double tolerance) override
    {
        return m_nurbs.sample(curve, tolerance);
    }
    bool needsFlatten(const IGiDrawable& drawable, const GiTransform& transform, const GsAttributes& byBlock,
                      bool* nonUniform) override
    {
        Shared& shared = m_model.sharedFor(drawable);
        return m_model.flattenCheck(shared, transform, byBlock, nonUniform, 0);
    }
    std::uint16_t patternIndex(const std::vector<double>& dashes) override { return m_model.patternIndexOf(dashes); }
    bool splitLongRuns() const override { return m_model.m_document != nullptr; }
    double globalLineTypeScale() const override { return m_model.m_lineTypeScale; }
    bool lineTypeMetrics(const GsLineTypeRef& lineType, double& period, double& firstDashCenter) override
    {
        return m_model.lineTypeMetrics(lineType, period, firstDashCenter);
    }
    const IGiDrawable* glyph(const IGiFont& font, char32_t code) override
    {
        const std::lock_guard<std::mutex> lock(g_fontMutex);
        return font.glyph(code);
    }
    bool glyphExtent(const IGiDrawable& glyph, double& minX, double& maxX) override
    {
        const Shared& shared = m_model.sharedFor(glyph);
        minX = shared.minX;
        maxX = shared.maxX;
        return shared.hasExtent;
    }
    bool slugGlyph(const IGiFont& font, char32_t code, std::uint32_t& outGlyphId,
                   double& outMinX, double& outMaxX) override
    {
        if (!m_model.m_device)
        {
            return false;
        }
        return m_model.m_device->glyphCache().acquire(font, code, outGlyphId, outMinX, outMaxX);
    }

    void beginSweep() { m_nurbs.beginSweep(); }
    void endSweep() { m_nurbs.endSweep(); }
    NurbsCache& nurbs() { return m_nurbs; }

private:
    GsModel& m_model;
    NurbsCache m_nurbs;
};

/// @brief 一个分块编译线程用的上下文：查过的图层、线型、共享几何记在本线程，第一次查时才加模型的锁
/// @details 并行编译期间表只增不改、共享几何不删（脏的先编译好），所以本线程记下的序号与指针一直有效
class GsModel::WorkerContext final : public GsCompileContext
{
public:
    explicit WorkerContext(GsModel& model) : m_model(model) {}

    std::uint16_t layerIndex(DmTypedId<DmLayer> layerId) override
    {
        auto it = m_layers.find(layerId);
        if (it != m_layers.end())
        {
            return it->second;
        }
        const std::lock_guard<std::recursive_mutex> lock(m_model.m_mutex);
        return m_layers[layerId] = m_model.layerIndexOf(layerId);
    }
    std::uint16_t lineTypeIndex(DmTypedId<DmLineType> lineTypeId) override
    {
        auto it = m_lineTypes.find(lineTypeId);
        if (it != m_lineTypes.end())
        {
            return it->second;
        }
        const std::lock_guard<std::recursive_mutex> lock(m_model.m_mutex);
        return m_lineTypes[lineTypeId] = m_model.lineTypeIndexOf(lineTypeId);
    }
    std::shared_ptr<const std::vector<GePoint3d>> sampleNurbs(const GiNurbs& curve, double tolerance) override
    {
        return m_model.m_compileContext->nurbs().sample(curve, tolerance);
    }
    bool needsFlatten(const IGiDrawable& drawable, const GiTransform& transform, const GsAttributes& byBlock,
                      bool* nonUniform) override
    {
        const std::lock_guard<std::recursive_mutex> lock(m_model.m_mutex);
        return m_model.m_compileContext->needsFlatten(drawable, transform, byBlock, nonUniform);
    }
    std::uint16_t patternIndex(const std::vector<double>& dashes) override
    {
        const std::lock_guard<std::recursive_mutex> lock(m_model.m_mutex);
        return m_model.patternIndexOf(dashes);
    }
    bool splitLongRuns() const override { return m_model.m_document != nullptr; }
    double globalLineTypeScale() const override { return m_model.m_lineTypeScale; }
    bool lineTypeMetrics(const GsLineTypeRef& lineType, double& period, double& firstDashCenter) override
    {
        const std::lock_guard<std::recursive_mutex> lock(m_model.m_mutex);
        return m_model.lineTypeMetrics(lineType, period, firstDashCenter);
    }
    const IGiDrawable* glyph(const IGiFont& font, char32_t code) override
    {
        const std::lock_guard<std::mutex> lock(g_fontMutex);
        return font.glyph(code);
    }
    bool glyphExtent(const IGiDrawable& glyph, double& minX, double& maxX) override
    {
        const Shared& shared = sharedOf(glyph, true);
        minX = shared.minX;
        maxX = shared.maxX;
        return shared.hasExtent;
    }
    bool slugGlyph(const IGiFont& font, char32_t code, std::uint32_t& outGlyphId,
                   double& outMinX, double& outMaxX) override
    {
        if (!m_model.m_device)
        {
            return false;
        }
        const GsGlyphKey key{font.fontCacheId(), code};
        auto it = m_slugGlyphs.find(key);
        if (it != m_slugGlyphs.end())
        {
            if (!it->second.valid)
            {
                return false;
            }
            outGlyphId = it->second.glyphId;
            outMinX = it->second.minX;
            outMaxX = it->second.maxX;
            return true;
        }
        CachedSlugGlyph entry;
        entry.valid = m_model.m_device->glyphCache().acquire(font, code, entry.glyphId, entry.minX, entry.maxX);
        m_slugGlyphs.emplace(key, entry);
        if (!entry.valid)
        {
            return false;
        }
        outGlyphId = entry.glyphId;
        outMinX = entry.minX;
        outMaxX = entry.maxX;
        return true;
    }

    /// @brief 共享几何（已编译）；glyph 为真时标记为字形（实例记录带字高）
    Shared& sharedOf(const IGiDrawable& drawable, bool glyph)
    {
        auto it = m_shared.find(&drawable);
        if (it != m_shared.end() && (!glyph || it->second->glyph))
        {
            return *it->second;
        }
        const std::lock_guard<std::recursive_mutex> lock(m_model.m_mutex);
        Shared& shared = m_model.sharedFor(drawable);
        shared.glyph = shared.glyph || glyph;
        m_shared[&drawable] = &shared;
        return shared;
    }

private:
    struct CachedSlugGlyph
    {
        bool valid = false;
        std::uint32_t glyphId = 0;
        double minX = 0.0;
        double maxX = 0.0;
    };

    GsModel& m_model;
    std::unordered_map<DmTypedId<DmLayer>, std::uint16_t> m_layers;
    std::unordered_map<DmTypedId<DmLineType>, std::uint16_t> m_lineTypes;
    std::unordered_map<const IGiDrawable*, Shared*> m_shared;
    std::unordered_map<GsGlyphKey, CachedSlugGlyph, GsGlyphKeyHash> m_slugGlyphs;
};

/// @brief 一个分块的编译结果（buildCell 写、commitCell 读）
struct GsModel::CellBuild
{
    std::array<std::vector<GsTexel>, kGsClassCount> records;
    std::vector<GsPrimRecord> prims;
    std::vector<Cell::InstanceSource> sources;   ///< 第一条是顶层几何的恒等实例
    std::vector<GsInstanceGroup> groups;         ///< 实例序号相对本分块的实例区段
    std::vector<Cell::Image> images;
    std::vector<GsInfiniteLine> infinite;        ///< 图元记录为本分块的序号
    std::vector<GsRunSummary> runs;
    bool hasPieces = false;
    bool hasBounds = false;
    GePoint3d minCorner;
    GePoint3d maxCorner;
    float maxArcRadius = 0.0f;                   ///< 顶层几何里圆弧的最大半径
    float maxGlyphHeight = 0.0f;                 ///< 顶层几何里 Outline Slug 字形的最大视在字高
    std::vector<std::pair<Node*, std::vector<Shared*>>> oldUses;  ///< 各节点原先用到的共享几何（更新依赖索引）
    double maxCurveTolerance = 0.0;              ///< 节点里离散曲线的最大弦高容差
};

namespace
{

/// @brief 重放一个节点的 GI 流，找出它里面的样条：变换与容差与 GsCompiler 编译时相同，后台离散的结果才能在编译时命中缓存
/// @details 嵌套绘制、pushTransform 照编译器的规则合成变换；drawShared 不跟进（共享几何不重新离散）
class NurbsCollector final : public IGiWorldDraw, public IGiGeometry, public IGiSubEntityTraits
{
public:
    explicit NurbsCollector(double tolerance) : m_tolerance(tolerance) { m_transforms.emplace_back(); }

    std::vector<std::pair<GiNurbs, double>> curves;   ///< 变换后的样条与离散用的容差

    IGiGeometry& geometry() override { return *this; }
    IGiSubEntityTraits& traits() override { return *this; }
    GiRegenType regenType() const override { return GiRegenType::Display; }
    double deviation() const override { return 1.0e-3; }
    bool isDragging() const override { return false; }

    void setColor(const DmColor&) override {}
    void setLayer(DmTypedId<DmLayer>) override {}
    void setLineType(DmTypedId<DmLineType>) override {}
    void setLineTypeScale(double) override {}
    void setLinePattern(const GiLinePattern&) override {}
    void setFill(const GiHatchPattern*) override {}
    void setLineWeight(DM::LineWidth) override {}
    void setTransparency(std::uint8_t) override {}
    void setSelectionMarker(std::int32_t) override {}
    void setScreenSpace(const GePoint3d*) override {}

    void polyline(std::span<const GePoint3d>, std::span<const double>, std::span<const GiSegmentWidth>,
                  GiPolylineFlags) override {}
    void circle(const GePoint3d&, double) override {}
    void arc(const GePoint3d&, double, double, double) override {}
    void ellipseArc(const GePoint3d&, const GeVector3d&, double, double, double) override {}
    void nurbs(const GiNurbs& curve) override
    {
        // 与 GsCompiler::nurbs 相同：变换控制点，默认容差按控制点包围框
        GiNurbs transformed = curve;
        double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;
        bool first = true;
        for (GePoint3d& p : transformed.controlPoints)
        {
            p = m_transforms.back().apply(p);
            minX = first ? p.x : std::min(minX, p.x);
            minY = first ? p.y : std::min(minY, p.y);
            maxX = first ? p.x : std::max(maxX, p.x);
            maxY = first ? p.y : std::max(maxY, p.y);
            first = false;
        }
        const double size = std::max(maxX - minX, maxY - minY);
        curves.emplace_back(std::move(transformed),
                            gsCurveTolerance(std::max(size * kGsCurveRelativeTolerance, 1.0e-12), m_tolerance));
    }
    void fill(std::span<const GiLoop>, GiFillRule) override {}
    void triangles(std::span<const GePoint3d>, std::span<const std::uint32_t>) override {}
    void glyphRun(const GiGlyphRun&) override {}
    void image(const GiImage&) override {}
    void point(const GePoint3d&) override {}
    void ray(const GePoint3d&, const GeVector3d&) override {}
    void xline(const GePoint3d&, const GeVector3d&) override {}
    void draw(const IGiDrawable& drawable) override
    {
        m_transforms.push_back(m_transforms.back());
        drawable.setAttributes(*this);
        drawable.worldDraw(*this);
        m_transforms.pop_back();
    }
    void drawShared(const IGiDrawable&, const GiTransform&, const GiByBlockTraits&) override {}
    void pushTransform(const GiTransform& transform) override
    {
        m_saved.push_back(m_transforms.back());
        m_transforms.back() = m_transforms.back() * transform;
    }
    void popTransform() override
    {
        if (!m_saved.empty())
        {
            m_transforms.back() = m_saved.back();
            m_saved.pop_back();
        }
    }

private:
    double m_tolerance;
    std::vector<GiTransform> m_transforms;
    std::vector<GiTransform> m_saved;
};

}  // namespace

/// @brief 后台离散样条的线程（RENDER_PLAN.md 第 4.3.10 节：放大后为可见的节点重新离散，先用旧结果画，好了再换）
/// @details 只做纯计算：离散好的点放进样条缓存（线程安全），任务做完记下节点（按实体地址与整图重建的代次），
///          由 GsModel::update() 在渲染线程上把节点的容差换成加密的、重编所在分块（编译时命中缓存）
class GsModel::Refiner
{
public:
    struct Job
    {
        const void* entity = nullptr;
        std::uint64_t generation = 0;
        double tolerance = 0.0;
        std::vector<std::pair<GiNurbs, double>> curves;
    };

    explicit Refiner(NurbsCache& cache)
        : m_cache(cache)
        , m_thread([this]() { run(); })
    {
    }

    ~Refiner()
    {
        {
            const std::lock_guard<std::mutex> lock(m_mutex);
            m_stop = true;
        }
        m_wake.notify_all();
        m_thread.join();
    }

    void post(Job job)
    {
        {
            const std::lock_guard<std::mutex> lock(m_mutex);
            m_queue.push_back(std::move(job));
        }
        m_wake.notify_one();
    }

    std::vector<Job> takeFinished()
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        return std::exchange(m_finished, {});
    }

    bool busy() const
    {
        const std::lock_guard<std::mutex> lock(m_mutex);
        return !m_queue.empty() || m_running || !m_finished.empty();
    }

private:
    void run()
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        for (;;)
        {
            m_wake.wait(lock, [this]() { return m_stop || !m_queue.empty(); });
            if (m_stop)
            {
                return;
            }
            Job job = std::move(m_queue.front());
            m_queue.pop_front();
            m_running = true;
            lock.unlock();
            for (const auto& [curve, tolerance] : job.curves)
            {
                m_cache.sample(curve, tolerance);
            }
            job.curves.clear();
            lock.lock();
            m_running = false;
            m_finished.push_back(std::move(job));
        }
    }

    NurbsCache& m_cache;
    mutable std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<Job> m_queue;
    std::vector<Job> m_finished;
    bool m_running = false;
    bool m_stop = false;
    std::thread m_thread;   ///< 最后构造：线程启动时其余成员都已就绪
};

void GsDrawList::clear()
{
    for (auto& c : commands)
    {
        c.clear();
    }
    smallArcs.clear();
    images.clear();
    chunks.clear();
}

bool GsDrawList::empty() const
{
    for (const auto& c : commands)
    {
        if (!c.empty())
        {
            return false;
        }
    }
    return images.empty() && smallArcs.empty();
}

// ---------------------------------------------------------------------------
// 构造与根
// ---------------------------------------------------------------------------

GsModel::GsModel(DmDocument& document)
    : m_document(&document)
    , m_primArena("gs prims", sizeof(GsPrimRecord), RhiBufferUsage::Texel, RhiFormat::RGBA32Uint)
    , m_instanceArena("gs instances", sizeof(GsInstanceRecord), RhiBufferUsage::Vertex, RhiFormat::Undefined)
{
    initialize();
    m_document->addListener(this);
}

GsModel::GsModel(const DmEntityGroup* group)
    : m_primArena("gs prims", sizeof(GsPrimRecord), RhiBufferUsage::Texel, RhiFormat::RGBA32Uint)
    , m_instanceArena("gs instances", sizeof(GsInstanceRecord), RhiBufferUsage::Vertex, RhiFormat::Undefined)
{
    if (group)
    {
        m_groups.push_back(group);
    }
    initialize();
}

GsModel::GsModel(std::vector<const DmEntityGroup*> groups)
    : m_groups(std::move(groups))
    , m_primArena("gs prims", sizeof(GsPrimRecord), RhiBufferUsage::Texel, RhiFormat::RGBA32Uint)
    , m_instanceArena("gs instances", sizeof(GsInstanceRecord), RhiBufferUsage::Vertex, RhiFormat::Undefined)
{
    initialize();
}

GsModel::~GsModel()
{
    m_refiner.reset();  // 后台线程用着样条缓存，先停
    if (m_document)
    {
        m_document->removeListener(this);
    }
    // GPU 资源先于设备释放（设备由最后一个持有者销毁）
    m_staged.clear();
    for (auto& cell : m_cells)
    {
        if (cell)
        {
            cell->images.clear();
        }
    }
    m_modelGroup.reset();
    for (auto& g : m_geometryGroups)
    {
        g.reset();
    }
    m_shared.clear();
    m_cells.clear();
    m_classArenas = {};
    m_primArena = GsArena("gs prims", sizeof(GsPrimRecord), RhiBufferUsage::Texel, RhiFormat::RGBA32Uint);
    m_instanceArena = GsArena("gs instances", sizeof(GsInstanceRecord), RhiBufferUsage::Vertex, RhiFormat::Undefined);
    m_stateBuffer.reset();
    m_layerBuffer.reset();
    m_lineTypeBuffer.reset();
    m_infiniteBuffer.reset();
    m_device.reset();
}

void GsModel::initialize()
{
    m_compileContext = std::make_unique<CompileContext>(*this);
    for (std::size_t i = 0; i < kGsClassCount; ++i)
    {
        const GsClass c = static_cast<GsClass>(i);
        if (c == GsClass::InfiniteLine)
        {
            continue;
        }
        m_classArenas[i] = std::make_unique<GsArena>("gs geometry", gsTexelsPerRecord(c) * sizeof(GsTexel),
                                                     RhiBufferUsage::Texel, RhiFormat::RGBA32Float);
    }
    m_verify = qEnvironmentVariableIntValue("YICAD_GS_VERIFY") != 0;
    m_fullRebuild = true;
}

void GsModel::activeSpaceChanged(DmBlock*)
{
    m_fullRebuild = true;
    m_pending = {};
}

void GsModel::entitiesChanged(const DmChangeSet& changes)
{
    if (changes.fullRebuild)
    {
        m_fullRebuild = true;
        m_pending = {};
        return;
    }
    if (!m_fullRebuild)
    {
        m_pending.merge(changes);
    }
}

void GsModel::PendingChanges::merge(const DmChangeSet& changes)
{
    // 先删除：之前对同一地址的修改作废（那个实体已经不在了）
    for (const void* destroyed : changes.destroyedEntities)
    {
        auto it = entityIndex.find(destroyed);
        if (it != entityIndex.end())
        {
            entities[it->second].entity = nullptr;
            entityIndex.erase(it);
        }
        destroyedEntities.push_back(destroyed);
    }
    for (const void* destroyed : changes.destroyedBlocks)
    {
        auto it = blockIndex.find(destroyed);
        if (it != blockIndex.end())
        {
            blocks[it->second] = nullptr;
            blockIndex.erase(it);
        }
        // 块里的图元随块一起删除
        for (DmEntityChange& change : entities)
        {
            if (change.entity && change.ownerBlock == destroyed)
            {
                entityIndex.erase(change.entity);
                change.entity = nullptr;
            }
        }
        destroyedBlocks.push_back(destroyed);
    }
    for (const DmEntityChange& change : changes.entities)
    {
        auto [it, inserted] = entityIndex.try_emplace(change.entity, entities.size());
        if (inserted)
        {
            entities.push_back(change);
        }
        else
        {
            entities[it->second].ownerBlock = change.ownerBlock;
        }
    }
    for (const DmBlock* block : changes.blocks)
    {
        if (blockIndex.try_emplace(block, blocks.size()).second)
        {
            blocks.push_back(block);
        }
    }
    layersChanged = layersChanged || changes.layersChanged;
    lineTypesChanged = lineTypesChanged || changes.lineTypesChanged;
    variablesChanged = variablesChanged || changes.variablesChanged;
}

bool GsModel::PendingChanges::isEmpty() const
{
    return entities.empty() && destroyedEntities.empty() && blocks.empty() && destroyedBlocks.empty() &&
           !layersChanged && !lineTypesChanged && !variablesChanged;
}

void GsModel::setContainer(const DmEntityGroup* group)
{
    m_groups.clear();
    if (group)
    {
        m_groups.push_back(group);
    }
    m_fullRebuild = true;
}

void GsModel::setGroups(std::vector<const DmEntityGroup*> groups)
{
    m_groups = std::move(groups);
    m_fullRebuild = true;
}

void GsModel::invalidate()
{
    m_fullRebuild = true;
}

void GsModel::setRootTransform(const GiTransform& transform)
{
    if (transform == m_rootTransform)
    {
        return;
    }
    m_rootTransform = transform;
    m_rootTransformDirty = true;
}

void GsModel::setSelectionSource(const ISelectionSource* source)
{
    m_selection = source;
    m_selectionDirty = true;
}

void GsModel::selectionChanged()
{
    m_selectionDirty = true;
}

template <typename F>
void GsModel::forEachRootEntity(F&& f) const
{
    if (m_document)
    {
        if (m_rootTable)
        {
            for (DmEntity* e : *const_cast<EntityTable*>(m_rootTable))
            {
                f(e);
            }
        }
        return;
    }
    for (const DmEntityGroup* group : m_groups)
    {
        if (!group)
        {
            continue;
        }
        for (DmEntity* e : *group)
        {
            if (e && !e->isErased())
            {
                f(e);
            }
        }
    }
}

void GsModel::releaseAll()
{
    for (auto& cell : m_cells)
    {
        if (cell)
        {
            releaseCell(*cell);
        }
    }
    for (auto& [drawable, shared] : m_shared)
    {
        releaseShared(*shared);
    }
    m_staged.clear();
    m_nodes.clear();
    m_cells.clear();
    m_freeCells.clear();
    m_cellOrigins.clear();
    m_dirtyCells.clear();
    m_shared.clear();
    m_dirtyShared.clear();
    m_root.reset();
    m_slotNodes.clear();
    m_freeSlots.clear();
    m_states.clear();
    m_selectedSlots.clear();
    m_statesResized = true;
    for (auto& arena : m_classArenas)
    {
        if (arena)
        {
            arena->reset();
        }
    }
    m_primArena.reset();
    m_instanceArena.reset();
}

void GsModel::rebuildAll()
{
    ++m_refineGeneration;
    m_refinedNodes.clear();
    releaseAll();
    m_pending = {};
    m_fullRebuild = false;

    if (m_document)
    {
        m_rootTable = m_document->activeSpace();
        m_rootOwner = m_rootTable ? m_rootTable->ownerBlock() : nullptr;
    }
    // 绘图次序：按实体表（容器）的顺序重新编号；已删除的实体保留原来的次序以便撤销时回到原位
    m_orders.clear();
    m_nextOrder = 0;

    // 总是可见的分块（序号 0）
    auto global = std::make_unique<Cell>();
    global->index = 0;
    global->origin = GePoint3d::kOrigin;
    m_cells.push_back(std::move(global));
    m_cellOrigins.push_back(GePoint3d::kOrigin);

    m_layerIndex.clear();
    m_layers.clear();
    m_lineTypeIndex.clear();
    m_patternIndex.clear();
    m_lineTypes.clear();
    m_lineTypeDashed.clear();
    m_lineTypeMetrics.clear();
    readLayers();
    readLineTypeScale();

    // 先建全部节点（记录 GI 流），再按内容的范围定四叉树的根，最后逐个放进分块
    std::vector<Node*> nodes;
    GePoint3d minCorner(std::numeric_limits<double>::max(), std::numeric_limits<double>::max());
    GePoint3d maxCorner(-std::numeric_limits<double>::max(), -std::numeric_limits<double>::max());
    bool any = false;
    forEachRootEntity([&](DmEntity* e) {
        if (m_document || e->isVisible())
        {
            nodes.push_back(createNode(e, false));
        }
    });
    // worldDraw 记成 GI 流在多个线程上并行（打开大图纸时最明显，第 4.3.11 节），对象状态再在当前线程上写
    gsParallelFor(nodes.size(), kMinParallelNodes, [&nodes](std::size_t i, unsigned) { recordNode(*nodes[i]); });
    for (Node* node : nodes)
    {
        applyNodeState(*node);
        if (!node->global)
        {
            minCorner.x = std::min(minCorner.x, node->minCorner.x);
            minCorner.y = std::min(minCorner.y, node->minCorner.y);
            maxCorner.x = std::max(maxCorner.x, node->maxCorner.x);
            maxCorner.y = std::max(maxCorner.y, node->maxCorner.y);
            any = true;
        }
    }
    m_root = std::make_unique<QuadNode>();
    if (any)
    {
        m_root->center = minCorner.midPoint(maxCorner);
        const double extent = std::max({maxCorner.x - minCorner.x, maxCorner.y - minCorner.y, 1.0e-6});
        m_root->half = std::exp2(std::ceil(std::log2(extent * 0.5 * 1.0001)));
    }
    else
    {
        m_root->center = GePoint3d::kOrigin;
        m_root->half = 1024.0;
    }
    for (Node* node : nodes)
    {
        placeNode(*node);
    }
    m_tablesDirty = true;
    m_selectionDirty = true;
    m_infiniteDirty = true;
    ++m_version;
}

// ---------------------------------------------------------------------------
// 节点
// ---------------------------------------------------------------------------

std::uint32_t GsModel::allocateSlot()
{
    if (!m_freeSlots.empty())
    {
        const std::uint32_t slot = m_freeSlots.back();
        m_freeSlots.pop_back();
        return slot;
    }
    const std::uint32_t slot = static_cast<std::uint32_t>(m_slotNodes.size());
    m_slotNodes.push_back(nullptr);
    if (m_states.size() <= slot)
    {
        m_states.resize(std::max<std::size_t>(1024, m_states.size() * 2));
        m_statesResized = true;
    }
    return slot;
}

std::uint32_t GsModel::orderOf(const DmEntity* entity)
{
    auto it = m_orders.find(entity);
    if (it != m_orders.end())
    {
        return it->second;
    }
    if (m_nextOrder >= kGsMaxOrder - 1)
    {
        // 次序用完：按现在的顺序重新编号（很少见），全部节点的状态都要重写
        m_orders.clear();
        m_nextOrder = 0;
        forEachRootEntity([this](DmEntity* e) { m_orders[e] = m_nextOrder++; });
        for (auto& [key, node] : m_nodes)
        {
            m_states[node->slot].order = m_orders[node->entity];
        }
        m_statesResized = true;  // 全部重传
        auto again = m_orders.find(entity);
        if (again != m_orders.end())
        {
            return again->second;
        }
    }
    const std::uint32_t order = m_nextOrder++;
    m_orders[entity] = order;
    return order;
}

GsModel::Node* GsModel::createNode(DmEntity* entity, bool record)
{
    auto node = std::make_unique<Node>();
    node->entity = entity;
    node->slot = allocateSlot();
    m_slotNodes[node->slot] = node.get();
    Node* raw = node.get();
    m_nodes[entity] = std::move(node);
    GsObjectState& state = m_states[raw->slot];
    state.order = orderOf(entity);
    markStateDirty(raw->slot);
    if (record)
    {
        refreshNode(*raw);
    }
    return raw;
}

void GsModel::recordNode(Node& node)
{
    // 只读实体、只写节点：可以在多个线程上同时记录（内置实体的 worldDraw 是 const 且线程安全的，第 4.3.11 节）
    const DmEntity* e = node.entity;
    bool hasInfinite = false;
    node.stream = GiStreamRecorder::record(*e, GiRegenType::Display, 0.0, &hasInfinite);
    node.revision = e->revision();
    node.weight = node.stream.byteSize();
    node.minCorner = e->getMin();
    node.maxCorner = e->getMax();
    node.global = hasInfinite || !validBounds(node.minCorner, node.maxCorner);
}

void GsModel::refreshNode(Node& node)
{
    recordNode(node);
    applyNodeState(node);
}

void GsModel::applyNodeState(Node& node)
{
    DmEntity* e = node.entity;
    GsObjectState& state = m_states[node.slot];
    DmTypedId<DmLayer> layerId = e->layerId();
    if (layerId.isNull())
    {
        if (DmLayer* resolved = e->getLayer(true))
        {
            layerId = DmTypedId<DmLayer>(resolved->getId());
        }
    }
    state.layer = layerIndexOf(layerId);
    // 包围框较长的一边：屏幕上小于阈值时画成一个点；射线、构造线等无限大的不算
    state.size = node.global ? std::numeric_limits<float>::max()
                             : static_cast<float>(std::max(node.maxCorner.x - node.minCorner.x,
                                                           node.maxCorner.y - node.minCorner.y));
    const bool hidden = !e->isVisibleSelf();
    state.flags = hidden ? (state.flags | kGsStateHidden) : (state.flags & ~kGsStateHidden);
    markStateDirty(node.slot);
}

void GsModel::removeNode(Node* node)
{
    m_refinedNodes.erase(node);
    unplaceNode(*node);
    for (Shared* s : node->uses)
    {
        s->users.erase(node);
    }
    m_states[node->slot] = GsObjectState{};
    markStateDirty(node->slot);
    m_slotNodes[node->slot] = nullptr;
    m_freeSlots.push_back(node->slot);
    m_nodes.erase(node->entity);
}

// ---------------------------------------------------------------------------
// 分块
// ---------------------------------------------------------------------------

GsModel::Cell& GsModel::createCell(QuadNode* quad, const GePoint3d& origin)
{
    std::uint32_t index = 0;
    if (!m_freeCells.empty())
    {
        index = m_freeCells.back();
        m_freeCells.pop_back();
    }
    else
    {
        index = static_cast<std::uint32_t>(m_cells.size());
        m_cells.emplace_back();
        m_cellOrigins.emplace_back();
    }
    auto cell = std::make_unique<Cell>();
    cell->index = index;
    cell->quad = quad;
    cell->origin = origin;
    m_cellOrigins[index] = origin;
    Cell* raw = cell.get();
    m_cells[index] = std::move(cell);
    if (quad)
    {
        quad->cell = raw;
    }
    return *raw;
}

void GsModel::growRoot(const GePoint3d& minCorner, const GePoint3d& maxCorner)
{
    // 根的范围（不含松散外扩）装不下时，往包围框的方向加一层父节点，旧根成为它的一个子节点
    for (int guard = 0; guard < 64; ++guard)
    {
        const QuadNode& r = *m_root;
        const bool inside = minCorner.x >= r.center.x - r.half && maxCorner.x <= r.center.x + r.half
                         && minCorner.y >= r.center.y - r.half && maxCorner.y <= r.center.y + r.half;
        if (inside)
        {
            return;
        }
        const GePoint3d mid = minCorner.midPoint(maxCorner);
        const double sx = mid.x >= r.center.x ? 1.0 : -1.0;
        const double sy = mid.y >= r.center.y ? 1.0 : -1.0;
        auto parent = std::make_unique<QuadNode>();
        parent->half = r.half * 2.0;
        parent->center = GePoint3d(r.center.x + sx * r.half, r.center.y + sy * r.half);
        parent->split = true;
        // 旧根在新根里的象限：与新根中心的相对位置
        const int qx = r.center.x >= parent->center.x ? 1 : 0;
        const int qy = r.center.y >= parent->center.y ? 1 : 0;
        std::unique_ptr<QuadNode> old = std::move(m_root);
        old->parent = parent.get();
        // 深度从根算起：全部子树加一
        std::vector<QuadNode*> stack{old.get()};
        while (!stack.empty())
        {
            QuadNode* q = stack.back();
            stack.pop_back();
            ++q->depth;
            for (auto& c : q->children)
            {
                if (c)
                {
                    stack.push_back(c.get());
                }
            }
        }
        parent->children[qy * 2 + qx] = std::move(old);
        m_root = std::move(parent);
    }
}

GsModel::Cell& GsModel::cellFor(Node& node)
{
    if (node.global)
    {
        return *m_cells[0];
    }
    growRoot(node.minCorner, node.maxCorner);
    const GePoint3d center = node.minCorner.midPoint(node.maxCorner);
    const double extent = std::max(node.maxCorner.x - node.minCorner.x, node.maxCorner.y - node.minCorner.y);
    QuadNode* q = m_root.get();
    // 松散四叉树：子节点的松散范围是它自身的两倍，尺寸不超过子节点边长的对象按中心放进子节点
    while (q->split && q->depth < kMaxDepth && extent <= q->half)
    {
        const int qx = center.x >= q->center.x ? 1 : 0;
        const int qy = center.y >= q->center.y ? 1 : 0;
        std::unique_ptr<QuadNode>& child = q->children[qy * 2 + qx];
        if (!child)
        {
            child = std::make_unique<QuadNode>();
            child->parent = q;
            child->depth = q->depth + 1;
            child->half = q->half * 0.5;
            child->center = GePoint3d(q->center.x + (qx ? 1.0 : -1.0) * child->half,
                                      q->center.y + (qy ? 1.0 : -1.0) * child->half);
        }
        q = child.get();
    }
    if (!q->cell)
    {
        createCell(q, q->center);
    }
    else if ((q->split || q->depth >= kMaxDepth) && q->cell->weight >= kCellBudget)
    {
        // 分裂过（或到了最深）的节点：留在这一层的是比子节点大的实体，再多也分不下去。当前的分块满了就另开一个，
        // 旧的照常画，节点只认新的；改一个实体只重编它所在的那一个（RENDER_PLAN.md 第 4.3.5 节，修改一个实体的开销以分块为上限）
        createCell(q, q->center);
    }
    return *q->cell;
}

void GsModel::placeNode(Node& node)
{
    Cell& cell = cellFor(node);
    node.cell = &cell;
    cell.nodes.push_back(&node);
    cell.weight += node.weight;
    markCellDirty(cell);
    splitIfNeeded(cell);
}

void GsModel::unplaceNode(Node& node)
{
    Cell* cell = node.cell;
    if (!cell)
    {
        return;
    }
    auto it = std::find(cell->nodes.begin(), cell->nodes.end(), &node);
    if (it != cell->nodes.end())
    {
        *it = cell->nodes.back();
        cell->nodes.pop_back();
    }
    cell->weight -= std::min(cell->weight, node.weight);
    node.cell = nullptr;
    markCellDirty(*cell);
}

void GsModel::splitIfNeeded(Cell& cell)
{
    QuadNode* q = cell.quad;
    if (!q || q->split || cell.weight <= kCellBudget || q->depth >= kMaxDepth || cell.nodes.size() < 2)
    {
        return;
    }
    q->split = true;
    std::vector<Node*> nodes = std::move(cell.nodes);
    cell.nodes.clear();
    cell.weight = 0;
    for (Node* n : nodes)
    {
        n->cell = nullptr;
    }
    for (Node* n : nodes)
    {
        placeNode(*n);
    }
    markCellDirty(cell);
}

void GsModel::markCellDirty(Cell& cell)
{
    if (!cell.dirty)
    {
        cell.dirty = true;
        m_dirtyCells.insert(&cell);
    }
}

void GsModel::releaseCell(Cell& cell)
{
    for (std::size_t i = 0; i < kGsClassCount; ++i)
    {
        if (m_classArenas[i] && !cell.ranges[i].empty())
        {
            m_classArenas[i]->free(cell.ranges[i]);
        }
        cell.ranges[i] = {};
    }
    if (!cell.prims.empty())
    {
        m_primArena.free(cell.prims);
    }
    if (!cell.instances.empty())
    {
        m_instanceArena.free(cell.instances);
    }
    cell.groups.clear();
    for (auto& commands : cell.commands)
    {
        commands.clear();
    }
    cell.lodCommands.clear();
    // 图片纹理留到这一轮更新结束：分块重新编译后多半还用同一张图，设备的纹理缓存里它还活着就不用重新解码、上传
    for (Cell::Image& image : cell.images)
    {
        if (image.texture)
        {
            m_retainedTextures.push_back(std::move(image.texture));
        }
    }
    cell.images.clear();
    cell.instanceSources.clear();
    if (!cell.infinite.empty())
    {
        cell.infinite.clear();
        m_infiniteDirty = true;
    }
}

// ---------------------------------------------------------------------------
// 共享几何
// ---------------------------------------------------------------------------

GsModel::Shared& GsModel::sharedFor(const IGiDrawable& drawable)
{
    auto it = m_shared.find(&drawable);
    if (it != m_shared.end())
    {
        if (!it->second->compiled || it->second->dirty)
        {
            compileShared(*it->second);
        }
        return *it->second;
    }
    auto shared = std::make_unique<Shared>();
    shared->drawable = &drawable;
    // 块定义取它的基点作原点（块里的实体一般在基点附近）；字形取 (0, 0)
    if (const auto* block = dynamic_cast<const DmBlock*>(&drawable))
    {
        shared->origin = const_cast<DmBlock*>(block)->getBasePoint();
    }
    else
    {
        shared->origin = GePoint3d::kOrigin;
    }
    Shared& ref = *shared;
    m_shared[&drawable] = std::move(shared);
    compileShared(ref);
    return ref;
}

void GsModel::compileShared(Shared& shared)
{
    releaseShared(shared);
    shared.compiled = true;
    shared.dirty = false;

    GsCompiled out;
    // 先标记已编译（上面），块自己引用自己时不会无限递归；用自己的编译器：可能正在编译某个节点时被要求编译
    GsCompiler compiler(*m_compileContext);
    compiler.compileShared(*shared.drawable, shared.origin, out);

    shared.primRecords = out.prims;
    shared.children = out.shared;
    shared.maxGlyphHeight = out.maxGlyphHeight;
    // 横向范围（定义坐标）：记录里的点加回原点；圆弧取圆心左右各一个半径
    shared.hasExtent = false;
    auto extend = [&shared](double low, double high) {
        shared.minX = shared.hasExtent ? std::min(shared.minX, low) : low;
        shared.maxX = shared.hasExtent ? std::max(shared.maxX, high) : high;
        shared.hasExtent = true;
    };
    for (GsClass c : {GsClass::Segment, GsClass::Fill, GsClass::Point})
    {
        for (const GsTexel& t : out.records[static_cast<std::size_t>(c)])
        {
            extend(t.x + shared.origin.x, t.x + shared.origin.x);
        }
    }
    const auto& arcs = out.records[static_cast<std::size_t>(GsClass::Arc)];
    shared.maxArcRadius = 0.0f;
    for (std::size_t i = 0; i + 1 < arcs.size(); i += 2)
    {
        extend(arcs[i].x - arcs[i].z + shared.origin.x, arcs[i].x + arcs[i].z + shared.origin.x);
        shared.maxArcRadius = std::max(shared.maxArcRadius, arcs[i].z);
    }
    shared.infinite = out.infinite;
    shared.images = out.images;
    for (const GsPrimRecord& p : out.prims)
    {
        const GsKind lineTypeKind = static_cast<GsKind>((p.kinds >> 2) & 3u);
        if (lineTypeKind == GsKind::Value && (p.lineTypeAndWeight & 0xFFFFu) != 0)
        {
            shared.explicitDashed = true;
        }
        else if (lineTypeKind == GsKind::ByBlock)
        {
            shared.byBlockLineType = true;
        }
        else if (lineTypeKind == GsKind::ByLayer)
        {
            const std::uint16_t layer = static_cast<std::uint16_t>(p.layers1 & 0xFFFFu);
            if (std::find(shared.byLayerLineTypeLayers.begin(), shared.byLayerLineTypeLayers.end(), layer)
                == shared.byLayerLineTypeLayers.end())
            {
                shared.byLayerLineTypeLayers.push_back(layer);
            }
        }
    }
    // 依赖：子共享几何改了，本共享几何的用户要重新展开
    shared.childShared.clear();
    for (const GsSharedUse& use : shared.children)
    {
        Shared& child = sharedFor(*use.drawable);
        child.parents.insert(&shared);
        child.glyph = child.glyph || use.glyph;
        shared.childShared.push_back(&child);
    }

    // 记录与图元记录放进数据区
    shared.prims = m_primArena.allocate(static_cast<std::uint32_t>(out.prims.size()));
    for (std::size_t i = 0; i < kGsClassCount; ++i)
    {
        const GsClass c = static_cast<GsClass>(i);
        auto& records = out.records[i];
        if (records.empty() || !m_classArenas[i])
        {
            continue;
        }
        rebasePrims(c, records, 0, shared.prims.offset);
        shared.ranges[i] = m_classArenas[i]->allocate(
            static_cast<std::uint32_t>(records.size() / gsTexelsPerRecord(c)));
        stage(*m_classArenas[i], shared.ranges[i], asBytes(records));
    }
    stage(m_primArena, shared.prims, asBytes(out.prims));
    ++m_version;
}

void GsModel::releaseShared(Shared& shared)
{
    for (std::size_t i = 0; i < kGsClassCount; ++i)
    {
        if (m_classArenas[i] && !shared.ranges[i].empty())
        {
            m_classArenas[i]->free(shared.ranges[i]);
        }
        shared.ranges[i] = {};
    }
    if (!shared.prims.empty())
    {
        m_primArena.free(shared.prims);
    }
    shared.primRecords.clear();
    shared.children.clear();
    shared.childShared.clear();
    shared.infinite.clear();
    shared.images.clear();
    shared.explicitDashed = false;
    shared.byBlockLineType = false;
    shared.byLayerLineTypeLayers.clear();
    shared.compiled = false;
}

void GsModel::markSharedDirty(Shared& shared)
{
    if (shared.dirty && m_dirtyShared.count(&shared))
    {
        return;
    }
    shared.dirty = true;
    m_dirtyShared.insert(&shared);
    for (Node* user : shared.users)
    {
        if (user->cell)
        {
            markCellDirty(*user->cell);
        }
    }
    for (Shared* parent : shared.parents)
    {
        markSharedDirty(*parent);
    }
}

void GsModel::destroyShared(const IGiDrawable* drawable)
{
    auto it = m_shared.find(drawable);
    if (it == m_shared.end())
    {
        return;
    }
    Shared* shared = it->second.get();
    // 用到它的节点与共享几何都要重新编译；之后不会再引用已释放的块（块参照找不到块定义就不画）
    markSharedDirty(*shared);
    for (Node* user : shared->users)
    {
        user->uses.erase(std::remove(user->uses.begin(), user->uses.end(), shared), user->uses.end());
    }
    for (auto& [key, other] : m_shared)
    {
        other->parents.erase(shared);
    }
    m_dirtyShared.erase(shared);
    releaseShared(*shared);
    m_shared.erase(it);
}

GsAttributes GsModel::resolveAgainst(const GsAttributes& inner, const GsAttributes& outer)
{
    // inner 是共享几何里一处嵌套使用的属性（随块指外层实例、实例图层指外层的实例图层），outer 是外层已解析的属性
    GsAttributes r = inner;
    const std::uint16_t outerLayer = outer.layer;
    auto layerOf = [outerLayer](std::uint16_t layer) { return layer == kGsLayerInstance ? outerLayer : layer; };
    r.layer = layerOf(inner.layer);

    if (inner.color.kind == GsKind::ByBlock)
    {
        r.color = outer.color;
    }
    else if (inner.color.kind == GsKind::ByLayer)
    {
        r.color.layer = layerOf(inner.color.layer);
    }
    if (r.color.kind == GsKind::ByLayer && r.color.layer == kGsLayerNone)
    {
        r.color = GsColorRef();
    }

    if (inner.lineType.kind == GsKind::ByBlock)
    {
        r.lineType = outer.lineType;
    }
    else if (inner.lineType.kind == GsKind::ByLayer)
    {
        r.lineType.layer = layerOf(inner.lineType.layer);
    }
    if (r.lineType.kind == GsKind::ByLayer && r.lineType.layer == kGsLayerNone)
    {
        r.lineType = GsLineTypeRef();
    }

    if (inner.lineWeight.kind == GsKind::ByBlock)
    {
        r.lineWeight = outer.lineWeight;
    }
    else if (inner.lineWeight.kind == GsKind::ByLayer)
    {
        r.lineWeight.layer = layerOf(inner.lineWeight.layer);
    }
    if (r.lineWeight.kind == GsKind::ByLayer && r.lineWeight.layer == kGsLayerNone)
    {
        r.lineWeight = GsLineWeightRef{GsKind::Value, static_cast<std::int16_t>(DM::WidthByLayer), kGsLayerNone};
    }
    return r;
}

bool GsModel::layerDashed(std::uint16_t layer) const
{
    if (layer >= m_layers.size())
    {
        return false;
    }
    const std::uint32_t lineType = m_layers[layer].lineTypeAndWeight & 0xFFFFu;
    return lineType != 0 && lineType < m_lineTypeDashed.size() && m_lineTypeDashed[lineType];
}

bool GsModel::isDashed(const Shared& shared, const GsAttributes& byBlock)
{
    if (shared.explicitDashed)
    {
        return true;
    }
    if (shared.byBlockLineType)
    {
        const GsLineTypeRef& lt = byBlock.lineType;
        if ((lt.kind == GsKind::Value && lt.index != 0) || (lt.kind == GsKind::ByLayer && layerDashed(lt.layer)))
        {
            return true;
        }
    }
    for (std::uint16_t layer : shared.byLayerLineTypeLayers)
    {
        if (layerDashed(layer == kGsLayerInstance ? byBlock.layer : layer))
        {
            return true;
        }
    }
    return false;
}

bool GsModel::flattenCheck(Shared& shared, const GiTransform& transform, const GsAttributes& byBlock, bool* nonUniform,
                           int depth)
{
    if (depth > kMaxExpandDepth)
    {
        return false;
    }
    const bool similar = transform.isSimilarity();
    if (!similar)
    {
        if (nonUniform)
        {
            *nonUniform = true;
        }
        if (isDashed(shared, byBlock))
        {
            return true;
        }
    }
    for (const GsSharedUse& use : shared.children)
    {
        Shared& child = sharedFor(*use.drawable);
        if (flattenCheck(child, transform * use.transform, resolveAgainst(use.byBlock, byBlock), nonUniform, depth + 1))
        {
            return true;
        }
    }
    return false;
}

void GsModel::expand(Shared& shared, const GiTransform& transform, const GsAttributes& byBlock, double lineTypeScale,
                     std::vector<Leaf>& leaves, int depth)
{
    if (depth > kMaxExpandDepth)
    {
        return;
    }
    // 只读：共享几何在分块编译之前都已编译好（更新时先编译脏的；新的在第一次 sharedFor 时编译，子对象随之编译），
    // 所以可以在多个线程上同时展开
    leaves.push_back({&shared, transform, byBlock, lineTypeScale});
    for (std::size_t i = 0; i < shared.children.size() && i < shared.childShared.size(); ++i)
    {
        const GsSharedUse& use = shared.children[i];
        expand(*shared.childShared[i], transform * use.transform, resolveAgainst(use.byBlock, byBlock),
               lineTypeScale * use.lineTypeScale, leaves, depth + 1);
    }
}

GsInstanceRecord GsModel::instanceRecord(const Leaf& leaf, const GePoint3d& origin, std::uint32_t slot,
                                         std::uint32_t cell) const
{
    // 世界 = 变换(共享原点 + 局部)；相对分块原点 = 线性部分·局部 + (变换(共享原点) - 分块原点)
    const GiTransform t = m_rootTransform * leaf.transform;
    const GePoint3d anchor = t.apply(leaf.shared->origin);
    GsInstanceRecord r;
    r.linear = {static_cast<float>(t.a()), static_cast<float>(t.b()), static_cast<float>(t.c()),
                static_cast<float>(t.d())};
    double scale = 1.0;
    if (!t.isSimilarity(&scale))
    {
        scale = 1.0;
    }
    r.translate = {static_cast<float>(anchor.x - origin.x), static_cast<float>(anchor.y - origin.y),
                   static_cast<float>(scale), static_cast<float>(leaf.lineTypeScale)};
    r.slot = slot;
    const GsAttributes& b = leaf.byBlock;
    r.byBlockColor = b.color.rgba;
    const std::uint32_t colorKind = b.color.kind == GsKind::ByLayer ? 1u : 0u;
    const std::uint32_t lineTypeKind = b.lineType.kind == GsKind::ByLayer ? 1u : 0u;
    const std::uint32_t lineWeightKind = b.lineWeight.kind == GsKind::ByLayer ? 1u : 0u;
    r.byBlockKinds = colorKind | (lineTypeKind << 2) | (lineWeightKind << 4);
    // 随块属性随层时用的图层：颜色、线型、线宽来自同一个调用方，取第一个随层的
    std::uint16_t byBlockLayer = kGsLayerNone;
    if (colorKind)
    {
        byBlockLayer = b.color.layer;
    }
    else if (lineTypeKind)
    {
        byBlockLayer = b.lineType.layer;
    }
    else if (lineWeightKind)
    {
        byBlockLayer = b.lineWeight.layer;
    }
    r.layers = static_cast<std::uint32_t>(b.layer) | (static_cast<std::uint32_t>(byBlockLayer) << 16);
    r.byBlockLineTypeAndWeight = gsPackLineTypeAndWeight(b.lineType.kind == GsKind::Value ? b.lineType.index : 0,
                                                         b.lineWeight.kind == GsKind::Value ? b.lineWeight.code : 0);
    r.cell = cell;
    if (leaf.shared->glyph)
    {
        // 字高：字形坐标里竖直的一个单位在世界里垂直于基线的长度
        const GeVector3d baseline = t.applyVector(GeVector3d(1.0, 0.0));
        const double length = std::hypot(baseline.x, baseline.y);
        r.textHeight = length > 0.0 ? static_cast<float>(std::fabs(t.determinant()) / length) : 0.0f;
    }
    r.rootScale = static_cast<float>(rootScale());
    return r;
}

double GsModel::rootScale() const
{
    double scale = 1.0;
    if (!m_rootTransform.isSimilarity(&scale))
    {
        scale = std::sqrt(std::fabs(m_rootTransform.determinant()));
    }
    return scale;
}

// ---------------------------------------------------------------------------
// 分块的编译
// ---------------------------------------------------------------------------

void GsModel::buildCell(const Cell& cell, CellBuild& b, GsCompiler& compiler, WorkerContext& context)
{
    // 只写本分块的节点与 b：分块之间可以在不同线程上同时构建（RENDER_PLAN.md 第 4.3.11 节）；
    // 数据区的分配、上传与依赖索引（共享几何的引用者）留给 commitCell 在当前线程上做
    b.sources.push_back({});  // 顶层几何的恒等实例
    // 每个共享几何的实例：按节点顺序排，同一节点的实例连续
    std::map<Shared*, std::vector<std::pair<Node*, Cell::InstanceSource>>> leavesByShared;

    // 同分块内顶层节点按绘图次序升序排列，保证 GsClass::Glyph 合批为 1 条间接命令后仍严格遵守绘图次序（D7）
    std::vector<Node*> orderedNodes = cell.nodes;
    std::sort(orderedNodes.begin(), orderedNodes.end(), [this](const Node* a, const Node* b) {
        const std::uint32_t orderA = m_states[a->slot].order;
        const std::uint32_t orderB = m_states[b->slot].order;
        return orderA != orderB ? (orderA < orderB) : (a < b);
    });

    GsCompiled out;
    std::vector<Leaf> leaves;
    for (Node* node : orderedNodes)
    {
        out.clear();
        GiStreamDrawable drawable(node->stream);
        compiler.compileNode(drawable, node->slot, cell.origin, out, node->tolerance);
        node->curveTolerance = out.curveTolerance;
        node->defaultCurveTolerance = out.defaultCurveTolerance;
        node->hasNurbs = out.hasNurbs;
        b.maxCurveTolerance = std::max(b.maxCurveTolerance, out.curveTolerance);
        b.maxGlyphHeight = std::max(b.maxGlyphHeight, out.maxGlyphHeight);

        const std::uint32_t primBase = static_cast<std::uint32_t>(b.prims.size());
        const auto& arcs = out.records[static_cast<std::size_t>(GsClass::Arc)];
        for (std::size_t i = 0; i + 1 < arcs.size(); i += 2)
        {
            b.maxArcRadius = std::max(b.maxArcRadius, arcs[i].z);
        }
        for (std::size_t i = 0; i < kGsClassCount; ++i)
        {
            const GsClass c = static_cast<GsClass>(i);
            auto& src = out.records[i];
            if (src.empty())
            {
                node->ranges[i] = {};
                continue;
            }
            const std::size_t first = b.records[i].size();
            b.records[i].insert(b.records[i].end(), src.begin(), src.end());
            rebasePrims(c, b.records[i], first, primBase);
            node->ranges[i] = {static_cast<std::uint32_t>(first / gsTexelsPerRecord(c)),
                               static_cast<std::uint32_t>(src.size() / gsTexelsPerRecord(c))};
        }
        b.prims.insert(b.prims.end(), out.prims.begin(), out.prims.end());

        // 按线型画的线的长度摘要：每种线型留最长的
        b.hasPieces = b.hasPieces || out.hasPieces;
        for (const GsRunSummary& run : out.runs)
        {
            auto it = std::find_if(b.runs.begin(), b.runs.end(),
                                   [&run](const GsRunSummary& r) { return r.lineType == run.lineType; });
            if (it == b.runs.end())
            {
                b.runs.push_back(run);
            }
            else
            {
                it->length = std::max(it->length, run.length);
            }
        }

        // 图片：每张一条
        node->images.clear();
        for (std::size_t k = 0; k < out.images.size(); ++k)
        {
            Cell::Image image;
            image.record = node->ranges[static_cast<std::size_t>(GsClass::Image)].offset + static_cast<std::uint32_t>(k);
            image.local = true;
            image.source = out.images[k];
            node->images.push_back(static_cast<std::uint32_t>(b.images.size()));
            b.images.push_back(std::move(image));
        }

        // 无限线（整体变换在 rebuildInfiniteLines 里代入）
        for (GsInfiniteLine line : out.infinite)
        {
            line.prim += primBase;
            b.infinite.push_back(line);
        }

        // 块参照、字形：展开到叶子。依赖索引（共享几何的引用者）在 commitCell 里只增删变化的部分
        b.oldUses.emplace_back(node, std::move(node->uses));
        node->uses.clear();
        node->groups.clear();
        node->nonUniform = out.hasNonUniformUse;
        for (const GsSharedUse& use : out.shared)
        {
            Shared& shared = context.sharedOf(*use.drawable, use.glyph);
            if (std::find(node->uses.begin(), node->uses.end(), &shared) == node->uses.end())
            {
                node->uses.push_back(&shared);
            }
            leaves.clear();
            expand(shared, use.transform, use.byBlock, use.lineTypeScale, leaves, 0);
            for (const Leaf& leaf : leaves)
            {
                leavesByShared[leaf.shared].push_back(
                    {node, {leaf.shared, leaf.transform, leaf.byBlock, node->slot, leaf.lineTypeScale}});
                // 共享几何里的射线、构造线：按这个插入变换到世界坐标，图元记录复制一份并代入实例的属性
                for (const GsInfiniteLine& local : leaf.shared->infinite)
                {
                    GsPrimRecord p = leaf.shared->primRecords[local.prim];
                    p.slot = node->slot;
                    p.lineTypeScale *= static_cast<float>(leaf.lineTypeScale);  // 无限线不经实例记录
                    GsInfiniteLine line;
                    line.base = leaf.transform.apply(local.base);
                    line.direction = leaf.transform.applyVector(local.direction);
                    line.ray = local.ray;
                    // 随块与实例图层在这里代入（无限线不经实例记录）
                    const GsAttributes& bb = leaf.byBlock;
                    const GsKind colorKind = static_cast<GsKind>(p.kinds & 3u);
                    if (colorKind == GsKind::ByBlock)
                    {
                        p.color = bb.color.rgba;
                        p.kinds = (p.kinds & ~3u) | static_cast<std::uint32_t>(bb.color.kind);
                        p.layers0 = (p.layers0 & 0xFFFFu) | (static_cast<std::uint32_t>(bb.color.layer) << 16);
                    }
                    if ((p.layers0 & 0xFFFFu) == kGsLayerInstance)
                    {
                        p.layers0 = (p.layers0 & 0xFFFF0000u) | bb.layer;
                    }
                    line.prim = static_cast<std::uint32_t>(b.prims.size());
                    b.prims.push_back(p);
                    b.infinite.push_back(line);
                }
            }
        }

        // 包围框
        if (!node->global)
        {
            if (!b.hasBounds)
            {
                b.minCorner = node->minCorner;
                b.maxCorner = node->maxCorner;
                b.hasBounds = true;
            }
            else
            {
                b.minCorner.x = std::min(b.minCorner.x, node->minCorner.x);
                b.minCorner.y = std::min(b.minCorner.y, node->minCorner.y);
                b.maxCorner.x = std::max(b.maxCorner.x, node->maxCorner.x);
                b.maxCorner.y = std::max(b.maxCorner.y, node->maxCorner.y);
            }
        }
    }

    // 实例：恒等实例之后按共享几何分组（序号相对本分块的实例区段，commitCell 里加上区段起点）
    for (auto& [shared, list] : leavesByShared)
    {
        GsInstanceGroup group;
        group.shared = shared;
        group.firstInstance = static_cast<std::uint32_t>(b.sources.size());
        Node* current = nullptr;
        for (auto& [node, source] : list)
        {
            if (node != current)
            {
                node->groups.push_back({shared, static_cast<std::uint32_t>(b.sources.size()), 0});
                current = node;
            }
            ++node->groups.back().count;
            b.sources.push_back(source);
        }
        group.count = static_cast<std::uint32_t>(b.sources.size()) - group.firstInstance;
        b.groups.push_back(group);
        // 块里的图片：每张按这组实例画
        for (std::size_t k = 0; k < shared->images.size(); ++k)
        {
            Cell::Image image;
            image.record = shared->ranges[static_cast<std::size_t>(GsClass::Image)].offset + static_cast<std::uint32_t>(k);
            image.firstInstance = group.firstInstance;
            image.instanceCount = group.count;
            image.source = shared->images[k];
            b.images.push_back(std::move(image));
        }
    }
}

void GsModel::commitCell(Cell& cell, CellBuild& b)
{
    releaseCell(cell);
    cell.dirty = false;
    cell.hasBounds = b.hasBounds;
    cell.minCorner = b.minCorner;
    cell.maxCorner = b.maxCorner;
    cell.runs = std::move(b.runs);
    cell.hasPieces = b.hasPieces;
    cell.groups = std::move(b.groups);
    cell.images = std::move(b.images);
    cell.infinite = std::move(b.infinite);
    cell.maxArcRadius = b.maxArcRadius;
    cell.maxGlyphHeight = b.maxGlyphHeight;
    cell.maxCurveTolerance = b.maxCurveTolerance;

    // 依赖索引只增删变化的部分：常用字形的引用者有几万个，每次重编都先删后插会在大集合上做几千次哈希操作
    for (auto& [node, oldUses] : b.oldUses)
    {
        for (Shared* s : node->uses)
        {
            if (std::find(oldUses.begin(), oldUses.end(), s) == oldUses.end())
            {
                s->users.insert(node);
            }
        }
        for (Shared* old : oldUses)
        {
            if (std::find(node->uses.begin(), node->uses.end(), old) == node->uses.end())
            {
                old->users.erase(node);
            }
        }
    }

    // 分配并写入
    cell.prims = m_primArena.allocate(static_cast<std::uint32_t>(b.prims.size()));
    for (std::size_t i = 0; i < kGsClassCount; ++i)
    {
        const GsClass c = static_cast<GsClass>(i);
        if (b.records[i].empty() || !m_classArenas[i])
        {
            continue;
        }
        rebasePrims(c, b.records[i], 0, cell.prims.offset);
        cell.ranges[i] = m_classArenas[i]->allocate(static_cast<std::uint32_t>(b.records[i].size() / gsTexelsPerRecord(c)));
        stage(*m_classArenas[i], cell.ranges[i], asBytes(b.records[i]));
    }
    stage(m_primArena, cell.prims, asBytes(b.prims));
    for (GsInfiniteLine& line : cell.infinite)
    {
        line.prim += cell.prims.offset;
    }
    if (!cell.infinite.empty())
    {
        m_infiniteDirty = true;
    }

    cell.instances = m_instanceArena.allocate(static_cast<std::uint32_t>(b.sources.size()));
    cell.instanceSources = std::move(b.sources);
    // 绝对位置：组与节点的实例序号加上区段起点；节点的几何范围加上数据区里的起点
    for (GsInstanceGroup& g : cell.groups)
    {
        g.firstInstance += cell.instances.offset;
    }
    for (Cell::Image& image : cell.images)
    {
        image.firstInstance += cell.instances.offset;
        if (image.local)
        {
            image.record += cell.ranges[static_cast<std::size_t>(GsClass::Image)].offset;
        }
    }
    for (Node* node : cell.nodes)
    {
        for (std::size_t i = 0; i < kGsClassCount; ++i)
        {
            if (!node->ranges[i].empty())
            {
                node->ranges[i].offset += cell.ranges[i].offset;
            }
        }
        for (GsInstanceGroup& g : node->groups)
        {
            g.firstInstance += cell.instances.offset;
        }
    }
    const std::vector<GsInstanceRecord> instances = instanceRecords(cell);
    buildCommands(cell, instances);
    stage(m_instanceArena, cell.instances, asBytes(instances));
    ++m_version;
}

void GsModel::buildCommands(Cell& cell, const std::vector<GsInstanceRecord>& instances) const
{
    // 分块的绘制命令备好：每帧收集可见分块时整段复制，不再逐个去取共享几何的区段（大图纸上那要几毫秒）。
    // 字形实例组与圆弧区段另放，带上 LOD 的上界，收集时按当前比例整组跳过或改用小圆弧程序（第 4.3.10 节）
    for (auto& commands : cell.commands)
    {
        commands.clear();
    }
    cell.lodCommands.clear();
    // 实例变换的最大伸缩（线性部分的最大奇异值）
    auto sigmaMax = [](const GsInstanceRecord& r) {
        const double a = r.linear[0], b = r.linear[1], c = r.linear[2], d = r.linear[3];
        const double p = (a * a + b * b + c * c + d * d) * 0.5;
        const double q = std::fabs(a * d - b * c);
        return std::sqrt(p + std::sqrt(std::max(p * p - q * q, 0.0)));
    };
    auto add = [&cell](GsClass c, const GsRange& range, std::uint32_t instanceCount, std::uint32_t firstInstance,
                       float textHeight, float arcRadius) {
        if (range.empty() || c == GsClass::Image)
        {
            return;
        }
        const std::uint32_t v = gsVerticesPerRecord(c);
        const RhiDrawIndirectArgs args{v * range.count, instanceCount, v * range.offset, firstInstance};
        if (textHeight > 0.0f || c == GsClass::Arc)
        {
            cell.lodCommands.push_back({c, args, textHeight, arcRadius});
        }
        else
        {
            cell.commands[static_cast<std::size_t>(c)].push_back(args);
        }
    };
    const double topSigma = instances.empty() ? 1.0 : sigmaMax(instances.front());
    const float topArcRadius = static_cast<float>(cell.maxArcRadius * topSigma);
    const float topGlyphHeight = static_cast<float>(cell.maxGlyphHeight * topSigma);
    for (std::size_t i = 0; i < kGsClassCount; ++i)
    {
        const GsClass c = static_cast<GsClass>(i);
        const float textHeight = c == GsClass::Glyph ? topGlyphHeight : 0.0f;
        add(c, cell.ranges[i], 1, cell.instances.offset, textHeight, topArcRadius);
    }
    for (const GsInstanceGroup& g : cell.groups)
    {
        const Shared* shared = static_cast<const Shared*>(g.shared);
        float textHeight = 0.0f;
        double sigma = 0.0;
        for (std::uint32_t k = 0; k < g.count; ++k)
        {
            const std::size_t index = g.firstInstance - cell.instances.offset + k;
            if (index < instances.size())
            {
                textHeight = std::max(textHeight, instances[index].textHeight);
                sigma = std::max(sigma, sigmaMax(instances[index]));
            }
        }
        // 不是字形时不按字高跳过（textHeight 为 0）；块内含 Slug 字形时按其最大视在字高参与 LOD
        const float groupText = shared->glyph ? std::max(textHeight, std::numeric_limits<float>::min()) : 0.0f;
        for (std::size_t i = 0; i < kGsClassCount; ++i)
        {
            const GsClass c = static_cast<GsClass>(i);
            const float classText = (c == GsClass::Glyph && shared->maxGlyphHeight > 0.0f)
                ? static_cast<float>(shared->maxGlyphHeight * sigma)
                : groupText;
            add(c, shared->ranges[i], g.count, g.firstInstance, classText,
                static_cast<float>(shared->maxArcRadius * sigma));
        }
    }
}

void GsModel::compileDirtyCells()
{
    if (m_dirtyCells.empty())
    {
        return;
    }
    YICAD_SCOPED_TIMER(yicad::counters::gsCompile());
    std::vector<Cell*> dirty;
    dirty.reserve(m_dirtyCells.size());
    for (Cell* cell : m_dirtyCells)
    {
        if (cell->dirty)
        {
            dirty.push_back(cell);
        }
    }
    m_dirtyCells.clear();
    // 重的放前面：分块大小不一，先领大的，最后剩下的都是小的，各线程差不多同时干完
    std::sort(dirty.begin(), dirty.end(), [](const Cell* a, const Cell* b) { return a->weight > b->weight; });

    // 每个线程一个编译器与一份带缓存的上下文；分块之间并行构建，再在当前线程上依次提交
    const unsigned workers = gsWorkerCount();
    std::vector<std::unique_ptr<WorkerContext>> contexts;
    std::vector<std::unique_ptr<GsCompiler>> compilers;
    for (unsigned w = 0; w < workers; ++w)
    {
        contexts.push_back(std::make_unique<WorkerContext>(*this));
        compilers.push_back(std::make_unique<GsCompiler>(*contexts.back()));
    }
    std::vector<CellBuild> builds(dirty.size());
    gsParallelFor(dirty.size(), kMinParallelCells, [&](std::size_t i, unsigned worker) {
        buildCell(*dirty[i], builds[i], *compilers[worker], *contexts[worker]);
    });
    for (std::size_t i = 0; i < dirty.size(); ++i)
    {
        commitCell(*dirty[i], builds[i]);
    }
}

std::vector<GsInstanceRecord> GsModel::instanceRecords(const Cell& cell) const
{
    std::vector<GsInstanceRecord> instances;
    instances.reserve(cell.instanceSources.size());
    for (const Cell::InstanceSource& s : cell.instanceSources)
    {
        if (!s.shared)
        {
            // 顶层几何：恒等变换（容器模型为整体变换）
            GsInstanceRecord identity;
            const GePoint3d moved = m_rootTransform.apply(cell.origin);
            identity.linear = {static_cast<float>(m_rootTransform.a()), static_cast<float>(m_rootTransform.b()),
                               static_cast<float>(m_rootTransform.c()), static_cast<float>(m_rootTransform.d())};
            double scale = 1.0;
            if (!m_rootTransform.isSimilarity(&scale))
            {
                scale = 1.0;
            }
            identity.translate = {static_cast<float>(moved.x - cell.origin.x), static_cast<float>(moved.y - cell.origin.y),
                                  static_cast<float>(scale), 1.0f};
            identity.cell = cell.index;
            identity.rootScale = static_cast<float>(rootScale());
            instances.push_back(identity);
        }
        else
        {
            instances.push_back(
                instanceRecord({s.shared, s.transform, s.byBlock, s.lineTypeScale}, cell.origin, s.slot, cell.index));
        }
    }
    return instances;
}

// ---------------------------------------------------------------------------
// 表
// ---------------------------------------------------------------------------

std::uint16_t GsModel::layerIndexOf(DmTypedId<DmLayer> layerId)
{
    DmLayer* layer = layerId.get();
    if (!layer)
    {
        return kGsLayerNone;
    }
    auto it = m_layerIndex.find(layerId);
    if (it != m_layerIndex.end())
    {
        return it->second;
    }
    const std::uint16_t index = static_cast<std::uint16_t>(m_layers.size());
    m_layerIndex[layerId] = index;
    GsLayerRecord record;
    const DmPen pen = layer->getPen();
    const DmColor& color = pen.getColor();
    record.color = gsPackColor(color.red(), color.green(), color.blue(), color.alpha());
    const DmTypedId<DmLineType> ltId = pen.lineTypeId();
    const std::uint16_t lineType = isByLayerOrByBlock(ltId) ? 0 : lineTypeIndexOf(ltId);
    record.lineTypeAndWeight = gsPackLineTypeAndWeight(lineType, pen.getWidth());
    record.flags = layer->isFrozen() ? kGsLayerFrozen : 0;
    m_layers.push_back(record);
    m_tablesDirty = true;
    return index;
}

std::uint16_t GsModel::lineTypeIndexOf(DmTypedId<DmLineType> lineTypeId)
{
    if (m_lineTypes.empty())
    {
        m_lineTypes.push_back(GsLineTypeRecord{});  // 0：连续线
        m_lineTypeDashed.push_back(false);
        m_lineTypeMetrics.emplace_back(0.0, 0.0);
    }
    if (isContinuous(lineTypeId))
    {
        return 0;
    }
    auto it = m_lineTypeIndex.find(lineTypeId);
    if (it != m_lineTypeIndex.end())
    {
        return it->second;
    }
    DmLineType* lineType = lineTypeId.get();
    if (!lineType)
    {
        return 0;
    }
    const std::uint16_t index = static_cast<std::uint16_t>(m_lineTypes.size());
    m_lineTypeIndex[lineTypeId] = index;
    setLineTypeEntry(index, lineType->getLineTypeData());
    return index;
}

std::uint16_t GsModel::patternIndexOf(const std::vector<double>& dashes)
{
    if (m_lineTypes.empty())
    {
        lineTypeIndexOf(DmTypedId<DmLineType>{});
    }
    auto it = m_patternIndex.find(dashes);
    if (it != m_patternIndex.end())
    {
        return it->second;
    }
    const std::uint16_t index = static_cast<std::uint16_t>(m_lineTypes.size());
    m_patternIndex[dashes] = index;
    setLineTypeEntry(index, dashes);
    return index;
}

void GsModel::setLineTypeEntry(std::uint16_t index, const std::vector<double>& dashes)
{
    if (index >= m_lineTypes.size())
    {
        m_lineTypes.resize(index + 1);
        m_lineTypeDashed.resize(index + 1, false);
        m_lineTypeMetrics.resize(index + 1);
    }
    m_lineTypes[index] = lineTypeRecord(dashes);
    m_lineTypeDashed[index] = true;
    double period = 0.0;
    double center = 0.0;
    gsPatternMetrics(dashes, period, center);
    m_lineTypeMetrics[index] = {period, center};
    m_tablesDirty = true;
}

bool GsModel::lineTypeMetrics(const GsLineTypeRef& lineType, double& period, double& firstDashCenter) const
{
    std::uint32_t index = 0;
    if (lineType.kind == GsKind::Value)
    {
        index = lineType.index;
    }
    else if (lineType.kind == GsKind::ByLayer && lineType.layer < m_layers.size())
    {
        index = m_layers[lineType.layer].lineTypeAndWeight & 0xFFFFu;
    }
    if (index == 0 || index >= m_lineTypeMetrics.size() || !(m_lineTypeMetrics[index].first > 0.0))
    {
        return false;
    }
    period = m_lineTypeMetrics[index].first;
    firstDashCenter = m_lineTypeMetrics[index].second;
    return true;
}

bool GsModel::readLineTypeScale()
{
    double scale = 1.0;
    if (m_document)
    {
        scale = m_document->getVariableDouble(QStringLiteral("$LTSCALE"), 1.0);
        if (!std::isfinite(scale) || scale <= 0.0)
        {
            scale = 1.0;
        }
    }
    const bool changed = scale != m_lineTypeScale;
    m_lineTypeScale = scale;
    return changed;
}

void GsModel::resplitLongRuns()
{
    for (auto& cell : m_cells)
    {
        if (!cell || cell->dirty)
        {
            continue;
        }
        bool resplit = cell->hasPieces;
        for (const GsRunSummary& run : cell->runs)
        {
            double period = 0.0;
            double center = 0.0;
            if (!resplit && lineTypeMetrics(run.lineType, period, center)
                && run.length / (period * m_lineTypeScale) > kGsPieceLimitPeriods)
            {
                resplit = true;
            }
        }
        if (resplit)
        {
            markCellDirty(*cell);
        }
    }
}

bool GsModel::readLayers()
{
    bool lineTypeChanged = false;
    // 已知的图层原地刷新（序号不变，编译过的几何仍然有效），文档里新的图层追加
    if (m_document && m_document->getLayerTable())
    {
        for (DmLayer* layer : *m_document->getLayerTable())
        {
            if (layer)
            {
                layerIndexOf(DmTypedId<DmLayer>(layer->getId()));
            }
        }
    }
    for (auto& [layerId, index] : m_layerIndex)
    {
        DmLayer* layer = layerId.get();
        if (!layer)
        {
            continue;
        }
        const DmPen pen = layer->getPen();
        const DmColor& color = pen.getColor();
        GsLayerRecord& record = m_layers[index];
        record.color = gsPackColor(color.red(), color.green(), color.blue(), color.alpha());
        const DmTypedId<DmLineType> ltId = pen.lineTypeId();
        const std::uint16_t lineType = isByLayerOrByBlock(ltId) ? 0 : lineTypeIndexOf(ltId);
        lineTypeChanged = lineTypeChanged || (record.lineTypeAndWeight & 0xFFFFu) != lineType;
        record.lineTypeAndWeight = gsPackLineTypeAndWeight(lineType, pen.getWidth());
        record.flags = layer->isFrozen() ? kGsLayerFrozen : 0;
    }
    m_tablesDirty = true;
    return lineTypeChanged;
}

void GsModel::readLineTypes()
{
    // 线型的图案改了：已知的线型原地重读（序号不变，编译过的几何里的序号仍然对）
    for (auto& [ltId, index] : m_lineTypeIndex)
    {
        DmLineType* lt = ltId.get();
        if (!lt)
        {
            continue;
        }
        setLineTypeEntry(index, lt->getLineTypeData());
    }
    m_tablesDirty = true;
}

void GsModel::setStateFlag(std::uint32_t slot, std::uint32_t flag, bool on)
{
    GsObjectState& s = m_states[slot];
    const std::uint32_t flags = on ? (s.flags | flag) : (s.flags & ~flag);
    if (flags != s.flags)
    {
        s.flags = flags;
        markStateDirty(slot);
    }
}

void GsModel::markStateDirty(std::uint32_t slot)
{
    m_statesDirtyBegin = std::min(m_statesDirtyBegin, slot);
    m_statesDirtyEnd = std::max(m_statesDirtyEnd, slot + 1);
    // 改动少时逐个上传：点选两个相隔很远的实体时，按范围上传会把中间几十万个槽位都传一遍
    if (m_dirtySlots.size() <= kSparseStateUploads)
    {
        m_dirtySlots.push_back(slot);
    }
}

bool GsModel::isSelectedSlot(std::uint32_t slot) const
{
    return slot < m_states.size() && (m_states[slot].flags & kGsStateSelected) != 0;
}

void GsModel::updateSelection()
{
    YICAD_SCOPED_TIMER(yicad::counters::regenSelection());
    // 选中标记就在对象状态里；上一次选中的槽位列表用来清掉不再选中的（第 4.9 节：只改变化的槽位）
    std::vector<std::uint32_t> selected;
    if (m_selection && m_selection->hasMoreThan(m_slotNodes.size() / 8))
    {
        // 选中的多（全选）：遍历全部对象问选择集，比逐个按实体找槽位快（少一次按 ID 找实体、一次按实体找节点）
        selected.reserve(m_slotNodes.size());
        for (std::uint32_t slot = 0; slot < m_slotNodes.size(); ++slot)
        {
            const Node* node = m_slotNodes[slot];
            if (!node)
            {
                continue;
            }
            const bool on = m_selection->isSelected(*node->entity);
            setStateFlag(slot, kGsStateSelected, on);
            if (on)
            {
                selected.push_back(slot);
            }
        }
    }
    else
    {
        if (m_selection)
        {
            const std::vector<DmEntity*> entities = m_selection->selectedEntities();
            selected.reserve(entities.size());
            for (DmEntity* e : entities)
            {
                const std::uint32_t slot = slotOf(e);
                if (slot != kGsNoSlot)
                {
                    selected.push_back(slot);
                }
            }
        }
        // 先清掉上一次的，再标这一次的：两次都选中的槽位标记不变，不算改动
        std::vector<std::uint8_t> keep;
        if (!m_selectedSlots.empty())
        {
            keep.assign(m_states.size(), 0);
            for (std::uint32_t slot : selected)
            {
                keep[slot] = 1;
            }
            for (std::uint32_t slot : m_selectedSlots)
            {
                if (slot < keep.size() && !keep[slot])
                {
                    setStateFlag(slot, kGsStateSelected, false);
                }
            }
        }
        for (std::uint32_t slot : selected)
        {
            setStateFlag(slot, kGsStateSelected, true);
        }
    }
    m_selectedSlots = std::move(selected);
}

std::uint32_t GsModel::slotOf(const DmEntity* entity) const
{
    auto it = m_nodes.find(entity);
    return it == m_nodes.end() ? kGsNoSlot : it->second->slot;
}

// ---------------------------------------------------------------------------
// 更新
// ---------------------------------------------------------------------------

void GsModel::update(GsDevice& device)
{
    if (!m_device)
    {
        m_device = device.shared_from_this();
    }

    applyFinishedRefinements();

    // 文档模型的整图重建计整个过程：建节点、编译分块与共享几何、上传（与原先旧渲染器的 render.regen 同一口径）；
    // 容器模型（预览等）内容一变就整体重建，不计入
    std::optional<yicad::ScopedTimer> regenTimer;
    const bool fullRebuild = m_fullRebuild;
    if (fullRebuild)
    {
        if (m_document && yicad::Profiler::isEnabled())
        {
            regenTimer.emplace(yicad::counters::regen());
        }
        m_compileContext->beginSweep();
        rebuildAll();
    }
    else if (!m_pending.isEmpty())
    {
        YICAD_SCOPED_TIMER(yicad::counters::gsChanges());
        const PendingChanges pending = std::move(m_pending);
        m_pending = {};
        const bool layers = pending.layersChanged;
        const bool lineTypes = pending.lineTypesChanged;
        const bool variables = pending.variablesChanged;
        for (const void* destroyed : pending.destroyedEntities)
        {
            auto it = m_nodes.find(destroyed);
            if (it != m_nodes.end())
            {
                removeNode(it->second.get());
            }
            m_orders.erase(destroyed);
        }
        for (const void* destroyed : pending.destroyedBlocks)
        {
            destroyShared(static_cast<const IGiDrawable*>(static_cast<const DmBlock*>(destroyed)));
        }
        for (const DmBlock* block : pending.blocks)
        {
            if (!block)
            {
                continue;
            }
            auto it = m_shared.find(static_cast<const IGiDrawable*>(block));
            if (it != m_shared.end())
            {
                markSharedDirty(*it->second);
            }
        }
        for (const DmEntityChange& change : pending.entities)
        {
            if (!change.entity || change.ownerBlock != m_rootOwner)
            {
                continue;  // 已删除的；块定义里的图元已按块定义处理
            }
            auto it = m_nodes.find(change.entity);
            if (change.entity->isErased())
            {
                if (it != m_nodes.end())
                {
                    removeNode(it->second.get());
                }
                continue;
            }
            if (it == m_nodes.end())
            {
                Node* node = createNode(change.entity);
                placeNode(*node);
            }
            else
            {
                Node& node = *it->second;
                unplaceNode(node);
                refreshNode(node);
                placeNode(node);
            }
        }
        bool resplit = false;
        if (lineTypes)
        {
            readLineTypes();
            resplit = true;
        }
        if (layers || lineTypes)
        {
            resplit = readLayers() || resplit;
            // 图层、线型改了：非等比插入要不要展开可能变了
            for (auto& [key, node] : m_nodes)
            {
                if (node->nonUniform && node->cell)
                {
                    markCellDirty(*node->cell);
                }
            }
            ++m_version;
        }
        // LTSCALE 只改每帧常量；分了段的超长虚线（段的相位按它算）与该分段的才重新编译
        if (variables && readLineTypeScale())
        {
            resplit = true;
            ++m_version;
        }
        if (resplit)
        {
            resplitLongRuns();
        }
    }

    // 共享几何先于分块编译：分块展开实例时要用
    if (!m_dirtyShared.empty())
    {
        std::vector<Shared*> dirty(m_dirtyShared.begin(), m_dirtyShared.end());
        m_dirtyShared.clear();
        for (Shared* s : dirty)
        {
            if (s->dirty)
            {
                compileShared(*s);
            }
        }
    }
    compileDirtyCells();
    if (m_rootTransformDirty)
    {
        // 整体变换（预览的拖动）：几何不动，只重写实例记录与无限线（RENDER_PLAN.md 第 4.3.9 节）
        m_rootTransformDirty = false;
        for (auto& cell : m_cells)
        {
            if (cell && !cell->instances.empty())
            {
                const std::vector<GsInstanceRecord> instances = instanceRecords(*cell);
                buildCommands(*cell, instances);
                stage(m_instanceArena, cell->instances, asBytes(instances));
            }
        }
        m_infiniteDirty = true;
        ++m_version;
    }
    if (m_selectionDirty)
    {
        m_selectionDirty = false;
        updateSelection();
        ++m_version;
    }
    if (m_infiniteDirty)
    {
        rebuildInfiniteLines();
    }

    if (fullRebuild)
    {
        m_compileContext->endSweep();
    }
    uploadAll(device);
    m_retainedTextures.clear();
    if (m_verify)
    {
        verifyRevisions();
    }
}

void GsModel::rebuildInfiniteLines()
{
    m_infiniteDirty = false;
    std::vector<GsTexel> texels;
    for (auto& cell : m_cells)
    {
        if (!cell)
        {
            continue;
        }
        for (const GsInfiniteLine& line : cell->infinite)
        {
            auto split = [](double v, float& hi, float& lo) {
                hi = static_cast<float>(v);
                lo = static_cast<float>(v - static_cast<double>(hi));
            };
            const GePoint3d base = m_rootTransform.apply(line.base);
            const GeVector3d direction = m_rootTransform.applyVector(line.direction);
            GsTexel a;
            split(base.x, a.x, a.z);
            split(base.y, a.y, a.w);
            const double len = std::hypot(direction.x, direction.y);
            GsTexel b;
            b.x = static_cast<float>(len > 0.0 ? direction.x / len : 1.0);
            b.y = static_cast<float>(len > 0.0 ? direction.y / len : 0.0);
            b.z = line.ray ? 1.0f : 0.0f;
            b.w = bitsFloat(line.prim);
            texels.push_back(a);
            texels.push_back(b);
        }
    }
    m_infiniteCount = static_cast<std::uint32_t>(texels.size() / 2);
    if (!m_device)
    {
        return;
    }
    RhiDevice& rhi = m_device->rhi();
    const std::size_t bytes = std::max<std::size_t>(texels.size(), 2) * sizeof(GsTexel);
    if (!m_infiniteBuffer || m_infiniteBuffer->size() < bytes)
    {
        RhiBufferDesc desc;
        desc.size = std::max<std::size_t>(bytes * 2, 1024);
        desc.usage = RhiBufferUsage::Texel;
        desc.debugName = "gs infinite lines";
        m_infiniteBuffer = rhi.createBuffer(desc);
        m_boundGeneration = ~0ull;
    }
    if (!texels.empty() && m_infiniteBuffer)
    {
        const std::vector<std::byte> data = asBytes(texels);
        rhi.upload(*m_infiniteBuffer, 0, data);
    }
    ++m_version;
}

void GsModel::stage(GsArena& arena, const GsRange& range, std::vector<std::byte> bytes)
{
    if (range.empty() || bytes.empty())
    {
        return;
    }
    m_staged.push_back({&arena, range, std::move(bytes)});
}

void GsModel::uploadAll(GsDevice& device)
{
    RhiDevice& rhi = device.rhi();
    // 数据区的容量跟上分配：要复制旧内容时开一个只做复制的帧
    bool needCopy = m_primArena.needsCopy() || m_instanceArena.needsCopy();
    for (auto& arena : m_classArenas)
    {
        needCopy = needCopy || (arena && arena->needsCopy());
    }
    RhiCommandList* copies = needCopy ? &rhi.beginOffscreenFrame() : nullptr;
    bool changed = m_primArena.sync(rhi, copies);
    changed = m_instanceArena.sync(rhi, copies) || changed;
    for (auto& arena : m_classArenas)
    {
        if (arena)
        {
            changed = arena->sync(rhi, copies) || changed;
        }
    }
    if (copies)
    {
        rhi.endFrame();
    }
    for (StagedWrite& w : m_staged)
    {
        w.arena->write(rhi, w.range, w.bytes);
    }
    m_staged.clear();

    // 图片纹理
    for (auto& cell : m_cells)
    {
        if (!cell)
        {
            continue;
        }
        for (Cell::Image& image : cell->images)
        {
            if (!image.texture)
            {
                image.texture = device.imageTexture(image.source.key, image.source.load);
                if (image.texture)
                {
                    RhiBindGroupDesc desc;
                    desc.layout = device.layout(GsLayout::Image);
                    RhiBindGroupEntry entry;
                    entry.binding = 0;
                    entry.texture = image.texture;
                    entry.sampler = device.imageSampler();
                    desc.entries = {entry};
                    desc.debugName = "gs image";
                    image.group = rhi.createBindGroup(desc);
                }
            }
        }
    }

    uploadStates(device);
    if (m_infiniteDirty)
    {
        rebuildInfiniteLines();
    }
    if (!m_infiniteBuffer)
    {
        rebuildInfiniteLines();
    }
    if (changed || !m_modelGroup)
    {
        m_boundGeneration = ~0ull;
    }
    rebuildBindGroups(device);
}

void GsModel::uploadStates(GsDevice& device)
{
    RhiDevice& rhi = device.rhi();
    // 对象状态
    const std::size_t stateBytes = std::max<std::size_t>(m_states.size(), 1) * sizeof(GsObjectState);
    if (!m_stateBuffer || m_stateBuffer->size() < stateBytes)
    {
        RhiBufferDesc desc;
        desc.size = stateBytes;
        desc.usage = RhiBufferUsage::Texel;
        desc.debugName = "gs object states";
        m_stateBuffer = rhi.createBuffer(desc);
        m_statesResized = true;
        m_boundGeneration = ~0ull;
    }
    if (m_stateBuffer && !m_states.empty())
    {
        bool wholeRange = m_dirtySlots.size() > kSparseStateUploads;
        if (m_statesResized)
        {
            m_statesDirtyBegin = 0;
            m_statesDirtyEnd = static_cast<std::uint32_t>(m_states.size());
            m_statesResized = false;
            wholeRange = true;
        }
        auto uploadRange = [&](std::size_t first, std::size_t end) {
            end = std::min(end, m_states.size());
            if (end <= first)
            {
                return;
            }
            rhi.upload(*m_stateBuffer, first * sizeof(GsObjectState),
                       std::span<const std::byte>(reinterpret_cast<const std::byte*>(m_states.data() + first),
                                                  (end - first) * sizeof(GsObjectState)));
        };
        if (m_statesDirtyEnd > m_statesDirtyBegin)
        {
            if (!wholeRange)
            {
                // 少：逐段上传连续的槽位
                std::sort(m_dirtySlots.begin(), m_dirtySlots.end());
                m_dirtySlots.erase(std::unique(m_dirtySlots.begin(), m_dirtySlots.end()), m_dirtySlots.end());
                std::size_t i = 0;
                while (i < m_dirtySlots.size())
                {
                    std::size_t j = i + 1;
                    while (j < m_dirtySlots.size() && m_dirtySlots[j] == m_dirtySlots[j - 1] + 1)
                    {
                        ++j;
                    }
                    uploadRange(m_dirtySlots[i], m_dirtySlots[j - 1] + 1);
                    i = j;
                }
            }
            else
            {
                uploadRange(m_statesDirtyBegin, m_statesDirtyEnd);
            }
        }
        m_statesDirtyBegin = std::numeric_limits<std::uint32_t>::max();
        m_statesDirtyEnd = 0;
        m_dirtySlots.clear();
    }

    // 图层表、线型表：小，整个重传
    if (m_tablesDirty)
    {
        m_tablesDirty = false;
        if (m_layers.empty())
        {
            m_layers.push_back(GsLayerRecord{});
        }
        if (m_lineTypes.empty())
        {
            lineTypeIndexOf(DmTypedId<DmLineType>{});
        }
        const std::size_t layerBytes = m_layers.size() * sizeof(GsLayerRecord);
        if (!m_layerBuffer || m_layerBuffer->size() < layerBytes)
        {
            RhiBufferDesc desc;
            desc.size = std::max<std::size_t>(layerBytes * 2, 1024);
            desc.usage = RhiBufferUsage::Texel;
            desc.debugName = "gs layers";
            m_layerBuffer = rhi.createBuffer(desc);
            m_boundGeneration = ~0ull;
        }
        const std::size_t lineTypeBytes = m_lineTypes.size() * sizeof(GsLineTypeRecord);
        if (!m_lineTypeBuffer || m_lineTypeBuffer->size() < lineTypeBytes)
        {
            RhiBufferDesc desc;
            desc.size = std::max<std::size_t>(lineTypeBytes * 2, 1024);
            desc.usage = RhiBufferUsage::Texel;
            desc.debugName = "gs line types";
            m_lineTypeBuffer = rhi.createBuffer(desc);
            m_boundGeneration = ~0ull;
        }
        if (m_layerBuffer)
        {
            rhi.upload(*m_layerBuffer, 0, asBytes(m_layers));
        }
        if (m_lineTypeBuffer)
        {
            rhi.upload(*m_lineTypeBuffer, 0, asBytes(m_lineTypes));
        }
        ++m_version;
    }
}

void GsModel::rebuildBindGroups(GsDevice& device)
{
    if (m_boundGeneration != ~0ull && m_modelGroup)
    {
        return;
    }
    if (!m_stateBuffer || !m_layerBuffer || !m_lineTypeBuffer || !m_primArena.buffer() || !m_infiniteBuffer)
    {
        return;
    }
    RhiDevice& rhi = device.rhi();
    auto texel = [](std::uint32_t binding, const RhiBufferPtr& buffer, RhiFormat format) {
        RhiBindGroupEntry e;
        e.binding = binding;
        e.buffer = buffer;
        e.texelFormat = format;
        return e;
    };
    RhiBindGroupDesc model;
    model.layout = device.layout(GsLayout::Model);
    model.entries = {texel(0, m_stateBuffer, RhiFormat::RGBA32Uint), texel(1, m_layerBuffer, RhiFormat::RGBA32Uint),
                     texel(2, m_lineTypeBuffer, RhiFormat::RGBA32Float),
                     texel(3, m_primArena.buffer(), RhiFormat::RGBA32Uint)};
    model.debugName = "gs model";
    m_modelGroup = rhi.createBindGroup(model);
    for (std::size_t i = 0; i < kGsClassCount; ++i)
    {
        const GsClass c = static_cast<GsClass>(i);
        const RhiBufferPtr& buffer = c == GsClass::InfiniteLine ? m_infiniteBuffer : m_classArenas[i]->buffer();
        if (!buffer)
        {
            m_geometryGroups[i].reset();
            continue;
        }
        RhiBindGroupDesc geometry;
        geometry.layout = device.layout(GsLayout::Geometry);
        geometry.entries = {texel(0, buffer, RhiFormat::RGBA32Float)};
        geometry.debugName = "gs geometry";
        m_geometryGroups[i] = rhi.createBindGroup(geometry);
    }
    m_boundGeneration = 0;
}

void GsModel::verifyRevisions()
{
    // 抽查：修订号对不上又不在待处理的变更里，说明有人改了实体却没登记（第 4.3.6 节）
    if (m_slotNodes.empty() || !m_document)
    {
        return;
    }
    for (std::uint32_t k = 0; k < kVerifyBatch; ++k)
    {
        const std::size_t slot = (m_verifyCursor++) % m_slotNodes.size();
        Node* node = m_slotNodes[slot];
        if (!node)
        {
            continue;
        }
        if (node->entity->revision() != node->revision && !m_document->changeTracker().isPending(node->entity))
        {
            GS_WARNING << "实体改了却没有登记变更（修订号 " << node->revision << " -> " << node->entity->revision()
                       << "，类型 " << node->entity->getTypeId().getName() << "）";
            node->revision = node->entity->revision();
            ++m_verifyMismatches;
        }
    }
}

// ---------------------------------------------------------------------------
// 曲线按缩放重新离散（第 4.3.10 节）
// ---------------------------------------------------------------------------

namespace
{
constexpr double kRefineErrorPixels = 0.5;    ///< 弦高在屏幕上超过它时重新离散
constexpr double kRefineTargetPixels = 0.125; ///< 重新离散的弦高（像素）：比阈值细，再放大一些不用马上又重算
}  // namespace

void GsModel::refineVisible(const GePoint3d& minCorner, const GePoint3d& maxCorner, double worldPerPixel)
{
    if (!m_document || !(worldPerPixel > 0.0))
    {
        return;
    }
    const double needed = kRefineErrorPixels * worldPerPixel;
    // 缩小回去：默认的容差已经够用的恢复默认（加密的几何不再需要，免得越积越多）
    for (auto it = m_refinedNodes.begin(); it != m_refinedNodes.end();)
    {
        Node* node = *it;
        if (node->defaultCurveTolerance <= needed && node->cell)
        {
            node->tolerance = 0.0;
            markCellDirty(*node->cell);
            it = m_refinedNodes.erase(it);
        }
        else
        {
            ++it;
        }
    }
    for (const auto& cell : m_cells)
    {
        if (!cell || !cell->quad || cell->maxCurveTolerance <= needed || !cell->hasBounds
            || cell->maxCorner.x < minCorner.x || cell->minCorner.x > maxCorner.x || cell->maxCorner.y < minCorner.y
            || cell->minCorner.y > maxCorner.y)
        {
            continue;
        }
        for (Node* node : cell->nodes)
        {
            if (node->curveTolerance <= needed || node->refining || node->global)
            {
                continue;
            }
            // 记录里的坐标是相对分块原点的 float：比它的精度还细没有意义
            const double magnitude =
                std::max({std::fabs(node->minCorner.x - cell->origin.x), std::fabs(node->maxCorner.x - cell->origin.x),
                          std::fabs(node->minCorner.y - cell->origin.y), std::fabs(node->maxCorner.y - cell->origin.y)});
            const double tolerance = std::max(kRefineTargetPixels * worldPerPixel, magnitude * 1.0e-6);
            if (!(tolerance < node->curveTolerance))
            {
                continue;
            }
            if (!node->hasNurbs)
            {
                // 只有椭圆：离散很便宜，直接在下一次更新时重编
                node->tolerance = tolerance;
                m_refinedNodes.insert(node);
                markCellDirty(*cell);
                continue;
            }
            // 样条：后台离散，好了再换（第 4.3.10 节）
            NurbsCollector collector(tolerance);
            const GiStreamDrawable drawable(node->stream);
            drawable.setAttributes(collector);
            drawable.worldDraw(collector);
            if (!m_refiner)
            {
                m_refiner = std::make_unique<Refiner>(m_compileContext->nurbs());
            }
            Refiner::Job job;
            job.entity = node->entity;
            job.generation = m_refineGeneration;
            job.tolerance = tolerance;
            job.curves = std::move(collector.curves);
            m_refiner->post(std::move(job));
            node->refining = true;
        }
    }
}

bool GsModel::refinementPending() const
{
    return (m_refiner && m_refiner->busy()) || !m_dirtyCells.empty();
}

void GsModel::applyFinishedRefinements()
{
    if (!m_refiner)
    {
        return;
    }
    for (const Refiner::Job& job : m_refiner->takeFinished())
    {
        if (job.generation != m_refineGeneration)
        {
            continue;  // 之后整图重建过，节点已经换了
        }
        auto it = m_nodes.find(job.entity);
        if (it == m_nodes.end() || !it->second->refining)
        {
            continue;  // 实体删了（同一地址上的新实体不在等这个结果）
        }
        Node& node = *it->second;
        node.refining = false;
        node.tolerance = job.tolerance;
        m_refinedNodes.insert(&node);
        if (node.cell)
        {
            markCellDirty(*node.cell);
        }
    }
}

// ---------------------------------------------------------------------------
// 收集绘制命令
// ---------------------------------------------------------------------------

void GsModel::collectVisible(const GePoint3d& minCorner, const GePoint3d& maxCorner, const GsLod& lod, GsDrawList& out) const
{
    auto mark = [&out]() {
        GsDrawList::Chunk chunk;
        for (std::size_t i = 0; i < kGsClassCount; ++i)
        {
            chunk.end[i] = static_cast<std::uint32_t>(out.commands[i].size());
        }
        chunk.smallArcsEnd = static_cast<std::uint32_t>(out.smallArcs.size());
        chunk.imagesEnd = static_cast<std::uint32_t>(out.images.size());
        out.chunks.push_back(chunk);
    };
    // 无限线总是可见，最先画；优先取全局分块 m_cells[0] 的实例，若仅有限包围框的块参照/自定义实体输出了无限线，则取首个已编译分块的顶层恒等实例
    if (m_infiniteCount > 0)
    {
        for (const auto& cell : m_cells)
        {
            if (cell && !cell->instances.empty())
            {
                out.commands[static_cast<std::size_t>(GsClass::InfiniteLine)].push_back(
                    {6 * m_infiniteCount, 1, 0, cell->instances.offset});
                mark();
                break;
            }
        }
    }

    // 可见分块先粗后细：松散四叉树里浅层的分块装的是大对象（渐进绘制先画它们，第 4.3.10 节），总是可见的分块最先
    std::vector<const Cell*> visible;
    visible.reserve(m_cells.size());
    for (const auto& cell : m_cells)
    {
        if (!cell || cell->instances.empty())
        {
            continue;
        }
        if (cell->quad && cell->hasBounds
            && (cell->maxCorner.x < minCorner.x || cell->minCorner.x > maxCorner.x
                || cell->maxCorner.y < minCorner.y || cell->minCorner.y > maxCorner.y))
        {
            continue;
        }
        visible.push_back(cell.get());
    }
    std::stable_sort(visible.begin(), visible.end(), [](const Cell* a, const Cell* b) {
        return (a->quad ? a->quad->depth : -1) < (b->quad ? b->quad->depth : -1);
    });

    // Pass 1：不透明图元分块（先粗后细），确保全部不透明深度完整写入后再绘制尾部 Glyph 分块（决策 D8）
    for (const Cell* cell : visible)
    {
        for (std::size_t i = 0; i < kGsClassCount; ++i)
        {
            if (static_cast<GsClass>(i) == GsClass::Glyph)
            {
                continue;
            }
            const auto& commands = cell->commands[i];
            out.commands[i].insert(out.commands[i].end(), commands.begin(), commands.end());
        }
        for (const Cell::LodCommand& c : cell->lodCommands)
        {
            if (c.cls == GsClass::Glyph)
            {
                continue;
            }
            if (c.textHeight > 0.0f && c.textHeight < lod.textHeight)
            {
                continue;  // 整组字形都小于阈值：着色器里也会全部折叠，由字形串的细条代替
            }
            if (c.cls == GsClass::Arc && c.arcRadius <= lod.arcRadius)
            {
                const std::uint32_t v = gsVerticesPerRecord(GsClass::Arc);
                out.smallArcs.push_back({6 * (c.args.vertexCount / v), c.args.instanceCount, 6 * (c.args.firstVertex / v),
                                         c.args.firstInstance});
                continue;
            }
            out.commands[static_cast<std::size_t>(c.cls)].push_back(c.args);
        }
        for (const Cell::Image& image : cell->images)
        {
            if (image.group)
            {
                out.images.push_back({{6, image.instanceCount, 6 * image.record, image.firstInstance}, image.group.get()});
            }
        }
        mark();
    }

    // Pass 2：Slug 字形分块排在全部不透明分块尾部
    constexpr std::size_t kGlyphIndex = static_cast<std::size_t>(GsClass::Glyph);
    for (const Cell* cell : visible)
    {
        const std::size_t before = out.commands[kGlyphIndex].size();
        const auto& glyphCommands = cell->commands[kGlyphIndex];
        out.commands[kGlyphIndex].insert(out.commands[kGlyphIndex].end(), glyphCommands.begin(), glyphCommands.end());
        for (const Cell::LodCommand& c : cell->lodCommands)
        {
            if (c.cls != GsClass::Glyph)
            {
                continue;
            }
            if (c.textHeight > 0.0f && c.textHeight < lod.textHeight)
            {
                continue;
            }
            out.commands[kGlyphIndex].push_back(c.args);
        }
        if (out.commands[kGlyphIndex].size() > before)
        {
            mark();
        }
    }
}

void GsModel::collectEntities(const std::vector<DmEntity*>& entities, GsDrawList& out, bool skipSelected) const
{
    for (DmEntity* e : entities)
    {
        auto it = m_nodes.find(e);
        if (it == m_nodes.end() || !it->second->cell)
        {
            continue;
        }
        const Node& node = *it->second;
        if (skipSelected && isSelectedSlot(node.slot))
        {
            continue;
        }
        appendNode(node, out);
    }
}

bool GsModel::collectSelected(GsDrawList& out, std::size_t limit) const
{
    if (m_selectedSlots.size() > limit)
    {
        return false;
    }
    for (std::uint32_t slot : m_selectedSlots)
    {
        const Node* node = slot < m_slotNodes.size() ? m_slotNodes[slot] : nullptr;
        if (node && node->cell && isSelectedSlot(slot))
        {
            appendNode(*node, out);
        }
    }
    return true;
}

void GsModel::appendNode(const Node& node, GsDrawList& out) const
{
    const Cell& cell = *node.cell;
    if (cell.instances.empty())
    {
        return;
    }
    for (std::size_t i = 0; i < kGsClassCount; ++i)
    {
        const GsClass c = static_cast<GsClass>(i);
        if (node.ranges[i].empty() || c == GsClass::Image)
        {
            continue;
        }
        const std::uint32_t v = gsVerticesPerRecord(c);
        out.commands[i].push_back({v * node.ranges[i].count, 1, v * node.ranges[i].offset, cell.instances.offset});
    }
    for (const GsInstanceGroup& g : node.groups)
    {
        const Shared* shared = static_cast<const Shared*>(g.shared);
        for (std::size_t i = 0; i < kGsClassCount; ++i)
        {
            const GsClass c = static_cast<GsClass>(i);
            if (shared->ranges[i].empty() || c == GsClass::Image)
            {
                continue;
            }
            const std::uint32_t v = gsVerticesPerRecord(c);
            out.commands[i].push_back({v * shared->ranges[i].count, g.count, v * shared->ranges[i].offset, g.firstInstance});
        }
    }
    for (std::uint32_t k : node.images)
    {
        const Cell::Image& image = cell.images[k];
        if (image.group)
        {
            out.images.push_back({{6, image.instanceCount, 6 * image.record, image.firstInstance}, image.group.get()});
        }
    }
}

void GsModel::collectBlock(const DmBlock* block, const GiTransform& transform, GsDrawList& out,
                           std::vector<GsInstanceRecord>& instances)
{
    if (!block)
    {
        return;
    }
    if (!m_device)
    {
        m_device = GsDevice::current();
    }
    Shared& root = sharedFor(*block);
    std::vector<Leaf> leaves;
    GsAttributes byBlock;
    expand(root, transform, byBlock, 1.0, leaves, 0);
    std::map<Shared*, std::vector<GsInstanceRecord>> grouped;
    for (const Leaf& leaf : leaves)
    {
        grouped[leaf.shared].push_back(instanceRecord(leaf, GePoint3d::kOrigin, kGsNoSlot, 0));
    }
    for (auto& [shared, list] : grouped)
    {
        const std::uint32_t first = static_cast<std::uint32_t>(instances.size());
        instances.insert(instances.end(), list.begin(), list.end());
        const std::uint32_t count = static_cast<std::uint32_t>(list.size());
        for (std::size_t i = 0; i < kGsClassCount; ++i)
        {
            const GsClass c = static_cast<GsClass>(i);
            if (shared->ranges[i].empty() || c == GsClass::Image)
            {
                continue;
            }
            const std::uint32_t v = gsVerticesPerRecord(c);
            out.commands[i].push_back({v * shared->ranges[i].count, count, v * shared->ranges[i].offset, first});
        }
    }
}

bool GsModel::bounds(GePoint3d& minCorner, GePoint3d& maxCorner) const
{
    bool any = false;
    for (const auto& [key, node] : m_nodes)
    {
        if (node->global)
        {
            continue;
        }
        if (!any)
        {
            minCorner = node->minCorner;
            maxCorner = node->maxCorner;
            any = true;
        }
        else
        {
            minCorner.x = std::min(minCorner.x, node->minCorner.x);
            minCorner.y = std::min(minCorner.y, node->minCorner.y);
            maxCorner.x = std::max(maxCorner.x, node->maxCorner.x);
            maxCorner.y = std::max(maxCorner.y, node->maxCorner.y);
        }
    }
    return any;
}
