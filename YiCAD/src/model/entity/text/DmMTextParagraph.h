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


/// @file DmMTextParagraph.h
/// @brief 轻量多行文字段落排版节点类（已脱离 DmEntity/DmObject，无虚表）

#ifndef DMMTEXTPARAGRAPH_H
#define DMMTEXTPARAGRAPH_H

#include <memory>
#include <vector>

#include "DmTextLayoutIter.h"
#include "GeBox3d.h"
#include "GeMatrix3d.h"
#include "GePoint3d.h"
#include "GeVector3d.h"

class DmChar;
class DmDocument;
class DmEntity;
class DmMText;
class DmMTextLine;

/// @brief 多行文字段落排版节点类（无基类、无虚表，独占持有段内 DmMTextLine）
class DmMTextParagraph
{
public:
    using iterator = DmUniquePtrIter<DmMTextLine>;
    using const_iterator = DmUniquePtrConstIter<DmMTextLine>;

    /// @brief 段落对齐方式枚举
    enum class Alignment
    {
        Default,    ///< 默认
        Left,       ///< 左对齐
        Mid,        ///< 居中
        Right,      ///< 右对齐
        Justify,    ///< 对正
        Distribute, ///< 分散对齐
    };

    /// @brief 构造多行文字段落排版节点（默认创建一行）
    /// @param ownerMText 所属多行文字（非拥有，可为空）
    explicit DmMTextParagraph(DmMText* ownerMText = nullptr);

    DmMTextParagraph(const DmMTextParagraph&) = delete;
    DmMTextParagraph& operator=(const DmMTextParagraph&) = delete;

    /// @brief 析构函数
    ~DmMTextParagraph();

    /// @brief 获取所属多行文字（非拥有）
    DmMText* ownerMText() const noexcept { return m_ownerMText; }
    /// @brief 设置所属多行文字
    void setOwnerMText(DmMText* ownerMText) noexcept { m_ownerMText = ownerMText; }
    /// @brief 沿排版树向上解析所属文档
    DmDocument* ownerDocument() const noexcept;

    /// @brief 深拷贝段落及全部行与字符（解除 ownerMText 绑定，回绑行的 ownerParagraph）
    std::unique_ptr<DmMTextParagraph> clone() const;

    /// @brief 获得左上角坐标
    GePoint3d getLeftTop() const { return m_leftTop; }
    /// @brief 设置左上角坐标并同步更新各行左上角
    void setLeftTop(const GePoint3d& leftTop);

    /// @brief 段落高度（含行间隔）
    double getHeight() const;
    /// @brief 获得除去最后一行下延空白的段落高
    double getHeightWithoutLastDescenderSpace() const;
    /// @brief 获得段落宽度。如果仅有一行，获得实际宽度；如果有多行取文字定义宽度
    double getWidth() const;

    /// @brief 获得段落对齐方式
    Alignment getAlignment() const noexcept { return m_eAlign; }
    /// @brief 设置段落对齐方式
    void setAlignent(const Alignment& align) noexcept { m_eAlign = align; }

    /// @brief 根据当前对齐方式获得初始定位
    GePoint3d getStartPosition() const;

    /// @brief 通过坐标定位字符
    void locateChar(const GePoint3d& pos, bool force, DmChar*& preChar, DmChar*& postChar, bool containNewLine = false);
    /// @brief 通过前后字符定位索引
    void locateCharIndex(const DmChar* preChar, const DmChar* postChar, int& index);
    /// @brief 获得字符索引
    int indexOf(const DmChar* c) const;

    /// @brief 在指定索引处移入多个字符（不能包含换行）
    void insertChars(int index, std::vector<std::unique_ptr<DmChar>> charsToInsert);
    /// @brief 在前后字符之间移入多个字符
    void insertChars(const DmChar* preChar, const DmChar* postChar, std::vector<std::unique_ptr<DmChar>> charsToInsert);
    /// @brief 在前后字符之间移入单个字符
    void insertChar(const DmChar* preChar, const DmChar* postChar, std::unique_ptr<DmChar> charToInsert);
    /// @brief 从索引开始移除指定数量的字符并转移所有权至 originChars
    void removeChars(int index, int count, std::vector<std::unique_ptr<DmChar>>& originChars);

    /// @brief 重排段内文字位置
    void updateTextPosition(const double& defineWidth);
    /// @brief 移除指定范围的字符并转移所有权至 removedCollect
    void removeRange(DmChar* beginC, DmChar* endC, std::vector<std::unique_ptr<DmChar>>& removedCollect);

