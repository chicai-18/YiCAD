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

/// @file DmShxParser.cpp
/// @brief SHX 字体整块二进制解析器与完整字节码虚拟机实现

#include "DmShxParser.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include <QByteArray>
#include <QFile>

#if defined(_WIN32)
# ifndef NOMINMAX
#  define NOMINMAX
# endif
# include <Windows.h>
#endif

namespace
{
constexpr double kPi = 3.1415926535897932384626433832795;
constexpr double kTwoPi = 2.0 * kPi;
constexpr double kQuarterPi = 0.25 * kPi;
constexpr int kMaxPosStack = 64;
constexpr int kMaxSubShapeDepth = 16;

constexpr std::uint8_t kShxEof = 0x1A;

/// @brief 16 方向普通向量表（与 AutoCAD SHX 规范一致）
constexpr std::array<double, 16> kDirX = {
    1.0,  1.0,  1.0,  0.5,  0.0, -0.5, -1.0, -1.0,
   -1.0, -1.0, -1.0, -0.5,  0.0,  0.5,  1.0,  1.0
};
constexpr std::array<double, 16> kDirY = {
    0.0,  0.5,  1.0,  1.0,  1.0,  1.0,  1.0,  0.5,
    0.0, -0.5, -1.0, -1.0, -1.0, -1.0, -1.0, -0.5
};

std::uint16_t readU16LE(const std::uint8_t* p) noexcept
{
    return static_cast<std::uint16_t>(p[0]) | (static_cast<std::uint16_t>(p[1]) << 8u);
}

std::uint32_t readU32LE(const std::uint8_t* p) noexcept
{
    return static_cast<std::uint32_t>(p[0])
         | (static_cast<std::uint32_t>(p[1]) << 8u)
         | (static_cast<std::uint32_t>(p[2]) << 16u)
         | (static_cast<std::uint32_t>(p[3]) << 24u);
}

/// @brief 在字节流中查找 0x1A 头终止符
std::size_t findHeaderEof(const std::uint8_t* data, std::size_t size) noexcept
{
    const std::size_t limit = std::min<std::size_t>(size, 64);
    for (std::size_t i = 0; i < limit; ++i)
    {
        if (data[i] == kShxEof)
        {
            return i;
        }
    }
    return size;
}

/// @brief 判断前导字节区间内是否包含特定 ASCII 标签（大小写不敏感）
bool headerContains(const std::uint8_t* data, std::size_t len, const char* tag) noexcept
{
    const std::size_t tagLen = std::strlen(tag);
    if (len < tagLen)
    {
        return false;
    }
    for (std::size_t i = 0; i + tagLen <= len; ++i)
    {
        bool match = true;
        for (std::size_t j = 0; j < tagLen; ++j)
        {
            char a = static_cast<char>(data[i + j]);
            if (a >= 'A' && a <= 'Z')
            {
                a = static_cast<char>(a - 'A' + 'a');
            }
            if (a != tag[j])
            {
                match = false;
                break;
            }
        }
        if (match)
        {
            return true;
        }
    }
    return false;
}

/// @brief 精确跳过一条变长 SHX 指令（供 _14OnlyForVertical 在横排模式下跳过使用）
void skipNextShxCommand(const std::vector<std::uint8_t>& bytes, std::size_t& idx, DmFontKind kind) noexcept
{
    if (idx >= bytes.size())
    {
        return;
    }
    const std::uint8_t op = bytes[idx++];
    switch (op)
    {
    case 0:
    case 1:
    case 2:
    case 5:
    case 6:
    case 14:
        break;
    case 3:
    case 4:
        if (idx < bytes.size())
        {
            ++idx;
        }
        break;
    case 7:
        if (kind == DmFontKind::ShxUnifont)
        {
            idx = std::min(idx + 2, bytes.size());
        }
        else if (kind == DmFontKind::ShxBigFont)
        {
            if (idx < bytes.size())
            {
                const std::uint8_t first = bytes[idx];
                if (first == 0)
                {
                    idx = std::min(idx + 7, bytes.size()); // 0 + prim(2) + baseX + baseY + w + h
                }
                else
                {
                    ++idx;
                }
            }
        }
        else
        {
            if (idx < bytes.size())
            {
                ++idx;
            }
        }
        break;
    case 8:
    case 10:
        idx = std::min(idx + 2, bytes.size());
        break;
    case 9:
        while (idx + 1 < bytes.size())
        {
            const std::uint8_t dx = bytes[idx];
            const std::uint8_t dy = bytes[idx + 1];
            idx += 2;
            if (dx == 0 && dy == 0)
            {
                break;
            }
        }
        break;
    case 11:
        idx = std::min(idx + 5, bytes.size());
        break;
    case 12:
        idx = std::min(idx + 3, bytes.size());
        break;
    case 13:
        while (idx + 1 < bytes.size())
        {
            const std::uint8_t dx = bytes[idx];
            const std::uint8_t dy = bytes[idx + 1];
            idx += 2;
            if (dx == 0 && dy == 0)
            {
                break;
            }
            if (idx < bytes.size())
            {
                ++idx;
            }
        }
        break;
    default:
        break; // 0x10..0xFF 单字节普通向量
    }
}

/// @brief 根据代码页将单个 Unicode 码点严格编码为双字节值（禁止 best-fit 替换）
bool encodeUnicodeDoubleByte(char32_t code, unsigned int codePage, std::uint16_t& outKey) noexcept
{
#if defined(_WIN32)
    wchar_t wide[2] = {};
    int wideLen = 0;
    if (code <= 0xFFFFu)
    {
        wide[0] = static_cast<wchar_t>(code);
        wideLen = 1;
    }
    else if (code <= 0x10FFFFu)
    {
        const std::uint32_t v = static_cast<std::uint32_t>(code - 0x10000u);
        wide[0] = static_cast<wchar_t>(0xD800u + (v >> 10u));
        wide[1] = static_cast<wchar_t>(0xDC00u + (v & 0x3FFu));
        wideLen = 2;
    }
    else
    {
        return false;
    }

    char outBytes[4] = {};
    BOOL usedDefault = FALSE;
    const int n = WideCharToMultiByte(
        codePage, WC_NO_BEST_FIT_CHARS, wide, wideLen, outBytes, static_cast<int>(sizeof(outBytes)),
        nullptr, &usedDefault);
    if (n == 2 && !usedDefault)
    {
        const auto hi = static_cast<std::uint8_t>(outBytes[0]);
        const auto lo = static_cast<std::uint8_t>(outBytes[1]);
        outKey = static_cast<std::uint16_t>((hi << 8u) | lo);
        return true;
    }
    return false;
#else
    (void)code;
    (void)codePage;
    (void)outKey;
    return false;
#endif
}

/// @brief 根据文件名或头描述推断 BigFont 首选代码页
unsigned int guessBigFontCodePage(const QString& hintName, const std::vector<std::uint8_t>& code0)
{
    const QString lowerName = hintName.toLower();
    if (lowerName.contains(QLatin1String("big5")) || lowerName.contains(QLatin1String("chineset"))
        || lowerName.contains(QLatin1String("cht")))
    {
        return 950;
    }
    if (lowerName.contains(QLatin1String("extfont")) || lowerName.contains(QLatin1String("jp"))
        || lowerName.contains(QLatin1String("kanji")))
    {
        return 932;
    }
    if (lowerName.contains(QLatin1String("whg")) || lowerName.contains(QLatin1String("whs"))
        || lowerName.contains(QLatin1String("korea")))
    {
        return 949;
    }
    if (!code0.empty())
    {
        const auto* raw = code0.data();
        const std::size_t len = code0.size();
        if (headerContains(raw, len, "big5") || headerContains(raw, len, "taiwan"))
        {
            return 950;
        }
        if (headerContains(raw, len, "jis") || headerContains(raw, len, "kanji"))
        {
            return 932;
        }
    }
    return 936;
}
} // namespace

