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

/// @file test_plugin_events.cpp
/// @brief 外部 C ABI 插件只读领域事件投影（纯 ABI v5，不兼容 v4）单元测试

#include <gtest/gtest.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <QMdiArea>
#include <QSet>
#include <QStringList>
#include <QTemporaryDir>
#include <QWidget>

#include "AppEventBus.h"
#include "DmDocument.h"
#include "DmLine.h"
#include "DocumentLifecycleCoordinator.h"
#include "DraftingSettings.h"
#include "EntityTable.h"
#include "HostApi.h"
#include "IDocumentManager.h"
#include "PluginManager.h"
#include "PluginRegistry.h"
#include "SelectionSet.h"
#include "UITabDrawWidget.h"
#include "YiCadPluginSdk.h"

#ifndef YICAD_DXF_PLUGIN_DLL
#error "test_plugin_events.cpp 需要 YICAD_DXF_PLUGIN_DLL"
#endif
#ifndef YICAD_DEMO_PLUGIN_DLL
#error "test_plugin_events.cpp 需要 YICAD_DEMO_PLUGIN_DLL"
#endif
#ifndef YICAD_TEST_EVENT_PLUGIN_DLL
#error "test_plugin_events.cpp 需要 YICAD_TEST_EVENT_PLUGIN_DLL"
#endif

namespace
{

class EventTestHostContext final : public PluginHostContext
{
public:
    void showPluginMessage(const QString& message) override
    {
        messages.append(message);
    }

    DmDocument* currentDocument() const noexcept override
    {
        return current;
    }

    bool isDocumentOpen(const DmDocument* document) const noexcept override
    {
        return open.contains(document);
    }

    GuiDocumentView* documentView(const DmDocument*) const noexcept override
    {
        return nullptr;
    }

    QStringList messages;
    DmDocument* current = nullptr;
    QSet<const DmDocument*> open;
};

struct RecordedEvent
{
    YiCadEventKind kind = YICAD_EVENT_NONE;
    YiCadDocumentHandle document = nullptr;
    YiCadDocumentHandle previousDocument = nullptr;
    uint32_t isAutoSave = 0;
    YiCadSelectionChangeReason reason = YICAD_SELECTION_REASON_PROGRAMMATIC;
    uint32_t selectedCount = 0;
    YiCadCommandKind commandKind = YICAD_COMMAND_KIND_NONE;
    YiCadCommandFinishOutcome outcome = YICAD_COMMAND_OUTCOME_COMPLETED;
    std::string text;
};

struct EventRecorder
{
    std::vector<RecordedEvent> events;
    std::function<void(const YiCadEventDataV5&)> hook;

    static void YICAD_PLUGIN_CALL callback(
        const YiCadEventDataV5* event,
        void* userData)
    {
        auto* self = static_cast<EventRecorder*>(userData);
        if (self == nullptr || event == nullptr)
        {
            return;
        }
        RecordedEvent rec;
        rec.kind = event->kind;
        switch (event->kind)
        {
        case YICAD_EVENT_DOCUMENT_OPENED:
            rec.document = event->payload.documentOpened.document;
            rec.text = yicad::plugin::copyString(event->payload.documentOpened.filePath);
            break;
        case YICAD_EVENT_ACTIVE_DOCUMENT_CHANGED:
            rec.previousDocument = event->payload.activeDocumentChanged.previousDocument;
            rec.document = event->payload.activeDocumentChanged.document;
            break;
        case YICAD_EVENT_DOCUMENT_CLOSING:
            rec.document = event->payload.documentClosing.document;
            break;
        case YICAD_EVENT_DOCUMENT_SAVED:
            rec.isAutoSave = event->payload.documentSaved.isAutoSave;
            rec.document = event->payload.documentSaved.document;
            rec.text = yicad::plugin::copyString(event->payload.documentSaved.filePath);
            break;
        case YICAD_EVENT_SELECTION_CHANGED:
            rec.reason = event->payload.selectionChanged.reason;
            rec.document = event->payload.selectionChanged.document;
            rec.selectedCount = event->payload.selectionChanged.selectedCount;
            break;
        case YICAD_EVENT_COMMAND_ENDED:
            rec.commandKind = event->payload.commandEnded.kind;
            rec.outcome = event->payload.commandEnded.outcome;
            rec.document = event->payload.commandEnded.document;
            rec.text = yicad::plugin::copyString(event->payload.commandEnded.commandId);
            break;
        default:
            break;
        }
        self->events.push_back(std::move(rec));
        if (self->hook)
        {
            self->hook(*event);
        }
    }
};

void YICAD_PLUGIN_CALL dummyPluginCommand(void*) noexcept {}

void commitFakePlugin(PluginRegistry& registry, const QString& pluginId)
{
    ASSERT_TRUE(registry.beginRegistration());
    ASSERT_TRUE(registry.stageCommand(
        pluginId, QStringLiteral("noop"), QStringLiteral("Noop"),
        &dummyPluginCommand, nullptr));
    PluginRecord record;
    record.pluginId = pluginId;
    record.pluginName = pluginId;
    record.pluginVersion = QStringLiteral("1.0.0");
    ASSERT_TRUE(registry.commitRegistration(record));
}

void writePluginManifest(const QDir& dir, const QString& name, const QString& dllPath)
{
    QFile file(dir.filePath(name));
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plugin dll=\"%1\"/>\n")
                   .arg(dllPath)
                   .toUtf8());
    file.close();
}

