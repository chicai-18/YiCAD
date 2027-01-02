/// @file test_document_lifecycle_events.cpp
/// @brief 文档生命周期协调器 DocumentLifecycleCoordinator 与 UITabDrawWidget 生命周期事件的单元测试
///
/// 覆盖：新建与活动文档切换（含 previousDocument 与去重）、UITabDrawWidget 打开有效文件/损坏文件
/// 零虚假事件与重复打开切页、保存前可否决（返回 false 与置 cancelled）/保存成功/另存为否决恢复/
/// 自动保存与标签标题更新、关闭前/关闭后严格成对与关闭活动文档后不传悬空指针、多文档下非活动文档
/// 变更聚合转发及注销/提前析构/视图提前析构安全。

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMdiArea>
#include <QObject>
#include <QPushButton>
#include <QStandardPaths>
#include <QString>
#include <QStyle>
#include <QStyleOptionButton>
#include <QTemporaryDir>
#include <QWidget>

#include "AppDocument.h"
#include "AppEventBus.h"
#include "DmBlock.h"
#include "DmBlockTable.h"
#include "DmChangeSet.h"
#include "DmColor.h"
#include "DmDocument.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLine.h"
#include "DmLineTypeTable.h"
#include "DmPen.h"
#include "DocumentFileService.h"
#include "DocumentLifecycleCoordinator.h"
#include "DraftingSettings.h"
#include "EntityTable.h"
#include "HostUiService.h"
#include "HostUiServiceAdapter.h"
#include "LineData.h"
#include "MDIWindow.h"
#include "MD5.h"
#include "SelectionSet.h"
#include "Transaction.h"
#include "UITabDrawWidget.h"
#include "support/FakeDocumentManager.h"
#include "support/FakeDocumentView.h"
#include "support/OcdSampleDocument.h"

using namespace yicad_test;

namespace
{
/// @brief 静默宿主服务：拦截打开失败警告与确认对话框，记录消息
class SilentFileHost : public HostUiServiceAdapter
{
public:
    bool confirmAnswer = false;
    QStringList warnings;
    QStringList messages;

    bool requestConfirmDialog(const QString&, const QString&) override { return confirmAnswer; }
    void requestWarningDialog(const QString& warning) override { warnings.append(warning); }
    void commandMessage(const QString& message) override { messages.append(message); }
};

/// @brief 提供真实 QObject 的最小视图替身，用于验证视图提前析构后事件指针自动置空
class QObjectDocumentView final : public QObject, public FakeDocumentView
{
public:
    explicit QObjectDocumentView(QObject* parent = nullptr)
        : QObject(parent)
    {
    }

    QObject* asQObject() override { return this; }
};

/// @brief 记录文档生命周期与聚合事件序列的辅助订阅器
struct LifecycleEventLog
{
    std::vector<std::string> sequence;
    std::vector<DocumentCreatedEvent> created;
    std::vector<DocumentOpenedEvent> opened;
    std::vector<ActiveDocumentChangedEvent> activeChanged;
    std::vector<DocumentSavingEvent> saving;
    std::vector<DocumentSavedEvent> saved;
    std::vector<DocumentClosingEvent> closing;
    std::vector<DocumentClosedEvent> closed;
    std::vector<DmDocument*> changedDocs;
    std::vector<bool> changedHasAdded;
    std::vector<bool> changedHasLayers;
    std::vector<DmDocument*> historyDocs;
    std::vector<ActiveSpaceChangedEvent> spaceChanged;
    std::vector<SelectionChangedEvent> selectionChanged;

    std::vector<ScopedEventSubscription> subs;

