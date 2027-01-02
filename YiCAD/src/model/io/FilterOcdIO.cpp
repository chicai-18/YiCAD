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

/// @file FilterOcdIO.cpp
/// @brief YCD2 原生二进制封包读写过滤器实现

#include "FilterOcdIO.h"

#include <filesystem>
#include <zlib.h>

#include <QFileInfo>

#include "backuppolicy.h"
#include "DmDocument.h"
#include "FileInfo.h"
#include "MinizipNgArchive.h"
#include "OcdBinaryFiler.h"
#include "Stream.h"
#include "Tools.h"
#include "Uuid.h"

namespace
{
constexpr const char* kImportSuffix = "ycd";
constexpr const char* kExportFormat = "Drawing Exchange YCD 2023 (*.ycd)";
constexpr const char* kDocumentEntryName = "document.bin";
} // namespace

bool FilterOcdIO::canImport(const QString& filename) const
{
    return QFileInfo(filename).suffix() == QLatin1String(kImportSuffix);
}

bool FilterOcdIO::canExport(const QString& type) const
{
    return type == QLatin1String(kExportFormat);
}

bool FilterOcdIO::fileImport(DmDocument& g, const QString& filename)
{
    const std::string strFileName = filename.toStdString();
    FileInfo fi(strFileName.c_str());
    Oifstream file(fi, std::ios::in | std::ios::binary);
    std::streambuf* buf = file.rdbuf();
    const std::streamoff size = buf->pubseekoff(0, std::ios::end, std::ios::in);
    buf->pubseekoff(0, std::ios::beg, std::ios::in);
    if (size < 22)
    {
        throw OneException("Invalid file");
    }

    MinizipNgArchiveReader archive(file);
    bool found = false;
    while (archive.nextEntry())
    {
        if (archive.entryName() == kDocumentEntryName)
        {
            found = true;
            break;
        }
    }
    if (!found)
    {
        throw OneException("Missing document.bin in YCD2 archive");
    }

    OcdBinaryFiler::readDocument(archive.stream(), g);
    return true;
}

bool FilterOcdIO::fileExport(DmDocument& g, const QString& strfile, const QString& /*type*/)
{
    const QString path = QFileInfo(strfile).absolutePath();
    if (!QFileInfo(path).isWritable())
    {
        return false;
    }

    const int compression = clamp<int>(3, Z_NO_COMPRESSION, Z_BEST_COMPRESSION);
    const std::string uuid = Uuid::createUuid();
    std::string tmpName = strfile.toStdString();
    tmpName += ".";
    tmpName += uuid;

    const auto parentPath = std::filesystem::absolute(std::filesystem::path(strfile.toStdString())).parent_path();
    std::filesystem::create_directories(parentPath);

    {
        FileInfo tmp(tmpName);
        Oofstream file(tmp, std::ios::out | std::ios::binary);
        if (!file.is_open())
        {
            throw OneException("Failed to save file");
        }

        MinizipNgArchiveWriter archive(file);
        archive.setComment("YiCAD Document");
        archive.setLevel(compression);
        archive.putNextEntry(kDocumentEntryName);
        OcdBinaryFiler::writeDocument(archive.stream(), g);
        archive.close();

        if (!file.good())
        {
            throw OneException("Failed to write all data to file");
        }
    }

    BackupPolicy policy;
    policy.setPolicy(BackupPolicy::Standard);
    policy.setNumberOfFiles(1);
    policy.apply(tmpName, strfile.toStdString());
    return true;
}

FilterInterface* FilterOcdIO::createFilter()
{
    return new FilterOcdIO();
}