class StubDocumentManager final : public IDocumentManager
{
public:
    DmDocument* currentDocument() const override { return nullptr; }
    GuiDocumentView* currentDocumentView() const override { return nullptr; }
    ICommandHost* currentCommandHost() const override { return nullptr; }
    ICommandHost* commandHost(const GuiDocumentView*) const override { return nullptr; }
    std::vector<DmDocument*> documents() const override { return {}; }
    std::vector<GuiDocumentView*> documentViews() const override { return {}; }
    SelectionSet* selection(const DmDocument*) const override { return nullptr; }
    void newDocument() override {}
    void openDocument() override {}
    void saveDocument() override {}
    void saveDocumentAs() override {}
    void exportImage() override {}
    QString untitledDocumentName(const DmDocument*) const override { return {}; }
};

void addLineEntity(DmDocument& doc, double x2)
{
    auto* line = new DmLine(nullptr, GePoint3d(0.0, 0.0, 0.0), GePoint3d(x2, 0.0, 0.0));
    line->setDocument(&doc);
    line->update();
    ASSERT_TRUE(doc.activeSpace()->add_direct(line));
}

} // namespace

TEST(PluginEventsTest, AbiV5布局与拒绝V4约束)
{
    EXPECT_EQ(YICAD_PLUGIN_ABI_MIN_VERSION, YICAD_PLUGIN_ABI_V5);
    EXPECT_EQ(YICAD_PLUGIN_ABI_MAX_VERSION, YICAD_PLUGIN_ABI_V5);
    EXPECT_EQ(YICAD_PLUGIN_ABI_VERSION, YICAD_PLUGIN_ABI_V5);
    EXPECT_EQ(sizeof(YiCadColorData), 8u);
    EXPECT_EQ(alignof(YiCadColorData), 1u);
    EXPECT_EQ(sizeof(YiCadHandle), 8u);
    EXPECT_EQ(sizeof(YiCadHostApi), YICAD_HOST_API_V5_SIZE);
    EXPECT_EQ(sizeof(YiCadEventApiV5), YICAD_EVENT_API_V5_SIZE);

    EventTestHostContext ctx;
    PluginRegistry registry;
    AppEventBus bus;
    HostApi hostApi(ctx, registry, &bus);
    const YiCadHostApi* raw = hostApi.api();
    ASSERT_NE(raw, nullptr);
    EXPECT_EQ(raw->abiVersion, YICAD_PLUGIN_ABI_V5);
    EXPECT_EQ(raw->structSize, YICAD_HOST_API_V5_SIZE);
    ASSERT_NE(raw->eventApi, nullptr);

    // 模拟 v4 宿主表视图：纯 ABI v5 SDK 必须拒绝
    YiCadHostApi v4View = *raw;
    v4View.abiVersion = YICAD_PLUGIN_ABI_V4;
    v4View.eventApi = nullptr;
    yicad::plugin::Host v4Host(&v4View);
    EXPECT_FALSE(static_cast<bool>(v4Host));
    EXPECT_FALSE(v4Host.hasEventApi());
    yicad::plugin::EventSubscription sub;
    EXPECT_EQ(
        v4Host.subscribeEvents("com.test.v4", YICAD_EVENT_MASK_ALL, &EventRecorder::callback, nullptr, sub),
        YICAD_EVENT_ERROR_UNAVAILABLE);
    EXPECT_FALSE(sub);

    yicad::plugin::Host v5Host(raw);
    EXPECT_TRUE(static_cast<bool>(v5Host));
    EXPECT_TRUE(v5Host.hasEventApi());
}