struct DmShxParser::VmState
{
    double curX = 0.0;
    double curY = 0.0;
    double scale = 1.0;
    bool penDown = true;

    std::array<GePoint3d, kMaxPosStack> posStack{};
    int stackTop = 0;

    std::vector<GePoint3d> activePoly;
    DmGlyph* outGlyph = nullptr;
    double unitScale = 1.0;
    bool hasGeometry = false;
    double rawMaxY = 0.0;

    void trackRawY(double y) noexcept
    {
        if (!hasGeometry || y > rawMaxY)
        {
            rawMaxY = y;
        }
        hasGeometry = true;
    }

    void flushPolyline()
    {
        if (activePoly.size() >= 2 && outGlyph)
        {
            DmGlyphPolyline poly;
            poly.points = std::move(activePoly);
            poly.closed = false;
            outGlyph->polylinesMut().push_back(std::move(poly));
        }
        activePoly.clear();
    }

    void appendLineSegment(double x0, double y0, double x1, double y1)
    {
        trackRawY(y0);
        trackRawY(y1);
        if (!outGlyph)
        {
            return;
        }
        const GePoint3d p0(x0 * unitScale, y0 * unitScale, 0.0);
        const GePoint3d p1(x1 * unitScale, y1 * unitScale, 0.0);
        if (activePoly.empty())
        {
            activePoly.push_back(p0);
        }
        else if (activePoly.back().distance2dSqTo(p0) > 1.0e-18)
        {
            flushPolyline();
            activePoly.push_back(p0);
        }
        activePoly.push_back(p1);
    }