    explicit LifecycleEventLog(AppEventBus& bus)
    {
        subs.push_back(bus.subscribe<DocumentCreatedEvent>(
            [this](const DocumentCreatedEvent& e)
            {
                sequence.push_back("Created");
                created.push_back(e);
            }));
        subs.push_back(bus.subscribe<DocumentOpenedEvent>(
            [this](const DocumentOpenedEvent& e)
            {
                sequence.push_back("Opened");
                opened.push_back(e);
            }));
        subs.push_back(bus.subscribe<ActiveDocumentChangedEvent>(
            [this](const ActiveDocumentChangedEvent& e)
            {
                sequence.push_back("ActiveChanged");
                activeChanged.push_back(e);
            }));
        subs.push_back(bus.subscribe<DocumentSavedEvent>(
            [this](const DocumentSavedEvent& e)
            {
                sequence.push_back(e.isAutoSave ? "AutoSaved" : "Saved");
                saved.push_back(e);
            }));
        subs.push_back(bus.subscribe<DocumentClosingEvent>(
            [this](const DocumentClosingEvent& e)
            {
                sequence.push_back("Closing");
                closing.push_back(e);
            }));
        subs.push_back(bus.subscribe<DocumentClosedEvent>(
            [this](const DocumentClosedEvent& e)
            {
                sequence.push_back("Closed");
                closed.push_back(e);
            }));
        subs.push_back(bus.subscribe<DocumentChangedEvent>(
            [this](const DocumentChangedEvent& e)
            {
                sequence.push_back("Changed");
                changedDocs.push_back(e.document);
                bool hasAdded = false;
                bool hasLayers = false;
                if (e.changes)
                {
                    hasLayers = e.changes->layersChanged;
                    for (const DmEntityChange& ch : e.changes->entities)
                    {
                        if (hasFlag(ch.flags, DmEntityChangeFlag::Added))
                        {
                            hasAdded = true;
                        }
                    }
                }
                changedHasAdded.push_back(hasAdded);
                changedHasLayers.push_back(hasLayers);
            }));
        subs.push_back(bus.subscribe<DocumentHistoryChangedEvent>(
            [this](const DocumentHistoryChangedEvent& e)
            {
                sequence.push_back("HistoryChanged");
                historyDocs.push_back(e.document);
            }));
        subs.push_back(bus.subscribe<ActiveSpaceChangedEvent>(
            [this](const ActiveSpaceChangedEvent& e)
            {
                sequence.push_back("ActiveSpaceChanged");
                spaceChanged.push_back(e);
            }));
        subs.push_back(bus.subscribe<SelectionChangedEvent>(
            [this](const SelectionChangedEvent& e)
            {
                sequence.push_back("SelectionChanged");
                selectionChanged.push_back(e);
            }));
    }

    void clear()
    {
        sequence.clear();
        created.clear();
        opened.clear();
        activeChanged.clear();
        saving.clear();
        saved.clear();
        closing.clear();
        closed.clear();
        changedDocs.clear();
        changedHasAdded.clear();
        changedHasLayers.clear();
        historyDocs.clear();
        spaceChanged.clear();
        selectionChanged.clear();
    }
};

/// @brief 无显示选项卡测试夹具：不调用顶层窗口 show()，不触发 GPU 初始化
struct TabLifecycleFixture : ::testing::Test
{
    SilentFileHost host;
    QTemporaryDir tempDir;
    FakeDocumentManager documents;
    AppEventBus bus;
    DocumentLifecycleCoordinator coordinator{bus};
    DraftingSettings draftingSettings{false};
    QWidget container;
    QMdiArea mdiArea{&container};
    std::unique_ptr<UITabDrawWidget> tabs;

    TabLifecycleFixture()
    {
        HostUiService::instance()->setService(&host);
        container.resize(800, 600);
        mdiArea.resize(800, 540);
        tabs = std::make_unique<UITabDrawWidget>(&container, documents, coordinator, draftingSettings);
        tabs->createTabDrawWidget(&mdiArea, nullptr, nullptr);
        documents.current = tabs->getCurrentMdiWindow() ? tabs->getCurrentMdiWindow()->getDocument() : nullptr;
    }

    ~TabLifecycleFixture() override
    {
        tabs.reset();
        HostUiService::instance()->setService(nullptr);
    }

    /// @brief 写出有效的 .ycd 样本文档
    QString writeValidDrawing(const QString& fileName)
    {
        const QString fullPath = tempDir.filePath(fileName);
        DmDocument doc;
        buildSample(doc);
        EXPECT_TRUE(DocumentFileService(doc).saveAs(fullPath, kOcdFormat));
        return fullPath;
    }

