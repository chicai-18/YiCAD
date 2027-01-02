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

/// @file DmLayout.h
/// @brief 布局对象（对齐 AutoCAD AcDbLayout，支撑多布局图纸空间）及其文档对象表

#ifndef DMLAYOUT_H
#define DMLAYOUT_H

#include <unordered_map>
#include <vector>

#include <QString>

#include "DmObject.h"
#include "GePoint3d.h"
#include "TableBase.h"

class DmBlock;

/// @brief 布局元数据（包含空间块关联与基础图纸/打印参数预留）
struct DmLayoutData
{
    QString name;                                                   ///< 布局名称
    DmTypedId<DmBlock> blockId;                                     ///< 关联空间块 ID（*Model_Space / *Paper_Space*）
    int tabOrder = 0;                                               ///< 标签页排序号（Model 固定为 0）
    bool isModelLayout = false;                                     ///< 是否为模型空间布局

    // 基础图纸与打印区元数据预留（为未来 DmViewport 与出图管线提供地基）
    QString mediaName = QStringLiteral("ISO_A4_(297.00_x_210.00_MM)"); ///< 图纸介质名称
    double paperWidth = 297.0;                                      ///< 图纸宽度（mm）
    double paperHeight = 210.0;                                     ///< 图纸高度（mm）
    double marginLeft = 10.0;                                       ///< 左页边距（mm）
    double marginBottom = 10.0;                                     ///< 下页边距（mm）
    double marginRight = 10.0;                                      ///< 右页边距（mm）
    double marginTop = 10.0;                                        ///< 上页边距（mm）
    GePoint3d limMin{0.0, 0.0, 0.0};                                ///< 布局界限左下角
    GePoint3d limMax{297.0, 210.0, 0.0};                            ///< 布局界限右上角
};

/// @brief 布局对象：关联一个模型空间或图纸空间 DmBlock
class DmLayout : public DmObject
{
    TYPESYSTEM_HEADER();

public:
    static const QString kModelLayoutName;        ///< 模型布局标准名 "Model"
    static const QString kDefaultPaperLayoutName; ///< 默认图纸布局标准名 "Layout1"

    DmLayout() = default;
    explicit DmLayout(const DmLayoutData& data);
    DmLayout(const DmLayout& other);
    DmLayout& operator=(const DmLayout& other);
    ~DmLayout() override = default;

    /// @brief 克隆布局对象（不继承 ID、所属表与保留标记）
    DmLayout* clone() const;

    /// @brief 获取布局名称
    QString name() const { return m_data.name; }
    /// @brief 兼容旧命名接口
    QString getName() const { return m_data.name; }
    /// @brief 设置布局名称
    void setName(const QString& newName);

    /// @brief 获取关联空间块强类型 ID
    DmTypedId<DmBlock> blockId() const noexcept { return m_data.blockId; }
    /// @brief 设置关联空间块强类型 ID
    void setBlockId(DmTypedId<DmBlock> id);
    /// @brief 解析关联空间块活对象指针
    DmBlock* block() const;

    /// @brief 获取标签排序号
    int tabOrder() const noexcept { return m_data.tabOrder; }
    /// @brief 设置标签排序号
    void setTabOrder(int order);

    /// @brief 是否为模型布局
    bool isModelLayout() const noexcept { return m_data.isModelLayout; }
    /// @brief 是否为图纸布局
    bool isPaperLayout() const noexcept { return !m_data.isModelLayout; }

    /// @brief 是否为内置保留布局（Model / Layout1）
    bool isReserved() const noexcept { return m_reserved; }
    /// @brief 设置内置保留标记
    void setReserved(bool reserved) noexcept { m_reserved = reserved; }

    /// @brief 获取图纸介质名
    QString mediaName() const { return m_data.mediaName; }
    /// @brief 设置图纸介质名
    void setMediaName(const QString& media);