    void appendArcOrCircle(double cx, double cy, double r, double startAngle, double sweepAngle, bool isFull)
    {
        if (!(r > 0.0))
        {
            return;
        }
        trackRawY(cy + r);
        trackRawY(cy - r);
        if (!outGlyph)
        {
            return;
        }
        flushPolyline();
        if (isFull)
        {
            outGlyph->circlesMut().push_back(DmGlyphCircle{
                GePoint3d(cx * unitScale, cy * unitScale, 0.0),
                r * unitScale
            });
        }
        else
        {
            outGlyph->arcsMut().push_back(DmGlyphArc{
                GePoint3d(cx * unitScale, cy * unitScale, 0.0),
                r * unitScale,
                startAngle,
                sweepAngle
            });
        }
    }

    void appendBulgeSegment(double x0, double y0, double x1, double y1, std::int8_t rawBulge)
    {
        const double clamped = static_cast<double>(std::clamp<int>(rawBulge, -127, 127));
        const double bulge = clamped / 127.0;
        if (std::fabs(bulge) < 1.0e-12)
        {
            appendLineSegment(x0, y0, x1, y1);
            return;
        }
        const double dx = x1 - x0;
        const double dy = y1 - y0;
        const double d = std::hypot(dx, dy);
        if (d < 1.0e-12)
        {
            return;
        }
        const double s = std::fabs(bulge) * d * 0.5;
        const double r = (d * d * 0.25 + s * s) / (2.0 * s);
        const double lx = -dy / d;
        const double ly = dx / d;
        const double midX = 0.5 * (x0 + x1);
        const double midY = 0.5 * (y0 + y1);
        const double sign = bulge > 0.0 ? 1.0 : -1.0;
        const double cx = midX + sign * lx * (r - s);
        const double cy = midY + sign * ly * (r - s);
        const double startAngle = std::atan2(y0 - cy, x0 - cx);
        const double sweepAngle = sign * 4.0 * std::atan(std::fabs(bulge));
        appendArcOrCircle(cx, cy, r, startAngle, sweepAngle, false);
    }
};

DmFontKind DmShxParser::probeShxHeader(QByteArrayView headerBytes) noexcept
{
    if (headerBytes.size() < 16)
    {
        return DmFontKind::Invalid;
    }
    const auto* data = reinterpret_cast<const std::uint8_t*>(headerBytes.data());
    const std::size_t size = static_cast<std::size_t>(headerBytes.size());
    const std::size_t eofPos = findHeaderEof(data, size);
    if (eofPos >= size)
    {
        return DmFontKind::Invalid;
    }

    if (headerContains(data, eofPos, "bigfont"))
    {
        return DmFontKind::ShxBigFont;
    }
    if (headerContains(data, eofPos, "unifont"))
    {
        return DmFontKind::ShxUnifont;
    }
    if (headerContains(data, eofPos, "shapes"))
    {
        if (eofPos + 3 > size)
        {
            return DmFontKind::Invalid;
        }
        const std::uint16_t minCode = readU16LE(data + eofPos + 1);
        return minCode == 0 ? DmFontKind::ShxAscii : DmFontKind::Invalid;
    }
    return DmFontKind::Invalid;
}

DmFontKind DmShxParser::probeShxFile(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
    {
        return DmFontKind::Invalid;
    }
    const QByteArray head = file.read(64);
    return probeShxHeader(head);
}

bool DmShxParser::parseFile(const QString& filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
    {
        return false;
    }
    const QByteArray data = file.readAll();
    return parseBytes(data, filePath);
}

bool DmShxParser::parseBytes(QByteArrayView bytes, const QString& hintName)
{
    m_kind = DmFontKind::Invalid;
    m_metrics = DmFontMetrics{};
    m_unitScale = 1.0;
    m_rawAbove = 0;
    m_rawBelow = 0;
    m_rawModes = 0;
    m_leadByteRanges.clear();
    m_rawGlyphs.clear();

    if (bytes.size() < 16)
    {
        return false;
    }
    const auto* data = reinterpret_cast<const std::uint8_t*>(bytes.data());
    const std::size_t size = static_cast<std::size_t>(bytes.size());
    const DmFontKind detected = probeShxHeader(bytes.first(std::min<qsizetype>(bytes.size(), 64)));
    if (detected == DmFontKind::Invalid)
    {
        return false;
    }
    const std::size_t eofPos = findHeaderEof(data, size);

    bool ok = false;
    switch (detected)
    {
    case DmFontKind::ShxAscii:
        ok = parseAsciiTable(data, size, eofPos);
        break;
    case DmFontKind::ShxUnifont:
        ok = parseUnifontTable(data, size, eofPos);
        break;
    case DmFontKind::ShxBigFont:
        ok = parseBigFontTable(data, size, eofPos);
        break;
    default:
        break;
    }
    if (!ok)
    {
        m_rawGlyphs.clear();
        m_leadByteRanges.clear();
        return false;
    }

    m_kind = detected;
    if (!extractFontMetrics(hintName))
    {
        m_kind = DmFontKind::Invalid;
        m_rawGlyphs.clear();
        m_leadByteRanges.clear();
        return false;
    }
    return true;
}

