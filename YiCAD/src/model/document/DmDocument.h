/**
 * Copyright (c) 2011-2018 by Andrew Mustun. All rights reserved.
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * YiCAD is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */


/// @file DmDocument.h
/// @brief 文档类，YiCAD的核心文档模型，管理实体、图层、块、样式等

#ifndef DMDOCUMENT_H
#define DMDOCUMENT_H

#include <cstddef>
#include <memory>
#include <vector>

#include <QString>

#include "DmBlock.h"
#include "EntityTable.h"
#include "DmBlockTable.h"
#include "DmDictionary.h"
#include "DmLayerTable.h"
#include "DmLayout.h"
#include "DmUnits.h"
#include "DmVariableDict.h"
#include "DmTextStyleTable.h"
#include "DmDimensionStyleTable.h"

#include "DmHandleTable.h"
#include "DmUndoManager.h"
#include "DmChangeSet.h"

class DmVariableDict;
class DmTextStyle;
class DmLineTypeTable;
class DmDocumentListener;

constexpr const char* DOCDEFAULTFORMAT = "Drawing Exchange YCD 2023 (*.ycd)";

/// @brief 读写文件的结果码
enum class DmFileStatus
{
    Ok,        ///< 成功
    NoFilter,  ///< 格式注册表里没有接得住该文件或格式的过滤器
    Failed     ///< 过滤器报告失败，或者抛出了异常
};

/// @brief DmDocument::readFile、readNativeFile、writeFile 的结果
struct DmFileResult
{
    DmFileStatus status = DmFileStatus::Ok;  ///< 结果码
    QString message;                         ///< 过滤器抛出的异常信息；其余情况为空

    /// @brief 是否成功
    bool ok() const { return status == DmFileStatus::Ok; }
};

/// @brief 文档
class DmDocument
{
public:
    DmDocument();
    virtual ~DmDocument();

    /// @brief 始终返回模型空间的实体表（*Model_Space，永不随块编辑或布局切换路由）
    /// @details 文件读写（FilterOcdIO / DXF）、全局查询、插件模型空间导入必须用此接口
    EntityTable* modelSpace();
    const EntityTable* modelSpace() const;

    /// @brief 返回默认图纸空间的实体表（*Paper_Space）
    EntityTable* paperSpace();
    const EntityTable* paperSpace() const;

    /// @brief 返回当前活跃编辑空间的实体表（优先级：块编辑栈顶块 -> 当前激活布局关联块 -> modelSpace()）
    /// @details 交互绘图/修改命令、SelectionSet、Snapper、GsModel 根节点使用此接口
    EntityTable* activeSpace();
    const EntityTable* activeSpace() const;

    /// @brief 遍历文档所有实体表（统一遍历块表：自然覆盖 *Model_Space、*Paper_Space、扩展布局与全部普通块）
    template <typename Fn>
    void forEachEntityTable(Fn&& fn)
    {
        if (m_blockTable)
        {
            for (DmBlock* block : *m_blockTable)
            {
                if (block)
                {
                    fn(block->getEntityTable());
                }
            }
        }
    }

    /// @brief 遍历文档所有实体表（只读版本）
    template <typename Fn>
    void forEachEntityTable(Fn&& fn) const
    {
        if (m_blockTable)
        {
            for (const DmBlock* block : *m_blockTable)
            {
                if (block)
                {
                    fn(block->getEntityTable());
                }
            }
        }
    }

    /// @brief 获取图层表
    /// @return 图层表指针
    DmLayerTable* getLayerTable();

    /// @brief 获取文字样式表
    /// @return 文字样式表指针
    DmTextStyleTable* getTextStyleTable();

    /// @brief 获取标注样式表
    /// @return 标注样式表指针
    DmDimensionStyleTable* getDimStyleTable();

    /// @brief 获取块表
    /// @return 块表指针
    DmBlockTable* getBlockTable();

