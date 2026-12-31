/******************************************************************************
**  libDXFrw - Library to read/write DXF files (ascii & binary)              **
**                                                                           **
**  Copyright (C) 2011-2015 José F. Soriano, rallazz@gmail.com               **
**                                                                           **
**  This library is free software, licensed under the terms of the GNU       **
**  General Public License as published by the Free Software Foundation,     **
**  either version 2 of the License, or (at your option) any later version.  **
**  You should have received a copy of the GNU General Public License        **
**  along with this program.  If not, see <http://www.gnu.org/licenses/>.    **
******************************************************************************/

#include <charconv>
#include <cstdlib>
#include <fstream>
#include <string>
#include <sstream>
#include "dxfreader.h"
#include "drw_textcodec.h"
#include "drw_dbg.h"

namespace
{
/// @brief YiCAD 本地修改（2026-12-31）：跳过前导 ASCII 空白，供 std::from_chars 使用。
const char* skipAsciiSpaces(const char* first, const char* last) noexcept
{
    while (first < last && (*first == ' ' || *first == '\t' || *first == '\r' || *first == '\n' || *first == '\v' || *first == '\f'))
    {
        ++first;
    }
    return first;
}
} // namespace

bool dxfReader::readRec(int *codeData) {
//    std::string text;
    int code;

    if (!readCode(&code))
        return false;
    *codeData = code;

    if (code < 10)
        readString();
    else if (code < 60)
        readDouble();
    else if (code < 80)
        readInt16();
    else if (code > 89 && code < 100) //TODO this is an int 32b
        readInt32();
    else if (code == 100 || code == 102 || code == 105)
        readString();
    else if (code > 109 && code < 150) //skip not used at the v2012
        readDouble();
    else if (code > 159 && code < 170) //skip not used at the v2012
        readInt64();
    else if (code < 180)
        readInt16();
    else if (code > 209 && code < 240) //skip not used at the v2012
        readDouble();
    else if (code > 269 && code < 290) //skip not used at the v2012
        readInt16();
    else if (code < 300) //TODO this is a boolean indicator, int in Binary?
        readBool();
    else if (code < 310)
        readString();
    else if (code < 320)
        readBinary();
    else if (code < 370)
        readString();
    else if (code < 390)
        readInt16();
    else if (code < 400)
        readString();
    else if (code < 410)
        readInt16();
    else if (code < 420)
        readString();
    else if (code < 430) //TODO this is an int 32b
        readInt32();
    else if (code < 440)
        readString();
    else if (code < 450) //TODO this is an int 32b
        readInt32();
    else if (code < 460) //TODO this is long??
        readInt32();
    else if (code < 470) //TODO this is a floating point double precision??
        readDouble();
    else if (code < 481)
        readString();
    else if( 999 == code && m_bIgnoreComments) {
        readString();
        return readRec( codeData);
    }
    else if (code == 1004)
        readBinary();
    else if (code > 998 && code < 1009) //skip not used at the v2012
        readString();
    else if (code < 1060) //TODO this is a floating point double precision??
        readDouble();
    else if (code < 1071)
        readInt16();
    else if (code == 1071) //TODO this is an int 32b
        readInt32();
    else if (skip)
        //skip safely this dxf entry ( ok for ascii dxf)
        readString();
    else
        //break in binary files because the conduct is unpredictable
        return false;

    return (filestr->good());
}
/// @brief YiCAD 本地修改（2026-10-05）：当前记录的原文，见头文件。
std::string dxfReader::getRawString() {
    if (skip) {
        // ASCII：文件里的原行，按文件的代码页转成 UTF-8（数字不受影响）
        /// @brief YiCAD 本地修改（2026-12-31）：字符串记录直接读取 strData，避免每行复制到 rawData。
        return decoder.toUtf8(m_rawInStrData ? strData : rawData);
    }
    std::ostringstream text;
    switch (type) {
    case STRING:
        return decoder.toUtf8(strData);
    case INT64:
        text << int64;
        break;
    case DOUBLE:
        text.precision(17);
        text << doubleData;
        break;
    default:
        text << intData;
        break;
    }
    return text.str();
}