bool DmShxParser::parseAsciiTable(const std::uint8_t* data, std::size_t size, std::size_t eofPos)
{
    if (eofPos + 7 > size)
    {
        return false;
    }
    const std::uint16_t minCode = readU16LE(data + eofPos + 1);
    if (minCode != 0)
    {
        return false;
    }
    const std::uint16_t count = readU16LE(data + eofPos + 5);
    const std::size_t tableStart = eofPos + 7;
    const std::size_t tableBytes = static_cast<std::size_t>(count) * 4u;
    if (tableStart + tableBytes > size)
    {
        return false;
    }

    std::size_t dataAddr = tableStart + tableBytes;
    for (std::uint16_t i = 0; i < count; ++i)
    {
        const std::uint16_t code = readU16LE(data + tableStart + i * 4u);
        const std::uint16_t len = readU16LE(data + tableStart + i * 4u + 2u);
        if (dataAddr + len > size)
        {
            return false;
        }
        if (len > 0)
        {
            m_rawGlyphs.emplace(code, std::vector<std::uint8_t>(data + dataAddr, data + dataAddr + len));
        }
        dataAddr += len;
    }
    return !m_rawGlyphs.empty();
}

bool DmShxParser::parseUnifontTable(const std::uint8_t* data, std::size_t size, std::size_t eofPos)
{
    if (eofPos + 3 > size)
    {
        return false;
    }
    const std::uint16_t count = readU16LE(data + eofPos + 1);
    std::size_t cur = eofPos + 3;
    for (std::uint16_t i = 0; i < count; ++i)
    {
        if (cur + 4 > size)
        {
            return false;
        }
        const std::uint16_t code = readU16LE(data + cur);
        const std::uint16_t len = readU16LE(data + cur + 2);
        cur += 4;
        if (cur + len > size)
        {
            return false;
        }
        if (len > 0)
        {
            m_rawGlyphs.emplace(code, std::vector<std::uint8_t>(data + cur, data + cur + len));
        }
        cur += len;
    }
    return !m_rawGlyphs.empty();
}

bool DmShxParser::parseBigFontTable(const std::uint8_t* data, std::size_t size, std::size_t eofPos)
{
    if (eofPos + 7 > size)
    {
        return false;
    }
    const std::uint16_t count = readU16LE(data + eofPos + 3);
    const std::uint16_t sectionCount = readU16LE(data + eofPos + 5);
    std::size_t pos = eofPos + 7;
    if (pos + static_cast<std::size_t>(sectionCount) * 4u > size)
    {
        return false;
    }

    m_leadByteRanges.reserve(sectionCount);
    for (std::uint16_t s = 0; s < sectionCount; ++s)
    {
        const std::uint16_t start = readU16LE(data + pos + s * 4u);
        const std::uint16_t end = readU16LE(data + pos + s * 4u + 2u);
        m_leadByteRanges.emplace_back(start, end);
    }
    pos += static_cast<std::size_t>(sectionCount) * 4u;

    if (pos + static_cast<std::size_t>(count) * 8u > size)
    {
        return false;
    }
    for (std::uint16_t i = 0; i < count; ++i)
    {
        const std::uint16_t code = readU16LE(data + pos + i * 8u);
        const std::uint16_t len = readU16LE(data + pos + i * 8u + 2u);
        const std::uint32_t addr = readU32LE(data + pos + i * 8u + 4u);
        // 关键防坑：BigFont 哈希表包含空槽（len == 0 或 addr == 0），必须跳过，防止覆盖有效记录（如 code 0）
        if (len == 0 || addr == 0)
        {
            continue;
        }
        if (static_cast<std::size_t>(addr) + len > size)
        {
            continue;
        }
        if (m_rawGlyphs.find(code) == m_rawGlyphs.end())
        {
            m_rawGlyphs.emplace(code, std::vector<std::uint8_t>(data + addr, data + addr + len));
        }
    }
    return !m_rawGlyphs.empty();
}

