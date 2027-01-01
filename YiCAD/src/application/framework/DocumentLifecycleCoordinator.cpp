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

/// @file DocumentLifecycleCoordinator.cpp
/// @brief 文档生命周期协调器与内部文档监听桥的实现

#include "DocumentLifecycleCoordinator.h"

#include <utility>

#include <QMetaObject>
#include <QObject>
#include <QPointer>

#include "AppDocument.h"
#include "AppEventBus.h"
#include "DmDocument.h"
#include "DmDocumentListener.h"
#include "DocumentFileService.h"
#include "IDocumentView.h"
#include "SelectionSet.h"

/// @brief 挂在单份打开文档上的内部监听桥：聚合 Model 通知、选区变更与存盘钩子
class DocumentLifecycleCoordinator::DocumentBridge final : public DmDocumentListener
{
public:
    DocumentBridge(DocumentLifecycleCoordinator& coordinator, AppDocument& appDoc,
                   IDocumentView* view, ICommandHost* host)
        : m_coordinator(&coordinator)
        , m_document(&appDoc.document())
        , m_selection(&appDoc.selection())
    {
        setViewAndHost(view, host);

        m_document->addListener(this);
        attachSaveHooks(appDoc.fileService());

        m_selectionChangedConn = QObject::connect(
            m_selection, &SelectionSet::changed, m_selection,
            [this](SelectionChangeReason reason)
            {
                if (!m_coordinator || !m_document)
                {
                    return;
                }
                IDocumentView* viewNow = liveView();
                ICommandHost* hostNow = liveHost();
                m_coordinator->eventBus().publish(SelectionChangedEvent{
                    m_document,
                    viewNow,
                    m_selection,
                    hostNow,
                    reason,
                    viewNow,
                    hostNow,
                });
            });

        // AppDocument 析构顺序为 graphics -> selection -> fileService -> document；
        // 在 selection::destroyed 到达时，document 与 fileService 仍存活，可安全兜底摘除。
        m_selectionDestroyedConn = QObject::connect(
            m_selection, &QObject::destroyed, m_selection,
            [this]()
            {
                DocumentLifecycleCoordinator* coordinator = m_coordinator;
                DmDocument* doc = m_document;
                detach(false);
                if (coordinator && doc)
                {
                    coordinator->handleBridgeDestroyed(doc);
                }
            });
    }

    ~DocumentBridge() override
    {
        detach(true);
    }

    /// @brief 更新关联的视图与命令宿主，并刷新视图存活守卫
    /// @param view 文档视图，可为空
    /// @param host 命令宿主，可为空
    void setViewAndHost(IDocumentView* view, ICommandHost* host)
    {
        m_view = view;
        m_host = host;
        QObject* viewObj = view ? view->asQObject() : nullptr;
        m_hasViewObject = (viewObj != nullptr);
        m_viewObjectGuard = m_hasViewObject ? QPointer<QObject>(viewObj) : QPointer<QObject>{};
    }

    /// @brief 为文档文件服务挂载保存前后生命周期钩子
    /// @param fileService 文档文件服务
    void attachSaveHooks(DocumentFileService& fileService)
    {
        DocumentLifecycleCoordinator* coordinator = m_coordinator;
        DmDocument* doc = m_document;
        if (!coordinator || !doc)
        {
            return;
        }
        DocumentFileService::SaveHooks hooks;
        hooks.beforeSave = [coordinator, doc](const QString& targetPath, bool isAutoSave)
        {
            return coordinator->requestDocumentSaving(*doc, targetPath, isAutoSave);
        };
        hooks.afterSave = [coordinator, doc](const QString& filePath, bool isAutoSave)
        {
            coordinator->notifyDocumentSaved(*doc, filePath, isAutoSave);
        };
        fileService.setSaveHooks(std::move(hooks));
    }

    /// @brief 安全摘除文档监听、保存钩子与选区连接；幂等
    /// @param disconnectSelection 是否主动调用 QObject::disconnect（在 SelectionSet 析构中应传 false）
    void detach(bool disconnectSelection)
    {
        if (disconnectSelection)
        {
            if (m_selectionChangedConn)
            {
                QObject::disconnect(m_selectionChangedConn);
            }
            if (m_selectionDestroyedConn)
            {
                QObject::disconnect(m_selectionDestroyedConn);
            }
        }
        m_selectionChangedConn = {};
        m_selectionDestroyedConn = {};

        if (m_document)
        {
            m_document->removeListener(this);
            // 经静态活表查找避免持有悬空的 DocumentFileService 指针
            if (DocumentFileService* fileService = DocumentFileService::find(m_document))
            {
                fileService->clearSaveHooks();
            }
            m_document = nullptr;
        }
        m_coordinator = nullptr;
        m_selection = nullptr;
        m_view = nullptr;
        m_host = nullptr;
        m_hasViewObject = false;
        m_viewObjectGuard.clear();
    }

    void documentModified() override {}
    void redrawRequested() override {}

    void entitiesChanged(const DmChangeSet& changes) override
    {
        if (!m_coordinator || !m_document)
        {
            return;
        }
        m_coordinator->eventBus().publish(DocumentChangedEvent{m_document, &changes});
    }

    void historyChanged() override
    {
        if (!m_coordinator || !m_document)
        {
            return;
        }
        m_coordinator->eventBus().publish(DocumentHistoryChangedEvent{
            m_document,
            liveView(),
            m_selection,
            liveHost(),
        });
    }

    void activeSpaceChanged(DmBlock* editingBlock) override
    {
        if (!m_coordinator || !m_document)
        {
            return;
        }
        m_coordinator->eventBus().publish(ActiveSpaceChangedEvent{m_document, editingBlock});
    }

private:
    /// @brief 返回当前仍存活的视图指针（支持无 QObject 的 FakeDocumentView）
    IDocumentView* liveView() const noexcept
    {
        return (!m_hasViewObject || !m_viewObjectGuard.isNull()) ? m_view : nullptr;
    }