    /// @brief 写出损坏的 .ycd 文件
    QString writeBrokenDrawing(const QString& fileName)
    {
        const QString fullPath = tempDir.filePath(fileName);
        EXPECT_TRUE(writeBytes(fullPath, QByteArray(4096, 'x')));
        return fullPath;
    }
};

/// @brief 向文档添加一个带事务的直线，同时标记文档为已修改并产生实体变更与历史变更
DmLine* addLineInTransaction(DmDocument& doc, double x2 = 20.0)
{
    Transaction tx("Add line", &doc);
    tx.start();
    auto* line = new DmLine(nullptr, LineData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(x2, 0.0, 0.0)));
    line->calculateBorders();
    doc.activeSpace()->add(line);
    tx.commit();
    return line;
}

/// @brief 计算自动保存临时副本路径
QString autoSaveCopyPath(const QString& baseName, const QString& md5Source)
{
    const QString tmpDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    const QString sName = QString::fromStdString(MD5::getMD5(md5Source.toStdString())).left(8);
    return QDir::cleanPath(tmpDir + QDir::separator() + baseName + "_" + sName + ".ycd");
}
}  // namespace

TEST(DocumentLifecycleCoordinatorTest, 新建与活动文档切换携带前文档且去重)
{
    FakeDocumentManager docs;
    AppEventBus bus;
    DocumentLifecycleCoordinator coordinator(bus);
    LifecycleEventLog log(bus);

    AppDocument app1(docs);
    AppDocument app2(docs);
    FakeDocumentView view1;
    FakeDocumentView view2;

    coordinator.registerDocument(app1, &view1, nullptr);
    coordinator.notifyDocumentCreated(app1.document());
    coordinator.notifyActiveDocumentChanged(&app1.document(), &view1, nullptr, &app1.selection());
    // 重复通知同一活动文档应去重
    coordinator.notifyActiveDocumentChanged(&app1.document(), &view1, nullptr, &app1.selection());

    ASSERT_EQ(log.sequence, (std::vector<std::string>{"Created", "ActiveChanged"}));
    ASSERT_EQ(log.activeChanged.size(), 1u);
    EXPECT_EQ(log.activeChanged[0].previousDocument, nullptr);
    EXPECT_EQ(log.activeChanged[0].document, &app1.document());
    EXPECT_EQ(log.activeChanged[0].activeView, &view1);

    coordinator.registerDocument(app2, &view2, nullptr);
    coordinator.notifyDocumentCreated(app2.document());
    coordinator.notifyActiveDocumentChanged(&app2.document(), &view2, nullptr, &app2.selection());

    ASSERT_EQ(log.activeChanged.size(), 2u);
    EXPECT_EQ(log.activeChanged[1].previousDocument, &app1.document());
    EXPECT_EQ(log.activeChanged[1].document, &app2.document());
    EXPECT_EQ(log.activeChanged[1].activeView, &view2);

    // 清空到无文档并去重
    coordinator.notifyActiveDocumentChanged(nullptr, nullptr, nullptr, nullptr);
    coordinator.notifyActiveDocumentChanged(nullptr, nullptr, nullptr, nullptr);
    ASSERT_EQ(log.activeChanged.size(), 3u);
    EXPECT_EQ(log.activeChanged[2].previousDocument, &app2.document());
    EXPECT_EQ(log.activeChanged[2].document, nullptr);
}

