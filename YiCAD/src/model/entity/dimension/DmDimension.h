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


/// @file DmDimension.h
/// @brief 标注基类

#ifndef DMDIMENSION_H
#define DMDIMENSION_H

#include "DmEntity.h"
#include "DmEntityGroup.h"
#include "DmMText.h"
#include "DmDimensionStyle.h"
#include "DimVars.h"
#include "DmMemento.h"

/// @brief 标注的一般数据
struct DmDimensionData
{
	DmDimensionData() = default;

	/// @param definitionPoint Definition point.
	/// @param middleOfText Middle point of dimension text.
	/// @param valign Vertical alignment.
	/// @param halign Horizontal alignment.
	/// @param lineSpacingStyle Line spacing style.
	/// @param lineSpacingFactor Line spacing factor.
	/// @param text Text string entered explicitly by user or null or "<>" for the actual measurement or " " (one blank space).for suppressing the text.
	/// @param style Dimension style name.
	/// @param angle Rotation angle of dimension text away from default orientation.
	DmDimensionData(const DmVector& definitionPoint, const DmVector& middleOfText, EMTextVertMode valign, EMTextHorzMode halign,
		double lineSpacingFactor, QString text, double angle, DmTypedId<DmDimensionStyle> styleId);
	DmDimensionData(const DmVector& definitionPoint, const DmVector& middleOfText, EMTextVertMode valign, EMTextHorzMode halign,
		double lineSpacingFactor, QString text, double angle, DmDimensionStyle* pStyle);

	/// @brief 定义点。对于对齐标注，为标注界线2起点到标注线的投影
	DmVector definitionPoint{false};
	EMTextVertMode valign = EMTextVertMode::kTextBottom;
	EMTextHorzMode halign = EMTextHorzMode::kTextLeft;
	double lineSpacingFactor = 0.0;
	QString text{""};
	//角度（弧度）。对于对齐标注，表示旋转角度
	double angle = 0.0;
	DmVector textCenter{false};
	DmTypedId<DmDimensionStyle> dimStyleId{};
	GeVector3d normal = GeVector3d::kZAxis; ///< 平面单位法向量（DXF 210）
	double elevation = 0.0;                 ///< 平面高程

	/// @brief 获取标注样式指针（便捷只读包装）
	DmDimensionStyle* dimStyle() const { return dimStyleId.get(); }
	/// @brief 设置标注样式指针（内部提取其强类型 ID）
	void setDimStyle(DmDimensionStyle* pStyle);

	///////以下为替代属性
public:
	DIM_FUNCS_DECLARE()
private:
	DIM_MEMERS_DECLARE()
};

/// @brief 标注的基类
class DmDimension : public DmEntity
{
	TYPESYSTEM_HEADER();
public:
	DmDimension();
	DmDimension(DmEntity* parent, const DmDimensionData& d);
	DmDimension(const DmDimension& other);
	~DmDimension();
	DmEntity* clone() const override;

	DmVector getNearestRef(const DmVector& coord, double* dist = nullptr) const override;

	DmDimensionData getData() const;
	DmDimensionData& getDataRef();

	/// @brief 获得标注的替代文字
	virtual QString getLabel() const;
	void setLabel(const QString& l);

	void update() override;
	virtual void updateDim(bool autoText = false);
	/// @brief 加入文档：没指定的尺寸线、尺寸界线线型取文档的随层线型
	void setDocument(DmDocument* pDoc) override;
	void addEntity(DmEntity* e);
	void clear();
	bool removeEntity(DmEntity* entity);

	DmVector getDefinitionPoint() const;

	DmVector getMiddleOfText() const;

	EMTextVertMode getVAlign() const;

	EMTextHorzMode getHAlign() const;

	double getLineSpacingFactor();
	double getLineSpacingFactor() const;

	DmTypedId<DmDimensionStyle> dimStyleId() const noexcept { return data.dimStyleId; }
	void setDimStyleId(DmTypedId<DmDimensionStyle> id) { data.dimStyleId = id; }
	DmDimensionStyle* getStyle();
	DmDimensionStyle* getStyle() const;
	void setStyle(DmDimensionStyle* pStyle);

	double getAngle();