TEST(PluginEventsTest, 订阅与退订参数校验及错误诊断)
{
    EventTestHostContext ctx;
    PluginRegistry registry;
    HostApi hostApi(ctx, registry, nullptr); // 无总线
    const YiCadHostApi* raw = hostApi.api();
    ASSERT_NE(raw, nullptr);
    yicad::plugin::Host host(raw);
    EventRecorder recorder;
    yicad::plugin::EventSubscription sub;

    // 1. 未绑定事件总线
    EXPECT_EQ(
        host.subscribeEvents("com.test.p", YICAD_EVENT_MASK_ALL, &EventRecorder::callback, &recorder, sub),
        YICAD_EVENT_ERROR_UNAVAILABLE);
    EXPECT_FALSE(host.eventLastError().empty());

    // 2. 绑定总线后测试未知插件、非法参数、非法句柄
    AppEventBus bus;
    hostApi.setEventBus(&bus);
    commitFakePlugin(registry, QStringLiteral("com.test.valid"));

    EXPECT_EQ(
        host.subscribeEvents("com.test.unknown", YICAD_EVENT_MASK_ALL, &EventRecorder::callback, &recorder, sub),
        YICAD_EVENT_ERROR_UNKNOWN_PLUGIN);
    EXPECT_FALSE(host.eventLastError().empty());

    EXPECT_EQ(
        host.subscribeEvents("com.test.valid", 0, &EventRecorder::callback, &recorder, sub),
        YICAD_EVENT_ERROR_INVALID_ARGUMENT);
    EXPECT_EQ(
        host.subscribeEvents("com.test.valid", UINT64_C(1) << 40, &EventRecorder::callback, &recorder, sub),
        YICAD_EVENT_ERROR_INVALID_ARGUMENT);
    EXPECT_EQ(
        host.subscribeEvents("com.test.valid", YICAD_EVENT_MASK_ALL, nullptr, &recorder, sub),
        YICAD_EVENT_ERROR_INVALID_ARGUMENT);
    EXPECT_EQ(
        host.subscribeEvents("", YICAD_EVENT_MASK_ALL, &EventRecorder::callback, &recorder, sub),
        YICAD_EVENT_ERROR_INVALID_ARGUMENT);

    // 底层结构体版本与尺寸校验
    YiCadEventSubscriptionHandle rawHandle = nullptr;
    YiCadEventSubscriptionV5 badReq{};
    badReq.structSize = YICAD_EVENT_SUBSCRIPTION_V5_MIN_SIZE - 1;
    badReq.abiVersion = YICAD_PLUGIN_ABI_V5;
    badReq.eventMask = YICAD_EVENT_MASK_DOCUMENT_OPENED;
    badReq.callback = &EventRecorder::callback;
    EXPECT_EQ(raw->eventApi->subscribeEvents("com.test.valid", &badReq, &rawHandle),
              YICAD_EVENT_ERROR_INVALID_ARGUMENT);
    EXPECT_EQ(rawHandle, nullptr);

    badReq.structSize = YICAD_EVENT_SUBSCRIPTION_V5_MIN_SIZE;
    badReq.abiVersion = YICAD_PLUGIN_ABI_V4;
    EXPECT_EQ(raw->eventApi->subscribeEvents("com.test.valid", &badReq, &rawHandle),
              YICAD_EVENT_ERROR_INVALID_ARGUMENT);

    // 非法句柄退订
    EXPECT_EQ(raw->eventApi->unsubscribeEvents(nullptr), YICAD_EVENT_ERROR_INVALID_HANDLE);
    EXPECT_EQ(raw->eventApi->unsubscribeEvents(reinterpret_cast<YiCadEventSubscriptionHandle>(0xDEAD)),
              YICAD_EVENT_ERROR_INVALID_HANDLE);

    // 正常订阅 + 重复退订 + RAII 退订
    YiCadEventSubscriptionHandle manualHandle = nullptr;
    badReq.abiVersion = YICAD_PLUGIN_ABI_V5;
    ASSERT_EQ(raw->eventApi->subscribeEvents("com.test.valid", &badReq, &manualHandle),
              YICAD_EVENT_SUCCESS);
    ASSERT_NE(manualHandle, nullptr);
    EXPECT_EQ(hostApi.activeEventSubscriptionCount(QStringLiteral("com.test.valid")), 1u);
    EXPECT_EQ(raw->eventApi->unsubscribeEvents(manualHandle), YICAD_EVENT_SUCCESS);
    EXPECT_EQ(raw->eventApi->unsubscribeEvents(manualHandle), YICAD_EVENT_ERROR_INVALID_HANDLE);
    EXPECT_EQ(hostApi.activeEventSubscriptionCount(QStringLiteral("com.test.valid")), 0u);

    {
        yicad::plugin::EventSubscription scoped;
        ASSERT_EQ(
            host.subscribeEvents("com.test.valid", YICAD_EVENT_MASK_DOCUMENT_SAVED, &EventRecorder::callback, &recorder, scoped),
            YICAD_EVENT_SUCCESS);
        EXPECT_TRUE(static_cast<bool>(scoped));
        EXPECT_EQ(hostApi.activeEventSubscriptionCount(), 1u);
    }
    EXPECT_EQ(hostApi.activeEventSubscriptionCount(), 0u);
}