    /// @brief 返回当前仍存活的命令宿主指针
    ICommandHost* liveHost() const noexcept
    {
        return (!m_hasViewObject || !m_viewObjectGuard.isNull()) ? m_host : nullptr;
    }

    DocumentLifecycleCoordinator* m_coordinator = nullptr;
    DmDocument* m_document = nullptr;
    SelectionSet* m_selection = nullptr;
    IDocumentView* m_view = nullptr;
    ICommandHost* m_host = nullptr;
    bool m_hasViewObject = false;
    QPointer<QObject> m_viewObjectGuard;
    QMetaObject::Connection m_selectionChangedConn;
    QMetaObject::Connection m_selectionDestroyedConn;
};

DocumentLifecycleCoordinator::DocumentLifecycleCoordinator(AppEventBus& eventBus)
    : m_eventBus(eventBus)
{
}

DocumentLifecycleCoordinator::~DocumentLifecycleCoordinator()
{
    auto bridges = std::move(m_bridges);
    m_bridges.clear();
    for (auto& [doc, bridge] : bridges)
    {
        (void)doc;
        if (bridge)
        {
            bridge->detach(true);
        }
    }
}

void DocumentLifecycleCoordinator::registerDocument(AppDocument& appDoc, IDocumentView* view, ICommandHost* host)
{
    DmDocument* doc = &appDoc.document();
    auto it = m_bridges.find(doc);
    if (it != m_bridges.end())
    {
        it->second->setViewAndHost(view, host);
        it->second->attachSaveHooks(appDoc.fileService());
        return;
    }
    m_bridges.emplace(doc, std::make_unique<DocumentBridge>(*this, appDoc, view, host));
}

void DocumentLifecycleCoordinator::unregisterDocument(DmDocument* doc)
{
    if (!doc)
    {
        return;
    }
    auto it = m_bridges.find(doc);
    if (it == m_bridges.end())
    {
        return;
    }
    // 先移出映射再卸载，防止回调重入修改 m_bridges
    std::unique_ptr<DocumentBridge> bridge = std::move(it->second);
    m_bridges.erase(it);
    if (bridge)
    {
        bridge->detach(true);
    }
}

bool DocumentLifecycleCoordinator::isRegistered(const DmDocument* doc) const noexcept
{
    if (!doc)
    {
        return false;
    }
    return m_bridges.find(const_cast<DmDocument*>(doc)) != m_bridges.end();
}

void DocumentLifecycleCoordinator::notifyDocumentCreated(DmDocument& doc)
{
    m_eventBus.publish(DocumentCreatedEvent{&doc});
}

void DocumentLifecycleCoordinator::notifyDocumentOpened(DmDocument& doc, const QString& filePath)
{
    m_eventBus.publish(DocumentOpenedEvent{&doc, filePath});
}

void DocumentLifecycleCoordinator::notifyActiveDocumentChanged(DmDocument* doc, IDocumentView* activeView,
                                                               ICommandHost* activeHost, SelectionSet* selection)
{
    const bool changed = m_activeDocumentDestroyed || m_activeDocument != doc || m_activeView != activeView ||
                         m_activeHost != activeHost || m_activeSelection != selection;
    if (!changed)
    {
        return;
    }

    DmDocument* const previous = m_activeDocumentDestroyed ? nullptr : m_activeDocument;
    m_activeDocument = doc;
    m_activeView = activeView;
    m_activeHost = activeHost;
    m_activeSelection = selection;
    m_activeDocumentDestroyed = false;

    m_eventBus.publish(ActiveDocumentChangedEvent{
        doc,
        activeView,
        selection,
        activeHost,
        previous,
        activeView,
        activeHost,
    });
}

bool DocumentLifecycleCoordinator::requestDocumentSaving(DmDocument& doc, const QString& targetPath, bool isAutoSave)
{
    DocumentSavingEvent event{&doc, targetPath, isAutoSave, false};
    return m_eventBus.publishVetoable(event);
}

void DocumentLifecycleCoordinator::notifyDocumentSaved(DmDocument& doc, const QString& filePath, bool isAutoSave)
{
    m_eventBus.publish(DocumentSavedEvent{&doc, filePath, isAutoSave});
}

void DocumentLifecycleCoordinator::notifyDocumentClosing(DmDocument& doc)
{
    m_eventBus.publish(DocumentClosingEvent{&doc});
    unregisterDocument(&doc);
}

void DocumentLifecycleCoordinator::notifyDocumentClosed(const void* documentKey)
{
    if (documentKey != nullptr && m_activeDocument == documentKey)
    {
        m_activeDocument = nullptr;
        m_activeView = nullptr;
        m_activeHost = nullptr;
        m_activeSelection = nullptr;
        m_activeDocumentDestroyed = true;
    }
    m_eventBus.publish(DocumentClosedEvent{documentKey});
}

void DocumentLifecycleCoordinator::handleBridgeDestroyed(DmDocument* doc)
{
    if (!doc)
    {
        return;
    }
    if (m_activeDocument == doc)
    {
        m_activeDocument = nullptr;
        m_activeView = nullptr;
        m_activeHost = nullptr;
        m_activeSelection = nullptr;
        m_activeDocumentDestroyed = true;
    }
    auto it = m_bridges.find(doc);
    if (it != m_bridges.end())
    {
        // bridge 自身在 selection::destroyed 中触发本调用，移入局部后再析构
        std::unique_ptr<DocumentBridge> bridge = std::move(it->second);
        m_bridges.erase(it);
    }
}
