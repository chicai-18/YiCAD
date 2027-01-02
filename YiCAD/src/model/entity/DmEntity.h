/**
 * Copyright (c) 2011-2018 by Andrew Mustun. All rights reserved.
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * YiCAD is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */


/// @file DmEntity.h
/// @brief 实体基类，所有CAD实体的抽象基类

#ifndef DBENTITY_H
#define DBENTITY_H

#include <map>
#include <memory>
#include <vector>

#include "DmObject.h"
#include "DmPen.h"
#include "DmVector.h"
#include "DmObjectId.h"
#include "GeBox3d.h"
#include "GeMatrix3d.h"
#include "IGiDrawable.h"

class DmArc;
class DmBlock;
class DmCircle;
class DmEntity;
class DmEntityContainer;
class DmDocument;
class DmDocumentTransfer;
class DmBlockReference;
class DmLine;
class DmPoint;
class DmPolyline;
class DmText;
class DmLayer;
class Quadratic;
class DmVector;
class DmVectorSolutions;
class QString;
class Writer;
class Reader;
class OutputStream;
class InputStream;

struct DmEntityBaseState;

using DmEntityPtr = std::shared_ptr<DmEntity>;

/// @brief 实体基类
/// @details 实体经 GI 描述自己的几何（IGiDrawable，RENDER_PLAN.md 第 4.2 节），渲染层不按实体类型分支
class DmEntity : public DmObject, public IGiDrawable
{
    TYPESYSTEM_HEADER();

public:
    DmEntity(DmEntity* parent = nullptr);
    virtual ~DmEntity() = default;

    void init();

    virtual DmEntity* clone() const = 0;

    /// @brief 按实体自身的画笔、图层与线型比例设置图元属性
    /// @details 颜色、线宽、线型原样给出（可以是 ByLayer、ByBlock）；无效画笔（!DmPen::isValid()）表示三项都取外层，
    ///          给出 ByBlock。图层为空表示取外层的图层。与 getPen(true)、getLayer(true) 沿父实体解析的规则一致。
    ///          实体线型比例不为 1 时给出（GI 里初值为 1）
    void setAttributes(IGiSubEntityTraits& traits) const override;

    /// @brief 经 GI 描述自身几何，见 IGiDrawable::worldDraw
    void worldDraw(IGiWorldDraw& wd) const override = 0;

    void resetBorders();
    void moveBorders(const DmVector& offset);
    void scaleBorders(const DmVector& center, const DmVector& factor);

    /// @brief 获取实体类型
    /// @return 实体类型枚举值
    virtual DM::EntityType getEntityType() const;

    /// @brief 获取实体总长度
    /// @return 实体长度
    virtual double getLength() const;

    /// @brief 获取父实体
    /// @return 父实体指针
    DmEntity* getParent() const;

    /// @brief 设置父实体
    /// @param p 父实体指针
    void setParent(DmEntity* p);

    virtual DmVector getCenter() const;
    virtual double getRadius() const;

    /// @brief 实体创建要添加到画布必须设置此属性
    /// @param pDoc 文档指针
    void setDocument(DmDocument* pDoc) override;

    /// @brief 改归 transfer 的目标文档
    /// @details 与 setDocument 不同，图层与画笔不换成目标文档的当前值：图层、线型以及派生类引用的
    ///          样式与块换成目标文档里的同名条目，目标文档没有时按 transfer 的约定处理
    ///          （见 DmDocumentTransfer）。最后 update()，按目标文档重新生成子实体
    void transferTo(DmDocumentTransfer& transfer);

    /// @brief 设置所属图层名称
    void setLayer(const QString& name);
    /// @brief 设置所属图层指针（内部提取其强类型 ID）
    void setLayer(DmLayer* l);
    /// @brief 设置所属图层强类型 ID
    virtual void setLayerId(DmTypedId<DmLayer> id);
    /// @brief 设置为当前文档活动图层
    void setLayerToActive();
    /// @brief 获取所属图层强类型 ID（未解析父实体链）
    DmTypedId<DmLayer> layerId() const noexcept { return m_layerId; }
    /// @brief 获取所属图层指针（便捷只读包装）
    DmLayer* layer() const;
    /// @brief 获取所属图层指针；resolve 为 true 且自身为空时沿父实体链向上解析
    DmLayer* getLayer(bool resolve = true) const;

    void setPen(const DmPen& pen);
    void setPenToActive();
    DmPen getPen(bool resolve = true) const;

    /// @brief 实体线型比例（AutoCAD 的"线型比例"特性），默认 1；加入文档时取文档变量 $CELTSCALE
    /// @details 屏幕上的划线长度 = 线型图案长度 × 实体线型比例 × LTSCALE（RENDER_PLAN.md 第 4.5.1 节）
    double getLineTypeScale() const { return m_lineTypeScale; }
    void setLineTypeScale(double scale) { m_lineTypeScale = scale; }

    /// @brief 实体是否为容器
    /// @return 如果是容器则返回true
    virtual bool isContainer() const = 0;

