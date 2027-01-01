/*
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

/// @file TestEventPlugin.cpp
/// @brief 测试专用 ABI v5 插件 DLL：用于验证只读事件投影、字符串寿命与卸载自动退订

#include "YiCadPluginSdk.h"

#include <string>

namespace
{

constexpr const char* kPluginId = "com.yicad.test.events";
constexpr const char* kRuntimeSubCommandId = "event.runtime-sub";

class TestEventPlugin final
{
public:
    bool initialize(const YiCadHostApi* api, YiCadPluginApi* plugin) noexcept
    {
        yicad::plugin::Host host(api);
        if (!host || plugin == nullptr || !host.hasEventApi())
        {
            return false;
        }
        m_host = host;
        plugin->pluginId = kPluginId;
        plugin->pluginName = "YiCAD Test Event Plugin";
        plugin->pluginVersion = "1.0.0";

        // 订阅全部 6 类只读事件；shutdown() 刻意不主动退订以验证宿主强制自动退订。
        if (m_host.subscribeEvents(
                kPluginId,
                YICAD_EVENT_MASK_ALL,
                &TestEventPlugin::onEvent,
                this,
                m_initSub) != YICAD_EVENT_SUCCESS)
        {
            return false;
        }

        return m_host.registerCommand(
            kPluginId,
            kRuntimeSubCommandId,
            "Toggle runtime event subscription",
            &TestEventPlugin::toggleRuntimeSub,
            this);
    }

    void shutdown() noexcept
    {
        m_runtimeSub = yicad::plugin::EventSubscription{};
        // 故意保留 m_initSub 的底层句柄（通过不清空，或让测试宿主在 shutdown 前先卸载）
        // 注意：m_initSub 在 DLL 卸载后才析构于全局静态期，因此这里释放本地指针但
        // 仅验证宿主 detachPluginEvents() 已经提前使事件失效；为避免卸载后调用宿主，
        // 在 shutdown 期间仍处于宿主存活期，通过直接置空内部指针不调退订函数——
        // 实际上若直接调 m_initSub.unsubscribe() 会掩盖自动退订测试，所以此处只重置 Host。
        m_host = yicad::plugin::Host{};
    }

private:
    static void YICAD_PLUGIN_CALL toggleRuntimeSub(void* userData) noexcept
    {
        yicad::plugin::invokeNoexcept([&]() {
            auto* self = static_cast<TestEventPlugin*>(userData);
            if (self == nullptr)
            {
                return;
            }
            if (self->m_runtimeSub)
            {
                self->m_runtimeSub.unsubscribe();
                self->m_host.message("RUNTIME_SUB:OFF");
                return;
            }
            const YiCadEventResult result = self->m_host.subscribeEvents(
                kPluginId,
                YICAD_EVENT_MASK_DOCUMENT_SAVED,
                &TestEventPlugin::onRuntimeSaved,
                self,
                self->m_runtimeSub);
            if (result == YICAD_EVENT_SUCCESS)
            {
                self->m_host.message("RUNTIME_SUB:ON");
            }
            else
            {
                self->m_host.message("RUNTIME_SUB:FAIL");
            }
        });
    }

    static void YICAD_PLUGIN_CALL onRuntimeSaved(
        const YiCadEventDataV5* event,
        void* userData) noexcept
    {
        yicad::plugin::invokeNoexcept([&]() {
            auto* self = static_cast<TestEventPlugin*>(userData);
            if (self == nullptr || event == nullptr ||
                event->kind != YICAD_EVENT_DOCUMENT_SAVED)
            {
                return;
            }
            const std::string path =
                yicad::plugin::copyString(event->payload.documentSaved.filePath);
            const std::string msg = "RUNTIME_SAVED:" + path;
            self->m_host.message(msg.c_str());
        });
    }

    static void YICAD_PLUGIN_CALL onEvent(
        const YiCadEventDataV5* event,
        void* userData) noexcept
    {
        yicad::plugin::invokeNoexcept([&]() {
            auto* self = static_cast<TestEventPlugin*>(userData);
            if (self == nullptr || event == nullptr ||
                event->abiVersion != YICAD_PLUGIN_ABI_V5)
            {
                return;
            }

            std::string line;
            switch (event->kind)
            {
            case YICAD_EVENT_DOCUMENT_OPENED:
            {
                const auto& p = event->payload.documentOpened;
                // 读取文档资源名以验证 readApi 的 scratch 不会覆盖 filePath 视图
                const auto doc = self->m_host.document(p.document);
                const auto layerCount = doc ? doc.layers().size() : 0U;
                line = "OPENED:doc=" + std::string(p.document != nullptr ? "1" : "0") +
                       ":layers=" + std::to_string(layerCount) +
                       ":path=" + yicad::plugin::copyString(p.filePath);
                break;
            }
            case YICAD_EVENT_ACTIVE_DOCUMENT_CHANGED:
            {
                const auto& p = event->payload.activeDocumentChanged;
                line = "ACTIVE:prev=" + std::string(p.previousDocument != nullptr ? "1" : "0") +
                       ":doc=" + std::string(p.document != nullptr ? "1" : "0");
                break;
            }
            case YICAD_EVENT_DOCUMENT_CLOSING:
            {
                const auto& p = event->payload.documentClosing;
                auto doc = self->m_host.document(p.document);
                const bool canRead = doc && !doc.layers().empty();
                const bool canWrite = doc && doc.addLine(0.0, 0.0, 10.0, 0.0);
                line = "CLOSING:doc=" + std::string(p.document != nullptr ? "1" : "0") +
                       ":read=" + std::string(canRead ? "1" : "0") +
                       ":write=" + std::string(canWrite ? "1" : "0");
                break;
            }
            case YICAD_EVENT_DOCUMENT_SAVED:
            {
                const auto& p = event->payload.documentSaved;
                const auto doc = self->m_host.document(p.document);
                const auto layerCount = doc ? doc.layers().size() : 0U;
                line = "SAVED:auto=" + std::to_string(p.isAutoSave) +
                       ":doc=" + std::string(p.document != nullptr ? "1" : "0") +
                       ":layers=" + std::to_string(layerCount) +
                       ":path=" + yicad::plugin::copyString(p.filePath);
                break;
            }
            case YICAD_EVENT_SELECTION_CHANGED:
            {
                const auto& p = event->payload.selectionChanged;
                line = "SELECTION:reason=" + std::to_string(p.reason) +
                       ":doc=" + std::string(p.document != nullptr ? "1" : "0") +
                       ":count=" + std::to_string(p.selectedCount);
                break;
            }
            case YICAD_EVENT_COMMAND_ENDED:
            {
                const auto& p = event->payload.commandEnded;
                const auto doc = self->m_host.document(p.document);
                const auto layerCount = doc ? doc.layers().size() : 0U;
                line = "CMD_ENDED:kind=" + std::to_string(p.kind) +
                       ":outcome=" + std::to_string(p.outcome) +
                       ":doc=" + std::string(p.document != nullptr ? "1" : "0") +
                       ":layers=" + std::to_string(layerCount) +
                       ":id=" + yicad::plugin::copyString(p.commandId);
                break;
            }
            default:
                line = "UNKNOWN";
                break;
            }
            self->m_host.message(line.c_str());
        });
    }

    yicad::plugin::Host m_host;
    yicad::plugin::EventSubscription m_initSub;
    yicad::plugin::EventSubscription m_runtimeSub;
};

TestEventPlugin g_plugin;

} // namespace

YICAD_PLUGIN_EXPORT uint32_t YICAD_PLUGIN_CALL
yicad_plugin_get_abi_version(void)
{
    return YICAD_PLUGIN_ABI_V5;
}

YICAD_PLUGIN_EXPORT YiCadResult YICAD_PLUGIN_CALL
yicad_plugin_init(const YiCadHostApi* host, YiCadPluginApi* plugin)
{
    return yicad::plugin::invokeNoexcept<YiCadResult>([&]() {
        return g_plugin.initialize(host, plugin)
            ? YICAD_SUCCESS
            : YICAD_FAILURE;
    }, YICAD_FAILURE);
}

YICAD_PLUGIN_EXPORT void YICAD_PLUGIN_CALL
yicad_plugin_shutdown(void)
{
    yicad::plugin::invokeNoexcept([&]() { g_plugin.shutdown(); });
}
