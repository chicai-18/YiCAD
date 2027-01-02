/// @file PluginGi.cpp
/// @brief 宿主 3D GI 表（ABI v5）的实现：O(1) 句柄安全校验、转成宿主类型交给 IGiGeometry / IGiSubEntityTraits

#include "PluginGi.h"

#include "DmBlock.h"
#include "DmBlockTable.h"
#include "DmDocument.h"
#include "DmEntity.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLineType.h"
#include "DmLineTypeTable.h"
#include "DmText.h"
#include "DmTextLayoutEngine.h"
#include "DmTextStyle.h"
#include "DmTextStyleTable.h"
#include "GiNurbs.h"
#include "GiTypes.h"
#include "IGiDrawable.h"
#include "IGiGeometry.h"
#include "IGiSubEntityTraits.h"
#include "PluginAbiConvert.h"
#include "YiCadLog.h"

#include <cmath>
#include <vector>

namespace
{

using namespace plugin_abi;

PluginGiContext* contextOf(YiCadGiContextHandle ctx) noexcept
{
    return static_cast<PluginGiContext*>(ctx);
}

/// @brief 在插件边界内调用：上下文为空、参数无效（body 返回 false）或抛异常都返回失败
template<typename Body>
YiCadResult guarded(YiCadGiContextHandle ctx, Body&& body) noexcept
{
    try
    {
        PluginGiContext* context = contextOf(ctx);
        return context != nullptr && body(*context) ? YICAD_SUCCESS : YICAD_FAILURE;
    }
    catch (...)
    {
        return YICAD_FAILURE;
    }
}

std::vector<GePoint3d> toPoints(const YiCadPoint3dArrayView& view)
{
    std::vector<GePoint3d> points;
    points.reserve(view.count);
    for (uint32_t i = 0; i < view.count; ++i)
    {
        points.push_back(toGePoint3d(view.data[i]));
    }
    return points;
}

/// @brief O(1) 纯只读句柄解析：校验句柄属于当前文档、未删除且类型匹配（工作线程并发安全）
template<typename T>
const T* resolveResource(DmDocument* document, YiCadHandle handle) noexcept
{
    if (document == nullptr || handle == YICAD_NULL_HANDLE)
    {
        return nullptr;
    }
    const DmObject* obj = document->findObject(DmHandle{handle});
    if (obj == nullptr || obj->isErased())
    {
        return nullptr;
    }
    return dynamic_cast<const T*>(obj);
}

YiCadResult YICAD_PLUGIN_CALL setColor(YiCadGiContextHandle ctx, const YiCadColorData* color) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        DmColor value;
        if (color == nullptr || !toDmColor(*color, value))
        {
            return false;
        }
        c.color = value;
        c.wd().traits().setColor(value);
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL setLayer(YiCadGiContextHandle ctx, YiCadHandle layer) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        const auto* layerObj = resolveResource<DmLayer>(c.document(), layer);
        if (layerObj == nullptr)
        {
            return false;
        }
        c.wd().traits().setLayer(DmTypedId<DmLayer>(layerObj->getId()));
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL setLineType(YiCadGiContextHandle ctx, YiCadHandle lineType) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        // 0 即随块（GI 的约定）
        if (lineType == YICAD_NULL_HANDLE)
        {
            c.lineTypeId = DmTypedId<DmLineType>{};
            c.wd().traits().setLineType(c.lineTypeId);
            return true;
        }
        const auto* lt = resolveResource<DmLineType>(c.document(), lineType);
        if (lt == nullptr)
        {
            return false;
        }
        c.lineTypeId = DmTypedId<DmLineType>(lt->getId());
        c.wd().traits().setLineType(c.lineTypeId);
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL setLineTypeScale(YiCadGiContextHandle ctx, double scale) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        if (!finiteValue(scale) || scale <= 0.0)
        {
            return false;
        }
        c.wd().traits().setLineTypeScale(scale);
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL setLineWeight(YiCadGiContextHandle ctx, int32_t weight) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        if (!validLineWidth(weight))
        {
            return false;
        }
        c.lineWeight = static_cast<DM::LineWidth>(weight);
        c.wd().traits().setLineWeight(c.lineWeight);
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL setTransparency(YiCadGiContextHandle ctx, uint32_t alpha) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        if (alpha > 255)
        {
            return false;
        }
        c.wd().traits().setTransparency(static_cast<std::uint8_t>(alpha));
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL setSelectionMarker(YiCadGiContextHandle ctx, int32_t marker) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        c.wd().traits().setSelectionMarker(marker);
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL setFillPattern(YiCadGiContextHandle ctx, const YiCadHatchPatternLine* lines,
                                             uint32_t count) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        if (count == 0)
        {
            c.wd().traits().setFill(nullptr);
            return true;
        }
        if (lines == nullptr || count > 10000)
        {
            return false;
        }
        GiHatchPattern pattern;
        pattern.lines.reserve(count);
        for (uint32_t i = 0; i < count; ++i)
        {
            const YiCadHatchPatternLine& in = lines[i];
            if (!finitePoint(in.basePoint) || !finitePoint(in.direction) || !finitePoint(in.offset) ||
                !validDoubleArray(in.dashes))
            {
                return false;
            }
            const GeVector3d direction = toGeVector3d(in.direction);
            const GeVector3d offset = toGeVector3d(in.offset);
            const double length = direction.length2d();
            if (!(length > 0.0) || std::abs(direction.x * offset.y - direction.y * offset.x) <= 1.0e-12 * length)
            {
                return false;
            }
            GiHatchPatternLine line;
            line.base = toGePoint3d(in.basePoint);
            line.direction = direction / length;
            line.offset = offset;
            line.dashes.assign(in.dashes.data, in.dashes.data + in.dashes.count);
            pattern.lines.push_back(std::move(line));
        }
        c.wd().traits().setFill(&pattern);
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL polyline(YiCadGiContextHandle ctx, const YiCadPoint3dArrayView* points,
                                       const YiCadDoubleArrayView* bulges, const YiCadDoubleArrayView* widths,
                                       uint32_t flags) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        constexpr uint32_t knownFlags = YICAD_GI_POLYLINE_CLOSED | YICAD_GI_POLYLINE_CONTINUOUS_LINETYPE;
        if (points == nullptr || points->count < 2 || !validPoint3dArray(*points) || (flags & ~knownFlags) != 0)
        {
            return false;
        }
        const bool closed = (flags & YICAD_GI_POLYLINE_CLOSED) != 0;
        const std::size_t segments = closed ? points->count : points->count - 1;
        const uint32_t bulgeCount = bulges == nullptr ? 0 : bulges->count;
        const uint32_t widthCount = widths == nullptr ? 0 : widths->count;
        if ((bulges != nullptr && !validDoubleArray(*bulges)) || (widths != nullptr && !validDoubleArray(*widths)) ||
            (bulgeCount != 0 && bulgeCount != segments) || (widthCount != 0 && widthCount != 2 * segments))
        {
            return false;
        }
        if (!c.consume(points->count))
        {
            return true;
        }
        const std::vector<GePoint3d> vertices = toPoints(*points);
        std::vector<double> bulgeValues;
        if (bulgeCount != 0)
        {
            bulgeValues.assign(bulges->data, bulges->data + bulgeCount);
        }
        std::vector<GiSegmentWidth> widthValues;
        for (uint32_t i = 0; i + 1 < widthCount; i += 2)
        {
            if (widths->data[i] < 0.0 || widths->data[i + 1] < 0.0)
            {
                return false;
            }
            widthValues.push_back(GiSegmentWidth{widths->data[i], widths->data[i + 1]});
        }
        GiPolylineFlags giFlags = GiPolylineFlags::None;
        if (closed)
        {
            giFlags = giFlags | GiPolylineFlags::Closed;
        }
        if ((flags & YICAD_GI_POLYLINE_CONTINUOUS_LINETYPE) != 0)
        {
            giFlags = giFlags | GiPolylineFlags::ContinuousLinetype;
        }
        c.wd().geometry().polyline(vertices, bulgeValues, widthValues, giFlags);
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL circle(YiCadGiContextHandle ctx, YiCadPoint3d center, double radius) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        if (!finitePoint(center) || !finiteValue(radius) || radius <= 0.0)
        {
            return false;
        }
        if (c.consume(1))
        {
            c.wd().geometry().circle(toGePoint3d(center), radius);
        }
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL arc(YiCadGiContextHandle ctx, YiCadPoint3d center, double radius, double startAngle,
                                  double sweepAngle) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        if (!finitePoint(center) || !finiteValue(radius) || radius <= 0.0 || !finiteValue(startAngle) ||
            !finiteValue(sweepAngle) || sweepAngle == 0.0)
        {
            return false;
        }
        if (c.consume(1))
        {
            c.wd().geometry().arc(toGePoint3d(center), radius, startAngle, sweepAngle);
        }
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL ellipseArc(YiCadGiContextHandle ctx, YiCadPoint3d center, YiCadVector3d majorAxis,
                                         double ratio, double startParameter, double endParameter) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        if (!finitePoint(center) || !finitePoint(majorAxis) || !(toGeVector3d(majorAxis).length() > 0.0) ||
            !finiteValue(ratio) || ratio <= 0.0 || ratio > 1.0 || !finiteValue(startParameter) ||
            !finiteValue(endParameter))
        {
            return false;
        }
        if (c.consume(1))
        {
            c.wd().geometry().ellipseArc(toGePoint3d(center), toGeVector3d(majorAxis), ratio, startParameter,
                                         endParameter);
        }
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL nurbs(YiCadGiContextHandle ctx, uint32_t degree,
                                    const YiCadPoint3dArrayView* controlPoints, const YiCadDoubleArrayView* knots,
                                    uint32_t closed) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        if (controlPoints == nullptr || knots == nullptr || degree < 1 || degree > 25 || closed > 1 ||
            !validPoint3dArray(*controlPoints) || !validDoubleArray(*knots) ||
            controlPoints->count < degree + 1 || knots->count != controlPoints->count + degree + 1)
        {
            return false;
        }
        for (uint32_t i = 1; i < knots->count; ++i)
        {
            if (knots->data[i] < knots->data[i - 1])
            {
                return false;
            }
        }
        GiNurbs curve;
        curve.degree = static_cast<int>(degree);
        curve.knots.assign(knots->data, knots->data + knots->count);
        curve.controlPoints = toPoints(*controlPoints);
        curve.closed = closed != 0;
        if (!curve.isValid())
        {
            return false;
        }
        if (c.consume(controlPoints->count))
        {
            c.wd().geometry().nurbs(curve);
        }
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL fill(YiCadGiContextHandle ctx, const YiCadGiLoop* loops, uint32_t loopCount,
                                   uint32_t fillRule) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        if (loops == nullptr || loopCount == 0 || loopCount > 100000 ||
            (fillRule != YICAD_GI_FILL_EVEN_ODD && fillRule != YICAD_GI_FILL_NON_ZERO))
        {
            return false;
        }
        std::vector<GiLoop> values;
        values.reserve(loopCount);
        std::size_t total = 0;
        for (uint32_t i = 0; i < loopCount; ++i)
        {
            const YiCadGiLoop& loop = loops[i];
            if (loop.points.count < 3 || !validPoint3dArray(loop.points) || !validDoubleArray(loop.bulges) ||
                (loop.bulges.count != 0 && loop.bulges.count != loop.points.count))
            {
                return false;
            }
            GiLoop value;
            value.points = toPoints(loop.points);
            value.bulges.assign(loop.bulges.data, loop.bulges.data + loop.bulges.count);
            total += loop.points.count;
            values.push_back(std::move(value));
        }
        if (c.consume(total))
        {
            c.wd().geometry().fill(values, fillRule == YICAD_GI_FILL_NON_ZERO ? GiFillRule::NonZero
                                                                              : GiFillRule::EvenOdd);
        }
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL triangles(YiCadGiContextHandle ctx, const YiCadPoint3dArrayView* vertices,
                                        const uint32_t* indices, uint32_t indexCount) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        if (vertices == nullptr || !validPoint3dArray(*vertices) || indexCount == 0 || indexCount % 3 != 0 ||
            indices == nullptr || indexCount > 3000000)
        {
            return false;
        }
        for (uint32_t i = 0; i < indexCount; ++i)
        {
            if (indices[i] >= vertices->count)
            {
                return false;
            }
        }
        if (c.consume(vertices->count + indexCount / 3))
        {
            const std::vector<GePoint3d> points = toPoints(*vertices);
            c.wd().geometry().triangles(points, std::span<const std::uint32_t>(indices, indexCount));
        }
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL text(YiCadGiContextHandle ctx, YiCadStringView value, YiCadHandle textStyle,
                                   const YiCadTextPlacement* placement) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        QString string;
        if (placement == nullptr || placement->structSize < YICAD_TEXT_PLACEMENT_MIN_SIZE ||
            !copyStringView(value, string) || !finitePoint(placement->insertionPoint) ||
            !finitePoint(placement->alignmentPoint) || !finiteValue(placement->height) || placement->height <= 0.0 ||
            !finiteValue(placement->rotation) || !finiteValue(placement->widthFactor) ||
            placement->widthFactor <= 0.0 || !finiteValue(placement->obliqueAngle) ||
            placement->horizontalAlignment < YICAD_TEXT_ALIGN_LEFT ||
            placement->horizontalAlignment > YICAD_TEXT_ALIGN_FIT ||
            placement->verticalAlignment < YICAD_TEXT_ALIGN_BASELINE ||
            placement->verticalAlignment > YICAD_TEXT_ALIGN_TOP)
        {
            return false;
        }
        DmDocument* document = c.document();
        DmTextStyle* style = nullptr;
        if (textStyle != YICAD_NULL_HANDLE)
        {
            style = const_cast<DmTextStyle*>(resolveResource<DmTextStyle>(document, textStyle));
            if (style == nullptr)
            {
                return false;
            }
        }
        else if (document != nullptr)
        {
            DmTextStyleTable* table = document->getTextStyleTable();
            style = table->find(QStringLiteral("Standard"));
            if (style == nullptr)
            {
                style = table->getActive();
            }
        }
        if (style == nullptr || string.isEmpty())
        {
            return style != nullptr;
        }
        if (!c.consume(static_cast<std::size_t>(string.size())))
        {
            return true;
        }
        TextData data(toGePoint3d(placement->insertionPoint), placement->height,
                      static_cast<ETextVertMode>(placement->verticalAlignment),
                      static_cast<ETextHorzMode>(placement->horizontalAlignment), string, style, placement->rotation,
                      EUpdateMode::NoUpdate);
        data.setAlignment(toGePoint3d(placement->alignmentPoint));
        data.setWidthFactor(placement->widthFactor);
        data.setSlashAngle(placement->obliqueAngle);
        const DmTypedId<DmLineType> continuousId = (document != nullptr && document->getLineTypeTable() != nullptr)
            ? document->getLineTypeTable()->continuousId()
            : DmTypedId<DmLineType>{};
        DmTextLayoutEngine::layoutSingleLine(data, style, continuousId).draw(c.wd());
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL image(YiCadGiContextHandle ctx, YiCadStringView path, YiCadPoint3d origin,
                                    YiCadVector3d u, YiCadVector3d v, uint32_t widthPixels,
                                    uint32_t heightPixels) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        QString file;
        if (!copyStringView(path, file) || file.isEmpty() || !finitePoint(origin) || !finitePoint(u) ||
            !finitePoint(v) || widthPixels == 0 || heightPixels == 0 || widthPixels > 1000000 ||
            heightPixels > 1000000)
        {
            return false;
        }
        if (c.consume(1))
        {
            GiImage value;
            value.origin = toGePoint3d(origin);
            value.u = toGeVector3d(u);
            value.v = toGeVector3d(v);
            value.width = static_cast<int>(widthPixels);
            value.height = static_cast<int>(heightPixels);
            value.path = file;
            c.wd().geometry().image(value);
        }
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL point(YiCadGiContextHandle ctx, YiCadPoint3d position) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        if (!finitePoint(position))
        {
            return false;
        }
        if (c.consume(1))
        {
            c.wd().geometry().point(toGePoint3d(position));
        }
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL ray(YiCadGiContextHandle ctx, YiCadPoint3d base, YiCadVector3d direction) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        if (!finitePoint(base) || !finitePoint(direction) || !(toGeVector3d(direction).length() > 0.0))
        {
            return false;
        }
        if (c.consume(1))
        {
            c.wd().geometry().ray(toGePoint3d(base), toGeVector3d(direction));
        }
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL xline(YiCadGiContextHandle ctx, YiCadPoint3d base, YiCadVector3d direction) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        if (!finitePoint(base) || !finitePoint(direction) || !(toGeVector3d(direction).length() > 0.0))
        {
            return false;
        }
        if (c.consume(1))
        {
            c.wd().geometry().xline(toGePoint3d(base), toGeVector3d(direction));
        }
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL drawBlock(YiCadGiContextHandle ctx, YiCadHandle block,
                                        const YiCadMatrix3d* transform) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        const auto* blockObj = resolveResource<DmBlock>(c.document(), block);
        if (transform == nullptr || !finiteMatrix(*transform) || blockObj == nullptr)
        {
            return false;
        }
        if (c.consume(1))
        {
            GiByBlockTraits byBlock;
            byBlock.color = c.color;
            byBlock.lineWeight = c.lineWeight;
            byBlock.lineTypeId = c.lineTypeId;
            c.wd().geometry().drawShared(*blockObj, toGiTransform(*transform), byBlock);
        }
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL pushTransform(YiCadGiContextHandle ctx, const YiCadMatrix3d* transform) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        if (transform == nullptr || !finiteMatrix(*transform) || c.transformDepth >= 1000)
        {
            return false;
        }
        c.wd().geometry().pushTransform(toGiTransform(*transform));
        ++c.transformDepth;
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL popTransform(YiCadGiContextHandle ctx) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        if (c.transformDepth <= 0)
        {
            return false;
        }
        c.wd().geometry().popTransform();
        --c.transformDepth;
        return true;
    });
}