    virtual bool isProcessed() const;
    virtual void setProcessed(bool on);
    bool isInWindow(DmVector v1, DmVector v2) const;
    virtual bool hasEndpointsWithinWindow(const DmVector& /*v1*/, const DmVector& /*v2*/);

    /// @brief 是否可见（结合自身可见性、图层冻结及派生类的块冻结状态）
    virtual bool isVisible() const;

    /// @brief 仅返回实体自身可见性标记，不查询图层或块冻结状态
    bool isVisibleSelf() const noexcept { return m_visible; }

    virtual void setVisible(bool v);

    bool isLocked() const;

    virtual void update();

    /// @brief 捕获当前实体的基础内存状态快照（Undo/Redo 专用）
    std::unique_ptr<IDmMemento> captureMemento() const override;

    /// @brief 与实体备忘录原位交换基础状态
    void swapMemento(IDmMemento& memento) override;

    virtual void setUpdateEnabled(bool on);

    /// @brief 获取实体 3D 轴对齐包围盒（空盒时 isEmpty() 为 true）
    const GeBox3d& boundingBox() const noexcept { return m_bounds; }

    DmVector getMin() const;
    DmVector getMax() const;
    DmVector getWidthHeight() const;

    virtual DmVector getStartpoint() const;
    virtual DmVector getEndpoint() const;

    /// @brief 在端点处计算方向，如果实体类型支持该方向，则派生实体必须实现该方向
    virtual double getDirection1() const;
    virtual double getDirection2() const;

    /// @brief 给定点求切线
    virtual DmVectorSolutions getTangentPoint(const DmVector& /*point*/) const;

    /// @brief 过指定点获得切向。不一定返回单位向量
    virtual DmVector getTangentDirection(const DmVector& /*point*/) const;

    /// @brief 获取实体参考点
    virtual DmVectorSolutions getRefPoints() const;

    /// @brief 获取最近端点
    virtual DmVector getNearestEndpoint(const DmVector& coord, double* dist = nullptr) const;

    /// @brief 获取实体上的最近点
    /// @param onEntity 点是否在实体上。对于圆弧，为false时可获得对应圆上最近点，为true时仅获得该圆弧上的点
    virtual DmVector getNearestPointOnEntity(const DmVector& /*coord*/, bool onEntity = true, double* dist = nullptr, DmEntity** entity = nullptr) const = 0;

    /// @brief 获取最近的中心点
    virtual DmVector getNearestCenter(const DmVector& coord, double* dist = nullptr) const = 0;

    /// @brief 获取中点
    virtual DmVector getMiddlePoint(void) const;
    virtual DmVector getNearestMiddle(const DmVector& coord, double* dist = nullptr, int middlePoints = 1) const = 0;

    /// @brief 获取最近捕捉点(参考点)
    virtual DmVector getNearestRef(const DmVector& coord, double* dist = nullptr) const;

    /// @brief 获取点到实体的距离
    virtual DmVector getNearestOrthTan(const DmVector& /*coord*/, const DmLine& /*normal*/, bool onEntity = false) const;
    virtual double getDistanceToPoint(const DmVector& coord, DmEntity** entity = nullptr, DM::ResolveLevel level = DM::ResolveNone) const;

    /// @brief 判断点是否在实体上
    virtual bool isPointOnEntity(const DmVector& coord, double tolerance = DM_TOLERANCE) const;

    virtual bool offset(const DmVector& /*coord*/, const double& /*distance*/);

    // Implementations must offset the entity by the distance at both directions used to generate tangential circles
    virtual std::vector<DmEntity*> offsetTwoSides(const double& /*distance*/) const;

    /// @brief 使用 4×4 仿射矩阵变换实体（唯一核心变换虚函数）
    /// @param xform 仿射变换矩阵
    /// @return 变换成功返回 true；奇异或几何不支持该变换（如圆/弧非均匀缩放）时保持不变并返回 false
    virtual bool transformBy(const GeMatrix3d& xform) = 0;

    /// @brief 平移实体（非虚便捷包装，内部转发 transformBy）
    void move(const DmVector& offset);

    /// @brief 绕指定中心逆时针旋转指定弧度角（非虚便捷包装，内部转发 transformBy）
    void rotateAngle(const DmVector& center, const double& angle);

    /// @brief 绕指定中心按角度向量方向旋转（非虚便捷包装，内部转发 transformBy）
    void rotate(const DmVector& center, const DmVector& angleVector);

    /// @brief 以指定中心按各轴因子缩放（非虚便捷包装，内部转发 transformBy）
    void scale(const DmVector& center, const DmVector& factor);

    /// @brief 以指定中心等比缩放（非虚便捷包装，内部转发 transformBy）
    void scale(const DmVector& center, const double& factor);

    /// @brief 以原点为中心按各轴因子缩放（非虚便捷包装，内部转发 transformBy）
    void scale(const DmVector& factor);

    /// @brief 关于过两点的直线镜像（非虚便捷包装，内部转发 transformBy）
    void mirror(const DmVector& axisPoint1, const DmVector& axisPoint2);

    // Implementations must drag the reference point(s) of all (sub-)entities that are very close to ref by offset.
    virtual void moveRef(const DmVector& /*ref*/, const DmVector& /*offset*/);

