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

/// @file ExtensionManager.cpp

#include "ExtensionManager.h"

#include <algorithm>
#include <string>
#include <utility>

#include <QDebug>

#include "AppEventBus.h"
#include "CommandRegistry.h"
#include "ExtensionNamespace.h"
#include "IExtension.h"
#include "IExtensionContext.h"
#include "IExtensionHost.h"

/// @brief 单个扩展的上下文：命名空间校验、命令登记，其余转给宿主。
///
/// 不放进匿名命名空间：ExtensionManager.h 里 `class ExtensionScopedContext;`
/// 的前置声明要与这里是同一个类型。
class ExtensionScopedContext final : public IExtensionContext
{
public:
    ExtensionScopedContext(IExtensionHost& host, std::string_view extensionId)
        : m_host(host), m_extensionId(extensionId)
    {
    }

    std::string_view extensionId() const override { return m_extensionId; }
    UIRibbonRegistrar& ribbon() override { return m_host.ribbonFor(m_extensionId); }
    QWidget* mainWindow() override { return m_host.mainWindow(); }
    DmDocument* currentDocument() const override { return m_host.currentDocument(); }
    GuiDocumentView* currentDocumentView() const override { return m_host.currentDocumentView(); }
    IDocumentManager* documentManager() override { return m_host.documentManager(); }

    bool registerSettingsPage(const QString& id, const QString& title, const QString& iconPath,
                              std::function<void()> open) override
    {
        if (!owns("settings page", id))
        {
            return false;
        }
        return m_host.registerSettingsPage(id, title, iconPath, std::move(open));
    }

    bool registerExclusiveCommand(const QString& id, ExclusiveCommandFactory factory, CommandInfo info) override
    {
        return registerChecked(id, [&]()
                               {
                                   return CommandRegistry::instance().registerExclusiveCommand(id, std::move(factory),
                                                                                               std::move(info));
                               });
    }

    bool registerInstantCommand(const QString& id, InstantCommand command, CommandInfo info) override
    {
        return registerChecked(id, [&]()
                               {
                                   return CommandRegistry::instance().registerInstantCommand(id, std::move(command),
                                                                                             std::move(info));
                               });
    }

    bool registerEntityEditor(DM::EntityType type, const QString& commandId) override
    {
        return owns("entity editor", commandId) && CommandRegistry::instance().registerEntityEditor(type, commandId);
    }

    bool registerPropertyEditor(DM::EntityType type, const QString& commandId) override
    {
        return owns("property editor", commandId) &&
               CommandRegistry::instance().registerPropertyEditor(type, commandId);
    }

    bool registerEntityClass(const DmCustomEntityClass& entityClass) override
    {
        if (!owns("entity class", entityClass.name))
        {
            return false;
        }
        if (!DmCustomEntityRegistry::instance().registerClass(entityClass))
        {
            qWarning("ExtensionManager: %s: entity class '%s' rejected by DmCustomEntityRegistry",
                     m_extensionId.c_str(), qUtf8Printable(entityClass.name));
            return false;
        }
        m_entityClasses.push_back(entityClass.name);
        return true;
    }
    bool registerEntityEditor(const QString& className, const QString& commandId) override
    {
        return owns("entity class", className) && owns("entity editor", commandId) &&
               CommandRegistry::instance().registerEntityEditor(className, commandId);
    }
    bool registerPropertyEditor(const QString& className, const QString& commandId) override
    {
        return owns("entity class", className) && owns("property editor", commandId) &&
               CommandRegistry::instance().registerPropertyEditor(className, commandId);
    }
    bool activateCommand(const QString& commandId) override { return m_host.activateCommand(commandId); }

    EventSubscriptionId onActiveDocumentChanged(
        std::function<void(const ActiveDocumentChangedEvent&)> handler) override
    {
        return subscribeChecked<ActiveDocumentChangedEvent>(std::move(handler));
    }

    EventSubscriptionId onSelectionChanged(
        std::function<void(const SelectionChangedEvent&)> handler) override
    {
        return subscribeChecked<SelectionChangedEvent>(std::move(handler));
    }

