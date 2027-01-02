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


/// @file DmChar.h
/// @brief 文字字符实体类

#ifndef DMCHAR_H
#define DMCHAR_H

#include <span>

#include <QString>
#include "DmEntity.h"
#include "GiTransform.h"


class DmLine;
class DmCharTemplate;
class DmMTextLine;
class DmMTextParagraph;
class DmText;
class IGiFont;

/// @brief 代表一个文字实体
class DmChar :public DmEntity
{
public:
	DmChar(DmCharTemplate* charTempl, DmMTextLine* ownerLine = nullptr);
	DmEntity* clone() const override;
	~DmChar();
	friend class DmCharTemplate;

	/// @brief 获取所属多行文字行（非多行文字或未挂载时为 nullptr）
	DmMTextLine* ownerLine() const noexcept { return m_ownerLine; }
	/// @brief 设置所属多行文字行
	void setOwnerLine(DmMTextLine* line) noexcept { m_ownerLine = line; }
	/// @brief 获取所属多行文字段落（经 ownerLine 解析）
	DmMTextParagraph* ownerParagraph() const noexcept;
	/// @brief 获取所属单行文字（仅单行文字场景非空）
	DmText* ownerText() const noexcept { return m_ownerText; }
	/// @brief 设置所属单行文字
	void setOwnerText(DmText* text) noexcept { m_ownerText = text; }
	/// @brief 查找所属文档（自身 -> 所属单行文字 -> 所属行 -> 段落 -> 多行文字）
	DmDocument* ownerDocument() const noexcept;
	
public:
	DM::EntityType getEntityType() const override;
	/// @brief 是否为空白符
	bool isWriteSpace() const;
	void addEntity(DmEntity* e);
	void removeEntity(DmEntity* e);

	QString getName() const;
	void setName(const QString& name);
	double getWidth() const;
	void setWidth(const double width);
	double getHeight() const;
	void setHeight(const double height);
	/// @brief 获得基线以上（非留白）高度
	double getAscender() const;
	/// @brief 获得基线以下（非留白）高度
	double getDescender() const;
	double getWidthFactor() const;
	void setWidthFactor(const double widthFactor);
	double getSlashAngle() const;
	void setSlashAngle(const double slashAngle);
	double getNominalHeight() const;
	void setNominalHeight(const double nominalHeight);
	DmVector getPosition() const;
	void setPosition(const DmVector& pos);
	bool hasOverline() const;
	DmLine* getOverline() const;
	void setOverline(DmLine* overline);
	void addOverline();
	void removeOverline();
	bool hasUnderline() const;
	DmLine* getUnderline() const;
	void setUnderline(DmLine* underline);
	void addUnderline();
	void removeUnderline();
	bool hasStrikethrough() const;
	DmLine* getStrikethrough() const;
	void setStrikethrough(DmLine* strikethrough);
	void addStrikethrough();
	void removeStrikethrough();
	bool isBold() const;
	void setBold(bool bold);
	bool isItalic() const;
	void setItalic(bool italic);

	void calculateBorders() override; 
	/// @brief 计算文字到点的距离。在包围框内，计算最近距离，在包围框外，返回无穷大
	double getDistanceToPoint(const DmVector& coord, DmEntity** entity = nullptr, DM::ResolveLevel level = DM::ResolveNone) const override;
	DmVector getNearestEndpoint(const DmVector& coord, double* dist = nullptr) const override;
	DmVector getNearestPointOnEntity(const DmVector& /*coord*/, bool onEntity = true, double* dist = nullptr, DmEntity** entity = nullptr) const override;
	DmVector getNearestCenter(const DmVector& coord, double* dist = nullptr) const override;
	DmVector getNearestMiddle(const DmVector& coord, double* dist = nullptr, int middlePoints = 1) const override;
	void setVisible(bool v) override;

	bool transformBy(const GeMatrix3d& xform) override;
	/// @brief 将字符笔画与装饰线分解为独立实体并追加到 out（所有权归调用方）
	void explode(std::vector<std::unique_ptr<DmEntity>>& out) const override;

	/// @brief 经 GI 描述自身几何（RENDER_PLAN.md 第 4.2 节）：字形与下划线、上划线、删除线
	void worldDraw(IGiWorldDraw& wd) const override;

	/// @brief 从字形模板坐标系到本字符当前位置的变换
	/// @details 合成了生成时的倾斜与宽度系数（DmCharTemplate::generateChar）以及此后的移动、旋转、缩放与镜像；
	///          本字符的笔画就是模板笔画经它变换的结果
	const GiTransform& getGlyphTransform() const;

	/// @brief 本字符的字形：模板所在的字体与字符码
	/// @return 没有模板、模板不属于某个字体、或名字不是单个字符时返回 false，这时笔画只能直接画
	bool getGlyph(const IGiFont*& font, char32_t& code) const;

	/// @brief 画一串字符：相邻且画笔、图层、字体都相同的字符合成一个字形串，作为一次嵌套绘制
	/// @details 每串按首个字符的属性画（ByBlock 取调用方，即文字实体）；装饰线按各自的属性嵌套绘制。
	///          单行文字、多行文字共用
	static void drawChars(IGiWorldDraw& wd, std::span<DmChar* const> chars);
public:
	DmCharTemplate* getCharTemplate() const;
	void setCharTemplate(DmCharTemplate* templ);
	bool isNewLine() const;
	bool isSpace() const;
	bool isTab() const;
	void moveTo(const DmVector& newPos);
private:
	QString m_name;			//字符名
	DmCharTemplate* m_pCharTemplate;	//文字对应的模板
	double m_dHeight;	//不留白高度，同DmCharTemplate
	double m_dWidth;	//宽度

	double m_dWidthFactor;	//宽度系数
	double m_dSlashAngle;	//倾斜角度（弧度角）
	double m_dNominalHeight;	//名义高度（UI输入的高度）
	bool m_isBold;		//是否为粗体
	bool m_isItalic;		//是否为斜体
	bool m_hasOverline;	//是否有上划线
	bool m_hasUnderline;	//是否有下划线
	bool m_hasStrikethrough;	//是否有删除线
	DmVector m_pos;	//文字所在的位置

	// 
	DmLine* m_overline;
	DmLine* m_underline;
	DmLine* m_strikethrough;

	DmMTextLine* m_ownerLine = nullptr; ///< 所属多行文字行
	DmText* m_ownerText = nullptr;      ///< 所属单行文字
	std::list<DmEntity*> entities;
	mutable std::list<DmEntity*> m_glyphStrokes; ///< 惰性物化的字形笔画副本（仅在拾取/子实体/无字形绘制时按 m_glyphTransform 生成）
	mutable bool m_strokesMaterialized = false;  ///< m_glyphStrokes 是否已按当前 m_glyphTransform 生成
	GiTransform m_glyphTransform;	///< 字形模板坐标系到当前位置的变换，见 getGlyphTransform()

	/// @brief 释放已物化的字形笔画并重置标志
	void clearGlyphStrokes() const;
	/// @brief 按当前 m_glyphTransform 惰性生成字形笔画到 m_glyphStrokes
	void ensureGlyphStrokes() const;
	/// @brief 字形以外的笔画（没有字形时直接画）与装饰线
	void drawStrokes(IGiWorldDraw& wd, bool includeGlyphStrokes) const;
};
#endif //!DMCHAR_H