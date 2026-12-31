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

/// @file CommandArgs.h
/// @brief 命令的结构化键值参数包，仅依赖 Qt Core，零控件依赖

#ifndef COMMANDARGS_H
#define COMMANDARGS_H

#include <initializer_list>
#include <map>
#include <utility>

#include <QString>
#include <QVariant>

/// @brief 传递给命令的结构化键值参数集合
class CommandArgs
{
public:
    CommandArgs() = default;

    /// @brief 以键值对初始化列表构造参数包
    /// @param items 初始键值对列表；键重复时以后出现的为准
    CommandArgs(std::initializer_list<std::pair<QString, QVariant>> items)
    {
        for (const auto& [key, val] : items)
        {
            m_values[key] = val;
        }
    }

    /// @brief 设置或覆写指定键的参数值
    /// @param key 参数键名
    /// @param value 参数值
    /// @return 返回自身引用，支持链式调用
    CommandArgs& set(const QString& key, QVariant value)
    {
        m_values[key] = std::move(value);
        return *this;
    }

    /// @brief 是否包含指定键
    bool contains(const QString& key) const
    {
        return m_values.find(key) != m_values.end();
    }

    /// @brief 参数包是否为空
    bool isEmpty() const
    {
        return m_values.empty();
    }

    /// @brief 获取原始参数值；键不存在时返回默认值
    QVariant value(const QString& key, const QVariant& defaultValue = {}) const
    {
        const auto it = m_values.find(key);
        return it == m_values.end() ? defaultValue : it->second;
    }

    /// @brief 以字符串形式读取参数；键不存在、值无效/为空或无法转换时返回默认值
    QString string(const QString& key, const QString& defaultValue = {}) const
    {
        const auto it = m_values.find(key);
        if (it == m_values.end() || !it->second.isValid() || it->second.isNull() || !it->second.canConvert<QString>())
        {
            return defaultValue;
        }
        return it->second.toString();
    }

    /// @brief 以布尔值形式读取参数；键不存在、值无效/为空或无法转换时返回默认值
    bool boolean(const QString& key, bool defaultValue = false) const
    {
        const auto it = m_values.find(key);
        if (it == m_values.end() || !it->second.isValid() || it->second.isNull() || !it->second.canConvert<bool>())
        {
            return defaultValue;
        }
        return it->second.toBool();
    }

    /// @brief 以整数形式读取参数；键不存在或转换失败时返回默认值
    int integer(const QString& key, int defaultValue = 0) const
    {
        const auto it = m_values.find(key);
        if (it == m_values.end() || !it->second.isValid() || it->second.isNull())
        {
            return defaultValue;
        }
        bool ok = false;
        const int result = it->second.toInt(&ok);
        return ok ? result : defaultValue;
    }

    /// @brief 以浮点数形式读取参数；键不存在或转换失败时返回默认值
    double number(const QString& key, double defaultValue = 0.0) const
    {
        const auto it = m_values.find(key);
        if (it == m_values.end() || !it->second.isValid() || it->second.isNull())
        {
            return defaultValue;
        }
        bool ok = false;
        const double result = it->second.toDouble(&ok);
        return ok ? result : defaultValue;
    }

private:
    std::map<QString, QVariant> m_values; ///< 参数键值存储
};

#endif // COMMANDARGS_H
