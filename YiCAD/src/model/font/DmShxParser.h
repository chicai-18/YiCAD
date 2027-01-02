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

/// @file DmShxParser.h
/// @brief SHX 字体整块二进制解析器与完整字节码虚拟机

#ifndef DMSHXPARSER_H
#define DMSHXPARSER_H

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include <QByteArrayView>
#include <QString>

#include "DmFontTypes.h"
#include "DmGlyph.h"

/// @brief 解析 AutoCAD SHX 矢量字体（shapes ASCII / unifont / bigfont）并执行字节码生成 DmGlyph
class DmShxParser
{
public:
    DmShxParser() = default;

    /// @brief 仅根据文件头前若干字节快速探测 SHX 字体类型（零全文件读取）
    /// @param headerBytes 文件头部字节切片（建议 >= 64 字节）
    /// @return 识别出的 DmFontKind；形文件或未知格式返回 Invalid
    static DmFontKind probeShxHeader(QByteArrayView headerBytes) noexcept;

    /// @brief 只读取文件头 <= 64 字节快速探测 SHX 字体类型
    /// @param filePath SHX 文件路径
    /// @return 识别出的 DmFontKind；无法打开或无效返回 Invalid
    static DmFontKind probeShxFile(const QString& filePath);

    /// @brief 整块读取并解析磁盘上的 SHX 文件
    /// @param filePath SHX 文件绝对路径
    /// @return 解析成功且为有效字体返回 true
    bool parseFile(const QString& filePath);

    /// @brief 直接从内存字节流解析 SHX 字体（供单元测试与内存资源使用）
    /// @param bytes 完整 SHX 文件字节
    /// @param hintName 可选文件名提示（用于 BigFont 代码页推断）
    /// @return 解析成功且为有效字体返回 true
    bool parseBytes(QByteArrayView bytes, const QString& hintName = QString());

    /// @brief 是否已完成有效解析
    bool isValid() const noexcept { return m_kind != DmFontKind::Invalid; }

    /// @brief 字体类型
    DmFontKind kind() const noexcept { return m_kind; }

    /// @brief 归一化后的全局字体度量（capHeight = 1.0）
    const DmFontMetrics& metrics() const noexcept { return m_metrics; }

    /// @brief 字形表中的原始条目数
    std::size_t rawGlyphCount() const noexcept { return m_rawGlyphs.size(); }

    /// @brief 从原始 SHX 字节单位到归一化 em 空间的缩放因子
    double unitScale() const noexcept { return m_unitScale; }

    /// @brief 判断字体是否包含指定 Unicode 码点对应的字形
    bool hasGlyph(char32_t unicodeCode) const;

    /// @brief 执行 SHX 字节码虚拟机并构建归一化后的纯值 DmGlyph
    /// @param unicodeCode Unicode 码点
    /// @param vertical 是否按竖排模式执行 _14OnlyForVertical 后的指令
    /// @return 生成的字形；缺失时返回 nullptr
    std::unique_ptr<DmGlyph> buildGlyph(char32_t unicodeCode, bool vertical = false) const;

private:
    struct VmState;

    /// @brief 解析 ASCII shapes 表
    bool parseAsciiTable(const std::uint8_t* data, std::size_t size, std::size_t eofPos);
    /// @brief 解析 Unifont 表
    bool parseUnifontTable(const std::uint8_t* data, std::size_t size, std::size_t eofPos);
    /// @brief 解析 BigFont 表与前导字节区间表
    bool parseBigFontTable(const std::uint8_t* data, std::size_t size, std::size_t eofPos);
    /// @brief 提取 code 0 字体度量并计算 m_unitScale（含 gbcbig.shx 特例兼容）
    bool extractFontMetrics(const QString& hintName);
    /// @brief 将 Unicode 码点映射为 SHX 内部字形键
    bool mapUnicodeToKey(char32_t unicodeCode, std::uint16_t& outKey) const;
    /// @brief 执行单条字形字节码（支持子形递归）
    void executeBytecode(const std::vector<std::uint8_t>& bytecode,
                         bool skipHeader,
                         bool vertical,
                         int depth,
                         VmState& state) const;
    /// @brief 仅用虚拟机试算单个字形原始高度上限（用于 above == 0 回退度量）
    double measureRawMaxY(std::uint16_t key) const;
    /// @brief 判断双字节高字节是否落在 BigFont 前导字节区间内
    bool isLeadByteInRanges(std::uint8_t leadByte) const noexcept;

    DmFontKind m_kind = DmFontKind::Invalid;
    DmFontMetrics m_metrics;
    double m_unitScale = 1.0;
    int m_rawAbove = 0;
    int m_rawBelow = 0;
    int m_rawModes = 0;
    unsigned int m_primaryCodePage = 936; ///< BigFont 默认优先尝试的 Windows 代码页
    std::vector<std::pair<std::uint16_t, std::uint16_t>> m_leadByteRanges;
    std::unordered_map<std::uint16_t, std::vector<std::uint8_t>> m_rawGlyphs;
};

#endif // DMSHXPARSER_H