	/// @brief 获取平面单位法向量
	const GeVector3d& normal() const noexcept { return data.normal; }
	/// @brief 设置平面法向量（自动单位化，零向量回退 +Z）
	void setNormal(const GeVector3d& n) noexcept;
	/// @brief 获取平面高程
	double elevation() const noexcept { return data.elevation; }
	/// @brief 设置平面高程
	void setElevation(double elev) noexcept { data.elevation = elev; }

	void calculateBorders() override;
	double getDistanceToPoint(const DmVector& coord, DmEntity** entity = nullptr, DM::ResolveLevel level = DM::ResolveNone) const override;
	DmVector getNearestEndpoint(const DmVector& coord, double* dist = nullptr) const override;
	DmVector getNearestPointOnEntity(const DmVector& /*coord*/, bool onEntity = true, double* dist = nullptr, DmEntity** entity = nullptr) const override;
	DmVector getNearestCenter(const DmVector& coord, double* dist = nullptr) const override;
	DmVector getNearestMiddle(const DmVector& coord, double* dist = nullptr, int middlePoints = 1) const override;
	void setVisible(bool v) override;

	bool transformBy(const GeMatrix3d& xform) override;

	/// @brief 只读访问标注非文字子图元（尺寸线、界线、箭头等）
	const DmEntityGroup& entities() const noexcept { return m_entities; }
	/// @brief 只读访问标注文字图元组
	const DmEntityGroup& textGroup() const noexcept { return m_textGroup; }

	/// @brief 将标注分解为独立实体并追加到 out（所有权归调用方）
	void explode(std::vector<std::unique_ptr<DmEntity>>& out) const override;

	/// @brief 经 GI 描述自身几何（RENDER_PLAN.md 第 4.2 节）
	void worldDraw(IGiWorldDraw& wd) const override;

	/// @brief 标注基类快照状态（供 DmDimension 与全部标注子类备忘录复用）
	struct DmDimensionState
	{
		DmEntityBaseState base;
		DmDimensionData data;
	};

	/// @brief 捕获标注基类纯内存备忘录（样式与替代线型随数据以强类型 DmTypedId 保存）
	std::unique_ptr<IDmMemento> captureMemento() const override;

	/// @brief 与标注基类备忘录原位交换状态
	void swapMemento(IDmMemento& memento) override;

	DM::ArrowType stringToArrow(const std::string& arrowName);

	// persistent helper
	virtual void saveStream(OutputStream& wrt) const override;
	virtual void restoreStream(InputStream& reader, const std::vector<PAIR>& revs) override;
	virtual void restoreStreamWithRev(InputStream& rdr, int rev) override;
    virtual void restoreStream(InputStream& rdr) override;

protected:
	/// @brief 变换标注基类公共数据（定义点、文字中心、角度、OCS 法向与高程）
	bool transformDimensionBase(const GeMatrix3d& xform);

	/// @brief 捕获标注基类状态（样式与替代线型/文字样式以强类型 DmTypedId 保存）
	DmDimensionState captureDimensionState() const;

	/// @brief 与标注基类状态原位交换
	void swapDimensionState(DmDimensionState& state);

	/// @brief 标注样式与替代属性里的文字样式换成目标文档的；箭头块在 update() 时从所属文档取
	void transferReferences(DmDocumentTransfer& transfer) override;

	/// @brief 用文字裁剪直线
	/// @retrun 成功裁剪返回true，否则false
	bool clipLine(const DmLine* line, const DmVector& clipTextBasePt, const DmVector& textDir, const double clipTextWidth);

	/// @brief 用文字裁剪圆弧
	/// @retrun 成功裁剪返回true，否则false
	bool clipArc(const DmArc* arc, const DmVector& clipTextBasePt, const DmVector& textDir, const double clipTextWidth);

	/// @brief 判断角度是否在两者之间（包括边界）
	/// @param angle[in] 待判断角度（0-2pi）
	/// /// @param startAngle[in] 起始角度（0-2pi）
	/// /// @param endAngle[in] 终止角度（0-2pi）
	bool isAngleBetween(const double angle, const double startAngle, const double endAngle) const;

	double angleBetween(const double startAngle, const double endAngle) const;

	/// @brief 生成并填充本标注的文字图元组 m_textGroup，返回其指针
	DmEntityGroup* getTextEntity(const double& textValue);

protected:
	DmDimensionData data;
	DmEntityGroup m_entities{true};   ///< 尺寸线、界线与箭头等可捕捉图元
	DmEntityGroup m_textGroup{true};  ///< 标注文字、分数线与文字框图元
};

#endif