int dxfReader::getHandleString(){
    /// @brief YiCAD 本地修改（2026-12-31）：改用 std::from_chars 解析十六进制句柄，避免逐实体构造 istringstream。
    const char* first = skipAsciiSpaces(strData.data(), strData.data() + strData.size());
    const char* last = strData.data() + strData.size();
    unsigned int value = 0;
    const auto [ptr, ec] = std::from_chars(first, last, value, 16);
    if (ec != std::errc{} || ptr == first)
    {
        return 0;
    }
    return static_cast<int>(value);
}

bool dxfReaderBinary::readCode(int *code) {
    unsigned short *int16p;
    char buffer[2];
    filestr->read(buffer,2);
    int16p = (unsigned short *) buffer;
//exist a 32bits int (code 90) with 2 bytes???
    if ((*code == 90) && (*int16p>2000)){
        DRW_DBG(*code); DRW_DBG(" de 16bits\n");
        filestr->seekg(-4, std::ios_base::cur);
        filestr->read(buffer,2);
        int16p = (unsigned short *) buffer;
    }
    *code = *int16p;
    DRW_DBG(*code); DRW_DBG("\n");

    return (filestr->good());
}

bool dxfReaderBinary::readString() {
    type = STRING;
    std::getline(*filestr, strData, '\0');
    DRW_DBG(strData); DRW_DBG("\n");
    return (filestr->good());
}

bool dxfReaderBinary::readString(std::string *text) {
    type = STRING;
    std::getline(*filestr, *text, '\0');
    DRW_DBG(*text); DRW_DBG("\n");
    return (filestr->good());
}

/// @brief YiCAD 本地修改（2026-10-05）：二进制块读成十六进制文字（与 ASCII DXF 相同），上游跳过。
bool dxfReaderBinary::readBinary() {
    unsigned char chunklen {0};

    filestr->read( reinterpret_cast<char *>(&chunklen), 1);
    std::string bytes(chunklen, '\0');
    filestr->read(&bytes[0], chunklen);
    static const char digits[] = "0123456789ABCDEF";
    strData.clear();
    for (unsigned char byte : bytes) {
        strData.push_back(digits[byte >> 4]);
        strData.push_back(digits[byte & 0x0F]);
    }
    type = STRING;
    DRW_DBG( chunklen); DRW_DBG( " byte(s) binary data\n");

    return (filestr->good());
}

bool dxfReaderBinary::readInt16() {
    type = INT32;
    char buffer[2];
    filestr->read(buffer,2);
    intData = (int)((buffer[1] << 8) | buffer[0]);
    DRW_DBG(intData); DRW_DBG("\n");
    return (filestr->good());
}

bool dxfReaderBinary::readInt32() {
    type = INT32;
    unsigned int *int32p;
    char buffer[4];
    filestr->read(buffer,4);
    int32p = (unsigned int *) buffer;
    intData = *int32p;
    DRW_DBG(intData); DRW_DBG("\n");
    return (filestr->good());
}

bool dxfReaderBinary::readInt64() {
    type = INT64;
    unsigned long long int *int64p; //64 bits integer pointer
    char buffer[8];
    filestr->read(buffer,8);
    int64p = (unsigned long long int *) buffer;
    int64 = *int64p;
    DRW_DBG(int64); DRW_DBG(" int64\n");
    return (filestr->good());
}

bool dxfReaderBinary::readDouble() {
    type = DOUBLE;
    double *result;
    char buffer[8];
    filestr->read(buffer,8);
    result = (double *) buffer;
    doubleData = *result;
    DRW_DBG(doubleData); DRW_DBG("\n");
    return (filestr->good());
}

//saved as int or add a bool member??
bool dxfReaderBinary::readBool() {
    char buffer[1];
    filestr->read(buffer,1);
    intData = (int)(buffer[0]);
    DRW_DBG(intData); DRW_DBG("\n");
    return (filestr->good());
}

bool dxfReaderAscii::readRawLine() {
    /// @brief YiCAD 本地修改（2026-12-31）：读入 rawData 并剥离末尾 CR，避免构造临时 std::string。
    std::getline(*filestr, rawData);
    if (!rawData.empty() && rawData.back() == '\r')
        rawData.pop_back();
    m_rawInStrData = false;
    return (filestr->good());
}

