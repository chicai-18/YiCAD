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

/// @file IExtensionContext.h
/// @brief 扩展拿到的上下文：Ribbon 注册、命令注册与启动、设置页、当前文档与打开的图纸。
///
/// 刻意保持精简（对齐 DS 的 IExtensionContext 设计），不暴露整个
/// ApplicationWindow。每个扩展拿到的是 ExtensionManager 为它单独构造的
/// 实例：扩展自己注册的命令、设置页与 Ribbon 条目，ID 都必须以
/// "<扩展 ID>." 开头（见 ExtensionNamespace.h），否则注册被拒绝并返回
/// false；扩展注册的命令在它的 OnShutdown 之后由 ExtensionManager 注销。

#ifndef IEXTENSIONCONTEXT_H
#define IEXTENSIONCONTEXT_H

#include <functional>
#include <string_view>

#include <QString>

#include "AppEventBus.h"
#include "CommandRegistry.h"
#include "DmCustomEntityRegistry.h"

class DmDocument;
class GuiDocumentView;
class IDocumentManager;
class QWidget;
class UIRibbonRegistrar;

/// @brief 扩展的上下文。
/// @note 本对象由 ExtensionManager 持有，从该扩展的 OnRegister 开始有效，
/// 到它的 OnShutdown 返回为止；扩展可以在这段时间内保留指向它的指针。
class IExtensionContext
{
public:
    virtual ~IExtensionContext() = default;

    /// @brief 本扩展的 ID（即 IExtension::Id()），拼命令 ID 等用。
    virtual std::string_view extensionId() const = 0;

    /// @brief Ribbon 注册入口。只能在 OnRegister 期间注册，之后注册表已冻结。
    virtual UIRibbonRegistrar& ribbon() = 0;

    /// @brief 主窗口，用作扩展弹出对话框时的父控件。
    virtual QWidget* mainWindow() = 0;

    /// @brief 当前活动文档；无打开文档时为 nullptr。
    virtual DmDocument* currentDocument() const = 0;

    /// @brief 当前活动文档视图；无打开文档时为 nullptr。
    virtual GuiDocumentView* currentDocumentView() const = 0;

    /// @brief 宿主管理的打开图纸：新建、打开、保存、导出图纸与遍历全部文档、视图都经它
    /// （如 ext.file、ext.options）。宿主持有，与本上下文同样有效。
    /// @return 宿主不管理图纸时（如单测）为 nullptr
    virtual IDocumentManager* documentManager() = 0;

    /// @brief 在"设置"类目里加一个设置页入口。
    /// @param id 必须在本扩展的命名空间内
    /// @param title 显示名（按钮提示）
    /// @param iconPath 图标路径，可为空（使用宿主的默认图标）
    /// @param open 用户点击该入口时调用
    /// @return id 不在本扩展命名空间内时返回 false。
    virtual bool registerSettingsPage(const QString& id, const QString& title,
                                      const QString& iconPath, std::function<void()> open) = 0;

    /// @brief 注册一条交互命令（见 CommandRegistry::registerExclusiveCommand）。
    /// @param id 必须在本扩展的命名空间内，如 "ext.dim.linear"
    /// @return id 不在本扩展命名空间内，或 CommandRegistry 拒绝时返回 false。
    virtual bool registerExclusiveCommand(const QString& id, ExclusiveCommandFactory factory, CommandInfo info) = 0;

    /// @brief 注册一条即时命令（见 CommandRegistry::registerInstantCommand），命名空间规则同上。
    virtual bool registerInstantCommand(const QString& id, InstantCommand command, CommandInfo info) = 0;

    /// @brief 登记某类实体的双击编辑命令（见 CommandRegistry::registerEntityEditor）。
    /// @param commandId 必须在本扩展的命名空间内，且已注册为交互命令；命令注销时登记随之删除
    /// @return 命名空间不符、命令未注册或这类实体已有编辑命令时返回 false。
    virtual bool registerEntityEditor(DM::EntityType type, const QString& commandId) = 0;

    /// @brief 登记某类实体的属性编辑命令（见 CommandRegistry::registerPropertyEditor）。
    /// @param commandId 必须在本扩展的命名空间内，且已注册为即时命令或交互命令；命令注销时登记随之删除
    /// @return 命名空间不符、命令未注册或这类实体已有属性编辑命令时返回 false。
    virtual bool registerPropertyEditor(DM::EntityType type, const QString& commandId) = 0;

    /// @brief 登记一个自定义实体类（RENDER_PLAN.md 第 4.8.2 节），扩展关闭时注销。
    /// @details T 派生自 DmCustomEntity，用 TYPESYSTEM_SOURCE_NAMED 注册类型，类名必须在本扩展的命名空间内
    ///          （如 "ext.pipe.PipeSegment"）。读盘按类名找这个类；没有登记的类读成代理实体
    /// @param proxyFlags 本扩展不在、实体读成代理时允许的操作，随图纸存
    /// @return 类名不在本扩展命名空间内或注册表拒绝（同名已登记、不能建实例）时返回 false。
    template <typename T>
    bool registerEntityClass(DmProxyFlags proxyFlags)
    {
        const std::string_view id = extensionId();
        return registerEntityClass(DmCustomEntityRegistry::describe<T>(
            proxyFlags, QString::fromUtf8(id.data(), static_cast<qsizetype>(id.size()))));
    }

    /// @brief 登记一个自定义实体类，见模板重载；entityClass 一般由 DmCustomEntityRegistry::describe 得出
    virtual bool registerEntityClass(const DmCustomEntityClass& entityClass) = 0;