TEST(PluginEventsTest, 六类事件到达与掩码过滤及非投影事件隔离)
{
    EventTestHostContext ctx;
    PluginRegistry registry;
    AppEventBus bus;
    HostApi hostApi(ctx, registry, &bus);
    commitFakePlugin(registry, QStringLiteral("com.test.events"));
    yicad::plugin::Host host(hostApi.api());

    DmDocument doc1;
    DmDocument doc2;
    addLineEntity(doc1, 10.0);
    addLineEntity(doc1, 20.0);
    ctx.open.insert(&doc1);
    ctx.open.insert(&doc2);
    ctx.current = &doc1;

    SelectionSet sel1(doc1);
    std::vector<DmEntity*> entities;
    for (DmEntity* e : *doc1.activeSpace())
    {
        entities.push_back(e);
    }
    ASSERT_EQ(entities.size(), 2u);
    sel1.add(entities[0]);
    sel1.add(entities[1]);

    EventRecorder allRec;
    EventRecorder cmdOnlyRec;
    yicad::plugin::EventSubscription allSub;
    yicad::plugin::EventSubscription cmdSub;
    ASSERT_EQ(host.subscribeEvents("com.test.events", YICAD_EVENT_MASK_ALL, &EventRecorder::callback, &allRec, allSub),
              YICAD_EVENT_SUCCESS);
    ASSERT_EQ(host.subscribeEvents("com.test.events", YICAD_EVENT_MASK_COMMAND_ENDED, &EventRecorder::callback, &cmdOnlyRec, cmdSub),
              YICAD_EVENT_SUCCESS);

    // 回调内调用 readApi 验证局部 UTF-8 缓冲不被覆盖
    allRec.hook = [&](const YiCadEventDataV5& ev) {
        if (ev.kind == YICAD_EVENT_DOCUMENT_OPENED)
        {
            const auto d = host.document(ev.payload.documentOpened.document);
            EXPECT_FALSE(d.layers().empty());
            EXPECT_EQ(yicad::plugin::copyString(ev.payload.documentOpened.filePath),
                      "C:/图纸/测试.dxf");
        }
        else if (ev.kind == YICAD_EVENT_COMMAND_ENDED &&
                 ev.payload.commandEnded.document != nullptr)
        {
            const auto d = host.document(ev.payload.commandEnded.document);
            EXPECT_FALSE(d.layers().empty());
            EXPECT_EQ(yicad::plugin::copyString(ev.payload.commandEnded.commandId),
                      "ext.draw.line");
        }
    };

    // 发布 6 类可投影事件
    bus.publish(DocumentOpenedEvent{&doc1, QStringLiteral("C:/图纸/测试.dxf")});
    bus.publish(ActiveDocumentChangedEvent{&doc1, &doc2, nullptr, nullptr, nullptr});
    bus.publish(DocumentSavedEvent{&doc1, QStringLiteral("C:/图纸/保存.ycd"), false});
    bus.publish(DocumentSavedEvent{&doc1, QStringLiteral("C:/图纸/自动.ycd"), true});
    bus.publish(SelectionChangedEvent{&doc1, &sel1, SelectionChangeReason::UserIdle, nullptr, nullptr});
    bus.publish(SelectionChangedEvent{&doc1, &sel1, SelectionChangeReason::SpaceChanged, nullptr, nullptr});
    bus.publish(CommandEndedEvent{&doc1, nullptr, QStringLiteral("ext.draw.line"),
                                  CommandKind::Exclusive, CommandFinishOutcome::Completed});
    bus.publish(CommandEndedEvent{nullptr, nullptr, QStringLiteral("ext.file.new"),
                                  CommandKind::Instant, CommandFinishOutcome::Failed});
    bus.publish(DocumentClosingEvent{&doc2});

    // 发布非投影事件：外部插件不应收到任何回调
    bus.publish(DocumentCreatedEvent{&doc1});
    bus.publish(DocumentClosedEvent{&doc2});
    bus.publish(DocumentChangedEvent{&doc1, nullptr});
    bus.publish(DocumentHistoryChangedEvent{&doc1});
    bus.publish(ActiveSpaceChangedEvent{&doc1, nullptr});
    bus.publish(CommandStartingEvent{&doc1, nullptr, QStringLiteral("ext.draw.line"), CommandKind::Exclusive});
    bus.publish(DraftingSettingsChangedEvent{});

    ASSERT_EQ(allRec.events.size(), 9u);
    EXPECT_EQ(allRec.events[0].kind, YICAD_EVENT_DOCUMENT_OPENED);
    EXPECT_EQ(allRec.events[0].text, "C:/图纸/测试.dxf");
    EXPECT_EQ(allRec.events[1].kind, YICAD_EVENT_ACTIVE_DOCUMENT_CHANGED);
    EXPECT_EQ(allRec.events[1].previousDocument, hostApi.documentHandle(&doc1));
    EXPECT_EQ(allRec.events[1].document, hostApi.documentHandle(&doc2));
    EXPECT_EQ(allRec.events[2].kind, YICAD_EVENT_DOCUMENT_SAVED);
    EXPECT_EQ(allRec.events[2].isAutoSave, 0u);
    EXPECT_EQ(allRec.events[2].text, "C:/图纸/保存.ycd");
    EXPECT_EQ(allRec.events[3].isAutoSave, 1u);
    EXPECT_EQ(allRec.events[4].kind, YICAD_EVENT_SELECTION_CHANGED);
    EXPECT_EQ(allRec.events[4].reason, YICAD_SELECTION_REASON_USER_IDLE);
    EXPECT_EQ(allRec.events[4].selectedCount, 2u);
    EXPECT_EQ(allRec.events[5].reason, YICAD_SELECTION_REASON_SPACE_CHANGED);
    EXPECT_EQ(allRec.events[6].kind, YICAD_EVENT_COMMAND_ENDED);
    EXPECT_EQ(allRec.events[6].commandKind, YICAD_COMMAND_KIND_EXCLUSIVE);
    EXPECT_EQ(allRec.events[6].outcome, YICAD_COMMAND_OUTCOME_COMPLETED);
    EXPECT_EQ(allRec.events[6].text, "ext.draw.line");
    EXPECT_EQ(allRec.events[7].document, nullptr);
    EXPECT_EQ(allRec.events[7].commandKind, YICAD_COMMAND_KIND_INSTANT);
    EXPECT_EQ(allRec.events[7].outcome, YICAD_COMMAND_OUTCOME_FAILED);
    EXPECT_EQ(allRec.events[8].kind, YICAD_EVENT_DOCUMENT_CLOSING);
    EXPECT_EQ(allRec.events[8].document, hostApi.documentHandle(&doc2));

    // 掩码过滤：仅订阅 CommandEnded 的监听器只收到 2 条
    ASSERT_EQ(cmdOnlyRec.events.size(), 2u);
    EXPECT_EQ(cmdOnlyRec.events[0].text, "ext.draw.line");
    EXPECT_EQ(cmdOnlyRec.events[1].text, "ext.file.new");
}

