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


/// @file DmBlockReference.h
/// @brief 块参照类，通过块定义实例化的实体对象

#ifndef DMBLOCKREFERENCE_H
#define DMBLOCKREFERENCE_H

#include "DmEntity.h"

class DmBlockTable;
class DmAttribute;

/// @brief 块参照数据结构
struct DmBlockReferenceData
{
    DmBlockReferenceData() = default;
    ~DmBlockReferenceData() = default;

    DmBlockReferenceData(const QString& name, GePoint3d insertionPoint, GeVector3d scaleFactor, double angle, int cols, int rows,
        GeVector3d spacing, DmBlockTable* blockSource = NULL, DM::UpdateMode updateMode = DM::Update, QString path = NULL);

    QString         name;
    GePoint3d       insertionPoint = GePoint3d::kOrigin;
    GeVector3d      scaleFactor = GeVector3d(1.0, 1.0, 1.0);
    double          angle = 0.0;
    int             cols = 0;
    int             rows = 0;
    GeVector3d      spacing = GeVector3d::zero();
    DmBlockTable*   blockSource = nullptr;  ///< 块来源表
    DM::UpdateMode  updateMode = DM::Update;  ///< 更新模式
    QString         path = NULL;
    GeVector3d      normal = GeVector3d::kZAxis; ///< 平面单位法向量（DXF 210）
    double          elevation = 0.0;             ///< 平面高程
};

/// @brief 块参照
/// 通过块定义实例化的实体对象
class DmBlockReference : public DmEntity
{
    TYPESYSTEM_HEADER();
public:
    DmBlockReference() = default;
    DmBlockReference(DmEntity* parent, const DmBlockReferenceData& d);
    virtual ~DmBlockReference();

    virtual DmEntity* clone() const;

    /// @return DM::EntityBlockReference
    virtual DM::EntityType getEntityType() const;

    /// @return 返回定义该块参照的数据副本
    DmBlockReferenceData getData() const;

    /// @brief 绑定所属文档；若块引用 ID 为空则按名称在文档或来源块表中补绑
    void setDocument(DmDocument* pDoc) override;

    /// @brief 获取关联块定义强类型 ID
    DmTypedId<DmBlock> blockId() const noexcept { return m_blockId; }
    /// @brief 设置关联块定义强类型 ID（若解析到活块则同步块名）
    void setBlockId(DmTypedId<DmBlock> id);
    /// @brief 获取关联块定义指针（严格纯只读便捷包装）
    DmBlock* block() const { return getBlockForInsert(); }

    DmBlock* getBlockForInsert() const;
    void setBlock(DmBlock* blc);

    virtual void update();

    QString getName() const;
    void setName(const QString& newName);

    GePoint3d getInsertionPoint() const;
    void setInsertionPoint(const GePoint3d& i);

    GeVector3d getScale() const;
    void setScale(const GeVector3d& s);

    double getAngle() const;
    void setAngle(double a);

    int getCols() const;
    void setCols(int c);

    int getRows() const;
    void setRows(int r);

    GeVector3d getSpacing() const;
    void setSpacing(const GeVector3d& s);

    /// @brief 获取平面单位法向量
    const GeVector3d& normal() const noexcept { return data.normal; }
    /// @brief 设置平面法向量（自动单位化，零向量回退 +Z）
    void setNormal(const GeVector3d& n) noexcept;
    /// @brief 获取平面高程
    double elevation() const noexcept { return data.elevation; }
    /// @brief 设置平面高程
    void setElevation(double elev) noexcept { data.elevation = elev; }

    QString getPath() const;
    void setPath(const QString path);

    /// @brief 将块参照的子实体克隆并追加到 out（所有权归调用方）
    void explode(std::vector<std::unique_ptr<DmEntity>>& out) const override;

    /// @brief 经 GI 描述自身几何（RENDER_PLAN.md 第 4.2 节）
    void worldDraw(IGiWorldDraw& wd) const override;

    /// @brief 捕获块参照纯内存备忘录（完整保留 rows/cols/spacing 与属性列表）
    std::unique_ptr<IDmMemento> captureMemento() const override;

    /// @brief 与块参照备忘录原位交换状态并按需展开子实体
    void swapMemento(IDmMemento& memento) override;

    /// @brief 画笔与图层同其他实体；自身的线型比例不交给块的内容（与 AutoCAD 相同，RENDER_PLAN.md 第 4.5.1 节）
    void setAttributes(IGiSubEntityTraits& traits) const override;

    QList<DmEntity*>& getEntityList();
    const QList<DmEntity*>& getEntityList() const;
    virtual void calculateBorders() override;
    void forcedCalculateBorders();

    /// @brief 添加属性实体到块参照。
    void addAttributes(const std::list<DmAttribute*>& attrs);

    /// @brief 获得块参照的属性
    std::list<DmAttribute*> getAttributes() const;

    virtual bool isVisible() const;

    virtual GeVectorSolutions getRefPoints() const override;
    virtual std::optional<GePoint3d> getMiddlePoint(void) const override;
    virtual std::optional<GePoint3d> getNearestRef(const GePoint3d& coord, double* dist = nullptr) const override;
    virtual double getDistanceToPoint(const GePoint3d& coord, DmEntity** entity = nullptr, DM::ResolveLevel level = DM::ResolveNone) const override;
    virtual std::optional<GePoint3d> getNearestPointOnEntity(const GePoint3d& coord, bool onEntity = true, double* dist = nullptr, DmEntity** entity = nullptr) const override;
    virtual std::optional<GePoint3d> getNearestEndpoint(const GePoint3d& coord, double* dist = nullptr) const override;
    virtual std::optional<GePoint3d> getNearestCenter(const GePoint3d& coord, double* dist = nullptr) const override;
    virtual std::optional<GePoint3d> getNearestMiddle(const GePoint3d& coord, double* dist = nullptr, int middlePoints = 1) const override;

    bool transformBy(const GeMatrix3d& xform) override;
    void moveRef(const GePoint3d& ref, const GeVector3d& offset) override;

    void filerOut(IDmFiler& filer) const override;
    void filerIn(IDmFiler& filer) override;
    void postLoadFinalize() override;

protected:
    /// @brief 块定义与属性换成目标文档的；其余子实体在 update() 时按目标文档里的块重新展开
    void transferReferences(DmDocumentTransfer& transfer) override;

    DmBlockReferenceData        data;
    DmTypedId<DmBlock>          m_blockId; ///< 关联块定义强类型 ID（严格纯只读解引用，零并发写）

private:
    QList<DmEntity*> m_subEntities;  ///< 展开的子实体，始终拥有所有权
};

#endif