TEST(DocumentLifecycleCoordinatorTest, 多文档下非活动文档变更聚合转发与注销安全)
{
    FakeDocumentManager docs;
    AppEventBus bus;
    DocumentLifecycleCoordinator coordinator(bus);
    LifecycleEventLog log(bus);

    AppDocument app1(docs);
    AppDocument app2(docs);
    FakeDocumentView view1;
    FakeDocumentView view2;

    coordinator.registerDocument(app1, &view1, nullptr);
    coordinator.notifyActiveDocumentChanged(&app1.document(), &view1, nullptr, &app1.selection());
    coordinator.registerDocument(app2, &view2, nullptr);
    // 重复注册幂等：不得导致双发
    coordinator.registerDocument(app2, &view2, nullptr);

    log.clear();

    // 在非活动文档 app2 上执行实体新增、图层修改、块编辑空间切换和选区修改
    DmLine* line = addLineInTransaction(app2.document());
    ASSERT_NE(line, nullptr);

    ASSERT_EQ(log.changedDocs.size(), 1u);
    EXPECT_EQ(log.changedDocs[0], &app2.document());
    EXPECT_TRUE(log.changedHasAdded[0]);
    EXPECT_FALSE(log.historyDocs.empty());
    EXPECT_EQ(log.historyDocs.back(), &app2.document());

    {
        Transaction tx("Add layer", &app2.document());
        tx.start();
        auto* layer = new DmLayer();
        layer->setDocument(&app2.document());
        layer->setData(
            DmLayerData(QStringLiteral("Doc2Layer"),
                        DmPen(DmColor(255, 0, 0), DM::Width05, app2.document().getLineTypeTable()->continuousId()), false, false));
        app2.document().getLayerTable()->add(layer);
        tx.commit();
    }
    EXPECT_TRUE(log.changedHasLayers.back());

    {
        SelectionSet::ScopedSelectionReason reason(app2.selection(), SelectionChangeReason::UserIdle);
        app2.selection().add(line);
    }
    ASSERT_EQ(log.selectionChanged.size(), 1u);
    EXPECT_EQ(log.selectionChanged[0].document, &app2.document());
    EXPECT_EQ(log.selectionChanged[0].selection, &app2.selection());
    EXPECT_EQ(log.selectionChanged[0].reason, SelectionChangeReason::UserIdle);
    EXPECT_EQ(log.selectionChanged[0].sourceView, &view2);

    DmBlockData blockData;
    blockData.name = QStringLiteral("TestBlock");
    auto* block = new DmBlock(&app2.document(), blockData);
    app2.document().getBlockTable()->add_direct(block);
    ASSERT_TRUE(app2.document().beginBlockEdit(block));
    app2.document().discardBlockEdit();

    ASSERT_GE(log.spaceChanged.size(), 2u);
    EXPECT_EQ(log.spaceChanged[0].document, &app2.document());
    EXPECT_EQ(log.spaceChanged[0].editingBlock, block);
    EXPECT_EQ(log.spaceChanged.back().document, &app2.document());
    EXPECT_EQ(log.spaceChanged.back().editingBlock, nullptr);

    // 注销 app2 后再次修改不得再发布任何事件
    coordinator.unregisterDocument(&app2.document());
    EXPECT_FALSE(coordinator.isRegistered(&app2.document()));
    log.clear();
    addLineInTransaction(app2.document(), 40.0);
    app2.selection().selectAll();
    EXPECT_TRUE(log.sequence.empty());
}

