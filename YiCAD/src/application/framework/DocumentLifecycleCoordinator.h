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

/// @file DocumentLifecycleCoordinator.h
/// @brief 文档生命周期协调器：作为文档生命周期事件与跨文档变更聚合的唯一发布源

#ifndef DOCUMENT_LIFECYCLE_COORDINATOR_H
#define DOCUMENT_LIFECYCLE_COORDINATOR_H

#include <memory>
#include <unordered_map>

#include <QString>

class AppDocument;
class AppEventBus;
class DmDocument;
class ICommandHost;
class IDocumentView;
class SelectionSet;

/// @brief 统一管理打开文档的生命周期事件发布与跨文档变更/选区桥接
/// @details 每份注册的 AppDocument 仅挂载一个内部监听桥，负责将 DmDocumentListener、
///          SelectionSet 与 DocumentFileService 的回调转发至 AppEventBus。
///          本类位于 application/framework/，不依赖 QWidget 或 UIView。
class DocumentLifecycleCoordinator
{
public:
    /// @brief 构造协调器
    /// @param eventBus 应用级领域事件总线；必须比本对象活得久
    explicit DocumentLifecycleCoordinator(AppEventBus& eventBus);

    /// @brief 析构协调器，安全摘除所有已注册文档的监听桥与保存钩子
    ~DocumentLifecycleCoordinator();

    DocumentLifecycleCoordinator(const DocumentLifecycleCoordinator&) = delete;
    DocumentLifecycleCoordinator& operator=(const DocumentLifecycleCoordinator&) = delete;

    /// @brief 获取绑定的领域事件总线
    /// @return 事件总线引用
    AppEventBus& eventBus() const noexcept { return m_eventBus; }

    /// @brief 注册一份打开的图纸，挂载文档变更、历史、编辑空间、选区与保存钩子
    /// @details 重复注册同一文档时幂等，仅更新关联的视图/宿主与保存钩子。
    /// @param appDoc 打开的图纸对象
    /// @param view 关联的文档视图，可为空
    /// @param host 关联的命令宿主，可为空
    void registerDocument(AppDocument& appDoc, IDocumentView* view = nullptr, ICommandHost* host = nullptr);

    /// @brief 注销文档并安全摘除其监听桥与保存钩子
    /// @param doc 目标文档指针；为空或未注册时安全无操作
    void unregisterDocument(DmDocument* doc);

    /// @brief 判断指定文档是否已注册到协调器
    /// @param doc 目标文档指针
    /// @return 已注册返回 true
    bool isRegistered(const DmDocument* doc) const noexcept;

    /// @brief 获取当前活动文档（已关闭或销毁时返回 nullptr）
    /// @return 活动文档指针
    DmDocument* activeDocument() const noexcept { return m_activeDocumentDestroyed ? nullptr : m_activeDocument; }

    /// @brief 发布新建文档完成事件
    /// @param doc 新建完成的文档
    void notifyDocumentCreated(DmDocument& doc);

    /// @brief 发布打开文档成功事件
    /// @param doc 打开成功的文档
    /// @param filePath 文档最终文件路径
    void notifyDocumentOpened(DmDocument& doc, const QString& filePath);

    /// @brief 更新并发布活动文档切换事件（状态未变化时去重不发）
    /// @param doc 新活动文档，可为空（表示无打开文档）
    /// @param activeView 新活动视图，可为空
    /// @param activeHost 新活动命令宿主，可为空
    /// @param selection 新活动文档的选择集，可为空
    void notifyActiveDocumentChanged(DmDocument* doc, IDocumentView* activeView, ICommandHost* activeHost,
                                     SelectionSet* selection);

    /// @brief 发布可否决的文档保存前事件
    /// @param doc 即将保存的文档
    /// @param targetPath 目标文件路径
    /// @param isAutoSave 是否为自动保存
    /// @return 全部订阅者允许保存返回 true，任一否决返回 false
    bool requestDocumentSaving(DmDocument& doc, const QString& targetPath, bool isAutoSave);

    /// @brief 发布文档保存成功事件
    /// @param doc 已保存的文档
    /// @param filePath 实际保存路径
    /// @param isAutoSave 是否为自动保存
    void notifyDocumentSaved(DmDocument& doc, const QString& filePath, bool isAutoSave);

    /// @brief 发布文档即将关闭事件，并立即摘除其监听桥以防析构期产生虚假事件
    /// @param doc 即将销毁的文档（回调期间仍有效）
    void notifyDocumentClosing(DmDocument& doc);

    /// @brief 发布文档已关闭事件（文档对象已销毁）
    /// @param documentKey 原文档地址键，严禁解引用
    void notifyDocumentClosed(const void* documentKey);

private:
    class DocumentBridge;

    /// @brief 文档提前析构时由内部桥接回调，安全移除映射并清理活动文档记录
    /// @param doc 正在析构的文档地址键
    void handleBridgeDestroyed(DmDocument* doc);

    AppEventBus& m_eventBus;                                                      ///< 领域事件总线
    std::unordered_map<DmDocument*, std::unique_ptr<DocumentBridge>> m_bridges;   ///< 已注册文档的监听桥
    DmDocument* m_activeDocument = nullptr;                                       ///< 当前活动文档
    IDocumentView* m_activeView = nullptr;                                        ///< 当前活动视图
    ICommandHost* m_activeHost = nullptr;                                         ///< 当前活动命令宿主
    SelectionSet* m_activeSelection = nullptr;                                    ///< 当前活动选择集
    bool m_activeDocumentDestroyed = false;                                       ///< 活动文档是否已被销毁/关闭
};

#endif  // DOCUMENT_LIFECYCLE_COORDINATOR_H
