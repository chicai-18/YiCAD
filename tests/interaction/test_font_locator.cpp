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

/// @file test_font_locator.cpp
/// @brief DirectWrite 零 FreeType 字体描述符枚举测试（因分层约束放在 tests/interaction/）

#include <gtest/gtest.h>

#include <chrono>

#include <QSet>
#include <QString>

#include "DmResourceLocator.h"
#include "FontLocator.h"

TEST(FontLocatorTest, EnumerateDescriptorsCompletenessAndSpeed)
{
    const auto t0 = std::chrono::steady_clock::now();
    const std::vector<DmFontDescriptor> descs = FontLocator::enumerateFontDescriptors({});
    const auto t1 = std::chrono::steady_clock::now();
    const double elapsedMs = std::chrono::duration<double, std::milli>(t1 - t0).count();

    if (descs.empty())
    {
        GTEST_SKIP() << "当前环境未枚举到系统字体";
    }

    // 零 FT_New_Face 枚举应足够轻量（宽容阈值防 CI 波动）
    EXPECT_LT(elapsedMs, 5000.0) << "枚举耗时 " << elapsedMs << " ms";

    QSet<QString> seenKeys;
    bool hasTtcSubFace = false;
    bool hasSimSunZhName = false;
    for (const DmFontDescriptor& d : descs)
    {
        EXPECT_TRUE(d.valid);
        EXPECT_FALSE(d.filePath.isEmpty());
        EXPECT_FALSE(d.fileName.isEmpty());
        EXPECT_FALSE(d.familyName.isEmpty());
        EXPECT_FALSE(d.localizedFamilyName.isEmpty());
        EXPECT_EQ(d.kind, DmFontKind::TrueType);

        const QString key = d.filePath.toLower() + QLatin1Char('#') + QString::number(d.faceIndex);
        EXPECT_FALSE(seenKeys.contains(key)) << "重复字体描述符: " << key.toStdString();
        seenKeys.insert(key);

        if (d.fileName.toLower().endsWith(QLatin1String(".ttc")) && d.faceIndex > 0)
        {
            hasTtcSubFace = true;
        }
        if (d.familyName.compare(QStringLiteral("SimSun"), Qt::CaseInsensitive) == 0
            && d.localizedFamilyName == QStringLiteral("宋体"))
        {
            hasSimSunZhName = true;
        }
    }

#if defined(Q_OS_WIN32)
    EXPECT_TRUE(hasTtcSubFace) << "Windows DirectWrite 应能枚举出 TTC 次级 faceIndex > 0 的子族";
    // 若系统含宋体则校验中文名读取成功
    const bool simsunPresent = std::any_of(descs.begin(), descs.end(), [](const DmFontDescriptor& d) {
        return d.familyName.compare(QStringLiteral("SimSun"), Qt::CaseInsensitive) == 0;
    });
    if (simsunPresent)
    {
        EXPECT_TRUE(hasSimSunZhName) << "SimSun 应提取到本地化族名 '宋体'";
    }
#else
    (void)hasTtcSubFace;
    (void)hasSimSunZhName;
#endif

    // 验证经 AppRuntimeService 注册的 DmResourceLocator::enumerateFonts() 可正常返回
    const std::vector<DmFontDescriptor> viaLocator = DmResourceLocator::enumerateFonts();
    EXPECT_FALSE(viaLocator.empty());
}