YiCadResult YICAD_PLUGIN_CALL setScreenSpace(YiCadGiContextHandle ctx, const YiCadPoint3d* anchor) noexcept
{
    return guarded(ctx, [&](PluginGiContext& c) {
        if (anchor != nullptr && !finitePoint(*anchor))
        {
            return false;
        }
        if (anchor == nullptr)
        {
            c.wd().traits().setScreenSpace(nullptr);
            c.screenSpace = false;
            return true;
        }
        const GePoint3d value = toGePoint3d(*anchor);
        c.wd().traits().setScreenSpace(&value);
        c.screenSpace = true;
        return true;
    });
}

YiCadHandle YICAD_PLUGIN_CALL findResource(YiCadGiContextHandle ctx, YiCadReadResourceKind kind,
                                           YiCadStringView name) noexcept
{
    try
    {
        PluginGiContext* c = contextOf(ctx);
        QString value;
        if (c == nullptr || c->document() == nullptr || !copyStringView(name, value) || value.isEmpty())
        {
            return YICAD_NULL_HANDLE;
        }
        DmDocument* document = c->document();
        switch (kind)
        {
        case YICAD_READ_LINE_TYPE:
        {
            DmLineTypeTable* table = document->getLineTypeTable();
            if (DmLineType* lineType = table->find(value))
            {
                return lineType->handle().value;
            }
            if (value.compare(QStringLiteral("ByLayer"), Qt::CaseInsensitive) == 0)
            {
                return table->byLayerId().handle().value;
            }
            if (value.compare(QStringLiteral("ByBlock"), Qt::CaseInsensitive) == 0)
            {
                return table->byBlockId().handle().value;
            }
            return YICAD_NULL_HANDLE;
        }
        case YICAD_READ_LAYER:
        {
            DmLayer* layer = document->getLayerTable()->find(value);
            return layer ? layer->handle().value : YICAD_NULL_HANDLE;
        }
        case YICAD_READ_TEXT_STYLE:
        {
            DmTextStyle* style = document->getTextStyleTable()->find(value);
            return style ? style->handle().value : YICAD_NULL_HANDLE;
        }
        case YICAD_READ_BLOCK:
        {
            DmBlock* block = document->getBlockTable()->find(value);
            return block ? block->handle().value : YICAD_NULL_HANDLE;
        }
        case YICAD_READ_LAYOUT:
        {
            DmLayout* layout = document->findLayout(value);
            return layout ? layout->handle().value : YICAD_NULL_HANDLE;
        }
        default:
            return YICAD_NULL_HANDLE;
        }
    }
    catch (...)
    {
        return YICAD_NULL_HANDLE;
    }
}