    EventSubscriptionId onDocumentHistoryChanged(
        std::function<void(const DocumentHistoryChangedEvent&)> handler) override
    {
        return subscribeChecked<DocumentHistoryChangedEvent>(std::move(handler));
    }

    EventSubscriptionId onDocumentClosing(
        std::function<void(const DocumentClosingEvent&)> handler) override
    {
        return subscribeChecked<DocumentClosingEvent>(std::move(handler));
    }

    EventSubscriptionId onDocumentCreated(
        std::function<void(const DocumentCreatedEvent&)> handler) override
    {
        return subscribeChecked<DocumentCreatedEvent>(std::move(handler));
    }

    EventSubscriptionId onDocumentOpened(
        std::function<void(const DocumentOpenedEvent&)> handler) override
    {
        return subscribeChecked<DocumentOpenedEvent>(std::move(handler));
    }

    EventSubscriptionId onDocumentSaved(
        std::function<void(const DocumentSavedEvent&)> handler) override
    {
        return subscribeChecked<DocumentSavedEvent>(std::move(handler));
    }

    EventSubscriptionId onDocumentClosed(
        std::function<void(const DocumentClosedEvent&)> handler) override
    {
        return subscribeChecked<DocumentClosedEvent>(std::move(handler));
    }

    EventSubscriptionId onDocumentChanged(
        std::function<void(const DocumentChangedEvent&)> handler) override
    {
        return subscribeChecked<DocumentChangedEvent>(std::move(handler));
    }

    EventSubscriptionId onActiveSpaceChanged(
        std::function<void(const ActiveSpaceChangedEvent&)> handler) override
    {
        return subscribeChecked<ActiveSpaceChangedEvent>(std::move(handler));
    }

    EventSubscriptionId onCommandStarting(
        std::function<void(const CommandStartingEvent&)> handler) override
    {
        return subscribeChecked<CommandStartingEvent>(std::move(handler));
    }

    EventSubscriptionId onCommandEnded(
        std::function<void(const CommandEndedEvent&)> handler) override
    {
        return subscribeChecked<CommandEndedEvent>(std::move(handler));
    }

    /// @brief 退订本扩展登记的全部领域事件，在其 OnShutdown 之后调用。
    void releaseSubscriptions()
    {
        m_subscriptions.clear();
    }

    /// @brief 注销本扩展注册过的全部命令，在其 OnShutdown 之后调用。
    void releaseCommands()
    {
        for (const QString& id : m_commands)
        {
            CommandRegistry::instance().unregisterCommand(id);
        }
        m_commands.clear();
    }

    /// @brief 注销本扩展登记过的自定义实体类，在其 OnShutdown 之后调用。
    /// @details 内存里已有的实体照常可用；之后读进来的这类实体是代理
    void releaseEntityClasses()
    {
        for (const QString& name : m_entityClasses)
        {
            DmCustomEntityRegistry::instance().unregisterClass(name);
        }
        m_entityClasses.clear();
    }

private:
    /// @brief 三种命令注册共用：先查命名空间，再交给注册表，成功后记下以便注销
    template <typename Register>
    bool registerChecked(const QString& id, Register&& doRegister)
    {
        if (!owns("command", id))
        {
            return false;
        }
        if (!doRegister())
        {
            qWarning("ExtensionManager: %s: command '%s' rejected by CommandRegistry (duplicate id or alias)",
                     m_extensionId.c_str(), qUtf8Printable(id));
            return false;
        }
        m_commands.push_back(id);
        return true;
    }

    bool owns(const char* kind, const QString& id) const
    {
        if (isInExtensionNamespace(m_extensionId, id))
        {
            return true;
        }
        qWarning("ExtensionManager: %s: %s '%s' is outside namespace '%s.'; rejected",
                 m_extensionId.c_str(), kind, qUtf8Printable(id), m_extensionId.c_str());
        return false;
    }