    /// @brief 通过索引获得字符（非拥有）
    DmChar* getChar(int index) const;
    /// @brief 获得指定范围的非拥有字符指针
    void getCharsByRange(int index, int count, std::vector<DmChar*>& chars) const;
    /// @brief 获得字符总数
    int getCharsCount(bool countLineFeed) const;

    /// @brief 获得前一行
    DmMTextLine* getPreLine(DmMTextLine* line);
    DmMTextLine* getPreLine(int lineIdx);
    /// @brief 获得后一行
    DmMTextLine* getPostLine(DmMTextLine* line);
    DmMTextLine* getPostLine(int lineIdx);

    /// @brief 转移本段全部字符的所有权至 outChars 并清空行
    void takeAllChars(std::vector<std::unique_ptr<DmChar>>& outChars);

    /// @brief 在结尾处移入换行符
    bool appendLineFeed(std::unique_ptr<DmChar> newLineChar);
    /// @brief 移除并交出段落结尾换行符的所有权
    std::unique_ptr<DmChar> takeLineFeed();
    /// @brief 是否存在换行符
    bool hasLineFeed() const;
    /// @brief 判断是否为空段落（没有任何字符，或者仅包含换行符）
    bool isEmptyParagraph() const;

    /// @brief 移入并添加行
    void addLine(std::unique_ptr<DmMTextLine> line);
    /// @brief 通过索引获得行（非拥有）
    DmMTextLine* lineAt(int index) const;
    /// @brief 行数量
    int size() const noexcept { return static_cast<int>(m_lines.size()); }
    /// @brief 移除并销毁行
    void removeLine(DmMTextLine* line);
    /// @brief 查找行索引
    int findLine(DmMTextLine* line) const;
    /// @brief 第一行
    DmMTextLine* first() const;
    /// @brief 最后一行
    DmMTextLine* last() const;

    const_iterator begin() const noexcept { return const_iterator(m_lines.cbegin()); }
    const_iterator end() const noexcept { return const_iterator(m_lines.cend()); }
    iterator begin() noexcept { return iterator(m_lines.begin()); }
    iterator end() noexcept { return iterator(m_lines.end()); }

    /// @brief 分解为各行字符的副本图元
    void explode(std::vector<std::unique_ptr<DmEntity>>& out) const;
    /// @brief 重新计算段落 3D 包围盒
    void calculateBorders();
    /// @brief 获取段落 3D 轴对齐包围盒
    const GeBox3d& boundingBox() const noexcept { return m_bounds; }
    /// @brief 计算点到段内字符的最近距离
    double getDistanceToPoint(const GePoint3d& coord) const;
    /// @brief 按 4×4 仿射矩阵变换段内各行
    bool transformBy(const GeMatrix3d& xform);
    /// @brief 平移段落
    void move(const GeVector3d& offset);
    /// @brief 绕指定中心按方向向量旋转段落
    void rotate(const GePoint3d& center, const GeVector3d& angleVector);

private:
    DmMTextLine* getPrePostLine(DmMTextLine* line, bool getPre);
    DmMTextLine* getPrePostLine(int lineIdx, bool getPre);

    /// @brief 通过段落的对齐方式设置行文字的位置
    void updateLineXPosition(std::vector<std::unique_ptr<DmMTextLine>>& targetLines, const double& defineWidth);
    /// @brief 居中对齐更新 x 位置
    void updateLineXPosition_Mid(std::vector<std::unique_ptr<DmMTextLine>>& targetLines, const double& defineWidth);
    /// @brief 右对齐更新 x 位置
    void updateLineXPosition_Right(std::vector<std::unique_ptr<DmMTextLine>>& targetLines, const double& defineWidth);
    /// @brief 分散对齐更新 x 位置
    void updateLineXPosition_Distribute(std::vector<std::unique_ptr<DmMTextLine>>& targetLines, const double& defineWidth);

    Alignment m_eAlign = Alignment::Default;            ///< 对齐方式
    GePoint3d m_leftTop = GePoint3d::kOrigin;           ///< 左上角坐标
    GeBox3d m_bounds;                                   ///< 段落 3D 轴对齐包围盒
    std::vector<std::unique_ptr<DmMTextLine>> m_lines;  ///< 独占持有的行列表
    DmMText* m_ownerMText = nullptr;                    ///< 所属多行文字（非拥有）
};

#endif //!DMMTEXTPARAGRAPH_H
