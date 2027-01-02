// SPDX-License-Identifier: LGPL-2.1-or-later

/***************************************************************************
 *   Copyright (c) 2011 Jürgen Riegel <juergen.riegel@web.de>              *
 *                                                                         *
 *   This file is part of the FreeCAD CAx development system.              *
 *                                                                         *
 *   This library is free software; you can redistribute it and/or         *
 *   modify it under the terms of the GNU Library General Public           *
 *   License as published by the Free Software Foundation; either          *
 *   version 2 of the License, or (at your option) any later version.      *
 *                                                                         *
 *   This library  is distributed in the hope that it will be useful,      *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU Library General Public License for more details.                  *
 *                                                                         *
 *   You should have received a copy of the GNU Library General Public     *
 *   License along with this library; see the file COPYING.LIB. If not,    *
 *   write to the Free Software Foundation, Inc., 59 Temple Place,         *
 *   Suite 330, Boston, MA  02111-1307, USA                                *
 *                                                                         *
 ***************************************************************************/

#ifndef BASE_WRITER_H
#define BASE_WRITER_H

#include "Archive.h"

#include <fstream>
#include <memory>
#include <set>
#include <string>
#include <sstream>
#include <vector>
#include <cassert>

/** The Writer class
 * This is an important helper class for the store and retrieval system
 * of persistent objects 
 */
class Writer
{

public:
    Writer();
    virtual ~Writer();

    /// switch the writer in XML only mode (no files allowed)
    void setForceXML(bool on);
    /// check on state
    bool isForceXML();
    void setFileVersion(int);
    int getFileVersion() const;

    /// insert a file as CDATA section in the XML file
    void insertAsciiFile(const char* FileName);
    /// insert a binary file BASE64 coded as CDATA section in the XML file
    void insertBinFile(const char* FileName);

    /// @name XML 缩进格式化
    //@{
    /// get the current indentation
    const char* ind() const {return indBuf;}
    /// increase indentation by one tab
    void incInd();
    /// decrease indentation by one tab
    void decInd();
    //@}

    void setMode(const std::string& mode);
    void setModes(const std::set<std::string>& modes);
    bool getMode(const std::string& mode) const;
    std::set<std::string> getModes() const;
    void clearMode(const std::string& mode);
    void clearModes();

    /** @name Error handling */
    //@{
    void addError(const std::string&);
    bool hasErrors() const;
    void clearErrors();
    std::vector<std::string> getErrors() const;
    //@}

    virtual std::ostream &Stream()=0;

    /// name for underlying file saves
    std::string ObjectName;

protected:
    std::vector<std::string> Errors;
    std::set<std::string> Modes;

    short indent;
    char indBuf[1024];

    bool forceXML;
    int fileVersion;

private:
    Writer(const Writer&);
    Writer& operator=(const Writer&);
};


/** The ZipWriter class, helper class implementation for the store and retrieval system
 * of persistent objects.
 *
 * Internally delegates to an ArchiveWriter implementation (currently minizip-ng).
 * Business code should not depend on the concrete archive backend.
 */
class ZipWriter : public Writer
{
public:
    ZipWriter(const char* FileName);
    ZipWriter(std::ostream&);
    virtual ~ZipWriter();

    virtual std::ostream &Stream();

    void setComment(const char* str);
    void setLevel(int level);
    void putNextEntry(const char* str);
    void close();

private:
    std::unique_ptr<ArchiveWriter> archive;
};

/*! The FileWriter class, who writes out the data into files
 * into a given directory name.
 */
class FileWriter : public Writer
{
public:
    FileWriter(const char* DirName);
    virtual ~FileWriter();

    void putNextEntry(const char* file);

    virtual std::ostream &Stream(){return FileStream;}
    void close() {FileStream.close();}

protected:
    std::string DirName;
    std::ofstream FileStream;
};

#endif // BASE_WRITER_H