TEST(DocumentLifecycleCoordinatorTest, 保存否决与自动保存及未注册独立服务隔离)
{
    SilentFileHost host;
    HostUiService::instance()->setService(&host);
    QTemporaryDir dir;
    FakeDocumentManager docs;
    AppEventBus bus;
    DocumentLifecycleCoordinator coordinator(bus);
    LifecycleEventLog log(bus);

    AppDocument app(docs);
    coordinator.registerDocument(app, nullptr, nullptr);
    addLineInTransaction(app.document());

    bool vetoByReturn = true;
    bool vetoByFlag = false;
    auto vetoSub = bus.subscribeVetoable<DocumentSavingEvent>(
        [&](DocumentSavingEvent& e)
        {
            log.saving.push_back(e);
            if (vetoByReturn)
            {
                return false;
            }
            if (vetoByFlag)
            {
                e.cancelled = true;
            }
            return true;
        });

    const QString targetFile = dir.filePath(QStringLiteral("veto_test.ycd"));

    // 1. 返回 false 否决另存为：不写盘、不发 Saved、恢复原文件名与格式
    EXPECT_FALSE(app.fileService().saveAs(targetFile, kOcdFormat, true));
    EXPECT_TRUE(app.fileService().wasLastSaveCancelled());
    EXPECT_TRUE(app.fileService().filename().isEmpty());
    EXPECT_FALSE(QFileInfo::exists(targetFile));
    EXPECT_TRUE(log.saved.empty());

    // 2. 置 cancelled = true 否决另存为
    vetoByReturn = false;
    vetoByFlag = true;
    EXPECT_FALSE(app.fileService().saveAs(targetFile, kOcdFormat, true));
    EXPECT_TRUE(app.fileService().wasLastSaveCancelled());
    EXPECT_FALSE(QFileInfo::exists(targetFile));
    EXPECT_TRUE(log.saved.empty());

    // 3. 自动保存被否决：不写临时副本，且 hasAutoSaved() 保持 false
    const QString untitledName = QStringLiteral("Step4AutoVeto_%1").arg(QDateTime::currentMSecsSinceEpoch());
    docs.untitledNames[&app.document()] = untitledName;
    const QString autoCopy = autoSaveCopyPath(untitledName, untitledName);
    QFile::remove(autoCopy);
    app.fileService().autoSave();
    EXPECT_TRUE(app.fileService().wasLastSaveCancelled());
    EXPECT_FALSE(app.fileService().hasAutoSaved());
    EXPECT_FALSE(QFileInfo::exists(autoCopy));
    EXPECT_TRUE(log.saved.empty());

    // 4. 放行手动保存：先 Saving(false) 后 Saved(false)，且 Saved 时已 markSaved()
    vetoByFlag = false;
    bool docModifiedDuringSaved = true;
    auto checkSavedSub = bus.subscribe<DocumentSavedEvent>(
        [&](const DocumentSavedEvent& e)
        {
            if (!e.isAutoSave)
            {
                docModifiedDuringSaved = e.document->isModified();
            }
        });
    log.clear();
    ASSERT_TRUE(app.fileService().saveAs(targetFile, kOcdFormat, true));
    EXPECT_FALSE(app.fileService().wasLastSaveCancelled());
    EXPECT_FALSE(docModifiedDuringSaved);
    ASSERT_EQ(log.saving.size(), 1u);
    EXPECT_FALSE(log.saving[0].isAutoSave);
    EXPECT_EQ(log.saving[0].targetPath, targetFile);
    ASSERT_EQ(log.saved.size(), 1u);
    EXPECT_FALSE(log.saved[0].isAutoSave);
    EXPECT_EQ(log.saved[0].filePath, targetFile);

    // 5. 放行自动保存：产生 Saving(true) 与 Saved(true)
    addLineInTransaction(app.document(), 50.0);
    const QString namedAutoCopy = autoSaveCopyPath(QFileInfo(targetFile).baseName(), targetFile);
    QFile::remove(namedAutoCopy);
    log.clear();
    ASSERT_TRUE(app.fileService().save(true, true));
    EXPECT_TRUE(QFileInfo::exists(namedAutoCopy));
    ASSERT_EQ(log.saving.size(), 1u);
    EXPECT_TRUE(log.saving[0].isAutoSave);
    ASSERT_EQ(log.saved.size(), 1u);
    EXPECT_TRUE(log.saved[0].isAutoSave);
    QFile::remove(namedAutoCopy);

    // 6. 未注册的独立 DocumentFileService 保存不触发总线事件
    log.clear();
    DmDocument standalone;
    buildSample(standalone);
    const QString standaloneFile = dir.filePath(QStringLiteral("standalone.ycd"));
    ASSERT_TRUE(DocumentFileService(standalone).saveAs(standaloneFile, kOcdFormat, true));
    EXPECT_TRUE(log.saving.empty());
    EXPECT_TRUE(log.saved.empty());

    HostUiService::instance()->setService(nullptr);
}

TEST(DocumentLifecycleCoordinatorTest, 文档提前析构与视图提前析构安全)
{
    FakeDocumentManager docs;
    AppEventBus bus;
    DocumentLifecycleCoordinator coordinator(bus);
    LifecycleEventLog log(bus);

    // AppDocument 未显式 unregisterDocument 直接析构：SelectionSet::destroyed 兜底摘除
    {
        AppDocument tempDoc(docs);
        coordinator.registerDocument(tempDoc, nullptr, nullptr);
        coordinator.notifyActiveDocumentChanged(&tempDoc.document(), nullptr, nullptr, &tempDoc.selection());
        EXPECT_TRUE(coordinator.isRegistered(&tempDoc.document()));
    }
    EXPECT_EQ(coordinator.activeDocument(), nullptr);

    // 切换到新文档时 previousDocument 绝不为已析构的悬空指针
    AppDocument app(docs);
    coordinator.registerDocument(app, nullptr, nullptr);
    coordinator.notifyActiveDocumentChanged(&app.document(), nullptr, nullptr, &app.selection());
    ASSERT_EQ(log.activeChanged.size(), 2u);
    EXPECT_EQ(log.activeChanged[1].previousDocument, nullptr);
    EXPECT_EQ(log.activeChanged[1].document, &app.document());

    // 视图提前析构后，事件里的 view / sourceView 应自动置空
    auto view = std::make_unique<QObjectDocumentView>();
    coordinator.registerDocument(app, view.get(), nullptr);
    view.reset();

    log.clear();
    addLineInTransaction(app.document());
    app.selection().selectAll();

    ASSERT_EQ(log.historyDocs.size(), 1u);
    ASSERT_EQ(log.selectionChanged.size(), 1u);
    EXPECT_EQ(log.selectionChanged[0].sourceView, nullptr);
    EXPECT_EQ(log.selectionChanged[0].sourceHost, nullptr);
}

