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


/// @file DmDimensionStyle.h
/// @brief 标注样式类

#ifndef DMDIMENSIONSTYLE_H
#define DMDIMENSIONSTYLE_H

#include <vector>
#include <QString> 
#include "Datamodel.h"
#include "DimVars.h"
#include "DmColor.h"
#include "TextConsts.h"
#include "DmSymbolTableRecord.h"

#include "DmLineTypeTable.h"

class DmVector;
class DmTextStyle;
class DmEntityGroup;
class DmDimension;
class DmDocument;
class DmDimensionStyleTable;
struct DmDimensionData;
class IDmFiler;

class DmDimensionStyleData
{
public:
	QString name{""};											//标注样式名
	DmDimensionStyleData() = default;
	DmDimensionStyleData(const DmDimensionData* dimData);
public:
	DIM_FUNCS_DECLARE()
private:
	DIM_MEMERS_DECLARE()
};

class DmDimensionStyle : public DmSymbolTableRecord
{
	TYPESYSTEM_HEADER();

public:
	DmDimensionStyle() = default;
	explicit DmDimensionStyle(const QString& name, DmTypedId<DmTextStyle> textStyleId);
	explicit DmDimensionStyle(const QString& name , DmTextStyle* pTextStyle);
	explicit DmDimensionStyle(const DmDimensionStyleData& data);
	explicit DmDimensionStyle(const DmDimensionStyle& style);
	explicit DmDimensionStyle(const DmDimensionStyle& temp, const QString& name);
	QString name() const override;
	void setName(const QString& name) override;
	/// @brief 加入文档：没指定的尺寸线、尺寸界线线型取文档的随层线型
	void setDocument(DmDocument* pDoc) override;
	void updateData(const DmDimensionStyleData& data);
	DmDimensionStyleData& getDataRef() { return m_styleData; }
	const DmDimensionStyleData& getDataConstRef() const { return m_styleData; }
	bool canArrow1Mirror() const;
	bool canArrow2Mirror() const;
	double getArrow1CutDistance() const;
	double getArrow2CutDistance() const;
	double getLeaderArrowCutDistance() const;
	static double getArrowCutDistance(DM::ArrowType arrowType);
	static QString getArrowBlockName(DM::ArrowType arrowType);
	/// @brief 获得有效的高度（不会为0）
	double getValidTextHeight() const;
	/// @brief 获得指定值的文字，文字会按标注样式格式生成并写入 outGroup
	void getText(const double& value, DmDimension* owner, DM::EntityType entityType, DmEntityGroup& outGroup) const;
	static void getText(const DmDimensionStyleData& styleData, const double& value, DmDimension* owner, DM::EntityType entityType, DmEntityGroup& outGroup);
	/// @brief 获得指定文本的文字，用于生成标注的"替代文字"，写入 outGroup
	void getText(const QString& label, DmDimension* owner, DmEntityGroup& outGroup) const;
	static void getText(const DmDimensionStyleData& styleData, const QString& label, DmDimension* owner, DmEntityGroup& outGroup);

	QString getFormatString(const double value, DM::EntityType entityType) const;
	static QString getFormatString(const DmDimensionStyleData& styleData, const double value, DM::EntityType entityType);

	void getPreview(DmEntityGroup* previewGroup) const;

	DM::ArrowType stringToArrow(const std::string& arrowName);

	/// @brief 捕获标注样式纯内存备忘录（文字样式与线型随 DmDimensionStyleData 以强类型 DmTypedId 保存）
	std::unique_ptr<IDmMemento> captureMemento() const override;

	/// @brief 与标注样式备忘录原位交换状态
	void swapMemento(IDmMemento& memento) override;

    /// @brief 写出标注变量组（供 DmDimensionStyle / DmDimension / DmLeader 复用）
    static void filerOutDimVars(IDmFiler& filer,
                                const DmDimensionStyleLineData& line,
                                const DmDimensionStyleArrowData& arrow,
                                const DmDimensionStyleTextData& text,
                                const DmDimensionStyleUnitData& unit);

    /// @brief 读回标注变量组（供 DmDimensionStyle / DmDimension / DmLeader 复用）
    static void filerInDimVars(IDmFiler& filer,
                               DmDimensionStyleLineData& line,
                               DmDimensionStyleArrowData& arrow,
                               DmDimensionStyleTextData& text,
                               DmDimensionStyleUnitData& unit);

    void filerOut(IDmFiler& filer) const override;
    void filerIn(IDmFiler& filer) override;

private:
	static void getTextForLinear(const DmDimensionStyleData& styleData, const double value, DmDimension* owner, DM::EntityType entityType, DmEntityGroup& outGroup);
	static void getTextForAngular(const DmDimensionStyleData& styleData, const double value, DmDimension* owner, DM::EntityType entityType, DmEntityGroup& outGroup);
	static std::vector<QString> getFormatStrsForAngular(const DmDimensionStyleData& styleData, const double value, DM::EntityType entityType);
	static std::vector<QString> getFormatStrsForLinear(const DmDimensionStyleData& styleData, const double value, DM::EntityType entityType);

	//添加前缀，后缀
	static void addPrePostfix(const DmDimensionStyleData& styleData, std::vector<QString>& strs, DM::EntityType entityType);

	/// @brief 根据精度获得角度的"度分秒"表达
	/// @param [in] 弧度角
	/// @retrun "度分秒"表达
	static QString getStrForDMS(const DmDimensionStyleData& styleData, const double rad);

	static std::vector<QString> getTextStringOfFraction(const DmDimensionStyleData& styleData, const double value);
	/// @brief 数值字符串去掉尾部的0
	static QString getTrimEndZero(const QString& valueStr);
	/// @brief 根据精度获得分母
	static int getPrecisionDenominator(const DmDimensionStyleData& styleData);
	/// @brief 获得小数分隔符
	static QString getDecimalSaparatorStr(const DmDimensionStyleData& styleData);
	static void createTextForStrs(const DmDimensionStyleData& styleData, DmDimension* owner, DmEntityGroup& outGroup, const std::vector<QString>& strs);
	static bool canArrowMirror(DM::ArrowType arrowType);

private:
	DmDimensionStyleData	m_styleData;
};
#endif