    /// @brief 获取线型表
    /// @return 线型表指针
    DmLineTypeTable* getLineTypeTable();

    // ---- 命名字典（NOD）与多布局管理 ----

    /// @brief 获取字典对象表
    DmDictionaryTable* getDictionaryTable();
    /// @brief 获取文档根命名字典（NOD）强类型 ID
    DmTypedId<DmDictionary> namedObjectsDictionaryId() const noexcept { return m_namedObjectsDictId; }
    /// @brief 获取文档根命名字典（NOD）指针
    DmDictionary* namedObjectsDictionary() const;
    /// @brief 获取 "ACAD_LAYOUT" 布局子字典强类型 ID
    DmTypedId<DmDictionary> layoutDictionaryId() const noexcept { return m_layoutDictId; }
    /// @brief 获取 "ACAD_LAYOUT" 布局子字典指针
    DmDictionary* layoutDictionary() const;

    /// @brief 获取布局对象表
    DmLayoutTable* getLayoutTable();
    /// @brief 获取当前激活布局强类型 ID
    DmTypedId<DmLayout> activeLayoutId() const noexcept { return m_activeLayoutId; }
    /// @brief 获取当前激活布局指针
    DmLayout* activeLayout() const;
    /// @brief 按名称查找未删除活布局
    DmLayout* findLayout(const QString& name) const;
    /// @brief 获取全部未删除活布局（按 tabOrder 升序、名称次序排列）
    std::vector<DmLayout*> layouts() const;

    /// @brief 新建图纸布局（自动创建 *Paper_SpaceN 空间块并登记进 ACAD_LAYOUT，可撤销）
    /// @param name 布局名称
    /// @return 新建的布局指针；重名或名称无效返回 nullptr
    DmLayout* createLayout(const QString& name);

    /// @brief 重命名布局（同步更新 ACAD_LAYOUT 键名，拒绝重命名 Model，可撤销）
    bool renameLayout(const QString& oldName, const QString& newName);

    /// @brief 删除用户图纸布局（自动切回 Model 并软删关联空间块，拒绝删除保留布局，可撤销）
    bool removeLayout(const QString& name);

    /// @brief 按名称切换当前激活布局（可撤销）
    bool setActiveLayout(const QString& name);
    /// @brief 切换当前激活布局（可撤销）
    bool setActiveLayout(DmLayout* layout);
    /// @brief 直接切换当前激活布局（不产生 Undo 记录）
    bool setActiveLayoutDirect(DmLayout* layout);

    /// @brief 供导入前清空调用：清除非保留布局与字典，重建默认 Model / Layout1 映射
    void resetLayoutsAndDictionariesForImport();

    /// @brief 供 YCD2 导入前清空全部 7 张表与文档根状态（按依赖逆序释放，含线型表）
    void clearForImport();

    /// @brief 供导入后或失败恢复调用：补齐缺失的保留线型、空间块、默认字典/布局、图层、样式与箭头块
    /// @details 若文件已指定当前激活布局/样式/图层，则保留原激活项不覆盖
    void addMissingDefaults();

    /// @brief 读盘挂载后恢复根字典 NOD、ACAD_LAYOUT 子字典与当前激活布局强类型 ID
    void restoreRootDictionaryAndLayoutIds(DmTypedId<DmDictionary> nodId,
                                           DmTypedId<DmDictionary> layoutDictId,
                                           DmTypedId<DmLayout> activeLayoutId);

    /// @brief 搜索包围框与指定区域有重叠的实体
    /// @param min 区域最小点
    /// @param max 区域最大点
    /// @param ents 输出：搜索结果
    /// @param onlyVisible 是否仅搜索可见实体
    /// @param searchSubEnts 是否搜索子实体
    void searchEntities(const GePoint3d& min, const GePoint3d& max, std::vector<DmEntity*>& ents, bool onlyVisible = true, bool searchSubEnts = true);

