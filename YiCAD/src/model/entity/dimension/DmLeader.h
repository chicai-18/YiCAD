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


/// @file DmLeader.h
/// @brief 引线标注类

#ifndef DMLEADER_H
#define DMLEADER_H

#include "DmEntity.h"
#include "DmEntityGroup.h"
#include "DmDimensionStyle.h"
#include "DimVars.h"

class DmLeaderData
{
public:
	DmLeaderData() = default;
	DmLeaderData(DmTypedId<DmDimensionStyle> styleId, const std::vector<DmVector>& _vertexes);
	DmLeaderData(DmDimensionStyle* style, const std::vector<DmVector>& _vertexes);
	DmTypedId<DmDimensionStyle> dimStyleId{};
	std::vector<DmVector> vertextes;
	GeVector3d normal = GeVector3d::kZAxis; ///< 平面单位法向量（DXF 210）
	double elevation = 0.0;                 ///< 平面高程

	/// @brief 获取标注样式指针（便捷只读包装）
	DmDimensionStyle* dimStyle() const { return dimStyleId.get(); }
	/// @brief 设置标注样式指针（内部提取其强类型 ID）
	void setDimStyle(DmDimensionStyle* style);

	///////以下为替代属性
public:
	DIM_FUNCS_DECLARE()
private:
	DIM_MEMERS_DECLARE()
};

/// @brief 引线标注的引线
class DmLeader : public DmEntity
{
	TYPESYSTEM_HEADER();
public:
	DmLeader(DmEntity* parent = NULL);
	DmLeader(DmEntity* parent, const DmLeaderData& d);
	DmLeader(const DmLeader& other);
	~DmLeader();
	DmEntity* clone() const override;

	DM::EntityType getEntityType() const override;
	void update() override;
	/// @brief 加入文档：没指定的线型取文档的随层线型
	void setDocument(DmDocument* pDoc) override;
	DmLeaderData getData() const;
	DmLeaderData& getDataRef();
	DmTypedId<DmDimensionStyle> dimStyleId() const noexcept { return data.dimStyleId; }
	void setDimStyleId(DmTypedId<DmDimensionStyle> id) { data.dimStyleId = id; }
	DmDimensionStyle* dimStyle() const { return data.dimStyle(); }
	DmDimensionStyle* getStyle() const { return data.dimStyle(); }
	void setStyle(DmDimensionStyle* style) { data.setDimStyle(style); }

	/// @brief 获取平面单位法向量
	const GeVector3d& normal() const noexcept { return data.normal; }
	/// @brief 设置平面法向量（自动单位化，零向量回退 +Z）
	void setNormal(const GeVector3d& n) noexcept;
	/// @brief 获取平面高程
	double elevation() const noexcept { return data.elevation; }
	/// @brief 设置平面高程
	void setElevation(double elev) noexcept { data.elevation = elev; }
	DmVectorSolutions getRefPoints() const override;

	void addEntity(DmEntity* e);
	void clear();

	DmEntity* addVertex(const DmVector& v);

	void calculateBorders() override;
	double getDistanceToPoint(const DmVector& coord, DmEntity** entity = nullptr, DM::ResolveLevel level = DM::ResolveNone) const override;
	DmVector getNearestEndpoint(const DmVector& coord, double* dist = nullptr) const override;
	DmVector getNearestPointOnEntity(const DmVector& coord, bool onEntity = true, double* dist = nullptr, DmEntity** entity = nullptr) const override;
	DmVector getNearestCenter(const DmVector& coord, double* dist = nullptr) const override;
	DmVector getNearestMiddle(const DmVector& coord, double* dist = nullptr, int middlePoints = 1) const override;
	void setVisible(bool v) override;

	bool transformBy(const GeMatrix3d& xform) override;
	void moveRef(const DmVector& ref, const DmVector& offset) override;

	/// @brief 只读访问引线子图元（箭头块参照与线段）
	const DmEntityGroup& entities() const noexcept { return m_entities; }

	/// @brief 将引线分解为独立实体并追加到 out（所有权归调用方）
	void explode(std::vector<std::unique_ptr<DmEntity>>& out) const override;

	/// @brief 经 GI 描述自身几何（RENDER_PLAN.md 第 4.2 节）
	void worldDraw(IGiWorldDraw& wd) const override;

	/// @brief 捕获引线纯内存备忘录（样式与替代线型随数据以强类型 DmTypedId 保存）
	std::unique_ptr<IDmMemento> captureMemento() const override;

	/// @brief 与引线备忘录原位交换状态
	void swapMemento(IDmMemento& memento) override;

	static std::string arrowToString(DM::ArrowType arrowType);
	static DM::ArrowType stringToArrow(const std::string& arrowName);

	// persistent helper
	virtual void saveStream(OutputStream& wrt) const override;
	virtual void restoreStream(InputStream& reader, const std::vector<PAIR>& revs) override;
	virtual void restoreStreamWithRev(InputStream& rdr, int rev) override;
    virtual void restoreStream(InputStream& rdr) override;

protected:
	/// @brief 标注样式与替代属性里的文字样式换成目标文档的；箭头块在 update() 时从所属文档取
	void transferReferences(DmDocumentTransfer& transfer) override;

	DmLeaderData	data;
	bool			empty = true;
	DmEntityGroup	m_entities{true};  ///< 箭头块参照与引线线段图元组
};

#endif