    /// @brief 按类名登记本扩展某个自定义实体类的双击编辑命令（见 CommandRegistry::registerEntityEditor）。
    /// @return 类名或命令不在本扩展命名空间内、命令未注册为交互命令或这个类已有编辑命令时返回 false。
    virtual bool registerEntityEditor(const QString& className, const QString& commandId) = 0;

    /// @brief 按类名登记本扩展某个自定义实体类的属性编辑命令（见 CommandRegistry::registerPropertyEditor）。
    /// @return 类名或命令不在本扩展命名空间内、命令未注册或这个类已有属性编辑命令时返回 false。
    virtual bool registerPropertyEditor(const QString& className, const QString& commandId) = 0;

    /// @brief 按命令 ID 启动命令（任意已注册命令，不限本扩展）。
    /// @return 命令未注册时返回 false。
    virtual bool activateCommand(const QString& commandId) = 0;

    /// @brief 订阅活动文档切换事件（扩展 Shutdown 后自动退订）。
    /// @param handler 事件回调
    /// @return 订阅句柄；宿主无事件总线或回调为空时返回 kInvalidEventSubscriptionId
    virtual EventSubscriptionId onActiveDocumentChanged(
        std::function<void(const ActiveDocumentChangedEvent&)> handler) = 0;

    /// @brief 订阅选区变化事件（扩展 Shutdown 后自动退订）。
    /// @param handler 事件回调
    /// @return 订阅句柄；宿主无事件总线或回调为空时返回 kInvalidEventSubscriptionId
    virtual EventSubscriptionId onSelectionChanged(
        std::function<void(const SelectionChangedEvent&)> handler) = 0;

    /// @brief 订阅文档撤销/重做历史变化事件（扩展 Shutdown 后自动退订）。
    /// @param handler 事件回调
    /// @return 订阅句柄；宿主无事件总线或回调为空时返回 kInvalidEventSubscriptionId
    virtual EventSubscriptionId onDocumentHistoryChanged(
        std::function<void(const DocumentHistoryChangedEvent&)> handler) = 0;

    /// @brief 订阅文档关闭事件（扩展 Shutdown 后自动退订）。
    /// @param handler 事件回调
    /// @return 订阅句柄；宿主无事件总线或回调为空时返回 kInvalidEventSubscriptionId
    virtual EventSubscriptionId onDocumentClosing(
        std::function<void(const DocumentClosingEvent&)> handler) = 0;

    /// @brief 订阅新建文档完成事件（扩展 Shutdown 后自动退订）。
    /// @param handler 事件回调
    /// @return 订阅句柄；宿主无事件总线或回调为空时返回 kInvalidEventSubscriptionId
    virtual EventSubscriptionId onDocumentCreated(
        std::function<void(const DocumentCreatedEvent&)> handler) = 0;

    /// @brief 订阅打开文档成功事件（扩展 Shutdown 后自动退订）。
    /// @param handler 事件回调
    /// @return 订阅句柄；宿主无事件总线或回调为空时返回 kInvalidEventSubscriptionId
    virtual EventSubscriptionId onDocumentOpened(
        std::function<void(const DocumentOpenedEvent&)> handler) = 0;

    /// @brief 订阅文档保存成功事件（扩展 Shutdown 后自动退订）。
    /// @param handler 事件回调
    /// @return 订阅句柄；宿主无事件总线或回调为空时返回 kInvalidEventSubscriptionId
    virtual EventSubscriptionId onDocumentSaved(
        std::function<void(const DocumentSavedEvent&)> handler) = 0;

    /// @brief 订阅文档已关闭事件（扩展 Shutdown 后自动退订）。
    /// @param handler 事件回调
    /// @return 订阅句柄；宿主无事件总线或回调为空时返回 kInvalidEventSubscriptionId
    virtual EventSubscriptionId onDocumentClosed(
        std::function<void(const DocumentClosedEvent&)> handler) = 0;

    /// @brief 订阅跨文档实体/符号表变更聚合事件（扩展 Shutdown 后自动退订）。
    /// @param handler 事件回调
    /// @return 订阅句柄；宿主无事件总线或回调为空时返回 kInvalidEventSubscriptionId
    virtual EventSubscriptionId onDocumentChanged(
        std::function<void(const DocumentChangedEvent&)> handler) = 0;

    /// @brief 订阅文档活动编辑空间变化事件（扩展 Shutdown 后自动退订）。
    /// @param handler 事件回调
    /// @return 订阅句柄；宿主无事件总线或回调为空时返回 kInvalidEventSubscriptionId
    virtual EventSubscriptionId onActiveSpaceChanged(
        std::function<void(const ActiveSpaceChangedEvent&)> handler) = 0;

    /// @brief 订阅命令即将启动事件（扩展 Shutdown 后自动退订）。
    /// @param handler 事件回调
    /// @return 订阅句柄；宿主无事件总线或回调为空时返回 kInvalidEventSubscriptionId
    virtual EventSubscriptionId onCommandStarting(
        std::function<void(const CommandStartingEvent&)> handler) = 0;

    /// @brief 订阅命令已结束事件（扩展 Shutdown 后自动退订）。
    /// @param handler 事件回调
    /// @return 订阅句柄；宿主无事件总线或回调为空时返回 kInvalidEventSubscriptionId
    virtual EventSubscriptionId onCommandEnded(
        std::function<void(const CommandEndedEvent&)> handler) = 0;
};

#endif  // IEXTENSIONCONTEXT_H