TEST_F(TabLifecycleFixture, 新建打开失败零虚假事件打开成功重复打开切页)
{
    LifecycleEventLog log(bus);

    DmDocument* doc1 = tabs->getCurrentMdiWindow()->getDocument();
    ASSERT_NE(doc1, nullptr);
    const QString validFile = writeValidDrawing(QStringLiteral("valid.ycd"));
    const QString brokenFile = writeBrokenDrawing(QStringLiteral("broken.ycd"));

    // 1. 新建第二张图纸：Created -> ActiveChanged(previousDocument == doc1)
    tabs->slotFileNew(QString());
    DmDocument* doc2 = tabs->getCurrentMdiWindow()->getDocument();
    ASSERT_NE(doc2, nullptr);
    ASSERT_NE(doc2, doc1);
    ASSERT_EQ(log.sequence, (std::vector<std::string>{"Created", "ActiveChanged"}));
    EXPECT_EQ(log.created[0].document, doc2);
    EXPECT_EQ(log.activeChanged[0].previousDocument, doc1);
    EXPECT_EQ(log.activeChanged[0].document, doc2);
    EXPECT_EQ(tabs->getTabDrawList()->size(), 2u);

    // 2. 打开损坏文件：标签数不变、活动文档不变、零虚假事件
    log.clear();
    tabs->slotFileOpen(brokenFile);
    EXPECT_EQ(tabs->getTabDrawList()->size(), 2u);
    EXPECT_EQ(tabs->getCurrentMdiWindow()->getDocument(), doc2);
    EXPECT_TRUE(log.sequence.empty());

    // 3. 打开有效文件：严格按 Opened(filePath) -> ActiveChanged 发布
    log.clear();
    tabs->slotFileOpen(validFile);
    ASSERT_EQ(tabs->getTabDrawList()->size(), 3u);
    DmDocument* doc3 = tabs->getCurrentMdiWindow()->getDocument();
    ASSERT_NE(doc3, nullptr);
    ASSERT_EQ(log.sequence, (std::vector<std::string>{"Opened", "ActiveChanged"}));
    EXPECT_EQ(log.opened[0].document, doc3);
    EXPECT_EQ(log.opened[0].filePath, validFile);
    EXPECT_EQ(log.activeChanged[0].previousDocument, doc2);
    EXPECT_EQ(log.activeChanged[0].document, doc3);

    // 4. 重复打开同一文件：只切换标签，不重复发 Opened
    log.clear();
    tabs->slotFileOpen(validFile);
    EXPECT_EQ(tabs->getTabDrawList()->size(), 3u);
    EXPECT_TRUE(log.opened.empty());
    EXPECT_TRUE(log.sequence.empty());
}

TEST_F(TabLifecycleFixture, 保存成功更新标签标题而自动保存不误改)
{
    SingleTabDrawDataRibbon* tab = tabs->getCurrentTabDrawData();
    ASSERT_NE(tab, nullptr);
    MDIWindow* mdi = tab->mdiWindow;
    ASSERT_NE(mdi, nullptr);
    DmDocument* doc = mdi->getDocument();
    ASSERT_NE(doc, nullptr);

    addLineInTransaction(*doc);
    const QString targetFile = tempDir.filePath(QStringLiteral("title_check.ycd"));
    ASSERT_TRUE(mdi->getAppDocument()->fileService().saveAs(targetFile, kOcdFormat, true));
    EXPECT_EQ(tab->name, QStringLiteral("title_check"));
    EXPECT_EQ(tab->fullPath, targetFile);
    EXPECT_TRUE(mdi->windowTitle().startsWith(QStringLiteral("title_check.ycd[*]")));

    // 自动保存不应改动用户标签标题与窗口标题
    const QString origTitle = mdi->windowTitle();
    addLineInTransaction(*doc, 30.0);
    const QString autoCopy = autoSaveCopyPath(QStringLiteral("title_check"), targetFile);
    QFile::remove(autoCopy);
    ASSERT_TRUE(mdi->getAppDocument()->fileService().save(true, true));
    EXPECT_EQ(tab->name, QStringLiteral("title_check"));
    EXPECT_EQ(tab->fullPath, targetFile);
    EXPECT_EQ(mdi->windowTitle(), origTitle);
    QFile::remove(autoCopy);
}