    /// @brief 指示已修改某个实体，需要更新视图及空间树
    /// @param modifiedEnt 已修改的实体
    void specifyModifiedEntity(DmEntity* modifiedEnt);

    /// @brief 指示已修改颜色（图层，线形，线宽，或线宽）
    void specifyPenModified();

    /// @brief 初始化文档
    void initDoc();

    /// @brief 读文件：先 initDoc()，再经格式注册表按文件找导入过滤器，读进本文档
    /// @details 只读，不做别的：不改文件名与保存格式、不弹框、不输出命令行消息。成功后文档
    ///          视为未修改。过滤器抛出的异常不穿出，转成 Failed，异常信息放进结果。
    ///          什么时候读、失败了怎么办由 Application 的 DocumentFileService 决定
    /// @param file 文件路径
    /// @return 结果
    DmFileResult readFile(const QString& file);

    /// @brief 按原生格式读文件，不看后缀；其余同 readFile
    /// @details 用于读 .bak 备份与自动保存的副本：它们是原生格式，后缀却不一定是 .ycd
    /// @param file 文件路径
    /// @return 结果
    DmFileResult readNativeFile(const QString& file);

    /// @brief 写文件：经格式注册表按格式名找导出过滤器，把本文档写到 file
    /// @details 只写，不做别的：不改文件名与保存格式、不改"已修改"状态、不弹框、不决定备份。
    ///          过滤器抛出的异常不穿出，转成 Failed，异常信息放进结果
    /// @param file 目标文件路径
    /// @param formatType 导出格式名
    /// @return 结果
    DmFileResult writeFile(const QString& file, const QString& formatType);

    /// @brief 把当前状态记为已保存：此后 isModified() 为假，直到再有修改
    void markSaved();

    /// @brief 撤销操作
    void undo();

    /// @brief 重做操作
    void redo();

    /// @brief 当前作用域是否可撤销
    bool canUndo() const;

    /// @brief 当前作用域是否可重做
    bool canRedo() const;

    /// @brief 获得undo，redo信息
    /// @param hasUndo 输出：是否有可撤销操作
    /// @param undoName 输出：撤销操作名称
    /// @param hasRedo 输出：是否有可重做操作
    /// @param redoName 输出：重做操作名称
    void getCmdData(bool& hasUndo, std::string& undoName, bool& hasRedo, std::string& redoName) const;

    /// @brief 刷新视图：刷出待处理变更、通知文档内容已修改并请求重绘（不再全量重建实体容器）
    void regenerate();

    /// @brief 获取文档保存路径
    /// @return 文件路径
    QString getFilename() const;

    /// @brief 设置文档保存路径
    /// @param filename 文件路径
    void setFilename(const QString& filename);

    /// @brief 获取保存文件格式
    /// @return 格式字符串
    QString getFormatType() const;

    /// @brief 设置文件保存格式
    /// @param ft 格式字符串
    void setFormatType(const QString& ft);

    /// @brief 注册监听者；已注册或为空时不做任何事
    /// @param listener 监听者，文档不拥有它
    void addListener(DmDocumentListener* listener);

    /// @brief 注销监听者；未注册时不做任何事
    /// @param listener 监听者
    void removeListener(DmDocumentListener* listener);

    /// @brief 通知监听者文档内容已修改：先交出累积的变更（flushChanges），再 documentModified()
    void notifyDocumentModified();

    /// @brief 变更跟踪器：实体表、符号表与撤销系统在这里登记改动（RENDER_PLAN.md 第 4.3.6 节）
    DmChangeTracker& changeTracker() { return m_changeTracker; }

    /// @brief 把累积的变更交给监听者（DmDocumentListener::entitiesChanged）；没有变更时什么也不做
    /// @details 撤销系统在提交、撤销、重做、回滚之后调用，读盘结束时调用（全部重建）
    void flushChanges();

    /// @brief 全部重建（REGEN）：监听者下一次取到的变更是 fullRebuild
    void requestFullRebuild();