    /// @brief 图纸宽度（mm）
    double paperWidth() const noexcept { return m_data.paperWidth; }
    /// @brief 图纸高度（mm）
    double paperHeight() const noexcept { return m_data.paperHeight; }
    /// @brief 设置图纸尺寸（mm）
    void setPaperSize(double width, double height);

    /// @brief 获取完整布局数据只读引用
    const DmLayoutData& data() const noexcept { return m_data; }
    /// @brief 更新完整布局数据
    void setData(const DmLayoutData& data);

    std::unique_ptr<IDmMemento> captureMemento() const override;
    void swapMemento(IDmMemento& memento) override;

    void saveStream(OutputStream& wrt) const override;
    void restoreStream(InputStream& reader, const std::vector<PAIR>& revs) override;
    void restoreStreamWithRev(InputStream& rdr, int rev) override;
    void restoreStream(InputStream& rdr) override;

private:
    void notifyChanged();

    DmLayoutData m_data;     ///< 布局数据
    bool m_reserved = false; ///< 是否为内置保留布局
};

/// @brief 布局对象表：管理文档内所有 DmLayout，支持事务可撤销激活切换
class DmLayoutTable : public IDmObjectTable
{
public:
    using iterator = FilterIterator<std::vector<DmLayout*>::iterator>;
    using const_iterator = FilterIterator<std::vector<DmLayout*>::const_iterator>;

    DmLayoutTable() = default;
    ~DmLayoutTable() override;

    void startModify(DmObject* obj) override;
    void setObjectErased(DmObject* obj, bool erased) override;
    void onObjectModified(DmObject* obj) override;
    void destroyObject(DmObject* obj) override;
    DmObject* getActiveObject() const override { return m_activeId.get(); }
    void setActiveObjectDirect(DmObject* obj) override;
    DmTableKind tableKind() const override { return DmTableKind::Layout; }

    /// @brief 经 Undo 引擎添加布局
    bool add(DmLayout* layout);
    /// @brief 直接添加布局（不产生 Undo 记录）
    bool add_direct(DmLayout* layout);
    /// @brief 通过 ID 逻辑删除布局（保留布局禁止删除）
    void remove(DmObjectId id);
    /// @brief 逻辑删除布局（保留布局禁止删除）
    void remove(DmLayout* layout);
    /// @brief 直接物理删除布局（保留布局禁止删除）
    bool remove_direct(DmLayout* layout);
    /// @brief 直接删除全部布局并注销句柄
    void clear_direct();
    /// @brief 仅物理删除非保留布局，保留布局保持原位
    void clearNonReserved_direct();

    /// @brief 按 ID 查找布局（含已逻辑删除但尚未物理 GC 的布局）
    DmLayout* find(DmObjectId id);
    const DmLayout* find(DmObjectId id) const;

    /// @brief 按名称查找未删除活布局
    DmLayout* find(const QString& name);
    const DmLayout* find(const QString& name) const;

    /// @brief 获取当前激活布局指针
    DmLayout* getActive() const { return m_activeId.get(); }
    /// @brief 获取当前激活布局强类型 ID
    DmTypedId<DmLayout> activeId() const noexcept { return m_activeId; }

    /// @brief 经 Undo 引擎切换当前激活布局（可撤销）
    void activate(DmLayout* layout);
    /// @brief 直接切换当前激活布局（不产生 Undo 记录）
    void activate_direct(DmLayout* layout);

    /// @brief 获取未删除布局数量（O(1)）
    unsigned int count() const noexcept { return m_liveCount; }

    iterator begin();
    iterator end();
    const_iterator begin() const;
    const_iterator end() const;

private:
    bool destroyUnchecked(DmLayout* layout);

    std::vector<DmLayout*> m_layouts;                     ///< 布局列表（含已逻辑删除记录）
    std::unordered_map<DmObjectId, DmLayout*> m_byId;     ///< ID 索引
    DmTypedId<DmLayout> m_activeId;                       ///< 当前激活布局强类型 ID
    unsigned int m_liveCount = 0;                         ///< 未删除布局计数
};

#endif // DMLAYOUT_H