TEST_F(TabLifecycleFixture, 关闭前关闭后严格成对且不传悬空前文档)
{
    LifecycleEventLog log(bus);
    DmDocument* doc1 = tabs->getCurrentMdiWindow()->getDocument();
    tabs->slotFileNew(QString());
    SingleTabDrawDataRibbon* tab1 = tabs->getTabDrawDataOfDocument(doc1);
    SingleTabDrawDataRibbon* tab2 = tabs->getCurrentTabDrawData();
    DmDocument* doc2 = tab2->mdiWindow->getDocument();
    ASSERT_NE(doc1, doc2);

    // 1. 关闭非活动文档 doc1：严格 Closing(doc1) -> Closed(doc1Key)，不发 ActiveChanged
    log.clear();
    bool doc1ValidDuringClosing = false;
    auto checkClosingSub = bus.subscribe<DocumentClosingEvent>(
        [&](const DocumentClosingEvent& e)
        {
            if (e.document == doc1)
            {
                doc1ValidDuringClosing = (e.document->modelSpace() != nullptr);
            }
        });
    const void* doc1Key = doc1;
    tabs->closeTab(tab1);
    EXPECT_TRUE(doc1ValidDuringClosing);
    ASSERT_EQ(log.sequence, (std::vector<std::string>{"Closing", "Closed"}));
    EXPECT_EQ(log.closing[0].document, doc1);
    EXPECT_EQ(log.closed[0].documentKey, doc1Key);
    EXPECT_FALSE(coordinator.isRegistered(doc1));

    // 2. 关闭最后一张活动文档 doc2：Closing -> Closed -> ActiveChanged(nullptr, previous=nullptr)
    log.clear();
    const void* doc2Key = doc2;
    tabs->closeTab(tab2);
    ASSERT_EQ(log.sequence, (std::vector<std::string>{"Closing", "Closed", "ActiveChanged"}));
    EXPECT_EQ(log.closing[0].document, doc2);
    EXPECT_EQ(log.closed[0].documentKey, doc2Key);
    EXPECT_EQ(log.activeChanged[0].document, nullptr);
    EXPECT_EQ(log.activeChanged[0].previousDocument, nullptr);
}