    /// @brief 请求监听者重绘
    void requestRedraw();

    /// @brief 获取文档当前画笔
    /// @return 当前画笔
    DmPen getActivePen() const;

    /// @brief 设置文档当前画笔（非事务直写）
    /// @param pen 画笔
    void setActivePen(DmPen pen);

    /// @brief 经 Undo 引擎切换文档当前画笔（可撤销）
    /// @param pen 新画笔
    void setActivePenTransactional(DmPen pen);

    /// @brief 经 Undo 引擎批量修改文档变量（可撤销）
    /// @param variables 待新增或覆盖的变量表
    void modifyVariablesTransactional(const QHash<QString, DmVariable>& variables);

    /// @brief 根据运行时对象标识查找对象（含已逻辑删除但尚未物理 GC 的对象）
    /// @param id 运行时对象标识
    /// @return 若属于本文档且尚未物理销毁则返回对象指针，否则返回 nullptr
    DmObject* findObject(DmObjectId id) const;

    /// @brief 根据持久句柄查找对象（含已逻辑删除但尚未物理 GC 的对象）
    /// @param handle 64 位持久句柄
    /// @return 若存在于本文档且尚未物理销毁则返回对象指针，否则返回 nullptr
    DmObject* findObject(DmHandle handle) const;

    // ---- 作用域式块编辑会话（支持任意层嵌套） ----

    /// @brief 进入块编辑会话：压入编辑栈与隔离 UndoScope，通知空间切换
    /// @param block 目标块定义
    /// @return 若 block 为空、已删除、已在当前编辑栈中或存在未提交事务则返回 false
    bool beginBlockEdit(DmBlock* block);

    /// @brief 提交并退出当前块编辑会话（压缩为父作用域单条原子事务）
    /// @return 是否成功提交并退出
    bool commitBlockEdit();

    /// @brief 放弃并退出当前块编辑会话（逆序回滚并销毁新建对象，父栈零污染）
    /// @return 是否成功放弃并退出
    bool discardBlockEdit();

    /// @brief 在保持块编辑会话打开的前提下做一次检查点提交（BSAVE 语义）
    /// @return 是否成功提交检查点
    bool checkpointBlockEdit();

    /// @brief 当前正在编辑的块（栈顶），不在块编辑中返回 nullptr
    DmBlock* activeEditBlock() const;

    /// @brief 当前块编辑会话栈（自外向内；空表示在模型空间）
    const std::vector<DmBlock*>& editBlockStack() const { return m_editBlocks; }

    /// @brief 判断指定块定义是否已在当前块编辑栈中（用于阻止循环嵌套编辑）
    bool isEditingBlock(const DmBlock* block) const;

    /// @brief 块编辑嵌套深度（0 表示在模型空间）
    std::size_t editSessionDepth() const { return m_editBlocks.size(); }

    /// @brief 当前块编辑会话自进入以来是否有净修改
    bool hasActiveEditSessionChanges() const;

    /// @brief 过渡兼容：直接切换当前编辑块（不创建 UndoScope，供旧用例兼容）
    /// @param block 块指针
    void setEditBlock(DmBlock* block);

    /// @brief 获取当前编辑的块（兼容别名）
    /// @return 当前编辑的块指针
    DmBlock* getEditingBlock() const { return activeEditBlock(); }

    // Wrappers for variable functions:
    void clearVariables();
    int countVariables();

    void addVariable(const QString& key, const GeVector3d& value, int code);
    void addVariable(const QString& key, const QString& value, int code);
    void addVariable(const QString& key, int value, int code);
    void addVariable(const QString& key, double value, int code);

    GeVector3d getVariableVector(const QString& key, const GeVector3d& def);
    QString getVariableString(const QString& key, const QString& def);
    int getVariableInt(const QString& key, int def) const;
    double getVariableDouble(const QString& key, double def);

    void removeVariable(const QString& key);