bool dxfReaderAscii::readCode(int *code) {
    /// @brief YiCAD 本地修改（2026-12-31）：复用 m_codeBuf 并使用 std::from_chars 解析组码。
    std::getline(*filestr, m_codeBuf);
    const char* first = skipAsciiSpaces(m_codeBuf.data(), m_codeBuf.data() + m_codeBuf.size());
    const char* last = m_codeBuf.data() + m_codeBuf.size();
    if (first < last && *first == '+')
        ++first;
    int value = 0;
    const auto [ptr, ec] = std::from_chars(first, last, value);
    *code = (ec == std::errc{} && ptr != first) ? value : 0;
    DRW_DBG(*code); DRW_DBG("\n");
    return (filestr->good());
}
bool dxfReaderAscii::readString(std::string *text) {
    type = STRING;
    std::getline(*filestr, *text);
    if (!text->empty() && text->back() == '\r')
        text->pop_back();
    /// @brief YiCAD 本地修改（2026-10-05）：记下原文，见 getRawString()。
    rawData = *text;
    m_rawInStrData = false;
    return (filestr->good());
}

bool dxfReaderAscii::readString() {
    type = STRING;
    std::getline(*filestr, strData);
    if (!strData.empty() && strData.back() == '\r')
        strData.pop_back();
    /// @brief YiCAD 本地修改（2026-12-31）：标记原文在 strData，省去每行拷贝到 rawData。
    m_rawInStrData = true;
    DRW_DBG(strData); DRW_DBG("\n");
    return (filestr->good());
}

bool dxfReaderAscii::readBinary() {
    return readString();
}

bool dxfReaderAscii::readInt16() {
    type = INT32;
    if (readRawLine()){
        const char* first = skipAsciiSpaces(rawData.data(), rawData.data() + rawData.size());
        const char* last = rawData.data() + rawData.size();
        if (first < last && *first == '+')
            ++first;
        int value = 0;
        const auto [ptr, ec] = std::from_chars(first, last, value);
        intData = (ec == std::errc{} && ptr != first) ? value : std::atoi(rawData.c_str());
        DRW_DBG(intData); DRW_DBG("\n");
        return true;
    } else
        return false;
}

bool dxfReaderAscii::readInt32() {
    type = INT32;
    return readInt16();
}

bool dxfReaderAscii::readInt64() {
    type = INT64;
    if (readRawLine()){
        const char* first = skipAsciiSpaces(rawData.data(), rawData.data() + rawData.size());
        const char* last = rawData.data() + rawData.size();
        if (first < last && *first == '+')
            ++first;
        unsigned long long int value = 0;
        const auto [ptr, ec] = std::from_chars(first, last, value);
        if (ec == std::errc{} && ptr != first) {
            int64 = value;
            intData = static_cast<int>(value);
        } else {
            intData = std::atoi(rawData.c_str());
            int64 = static_cast<unsigned long long int>(intData);
        }
        DRW_DBG(int64); DRW_DBG("\n");
        return true;
    } else
        return false;
}

bool dxfReaderAscii::readDouble() {
    type = DOUBLE;
    if (readRawLine()){
        /// @brief YiCAD 本地修改（2026-12-31）：改用 std::from_chars 解析浮点数（失败回退 strtod），消除数百万次 istringstream 构造。
        const char* first = skipAsciiSpaces(rawData.data(), rawData.data() + rawData.size());
        const char* last = rawData.data() + rawData.size();
        if (first < last && *first == '+')
            ++first;
        double value = 0.0;
        const auto [ptr, ec] = std::from_chars(first, last, value);
        if (ec == std::errc{} && ptr != first) {
            doubleData = value;
        } else {
            char* endPtr = nullptr;
            const double fallback = std::strtod(rawData.c_str(), &endPtr);
            if (endPtr != rawData.c_str()) {
                doubleData = fallback;
            }
        }
        DRW_DBG(doubleData); DRW_DBG("\n");
        return true;
    } else
        return false;
}

//saved as int or add a bool member??
bool dxfReaderAscii::readBool() {
    type = BOOL;
    if (readRawLine()){
        const char* first = skipAsciiSpaces(rawData.data(), rawData.data() + rawData.size());
        const char* last = rawData.data() + rawData.size();
        if (first < last && *first == '+')
            ++first;
        int value = 0;
        const auto [ptr, ec] = std::from_chars(first, last, value);
        intData = (ec == std::errc{} && ptr != first) ? value : std::atoi(rawData.c_str());
        DRW_DBG(intData); DRW_DBG("\n");
        return true;
    } else
        return false;
}