TEST(PluginEventsTest, 文档句柄校验与关闭期写保护)
{
    EventTestHostContext ctx;
    PluginRegistry registry;
    AppEventBus bus;
    HostApi hostApi(ctx, registry, &bus);
    commitFakePlugin(registry, QStringLiteral("com.test.handles"));
    yicad::plugin::Host host(hostApi.api());

    DmDocument openDoc;
    DmDocument closedDoc;
    ctx.open.insert(&openDoc);

    const YiCadDocumentHandle openHandle = hostApi.documentHandle(&openDoc);
    ASSERT_NE(openHandle, nullptr);
    EXPECT_NE(openHandle, static_cast<void*>(&openDoc)) << "不得把裸 DmDocument* 暴露给插件";
    EXPECT_TRUE(hostApi.isDocumentHandleValid(openHandle));
    EXPECT_EQ(hostApi.documentHandle(&closedDoc), nullptr);

    EventRecorder rec;
    bool closingReadOk = false;
    bool closingAddBlocked = false;
    bool closingTxBlocked = false;
    bool closingImportBlocked = false;
    rec.hook = [&](const YiCadEventDataV5& ev) {
        if (ev.kind == YICAD_EVENT_DOCUMENT_CLOSING)
        {
            const auto doc = host.document(ev.payload.documentClosing.document);
            closingReadOk = doc && !doc.layers().empty();
            closingAddBlocked = !doc.addLine(0.0, 0.0, 5.0, 0.0);
            closingTxBlocked = !doc.beginTransaction("should-fail");
            closingImportBlocked = !doc.beginImport();
        }
    };

    yicad::plugin::EventSubscription sub;
    ASSERT_EQ(host.subscribeEvents("com.test.handles", YICAD_EVENT_MASK_ALL, &EventRecorder::callback, &rec, sub),
              YICAD_EVENT_SUCCESS);

    // 未打开文档的文档级事件应被丢弃
    bus.publish(DocumentOpenedEvent{&closedDoc, QStringLiteral("ghost.ycd")});
    bus.publish(DocumentSavedEvent{&closedDoc, QStringLiteral("ghost.ycd"), false});
    bus.publish(SelectionChangedEvent{&closedDoc, nullptr, SelectionChangeReason::Programmatic, nullptr, nullptr});
    bus.publish(DocumentClosingEvent{&closedDoc});
    EXPECT_TRUE(rec.events.empty());

    // ActiveDocumentChanged 中已关闭的 previousDocument 应映射为 nullptr
    bus.publish(ActiveDocumentChangedEvent{&closedDoc, &openDoc, nullptr, nullptr, nullptr});
    ASSERT_EQ(rec.events.size(), 1u);
    EXPECT_EQ(rec.events[0].previousDocument, nullptr);
    EXPECT_EQ(rec.events[0].document, openHandle);

    // DocumentClosing 期间允许只读查询，但拒绝写入/事务/导入
    bus.publish(DocumentClosingEvent{&openDoc});
    EXPECT_TRUE(closingReadOk);
    EXPECT_TRUE(closingAddBlocked);
    EXPECT_TRUE(closingTxBlocked);
    EXPECT_TRUE(closingImportBlocked);

    ctx.open.remove(&openDoc);
    EXPECT_FALSE(hostApi.isDocumentHandleValid(openHandle));
}