    QHash<QString, DmVariable>& getVariableDict();

    DM::LinearFormat getLinearFormat();
    DM::LinearFormat getLinearFormat(int f);
    int getLinearPrecision();
    DM::AngleFormat getAngleFormat();
    int getAnglePrecision();

    /// @brief 设置图纸单位
    /// @param u 单位类型
    void setUnit(DM::Unit u);

    /// @brief 获取图纸单位
    /// @return 单位类型
    DM::Unit getUnit() const;

    /// @brief 判断网格是否开启
    /// @return 如果网格开启则返回true
    bool isGridOn();

    /// @brief 设置网格显示状态
    /// @param on 是否显示网格
    void setGridOn(bool on);

    /// @brief 获取doc是否修改
    /// @return 如果已修改则返回true
    bool isModified() const;

public:
    /// @brief 获取 Undo/Redo 管理器引用
    DmUndoManager& undoManager() { return *m_undoManager; }
    const DmUndoManager& undoManager() const { return *m_undoManager; }

    /// @brief 获取 Undo/Redo 管理器指针（构造/析构期可能为空）
    DmUndoManager* undoManagerPtr() const { return m_undoManager.get(); }

    /// @brief 获取文档稳定句柄池
    DmHandleTable& handleTable() { return m_handleTable; }
    const DmHandleTable& handleTable() const { return m_handleTable; }

    friend class EntityTable;
    friend class DmLayoutTable;

private:
    /// @brief 初始化默认 NOD、"ACAD_LAYOUT"、Model 与 Layout1 布局
    void initDefaultDictionariesAndLayouts();

    /// @brief 供 DmLayoutTable 回调同步当前激活布局状态与通知
    void syncActiveLayoutFromTable(DmLayout* layout, bool changed);

    /// @brief 通知监听者 Undo/Redo 历史栈或事务状态变化
    void notifyHistoryChanged();

    /// @brief 通知监听者活跃编辑空间切换
    void notifyActiveSpaceChanged();

    // 必须为第一个成员：保证最先构造、最后析构，使所有对象析构期间 DmObjectStub* 仍有效可读
    DmHandleTable                       m_handleTable; ///< 稳定句柄池与持久句柄映射表

    DmLineTypeTable*                    m_LineTypeTable = nullptr; ///< 线型表
    DmLayerTable*                       m_layerTable = nullptr; ///< 层表
    DmTextStyleTable*                   m_textStyleTable = nullptr; ///< 文字样式表
    DmDimensionStyleTable*              m_dimStyleTable = nullptr; ///< 标注样式表
    DmBlockTable*                       m_blockTable = nullptr; ///< 块表（内含 *Model_Space / *Paper_Space）
    DmDictionaryTable*                  m_dictTable = nullptr; ///< 字典对象表
    DmLayoutTable*                      m_layoutTable = nullptr; ///< 布局对象表

    DmTypedId<DmDictionary>             m_namedObjectsDictId; ///< 文档根字典 NOD 强类型 ID
    DmTypedId<DmDictionary>             m_layoutDictId;       ///< ACAD_LAYOUT 子字典强类型 ID
    DmTypedId<DmLayout>                 m_activeLayoutId;     ///< 当前激活布局强类型 ID

    DmVariableDict                      m_variableDict; ///< 变量字典
    std::unique_ptr<DmUndoManager>      m_undoManager; ///< 纯 C++ Undo/Redo 引擎
    std::vector<DmBlock*>               m_editBlocks; ///< 块编辑会话栈（与 UndoScope 栈一一对应）

    std::vector<DmDocumentListener*>    m_listeners; ///< 监听者（如画布），不拥有
    DmChangeTracker                     m_changeTracker; ///< 变更跟踪器；有监听者时才记录
    DmPen                               m_activePen; ///< 文档当前的画笔
    QString                             m_filename; ///< 文档保存路径
    QString                             m_formatType; ///< 保存格式名
};

#endif