bool DmShxParser::extractFontMetrics(const QString& hintName)
{
    const auto it0 = m_rawGlyphs.find(0);
    if (it0 == m_rawGlyphs.end())
    {
        return false;
    }
    const auto& code0 = it0->second;
    auto nulIt = std::find(code0.begin(), code0.end(), std::uint8_t{0});
    if (nulIt == code0.end())
    {
        return false;
    }
    const std::size_t tailOffset = static_cast<std::size_t>(std::distance(code0.begin(), nulIt)) + 1u;
    if (code0.size() - tailOffset < 4u)
    {
        return false;
    }

    m_rawAbove = static_cast<int>(code0[tailOffset]);
    m_rawBelow = static_cast<int>(code0[tailOffset + 1]);
    m_rawModes = static_cast<int>(code0[tailOffset + 2]);
    m_metrics.verticalSupported = (m_rawModes == 2);

    if (m_kind == DmFontKind::ShxBigFont)
    {
        m_primaryCodePage = guessBigFontCodePage(hintName, code0);
    }

    double uCap = 0.0;
    if (m_rawAbove > 0)
    {
        uCap = static_cast<double>(m_rawAbove);
    }
    else
    {
        // gbcbig.shx 等大字体存在 above == 0 且子形内缩放（如 below=64 但字形实际高度约 7.5）的特例
        double rawMaxY = measureRawMaxY(0x48u); // 'H'
        if (!(rawMaxY > 0.0))
        {
            rawMaxY = measureRawMaxY(0x41u); // 'A'
        }
        if (!(rawMaxY > 0.0))
        {
            rawMaxY = measureRawMaxY(0xD6D0u); // '中' (GBK)
        }
        if (!(rawMaxY > 0.0))
        {
            for (const auto& [k, v] : m_rawGlyphs)
            {
                if (k == 0 || v.empty())
                {
                    continue;
                }
                rawMaxY = measureRawMaxY(k);
                if (rawMaxY > 0.0)
                {
                    break;
                }
            }
        }
        if (m_rawBelow > 0 && rawMaxY > 0.0 && rawMaxY < 0.5 * static_cast<double>(m_rawBelow))
        {
            uCap = (m_rawBelow == 64 && rawMaxY >= 6.0 && rawMaxY <= 9.0) ? 8.0 : rawMaxY;
        }
        else if (m_rawBelow > 0)
        {
            uCap = static_cast<double>(m_rawBelow);
        }
        else
        {
            uCap = rawMaxY > 0.0 ? rawMaxY : 1.0;
        }
    }

    m_unitScale = 1.0 / uCap;
    m_metrics.capHeight = 1.0;
    m_metrics.ascender = 1.0;
    if (m_kind == DmFontKind::ShxBigFont)
    {
        // BigFont 中尾字段 [1] 往往存储宽度/网格尺寸（如 HZFS.SHX 为 96），仅在小于 above 时视为降部
        m_metrics.descender = (m_rawAbove > 0 && m_rawBelow < m_rawAbove)
            ? static_cast<double>(m_rawBelow) * m_unitScale
            : 0.0;
    }
    else
    {
        m_metrics.descender = static_cast<double>(m_rawBelow) * m_unitScale;
    }
    m_metrics.lineHeight = 5.0 / 3.0;
    m_metrics.defaultSpaceWidth = 0.35;
    return true;
}

double DmShxParser::measureRawMaxY(std::uint16_t key) const
{
    const auto it = m_rawGlyphs.find(key);
    if (it == m_rawGlyphs.end())
    {
        return 0.0;
    }
    VmState state;
    state.outGlyph = nullptr;
    state.unitScale = 1.0;
    executeBytecode(it->second, true, false, 0, state);
    return state.hasGeometry ? state.rawMaxY : 0.0;
}

bool DmShxParser::isLeadByteInRanges(std::uint8_t leadByte) const noexcept
{
    if (m_leadByteRanges.empty())
    {
        return true;
    }
    for (const auto& [lo, hi] : m_leadByteRanges)
    {
        if (leadByte >= lo && leadByte <= hi)
        {
            return true;
        }
    }
    return false;
}

bool DmShxParser::mapUnicodeToKey(char32_t unicodeCode, std::uint16_t& outKey) const
{
    if (unicodeCode == 0)
    {
        return false;
    }

    if (m_kind == DmFontKind::ShxAscii || m_kind == DmFontKind::ShxUnifont)
    {
        if (unicodeCode > 0xFFFFu)
        {
            return false;
        }
        const auto key = static_cast<std::uint16_t>(unicodeCode);
        if (m_rawGlyphs.find(key) != m_rawGlyphs.end())
        {
            outKey = key;
            return true;
        }
        return false;
    }

    if (m_kind == DmFontKind::ShxBigFont)
    {
        if (unicodeCode < 0x100u)
        {
            const auto key = static_cast<std::uint16_t>(unicodeCode);
            if (m_rawGlyphs.find(key) != m_rawGlyphs.end())
            {
                outKey = key;
                return true;
            }
            return false;
        }

        const std::array<unsigned int, 4> codePages = {m_primaryCodePage, 936u, 932u, 950u};
        for (std::size_t i = 0; i < codePages.size(); ++i)
        {
            const unsigned int cp = codePages[i];
            if (i > 0 && cp == m_primaryCodePage)
            {
                continue;
            }
            std::uint16_t key = 0;
            if (encodeUnicodeDoubleByte(unicodeCode, cp, key))
            {
                const auto lead = static_cast<std::uint8_t>((key >> 8u) & 0xFFu);
                if (isLeadByteInRanges(lead) && m_rawGlyphs.find(key) != m_rawGlyphs.end())
                {
                    outKey = key;
                    return true;
                }
            }
        }
    }
    return false;
}

