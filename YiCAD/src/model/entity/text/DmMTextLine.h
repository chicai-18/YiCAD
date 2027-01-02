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


/// @file DmMTextLine.h
/// @brief 轻量多行文字行排版节点类（已脱离 DmEntity/DmObject，无虚表）

#ifndef DMMTEXTLINE_H
#define DMMTEXTLINE_H

#include <memory>
#include <vector>

#include "DmTextLayoutIter.h"
#include "GeBox3d.h"
#include "GeMatrix3d.h"
#include "GePoint3d.h"

class DmChar;
class DmDocument;
class DmEntity;
class DmMText;
class DmMTextParagraph;

/// @brief 多行文字行排版节点类（无基类、无虚表，独占持有行内 DmChar）
class DmMTextLine
{
public:
    using iterator = DmUniquePtrIter<DmChar>;
    using const_iterator = DmUniquePtrConstIter<DmChar>;

    /// @brief 构造多行文字行排版节点
    /// @param ownerPara 所属段落（非拥有，可为空）
    explicit DmMTextLine(DmMTextParagraph* ownerPara = nullptr);

    DmMTextLine(const DmMTextLine&) = delete;
    DmMTextLine& operator=(const DmMTextLine&) = delete;

    /// @brief 析构函数
    ~DmMTextLine();

    /// @brief 获取所属段落（非拥有）
    DmMTextParagraph* ownerParagraph() const noexcept { return m_ownerPara; }
    /// @brief 设置所属段落
    void setOwnerParagraph(DmMTextParagraph* ownerPara) noexcept { m_ownerPara = ownerPara; }
    /// @brief 沿排版树向上解析所属文档
    DmDocument* ownerDocument() const noexcept;

    /// @brief 深拷贝行及行内所有字符（解除所属段落绑定，回绑字符的 ownerLine）
    std::unique_ptr<DmMTextLine> clone() const;

    /// @brief 更新行高与基线以下最大高度
    void updateHeight();
    /// @brief 获得行高
    double getHeight() const noexcept { return m_dHeight; }
    /// @brief 设置行高
    void setHeight(double height) noexcept { m_dHeight = height; }
    /// @brief 计算带行间距的行高
    double getHeightWithSpace() const;
    /// @brief 获得基线以下最大高度
    double getDescender() const noexcept { return m_dDescender; }

    /// @brief 更新行宽
    void updateWidth();
    /// @brief 获得行宽
    double getWidth() const noexcept { return m_dWidth; }

    /// @brief 获得左上角坐标
    GePoint3d getLeftTop() const { return m_leftTop; }
    /// @brief 设置左上角坐标
    void setLeftTop(const GePoint3d& leftTop) { m_leftTop = leftTop; }

    /// @brief 通过坐标定位字符
    void locateChar(const GePoint3d& pos, bool force, DmChar*& preChar, DmChar*& postChar, bool containNewLine = false);

    /// @brief 转移本行全部字符的所有权到 outChars（解绑 ownerLine）
    void takeAllChars(std::vector<std::unique_ptr<DmChar>>& outChars);

    /// @brief 获得最后一个字符
    /// @param includeLineFeed 是否可以是换行符
    DmChar* getLastChar(bool includeLineFeed) const;

    /// @brief 获得第一个字符
    /// @param includeLineFeed 是否可以是换行符
    DmChar* getFirstChar(bool includeLineFeed) const;

    /// @brief 此行结尾是否包含换行
    bool hasLineFeed() const;

    /// @brief 在指定索引处移入多个字符
    void insertChars(int index, std::vector<std::unique_ptr<DmChar>> chs);
    /// @brief 在指定索引处移入单个字符
    void insertChar(int index, std::unique_ptr<DmChar> c);
    /// @brief 添加字符到末尾（接管所有权）
    void addChar(std::unique_ptr<DmChar> c);
    /// @brief 移除并销毁指定字符
    bool removeChar(DmChar* c);
    /// @brief 移除指定字符并交出其所有权（解绑 ownerLine）
    std::unique_ptr<DmChar> takeChar(DmChar* c);
    /// @brief 从索引开始移除指定数量的字符并转移所有权至 originChars
    void removeChars(int index, int count, std::vector<std::unique_ptr<DmChar>>& originChars);

    /// @brief 获得指定范围的非拥有字符指针
    void getCharsByRange(int index, int count, std::vector<DmChar*>& chars) const;

    /// @brief 通过索引获得字符（非拥有）
    DmChar* charAt(int index) const;
    /// @brief 字符数量
    int size() const noexcept { return static_cast<int>(m_chars.size()); }
    /// @brief 查找字符索引（未找到返回 -1）
    int findChar(const DmChar* c) const;
    /// @brief 第一个字符
    DmChar* first() const;
    /// @brief 最后一个字符
    DmChar* last() const;
    /// @brief 是否为空
    bool isEmpty() const noexcept { return m_chars.empty(); }

    const_iterator begin() const noexcept { return const_iterator(m_chars.cbegin()); }
    const_iterator end() const noexcept { return const_iterator(m_chars.cend()); }
    iterator begin() noexcept { return iterator(m_chars.begin()); }
    iterator end() noexcept { return iterator(m_chars.end()); }

    /// @brief 分解为字符的副本图元
    void explode(std::vector<std::unique_ptr<DmEntity>>& out) const;
    /// @brief 重新计算行 3D 包围盒
    void calculateBorders();
    /// @brief 获取行 3D 轴对齐包围盒
    const GeBox3d& boundingBox() const noexcept { return m_bounds; }
    /// @brief 计算点到行内字符的最近距离
    double getDistanceToPoint(const GePoint3d& coord) const;
    /// @brief 按 4×4 仿射矩阵变换行内字符
    bool transformBy(const GeMatrix3d& xform);

private:
    double m_dHeight = 0.0;                     ///< 行高（最大的文字基线以上高度，最小取名义高度，不包括间隔）
    double m_dDescender = 0.0;                  ///< 最大的文字基线以下高度（大于等于 0）
    double m_dWidth = 0.0;                      ///< 行宽
    GePoint3d m_leftTop = GePoint3d::kOrigin;   ///< 左上角坐标
    GeBox3d m_bounds;                           ///< 行 3D 轴对齐包围盒
    std::vector<std::unique_ptr<DmChar>> m_chars; ///< 独占持有的字符列表
    DmMTextParagraph* m_ownerPara = nullptr;    ///< 所属段落（非拥有）
};

#endif //!DMMTEXTLINE_H
