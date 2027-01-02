/// @file PluginAbiConvert.h
/// @brief 插件 ABI v5 的值与宿主类型之间的转换与校验，HostApi、插件实体类（PluginEntityClass）与 GI 表（PluginGi）共用

#ifndef PLUGIN_ABI_CONVERT_H
#define PLUGIN_ABI_CONVERT_H

#include "YiCadPluginAbi.h"

#include "Datamodel.h"
#include "DmColor.h"
#include "DmVector.h"
#include "GeBox3d.h"
#include "GeInterop.h"
#include "GeMatrix3d.h"
#include "GePoint3d.h"
#include "GeVector3d.h"
#include "GiTransform.h"

#include <QByteArray>
#include <QString>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>

namespace plugin_abi
{

/// @brief 定长元素数组视图是否可读：数量不超过上限、指针对齐、不越过地址空间
template<typename Element, typename View>
bool validFixedArrayView(
    const View& view,
    uint32_t maximumCount = 1000000) noexcept
{
    if (view.count == 0)
    {
        return true;
    }
    if (view.data == nullptr || view.count > maximumCount)
    {
        return false;
    }
    const auto address = reinterpret_cast<std::uintptr_t>(view.data);
    if (address % alignof(Element) != 0 ||
        view.count > std::numeric_limits<std::size_t>::max() /
            sizeof(Element))
    {
        return false;
    }
    const auto byteCount = static_cast<std::size_t>(view.count) *
        sizeof(Element);
    return byteCount <= std::numeric_limits<std::uintptr_t>::max() - address;
}

/// @brief 复制 UTF-8 字符串视图；不是合法 UTF-8 或含 NUL 时返回 false
inline bool copyStringView(const YiCadStringView& source, QString& target) noexcept
{
    try
    {
        if ((source.data == nullptr && source.size != 0) ||
            source.size > static_cast<uint32_t>(std::numeric_limits<int>::max()))
        {
            return false;
        }
        if (source.size == 0)
        {
            target.clear();
            return true;
        }
        const auto address = reinterpret_cast<std::uintptr_t>(source.data);
        if (source.size >
            std::numeric_limits<std::uintptr_t>::max() - address)
        {
            return false;
        }
        if (std::memchr(source.data, '\0', source.size) != nullptr)
        {
            return false;
        }
        const QByteArray bytes(source.data, static_cast<int>(source.size));
        target = QString::fromUtf8(bytes.constData(), bytes.size());
        return target.toUtf8() == bytes;
    }
    catch (...)
    {
        target.clear();
        return false;
    }
}

/// @brief 线宽是否为 YiCAD 定义的标准线宽或 -3、-2、-1
inline bool validLineWidth(int32_t width) noexcept
{
    switch (width)
    {
    case -3: case -2: case -1: case 0: case 5: case 9: case 13:
    case 15: case 18: case 20: case 25: case 30: case 35: case 40:
    case 50: case 53: case 60: case 70: case 80: case 90: case 100:
    case 106: case 120: case 140: case 158: case 200: case 211:
        return true;
    default:
        return false;
    }
}

/// @brief 8 字节 ABI 颜色转宿主 8 字节 DmColor；ACI 换成 RGB
inline bool toDmColor(const YiCadColorData& source, DmColor& color) noexcept
{
    if (source.reserved[0] != 0 || source.reserved[1] != 0)
    {
        return false;
    }
    switch (source.method)
    {
    case YICAD_COLOR_BY_LAYER:
        color = DmColor::byLayer();
        return true;
    case YICAD_COLOR_BY_BLOCK:
        color = DmColor::byBlock();
        return true;
    case YICAD_COLOR_ACI:
        if (source.aci < 1 || source.aci > 255)
        {
            return false;
        }
        color = DM::indexColors[source.aci];
        return true;
    case YICAD_COLOR_RGB:
        color = DmColor(source.red, source.green, source.blue, source.alpha);
        return true;
    default:
        return false;
    }
}

/// @brief 宿主 8 字节 DmColor 转 8 字节 ABI 颜色（随层、随块、RGB+Alpha）
inline YiCadColorData readColor(const DmColor& value) noexcept
{
    if (value.isByLayer())
    {
        return {0, 0, 0, 255, YICAD_COLOR_BY_LAYER, 0, {0, 0}};
    }
    if (value.isByBlock())
    {
        return {0, 0, 0, 255, YICAD_COLOR_BY_BLOCK, 0, {0, 0}};
    }
    return {
        static_cast<uint8_t>(value.red()),
        static_cast<uint8_t>(value.green()),
        static_cast<uint8_t>(value.blue()),
        static_cast<uint8_t>(value.alpha()),
        YICAD_COLOR_RGB,
        0,
        {0, 0}};
}

inline bool finiteValue(double value) noexcept
{
    constexpr double limit = 1.0e150;
    return std::isfinite(value) && std::abs(value) <= limit;
}

inline bool finitePoint(const YiCadPoint3d& point) noexcept
{
    return finiteValue(point.x) && finiteValue(point.y) && finiteValue(point.z);
}

inline bool finitePoint(const YiCadPoint2d& point) noexcept
{
    return finiteValue(point.x) && finiteValue(point.y);
}

inline GePoint3d toGePoint3d(const YiCadPoint3d& point) noexcept
{
    return GePoint3d(point.x, point.y, point.z);
}

inline GeVector3d toGeVector3d(const YiCadVector3d& vector) noexcept
{
    return GeVector3d(vector.x, vector.y, vector.z);
}

inline DmVector toDmVector(const YiCadPoint3d& point) noexcept
{
    return DmVector(point.x, point.y, point.z);
}

inline DmVector toDmVector(const YiCadPoint2d& point) noexcept
{
    return DmVector(point.x, point.y);
}

inline YiCadPoint3d toAbiPoint3d(const GePoint3d& point) noexcept
{
    return {point.x, point.y, point.z};
}

inline YiCadPoint3d toAbiPoint3d(const DmVector& point) noexcept
{
    return {point.x, point.y, point.z};
}

inline YiCadVector3d toAbiVector3d(const GeVector3d& vector) noexcept
{
    return {vector.x, vector.y, vector.z};
}

inline YiCadPoint2d readPoint2d(const GePoint3d& value) noexcept
{
    return {value.x, value.y};
}

inline YiCadPoint2d readPoint2d(const GeVector3d& value) noexcept
{
    return {value.x, value.y};
}

inline YiCadPoint2d readPoint2d(const DmVector& value) noexcept
{
    return {value.x, value.y};
}

inline YiCadPoint3d readPoint(const GePoint3d& value) noexcept
{
    return {value.x, value.y, value.z};
}

inline YiCadPoint3d readPoint(const DmVector& value) noexcept
{
    return {value.x, value.y, value.z};
}

inline YiCadVector3d readVector(const GeVector3d& value) noexcept
{
    return {value.x, value.y, value.z};
}

inline bool validPointArray(const YiCadPoint2dArrayView& points) noexcept
{
    if (!validFixedArrayView<YiCadPoint2d>(points))
    {
        return false;
    }
    for (uint32_t index = 0; index < points.count; ++index)
    {
        if (!finitePoint(points.data[index]))
        {
            return false;
        }
    }
    return true;
}

inline bool validPoint3dArray(const YiCadPoint3dArrayView& points) noexcept
{
    if (!validFixedArrayView<YiCadPoint3d>(points))
    {
        return false;
    }
    for (uint32_t index = 0; index < points.count; ++index)
    {
        if (!finitePoint(points.data[index]))
        {
            return false;
        }
    }
    return true;
}

inline bool validDoubleArray(const YiCadDoubleArrayView& values) noexcept
{
    if (!validFixedArrayView<double>(values))
    {
        return false;
    }
    for (uint32_t index = 0; index < values.count; ++index)
    {
        if (!finiteValue(values.data[index]))
        {
            return false;
        }
    }
    return true;
}

/// @brief 4×4 矩阵的系数都有限
inline bool finiteMatrix(const YiCadMatrix3d& matrix) noexcept
{
    for (int i = 0; i < 16; ++i)
    {
        if (!finiteValue(matrix.m[i]))
        {
            return false;
        }
    }
    return true;
}

inline GeMatrix3d toGeMatrix3d(const YiCadMatrix3d& matrix) noexcept
{
    GeMatrix3d result;
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            result.entry[r][c] = matrix.m[r * 4 + c];
        }
    }
    return result;
}

inline YiCadMatrix3d toAbiMatrix3d(const GeMatrix3d& matrix) noexcept
{
    YiCadMatrix3d result{};
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            result.m[r * 4 + c] = matrix.entry[r][c];
        }
    }
    return result;
}

inline GiTransform toGiTransform(const YiCadMatrix3d& matrix) noexcept
{
    return GiTransform::fromGeMatrix3d(toGeMatrix3d(matrix));
}

inline YiCadMatrix3d toAbiMatrix3d(const GiTransform& transform) noexcept
{
    return toAbiMatrix3d(transform.toGeMatrix3d());
}

/// @brief 把 QString 转成 UTF-8 存进 scratch，交出指向它的视图
inline YiCadStringView readString(const QString& value, std::string& scratch)
{
    const auto bytes = value.toUtf8();
    scratch.assign(bytes.constData(), static_cast<std::size_t>(bytes.size()));
    return {scratch.empty() ? nullptr : scratch.data(),
        static_cast<uint32_t>(scratch.size())};
}

} // namespace plugin_abi

#endif // PLUGIN_ABI_CONVERT_H