TEST(PluginEventsTest, 回调重入拦截关图卸载与自退订异常安全)
{
    EventTestHostContext ctx;
    PluginRegistry registry;
    AppEventBus bus;
    HostApi hostApi(ctx, registry, &bus);
    QTemporaryDir manifestDir;
    PluginManager manager(hostApi, registry, manifestDir.path());
    manager.loadAll();
    commitFakePlugin(registry, QStringLiteral("com.test.reentry"));
    yicad::plugin::Host host(hostApi.api());

    DmDocument doc;
    ctx.open.insert(&doc);

    // 接入 UITabDrawWidget 验证回调重入期 closeTab 被拦截
    QWidget hostWidget;
    QMdiArea mdiArea(&hostWidget);
    StubDocumentManager docMgr;
    DocumentLifecycleCoordinator lifecycle(bus);
    DraftingSettings drafting;
    UITabDrawWidget tabs(&hostWidget, docMgr, lifecycle, drafting);
    tabs.createTabDrawWidget(&mdiArea, nullptr, nullptr);
    tabs.setDocumentCloseGuard([&](const DmDocument* d) {
        return hostApi.checkDocumentCloseAllowed(d) == YICAD_EVENT_SUCCESS;
    });
    ASSERT_EQ(tabs.getTabDrawList()->size(), 1u);
    SingleTabDrawDataRibbon* initialTab = tabs.getTabDrawList()->front();

    EventRecorder rec1;
    EventRecorder rec2;
    yicad::plugin::EventSubscription sub1;
    yicad::plugin::EventSubscription sub2;
    yicad::plugin::EventSubscription subAddedInCallback;

    bool sawDispatching = false;
    YiCadEventResult closeGuardRes = YICAD_EVENT_SUCCESS;
    YiCadEventResult unloadGuardRes = YICAD_EVENT_SUCCESS;
    YiCadEventResult detachGuardRes = YICAD_EVENT_SUCCESS;
    YiCadEventResult tryShutdownRes = YICAD_EVENT_SUCCESS;
    int closeBlockedTabCount = 0;

    rec1.hook = [&](const YiCadEventDataV5&) {
        sawDispatching = hostApi.isDispatchingEvent();
        closeGuardRes = hostApi.checkDocumentCloseAllowed(&doc);
        unloadGuardRes = hostApi.checkPluginUnloadAllowed(QStringLiteral("com.test.reentry"));
        detachGuardRes = hostApi.detachPluginEvents(QStringLiteral("com.test.reentry"));
        tryShutdownRes = manager.tryShutdownAll();
        tabs.closeTab(initialTab);
        closeBlockedTabCount = static_cast<int>(tabs.getTabDrawList()->size());

        // 回调内退订自身并新增订阅，不应破坏派发迭代器
        sub1.unsubscribe();
        ASSERT_EQ(host.subscribeEvents("com.test.reentry", YICAD_EVENT_MASK_DOCUMENT_SAVED,
                                       &EventRecorder::callback, &rec2, subAddedInCallback),
                  YICAD_EVENT_SUCCESS);
        throw std::runtime_error("plugin callback exception should be isolated");
    };

    ASSERT_EQ(host.subscribeEvents("com.test.reentry", YICAD_EVENT_MASK_DOCUMENT_SAVED,
                                   &EventRecorder::callback, &rec1, sub1),
              YICAD_EVENT_SUCCESS);
    ASSERT_EQ(host.subscribeEvents("com.test.reentry", YICAD_EVENT_MASK_DOCUMENT_SAVED,
                                   &EventRecorder::callback, &rec2, sub2),
              YICAD_EVENT_SUCCESS);

    bus.publish(DocumentSavedEvent{&doc, QStringLiteral("reentry.ycd"), false});

    EXPECT_TRUE(sawDispatching);
    EXPECT_FALSE(hostApi.isDispatchingEvent()) << "回调抛异常后也应恢复派发深度";
    EXPECT_EQ(closeGuardRes, YICAD_EVENT_ERROR_REENTRANT_FORBIDDEN);
    EXPECT_EQ(unloadGuardRes, YICAD_EVENT_ERROR_REENTRANT_FORBIDDEN);
    EXPECT_EQ(detachGuardRes, YICAD_EVENT_ERROR_REENTRANT_FORBIDDEN);
    EXPECT_EQ(tryShutdownRes, YICAD_EVENT_ERROR_REENTRANT_FORBIDDEN);
    EXPECT_EQ(closeBlockedTabCount, 1) << "重入期 closeTab 应被守卫拦截";
    EXPECT_FALSE(manager.isShutdown());
    EXPECT_EQ(rec1.events.size(), 1u);
    EXPECT_EQ(rec2.events.size(), 1u) << "异常被隔离且后续订阅者仍收到事件";
    EXPECT_EQ(hostApi.activeEventSubscriptionCount(QStringLiteral("com.test.reentry")), 2u);

    // 派发结束后允许关闭文档与卸载插件
    EXPECT_EQ(hostApi.checkDocumentCloseAllowed(&doc), YICAD_EVENT_SUCCESS);
    EXPECT_EQ(manager.tryShutdownAll(), YICAD_EVENT_SUCCESS);
    EXPECT_TRUE(manager.isShutdown());
    tabs.setDocumentCloseGuard({});
}