bool DmShxParser::hasGlyph(char32_t unicodeCode) const
{
    std::uint16_t key = 0;
    return mapUnicodeToKey(unicodeCode, key);
}

void DmShxParser::executeBytecode(const std::vector<std::uint8_t>& bytecode,
                                  bool skipHeader,
                                  bool vertical,
                                  int depth,
                                  VmState& state) const
{
    if (depth > kMaxSubShapeDepth || bytecode.empty())
    {
        return;
    }

    std::size_t idx = 0;
    if (skipHeader)
    {
        while (idx < bytecode.size() && bytecode[idx] != 0)
        {
            ++idx;
        }
        if (idx >= bytecode.size())
        {
            return;
        }
        ++idx; // 跳过描述字符串结尾的 '\0'
    }

    while (idx < bytecode.size())
    {
        const std::uint8_t op = bytecode[idx++];
        switch (op)
        {
        case 0: // 结束
            state.flushPolyline();
            return;

        case 1: // 落笔
            state.penDown = true;
            break;

        case 2: // 抬笔
            state.flushPolyline();
            state.penDown = false;
            break;

        case 3: // 长度除以下一字节
            if (idx < bytecode.size())
            {
                const std::uint8_t factor = bytecode[idx++];
                if (factor != 0)
                {
                    state.scale /= static_cast<double>(factor);
                }
            }
            break;

        case 4: // 长度乘以下一字节
            if (idx < bytecode.size())
            {
                const std::uint8_t factor = bytecode[idx++];
                if (factor != 0)
                {
                    state.scale *= static_cast<double>(factor);
                }
            }
            break;

        case 5: // 位置入栈
            if (state.stackTop < kMaxPosStack)
            {
                state.posStack[static_cast<std::size_t>(state.stackTop++)] =
                    GePoint3d(state.curX, state.curY, 0.0);
            }
            break;

        case 6: // 位置出栈（先冲刷当前折线防止跨位置连线）
            state.flushPolyline();
            if (state.stackTop > 0)
            {
                const GePoint3d saved = state.posStack[static_cast<std::size_t>(--state.stackTop)];
                state.curX = saved.x;
                state.curY = saved.y;
            }
            break;

        case 7: // 插入子形
        {
            std::uint16_t subId = 0;
            bool extendedSub = false;
            double savedX = state.curX;
            double savedY = state.curY;
            double savedScale = state.scale;
            bool savedPen = state.penDown;
            double extW = 0.0;
            double extH = 0.0;

            if (m_kind == DmFontKind::ShxUnifont)
            {
                if (idx + 2 > bytecode.size())
                {
                    return;
                }
                subId = static_cast<std::uint16_t>((static_cast<std::uint16_t>(bytecode[idx]) << 8u)
                                                   | static_cast<std::uint16_t>(bytecode[idx + 1]));
                idx += 2;
            }
            else if (m_kind == DmFontKind::ShxBigFont)
            {
                if (idx >= bytecode.size())
                {
                    return;
                }
                const std::uint8_t first = bytecode[idx++];
                if (first != 0)
                {
                    subId = first;
                }
                else
                {
                    // 扩展大字体原语调用：0, primHi, primLo, baseX, baseY, width, height
                    if (idx + 6 > bytecode.size())
                    {
                        return;
                    }
                    subId = static_cast<std::uint16_t>((static_cast<std::uint16_t>(bytecode[idx]) << 8u)
                                                       | static_cast<std::uint16_t>(bytecode[idx + 1]));
                    const double baseX = static_cast<double>(bytecode[idx + 2]);
                    const double baseY = static_cast<double>(bytecode[idx + 3]);
                    extW = static_cast<double>(bytecode[idx + 4]);
                    extH = static_cast<double>(bytecode[idx + 5]);
                    idx += 6;
                    extendedSub = true;
                    state.flushPolyline();
                    state.curX += baseX * state.scale;
                    state.curY += baseY * state.scale;
                    if (extW > 0.0 && m_rawAbove > 0)
                    {
                        state.scale *= (extW / static_cast<double>(m_rawAbove));
                    }
                    else if (extH > 0.0 && m_rawBelow > 0)
                    {
                        state.scale *= (extH / static_cast<double>(m_rawBelow));
                    }
                }
            }
            else
            {
                if (idx >= bytecode.size())
                {
                    return;
                }
                subId = bytecode[idx++];
            }

            if (const auto subIt = m_rawGlyphs.find(subId); subIt != m_rawGlyphs.end())
            {
                state.flushPolyline();
                executeBytecode(subIt->second, true, vertical, depth + 1, state);
                state.flushPolyline();
            }
            if (extendedSub)
            {
                state.curX = savedX;
                state.curY = savedY;
                state.scale = savedScale;
                state.penDown = savedPen;
            }
            break;
        }

        case 8: // 单步 (dx, dy) 位移
            if (idx + 2 <= bytecode.size())
            {
                const double dx = static_cast<double>(static_cast<std::int8_t>(bytecode[idx])) * state.scale;
                const double dy = static_cast<double>(static_cast<std::int8_t>(bytecode[idx + 1])) * state.scale;
                idx += 2;
                const double nextX = state.curX + dx;
                const double nextY = state.curY + dy;
                if (state.penDown)
                {
                    state.appendLineSegment(state.curX, state.curY, nextX, nextY);
                }
                state.curX = nextX;
                state.curY = nextY;
            }
            break;

        case 9: // 连续 (dx, dy) 位移，以 (0, 0) 结尾
            while (idx + 1 < bytecode.size())
            {
                const auto rx = static_cast<std::int8_t>(bytecode[idx]);
                const auto ry = static_cast<std::int8_t>(bytecode[idx + 1]);
                idx += 2;
                if (rx == 0 && ry == 0)
                {
                    break;
                }
                const double nextX = state.curX + static_cast<double>(rx) * state.scale;
                const double nextY = state.curY + static_cast<double>(ry) * state.scale;
                if (state.penDown)
                {
                    state.appendLineSegment(state.curX, state.curY, nextX, nextY);
                }
                state.curX = nextX;
                state.curY = nextY;
            }
            break;

        case 10: // 八分圆弧 (radius, ±0SC)
            if (idx + 2 <= bytecode.size())
            {
                const double radius = static_cast<double>(bytecode[idx]) * state.scale;
                const std::uint8_t sc = bytecode[idx + 1];
                idx += 2;
                const bool clockwise = (sc & 0x80u) != 0u;
                const int startOct = (sc >> 4u) & 0x07;
                const int spanOct = sc & 0x07;
                const double startAngle = static_cast<double>(startOct) * kQuarterPi;
                const double cx = state.curX - std::cos(startAngle) * radius;
                const double cy = state.curY - std::sin(startAngle) * radius;
                if (spanOct == 0)
                {
                    if (state.penDown)
                    {
                        state.appendArcOrCircle(cx, cy, radius, 0.0, kTwoPi, true);
                    }
                }
                else
                {
                    const double sweepAngle = (clockwise ? -1.0 : 1.0) * static_cast<double>(spanOct) * kQuarterPi;
                    const double endAngle = startAngle + sweepAngle;
                    if (state.penDown)
                    {
                        state.appendArcOrCircle(cx, cy, radius, startAngle, sweepAngle, false);
                    }
                    state.curX = cx + std::cos(endAngle) * radius;
                    state.curY = cy + std::sin(endAngle) * radius;
                }
            }
            break;

        case 11: // 复杂分数圆弧 (startOff, endOff, hiR, loR, ±0SC)
            if (idx + 5 <= bytecode.size())
            {
                const double startOff = static_cast<double>(bytecode[idx]);
                const double endOff = static_cast<double>(bytecode[idx + 1]);
                const double hiR = static_cast<double>(bytecode[idx + 2]);
                const double loR = static_cast<double>(bytecode[idx + 3]);
                const std::uint8_t sc = bytecode[idx + 4];
                idx += 5;

                const double radius = (hiR * 256.0 + loR) * state.scale;
                const bool clockwise = (sc & 0x80u) != 0u;
                const int startOct = (sc >> 4u) & 0x07;
                const int spanOct = sc & 0x07;
                const double dir = clockwise ? -1.0 : 1.0;

                const double startAngle = (static_cast<double>(startOct) + dir * (startOff / 256.0)) * kQuarterPi;
                const double cx = state.curX - std::cos(startAngle) * radius;
                const double cy = state.curY - std::sin(startAngle) * radius;

                if (spanOct == 0 && endOff == 0.0)
                {
                    if (state.penDown)
                    {
                        state.appendArcOrCircle(cx, cy, radius, 0.0, kTwoPi, true);
                    }
                }
                else
                {
                    double spanOctF = 0.0;
                    if (endOff == 0.0)
                    {
                        spanOctF = static_cast<double>(spanOct) - (startOff / 256.0);
                    }
                    else
                    {
                        const int fullOcts = (spanOct > 0) ? (spanOct - 1) : 7;
                        spanOctF = static_cast<double>(fullOcts) + (endOff - startOff) / 256.0;
                    }
                    if (spanOctF <= 0.0)
                    {
                        spanOctF += 8.0;
                    }
                    const double sweepAngle = dir * spanOctF * kQuarterPi;
                    const double endAngle = startAngle + sweepAngle;
                    if (state.penDown)
                    {
                        state.appendArcOrCircle(cx, cy, radius, startAngle, sweepAngle, false);
                    }
                    state.curX = cx + std::cos(endAngle) * radius;
                    state.curY = cy + std::sin(endAngle) * radius;
                }
            }
            break;

        case 12: // 单段凸度圆弧 (dx, dy, bulge)
            if (idx + 3 <= bytecode.size())
            {
                const double dx = static_cast<double>(static_cast<std::int8_t>(bytecode[idx])) * state.scale;
                const double dy = static_cast<double>(static_cast<std::int8_t>(bytecode[idx + 1])) * state.scale;
                const auto bulge = static_cast<std::int8_t>(bytecode[idx + 2]);
                idx += 3;
                const double nextX = state.curX + dx;
                const double nextY = state.curY + dy;
                if (state.penDown)
                {
                    state.appendBulgeSegment(state.curX, state.curY, nextX, nextY, bulge);
                }
                state.curX = nextX;
                state.curY = nextY;
            }
            break;

        case 13: // 连续凸度圆弧，以 (0, 0) 结尾
            while (idx + 1 < bytecode.size())
            {
                const auto rx = static_cast<std::int8_t>(bytecode[idx]);
                const auto ry = static_cast<std::int8_t>(bytecode[idx + 1]);
                idx += 2;
                if (rx == 0 && ry == 0)
                {
                    break;
                }
                if (idx >= bytecode.size())
                {
                    break;
                }
                const auto bulge = static_cast<std::int8_t>(bytecode[idx++]);
                const double nextX = state.curX + static_cast<double>(rx) * state.scale;
                const double nextY = state.curY + static_cast<double>(ry) * state.scale;
                if (state.penDown)
                {
                    state.appendBulgeSegment(state.curX, state.curY, nextX, nextY, bulge);
                }
                state.curX = nextX;
                state.curY = nextY;
            }
            break;

        case 14: // 仅竖排模式执行下一条命令
            if (!vertical)
            {
                skipNextShxCommand(bytecode, idx, m_kind);
            }
            break;

        default: // 0x10..0xFF 普通 16 方向向量
        {
            const int len = static_cast<int>(op >> 4u);
            const int dir = static_cast<int>(op & 0x0Fu);
            const double nextX = state.curX + kDirX[static_cast<std::size_t>(dir)] * static_cast<double>(len) * state.scale;
            const double nextY = state.curY + kDirY[static_cast<std::size_t>(dir)] * static_cast<double>(len) * state.scale;
            if (state.penDown)
            {
                state.appendLineSegment(state.curX, state.curY, nextX, nextY);
            }
            state.curX = nextX;
            state.curY = nextY;
            break;
        }
        }
    }
    state.flushPolyline();
}