    /// @brief 几何上是否支持打断/修剪（仅表达几何能力，不含锁定、可见等编辑态判断）
    /// @return 支持打断或修剪返回 true；默认返回 false
    virtual bool canSplit() const;

    /// @brief 几何上是否支持单点打断（闭合曲线不支持单点打断）
    /// @return 支持单点打断返回 true；默认返回 canSplit()
    virtual bool canSplitAtPoint() const;

    /// @brief 单点打断：在 cutCoord 处把实体切分为多段（通常为 2 段）
    /// @param cutCoord 打断点坐标（须有效、不在起终点处且位于实体上）
    /// @param outSegments 输出切分后的子实体列表；进入函数先清空，失败时保持为空
    /// @return 成功返回 true
    virtual bool splitAt(const DmVector& cutCoord,
                         std::vector<std::unique_ptr<DmEntity>>& outSegments) const;

    /// @brief 两点打断：在 firstCoord 与 secondCoord 处切分实体
    /// @param firstCoord 第一打断点
    /// @param secondCoord 第二打断点
    /// @param outSegments 输出切分后的子实体列表；进入函数先清空，失败时保持为空
    /// @return 成功返回 true
    virtual bool splitBetween(const DmVector& firstCoord,
                              const DmVector& secondCoord,
                              std::vector<std::unique_ptr<DmEntity>>& outSegments) const;

    /// @brief 从同类实体拷贝几何数据并更新包围盒/缓存（用于就地替换并保留实体 ID）
    /// @param other 数据来源实体
    /// @return 类型匹配且更新成功返回 true；默认返回 false
    virtual bool copyGeometryFrom(const DmEntity& other);

    /// @brief 重新计算实体的边界
    virtual void calculateBorders() = 0;
    virtual Quadratic getQuadratic() const;

    /// @brief 获取该实体的子实体
    virtual std::list<DmEntity*> getSubEntities() const = 0;

    // persistent helper
    virtual void saveStream(OutputStream& wrt) const override;
    virtual void restoreStream(InputStream& rdr, const std::vector<PAIR>& revs) override;
    virtual void restoreStreamWithRev(InputStream& rdr, int rev) override;
    virtual void restoreStream(InputStream& rdr) override;

protected:
    /// @brief 捕获 DmEntity 公共属性快照（图层、画笔、线型比例、标志位、扩展属性）
    DmEntityBaseState captureEntityBase() const;

    /// @brief 与实体公共属性快照原位交换（优先按 DmObjectId 还原跨表指针，保留画笔有效性）
    void swapEntityBase(DmEntityBaseState& state);

    /// @brief 派生类改归自己引用的样式、块以及自己持有的子实体；默认什么也不做
    /// @details 由 transferTo 在改动所属文档之前调用，这时实体仍属于原来的文档
    virtual void transferReferences(DmDocumentTransfer& transfer);

    /// @brief 校验单点打断公共前置条件（点有效、支持单点打断、不在端点处、在实体上）
    /// @param cutCoord 待校验的打断点坐标
    /// @return 满足全部条件返回 true
    bool validateSplitAtPoint(const DmVector& cutCoord) const;

    /// @brief 校验两点打断公共前置条件（两点有效、不重合、支持打断、均在实体上）
    /// @param firstCoord 第一打断点
    /// @param secondCoord 第二打断点
    /// @return 满足全部条件返回 true
    bool validateSplitBetweenPoints(const DmVector& firstCoord, const DmVector& secondCoord) const;

    /// @brief 为打断产生的子实体复制未解析的画笔与图层（保留 ByLayer/ByBlock）并调用 update()
    /// @param seg 待设置属性的子实体
    void applySplitSegmentAttributes(DmEntity& seg) const;

    /// @brief 校验矩阵元素全部有限、为仿射矩阵且非奇异
    static bool isValidTransform(const GeMatrix3d& xform) noexcept;

    /// @brief 变换 OCS 平面的法向与高程
    /// @param xform 仿射变换矩阵
    /// @param ioNormal 原/新平面单位法向量
    /// @param ioElevation 原/新平面高程
    /// @param refPoint 可选参考点（变换前）；为空时取 origin + oldNormal * ioElevation
    static void transformOcsPlane(const GeMatrix3d& xform,
                                  GeVector3d& ioNormal,
                                  double& ioElevation,
                                  const GePoint3d* refPoint = nullptr) noexcept;

    DmEntity*                       parent = nullptr;              ///< 该实体的父实体
    GeBox3d                         m_bounds;                       ///< 实体的 3D 轴对齐包围盒
    DmTypedId<DmLayer>              m_layerId;                      ///< 实体所属图层强类型 ID
    DmPen                           pen;                            ///< 实体的画笔
    bool                            updateEnabled = true;           ///< 是否启用自动更新（当前由 DmBlockReference::update 与 DmPolyline 多步变换使用，待 S5/S8 移除）

private:
    double                          m_lineTypeScale = 1.0;          ///< 实体线型比例
    bool                            m_visible = true;               ///< 实体自身可见性标记
    bool                            m_processed = false;            ///< 算法处理标记
};

#endif