TEST(PluginEventsTest, 真实V5插件加载与卸载自动退订)
{
    EventTestHostContext ctx;
    PluginRegistry registry;
    AppEventBus bus;
    HostApi hostApi(ctx, registry, &bus);
    QTemporaryDir manifestDir;
    ASSERT_TRUE(manifestDir.isValid());
    writePluginManifest(QDir(manifestDir.path()), QStringLiteral("dxf.xml"),
                        QStringLiteral(YICAD_DXF_PLUGIN_DLL));
    writePluginManifest(QDir(manifestDir.path()), QStringLiteral("demo.xml"),
                        QStringLiteral(YICAD_DEMO_PLUGIN_DLL));
    writePluginManifest(QDir(manifestDir.path()), QStringLiteral("events.xml"),
                        QStringLiteral(YICAD_TEST_EVENT_PLUGIN_DLL));

    PluginManager manager(hostApi, registry, manifestDir.path());
    manager.loadAll();

    ASSERT_TRUE(manager.isPluginActive(QStringLiteral("com.yicad.dxf")));
    ASSERT_TRUE(manager.isPluginActive(QStringLiteral("com.yicad.demo")));
    ASSERT_TRUE(manager.isPluginActive(QStringLiteral("com.yicad.test.events")));
    EXPECT_EQ(hostApi.activeEventSubscriptionCount(QStringLiteral("com.yicad.test.events")), 1u);

    // 验证 6 类事件真实到达 v5 插件 DLL，且回调内 readApi 不冲毁字符串
    DmDocument doc;
    addLineEntity(doc, 10.0);
    ctx.open.insert(&doc);
    ctx.current = &doc;
    SelectionSet sel(doc);
    for (DmEntity* e : *doc.activeSpace())
    {
        sel.add(e);
    }

    bus.publish(DocumentOpenedEvent{&doc, QStringLiteral("C:/工程/图纸.ycd")});
    bus.publish(ActiveDocumentChangedEvent{nullptr, &doc, nullptr, nullptr, &sel});
    bus.publish(DocumentSavedEvent{&doc, QStringLiteral("C:/工程/保存.ycd"), false});
    bus.publish(SelectionChangedEvent{&doc, &sel, SelectionChangeReason::UserIdle, nullptr, nullptr});
    bus.publish(CommandEndedEvent{&doc, nullptr, QStringLiteral("ext.draw.circle"),
                                  CommandKind::Exclusive, CommandFinishOutcome::Cancelled});
    bus.publish(DocumentClosingEvent{&doc});

    const QString joined = ctx.messages.join(QLatin1Char('\n'));
    EXPECT_TRUE(joined.contains(QStringLiteral("OPENED:doc=1:layers="))) << joined.toStdString();
    EXPECT_TRUE(joined.contains(QStringLiteral(":path=C:/工程/图纸.ycd"))) << joined.toStdString();
    EXPECT_TRUE(joined.contains(QStringLiteral("ACTIVE:prev=0:doc=1"))) << joined.toStdString();
    EXPECT_TRUE(joined.contains(QStringLiteral("SAVED:auto=0:doc=1:layers="))) << joined.toStdString();
    EXPECT_TRUE(joined.contains(QStringLiteral(":path=C:/工程/保存.ycd"))) << joined.toStdString();
    EXPECT_TRUE(joined.contains(QStringLiteral("SELECTION:reason=0:doc=1:count=1"))) << joined.toStdString();
    EXPECT_TRUE(joined.contains(QStringLiteral("CMD_ENDED:kind=1:outcome=1:doc=1:layers="))) << joined.toStdString();
    EXPECT_TRUE(joined.contains(QStringLiteral(":id=ext.draw.circle"))) << joined.toStdString();
    EXPECT_TRUE(joined.contains(QStringLiteral("CLOSING:doc=1:read=1:write=0"))) << joined.toStdString();

    // 验证运行期动态订阅命令
    ctx.messages.clear();
    ASSERT_TRUE(registry.executeCommand(QStringLiteral("com.yicad.test.events"),
                                        QStringLiteral("event.runtime-sub")));
    EXPECT_TRUE(ctx.messages.contains(QStringLiteral("RUNTIME_SUB:ON")));
    EXPECT_EQ(hostApi.activeEventSubscriptionCount(QStringLiteral("com.yicad.test.events")), 2u);
    bus.publish(DocumentSavedEvent{&doc, QStringLiteral("dynamic.ycd"), false});
    EXPECT_TRUE(ctx.messages.contains(QStringLiteral("RUNTIME_SAVED:dynamic.ycd")));

    // 验证注册事务暂存订阅回滚安全
    ASSERT_TRUE(registry.beginRegistration());
    YiCadEventSubscriptionV5 stagedReq{};
    stagedReq.structSize = YICAD_EVENT_SUBSCRIPTION_V5_MIN_SIZE;
    stagedReq.abiVersion = YICAD_PLUGIN_ABI_V5;
    stagedReq.eventMask = YICAD_EVENT_MASK_DOCUMENT_OPENED;
    stagedReq.callback = &EventRecorder::callback;
    YiCadEventSubscriptionHandle stagedHandle = nullptr;
    ASSERT_EQ(hostApi.api()->eventApi->subscribeEvents("com.yicad.staged", &stagedReq, &stagedHandle),
              YICAD_EVENT_SUCCESS);
    EXPECT_EQ(hostApi.activeEventSubscriptionCount(QStringLiteral("com.yicad.staged")), 1u);
    hostApi.rollbackStagedPluginEvents();
    registry.rollbackRegistration();
    EXPECT_EQ(hostApi.activeEventSubscriptionCount(QStringLiteral("com.yicad.staged")), 0u);

    // 卸载 DLL（m_initSub 刻意未在 shutdown 中手动退订）：宿主必须已强制自动退订
    ctx.messages.clear();
    manager.shutdownAll();
    EXPECT_EQ(hostApi.activeEventSubscriptionCount(), 0u);
    bus.publish(DocumentOpenedEvent{&doc, QStringLiteral("after_unload.ycd")});
    bus.publish(ActiveDocumentChangedEvent{&doc, nullptr, nullptr, nullptr, nullptr});
    bus.publish(DocumentSavedEvent{&doc, QStringLiteral("after_unload.ycd"), false});
    bus.publish(SelectionChangedEvent{&doc, &sel, SelectionChangeReason::Programmatic, nullptr, nullptr});
    bus.publish(CommandEndedEvent{&doc, nullptr, QStringLiteral("after.unload"),
                                  CommandKind::Instant, CommandFinishOutcome::Completed});
    bus.publish(DocumentClosingEvent{&doc});
    EXPECT_TRUE(ctx.messages.isEmpty());
}