    /// @brief 经宿主事件总线泛型订阅事件并保存 RAII 句柄，以便扩展关闭时统一安全退订
    template <typename Event>
    EventSubscriptionId subscribeChecked(std::function<void(const Event&)> handler)
    {
        AppEventBus* bus = m_host.eventBus();
        if (!bus)
        {
            return kInvalidEventSubscriptionId;
        }
        ScopedEventSubscription sub = bus->subscribe<Event>(std::move(handler));
        if (!sub.isActive())
        {
            return kInvalidEventSubscriptionId;
        }
        const EventSubscriptionId id = sub.id();
        m_subscriptions.push_back(std::move(sub));
        return id;
    }

    IExtensionHost& m_host;
    std::string m_extensionId;
    std::vector<QString> m_commands;
    std::vector<QString> m_entityClasses;
    std::vector<ScopedEventSubscription> m_subscriptions;
};

ExtensionManager& ExtensionManager::instance()
{
    static ExtensionManager manager;
    return manager;
}

ExtensionManager::~ExtensionManager()
{
    // 防御性兜底：正常路径下调用方应显式调用 Shutdown()（见
    // ApplicationWindow::~ApplicationWindow() 的插入点）。如果走到这里时
    // 还有未关闭的扩展，说明调用方漏调了，发出警告并补上，避免扩展的
    // OnShutdown() 完全不执行。Shutdown() 本身幂等，正常路径下这里
    // m_extensions 已经是空的，不会重复触发 OnShutdown()。
    if (!m_extensions.empty())
    {
        qWarning("ExtensionManager: 析构时仍有未 Shutdown() 的扩展，自动补调");
        Shutdown();
    }
}

bool ExtensionManager::Register(std::unique_ptr<IExtension> ext)
{
    if (!ext)
    {
        qWarning("ExtensionManager::Register: 扩展指针为空");
        return false;
    }
    if (m_booted)
    {
        qWarning("ExtensionManager::Register: BootAll 之后不能再注册新扩展（%s）",
                 std::string(ext->Id()).c_str());
        return false;
    }
    const std::string_view id = ext->Id();
    if (Find(id) != nullptr)
    {
        qWarning("ExtensionManager::Register: 重复的扩展 Id（%s）", std::string(id).c_str());
        return false;
    }
    m_extensions.push_back(Slot{std::move(ext), nullptr});
    return true;
}

void ExtensionManager::BootAll(IExtensionHost& host)
{
    if (m_booted)
    {
        qWarning("ExtensionManager::BootAll: 已经启动过，本次调用被忽略");
        return;
    }
    m_booted = true;
    for (auto& slot : m_extensions)
    {
        slot.context = std::make_unique<ExtensionScopedContext>(host, slot.extension->Id());
        slot.extension->OnRegister(*slot.context);
    }
}

void ExtensionManager::Shutdown()
{
    // 只有真正 BootAll 过的扩展才配对调用 OnShutdown()——从未
    // OnRegister() 过的扩展不该收到 OnShutdown()。清空 + 复位
    // m_booted 让管理器回到初始状态，可以重新 Register/BootAll
    // （单测需要这个；生产环境下 Shutdown 只在进程退出前调用一次，
    // 不存在真的"重新启动"场景，复位状态对生产行为没有影响）。
    // 扩展注册的命令在它自己的 OnShutdown 之后注销，OnShutdown 期间
    // 仍然可以按 ID 启动自己的命令。
    if (m_booted)
    {
        for (auto it = m_extensions.rbegin(); it != m_extensions.rend(); ++it)
        {
            it->extension->OnShutdown();
            if (it->context)
            {
                it->context->releaseSubscriptions();
                it->context->releaseCommands();
                it->context->releaseEntityClasses();
            }
        }
    }
    m_extensions.clear();
    m_booted = false;
}

IExtension* ExtensionManager::Find(std::string_view id) const
{
    auto it = std::find_if(m_extensions.begin(), m_extensions.end(),
                            [id](const Slot& slot) { return slot.extension->Id() == id; });
    return it == m_extensions.end() ? nullptr : it->extension.get();
}