TEST_F(TabLifecycleFixture, 修改撤销重做保存自动保存与长文件名同步标签星号标记)
{
    SingleTabDrawDataRibbon* tab1 = tabs->getCurrentTabDrawData();
    ASSERT_NE(tab1, nullptr);
    ASSERT_NE(tab1->mdiWindow, nullptr);
    ASSERT_NE(tab1->textBtn, nullptr);
    DmDocument* doc1 = tab1->mdiWindow->getDocument();
    ASSERT_NE(doc1, nullptr);

    // 1. 新建标签页初始无 * 且窗口未标记修改
    EXPECT_EQ(tab1->textBtn->text(), QStringLiteral("Drawing1"));
    EXPECT_FALSE(tab1->mdiWindow->isWindowModified());

    // 2. 事务新增实体后显示 * 且同步窗口修改标记
    addLineInTransaction(*doc1);
    EXPECT_EQ(tab1->textBtn->text(), QStringLiteral("Drawing1*"));
    EXPECT_TRUE(tab1->mdiWindow->isWindowModified());

    // 3. 撤销回到已保存状态后 * 消失
    doc1->undo();
    EXPECT_EQ(tab1->textBtn->text(), QStringLiteral("Drawing1"));
    EXPECT_FALSE(tab1->mdiWindow->isWindowModified());

    // 4. 重做后 * 重新出现
    doc1->redo();
    EXPECT_EQ(tab1->textBtn->text(), QStringLiteral("Drawing1*"));
    EXPECT_TRUE(tab1->mdiWindow->isWindowModified());

    // 5. 手动另存为后 * 清除
    const QString savedFile = tempDir.filePath(QStringLiteral("star_check.ycd"));
    ASSERT_TRUE(tab1->mdiWindow->getAppDocument()->fileService().saveAs(savedFile, kOcdFormat, true));
    EXPECT_EQ(tab1->textBtn->text(), QStringLiteral("star_check"));
    EXPECT_FALSE(tab1->mdiWindow->isWindowModified());

    // 6. 再次修改并执行自动保存后 * 仍保留
    addLineInTransaction(*doc1, 30.0);
    EXPECT_EQ(tab1->textBtn->text(), QStringLiteral("star_check*"));
    const QString autoCopy = autoSaveCopyPath(QStringLiteral("star_check"), savedFile);
    QFile::remove(autoCopy);
    ASSERT_TRUE(tab1->mdiWindow->getAppDocument()->fileService().save(true, true));
    EXPECT_EQ(tab1->textBtn->text(), QStringLiteral("star_check*"));
    EXPECT_TRUE(tab1->mdiWindow->isWindowModified());
    QFile::remove(autoCopy);

    // 7. 多标签下修改非活动文档，其标签页同样同步出现 *，活动标签不受影响
    tabs->slotFileNew(QString());
    SingleTabDrawDataRibbon* tab2 = tabs->getCurrentTabDrawData();
    ASSERT_NE(tab2, nullptr);
    ASSERT_NE(tab2, tab1);
    EXPECT_EQ(tab2->textBtn->text(), QStringLiteral("Drawing2"));
    ASSERT_TRUE(tab1->mdiWindow->getAppDocument()->fileService().save(false, true));
    EXPECT_EQ(tab1->textBtn->text(), QStringLiteral("star_check"));
    addLineInTransaction(*doc1, 40.0);
    EXPECT_EQ(tab1->textBtn->text(), QStringLiteral("star_check*"));
    EXPECT_EQ(tab2->textBtn->text(), QStringLiteral("Drawing2"));
    EXPECT_FALSE(tab2->mdiWindow->isWindowModified());

    // 8. 模拟 light.qss 内边距样式，超长文件名无论是否修改都不越过内容区域宽度且尾部保留 *
    tab1->textBtn->setStyleSheet(QStringLiteral(
        "QPushButton { border: 0px; padding: 0px 4px 0px 8px; text-align: left; }"));
    tab1->textBtn->style()->unpolish(tab1->textBtn);
    tab1->textBtn->style()->polish(tab1->textBtn);
    tab1->textBtn->ensurePolished();

    const QString longFile = tempDir.filePath(QStringLiteral("benchmark_small_very_long_drawing_name.ycd"));
    ASSERT_TRUE(tab1->mdiWindow->getAppDocument()->fileService().saveAs(longFile, kOcdFormat, true));

    QStyleOptionButton opt;
    opt.initFrom(tab1->textBtn);
    const int contentWidth = tab1->textBtn->style()->subElementRect(
        QStyle::SE_PushButtonContents, &opt, tab1->textBtn).width();
    const QFontMetrics fm = tab1->textBtn->fontMetrics();
    EXPECT_FALSE(tab1->textBtn->text().endsWith(QLatin1Char('*')));
    EXPECT_LE(fm.horizontalAdvance(tab1->textBtn->text()), contentWidth);

    addLineInTransaction(*doc1, 50.0);
    EXPECT_TRUE(tab1->textBtn->text().endsWith(QLatin1Char('*')));
    EXPECT_LE(fm.horizontalAdvance(tab1->textBtn->text()), contentWidth);

    tabs->layoutWidgets(0, 640, 480, 24);
    opt.initFrom(tab1->textBtn);
    const int relaidContentWidth = tab1->textBtn->style()->subElementRect(
        QStyle::SE_PushButtonContents, &opt, tab1->textBtn).width();
    EXPECT_TRUE(tab1->textBtn->text().endsWith(QLatin1Char('*')));
    EXPECT_LE(tab1->textBtn->fontMetrics().horizontalAdvance(tab1->textBtn->text()), relaidContentWidth);
}