const YiCadGiApi kGiApi{
    static_cast<uint32_t>(sizeof(YiCadGiApi)),
    YICAD_PLUGIN_ABI_V5,
    &setColor,
    &setLayer,
    &setLineType,
    &setLineTypeScale,
    &setLineWeight,
    &setTransparency,
    &setSelectionMarker,
    &setFillPattern,
    &polyline,
    &circle,
    &arc,
    &ellipseArc,
    &nurbs,
    &fill,
    &triangles,
    &text,
    &image,
    &point,
    &ray,
    &xline,
    &drawBlock,
    &pushTransform,
    &popTransform,
    &setScreenSpace,
    &findResource,
};

} // namespace

PluginGiContext::PluginGiContext(IGiWorldDraw& wd, const DmEntity* entity, const char* className)
    : m_wd(wd)
    , m_className(className)
{
    color = DmColor::byBlock();
    if (entity != nullptr)
    {
        m_document = entity->getDocument();
        const DmPen pen = entity->getPen(false);
        if (pen.isValid())
        {
            color = pen.getColor();
            lineWeight = pen.getWidth();
            lineTypeId = pen.lineTypeId();
        }
    }
}

PluginGiContext::~PluginGiContext()
{
    try
    {
        while (transformDepth > 0)
        {
            m_wd.geometry().popTransform();
            --transformDepth;
        }
        if (screenSpace)
        {
            m_wd.traits().setScreenSpace(nullptr);
        }
    }
    catch (...)
    {
    }
}

bool PluginGiContext::consume(std::size_t count)
{
    if (m_truncated)
    {
        return false;
    }
    if (count > kMaxElements - m_used)
    {
        m_truncated = true;
        YICAD_LOG(yicad::log::plugin(), yicad::LogLevel::Warning)
            << "插件实体 " << (m_className ? m_className : "") << " 的一次 worldDraw 输出超过 " << kMaxElements
            << " 个点与图元，之后的图元已丢弃";
        return false;
    }
    m_used += count;
    return true;
}

const YiCadGiApi& pluginGiApi() noexcept
{
    return kGiApi;
}
