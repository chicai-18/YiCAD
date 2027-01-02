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

/// @file FilterOcdIO.h
/// @brief YCD2 原生二进制封包读写过滤器

#ifndef FILTER_OCD_IO_H
#define FILTER_OCD_IO_H

#include "FilterInterface.h"

class DmDocument;

/// @brief YCD2 原生格式读写过滤器（ZIP 容器内单条目 document.bin）
class FilterOcdIO : public FilterInterface
{
public:
    /// @brief 原生 YCD2 格式的导入文件过滤串
    static constexpr const char* kImportFilter = "Drawing Exchange YCD (*.ycd)";
    /// @brief 原生 YCD2 格式的默认导出格式名称
    static constexpr const char* kExportFormat = "Drawing Exchange YCD 2023 (*.ycd)";

    FilterOcdIO() = default;
    ~FilterOcdIO() override = default;

    /// @brief 判断文件后缀是否支持导入
    bool canImport(const QString& filename) const override;

    /// @brief 判断格式名称是否支持导出
    bool canExport(const QString& type) const override;

    /// @brief 从 YCD2 文件导入整份文档
    bool fileImport(DmDocument& g, const QString& file) override;

    /// @brief 将整份文档导出为 YCD2 文件
    bool fileExport(DmDocument& g, const QString& file, const QString& version) override;

    /// @brief 创建过滤器实例
    static FilterInterface* createFilter();
};

#endif // FILTER_OCD_IO_H