std::unique_ptr<DmGlyph> DmShxParser::buildGlyph(char32_t unicodeCode, bool vertical) const
{
    std::uint16_t key = 0;
    if (!mapUnicodeToKey(unicodeCode, key))
    {
        return nullptr;
    }
    const auto it = m_rawGlyphs.find(key);
    if (it == m_rawGlyphs.end())
    {
        return nullptr;
    }

    auto glyph = std::make_unique<DmGlyph>();
    VmState state;
    state.outGlyph = glyph.get();
    state.unitScale = m_unitScale;
    executeBytecode(it->second, true, vertical, 0, state);
    state.flushPolyline();
    glyph->finalize();

    // 真实 advanceX 取笔尖最终 X（未推进时回退至字形紧致 maxX）
    const double penAdvanceX = state.curX * m_unitScale;
    if (penAdvanceX > 0.0)
    {
        glyph->metricsMut().advanceX = penAdvanceX;
    }
    else if (!glyph->isEmpty())
    {
        glyph->metricsMut().advanceX = std::max(0.0, glyph->metrics().maxX);
    }
    else if (unicodeCode == U' ')
    {
        glyph->metricsMut().advanceX = m_metrics.defaultSpaceWidth;
        glyph->metricsMut().isWhitespace = true;
    }
    return glyph;
}
