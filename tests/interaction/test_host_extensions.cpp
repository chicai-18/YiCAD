/// @file test_host_extensions.cpp
/// @brief 文件、图层、选项扩展（业务工具化第三步第⑤批）的单元测试
///
/// 覆盖：三个扩展注册的即时命令与打断方式、原内置 ID 不再存在、按钮挂进宿主
/// 占位的面板、文件命令经宿主管理的打开图纸执行、没有打开的图纸或文档时命令什么也不做、
/// 图层命令经 CommandArgs 直接驱动与 Document 作用域、Shutdown 后命令注销；图层与设置
/// 命令弹出各自的对话框（扩展直接构造，经 DialogRecorder 记录并视为取消）；图层下拉框
/// 改名后动态返回新图层名。
///
/// ExtensionManager 与 CommandRegistry 是进程范围的单例，用例结束前 Shutdown()。

#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>
#include <QWidget>

#include "CommandDispatcher.h"
#include "CommandRegistry.h"
#include "CustomComboboxItem.h"
#include "DmBlock.h"
#include "DmBlockTable.h"
#include "DmDocument.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLine.h"
#include "EntityTable.h"
#include "ExtensionManager.h"
#include "FileExtension.h"
#include "LayerExtension.h"
#include "LineData.h"
#include "OptionsExtension.h"
#include "SelectionSet.h"
#include "UIRibbonRegistry.h"
#include "support/DialogRecorder.h"
#include "support/FakeDocumentManager.h"
#include "support/FakeExtensionHost.h"

using yicad_test::DialogRecorder;
using yicad_test::FakeDocumentManager;
using yicad_test::FakeExtensionHost;

namespace
{
const char* const kFileCommands[] = {"ext.file.new", "ext.file.open", "ext.file.save", "ext.file.save_as",
                                     "ext.file.export_image"};

const char* const kOtherCommands[] = {
    "ext.layer.activate",   "ext.layer.add",        "ext.layer.rename",   "ext.layer.color",
    "ext.layer.delete",     "ext.layer.freeze",     "ext.layer.lock",     "ext.layer.print",
    "ext.layer.freeze_all", "ext.layer.defreeze_all", "ext.layer.lock_all", "ext.layer.unlock_all",
    "ext.options.general",  "ext.options.drawing",
};

/// @brief 注册并启动三个扩展，析构时 Shutdown
struct HostExtensions
{
    FakeExtensionHost host;

    HostExtensions()
    {
        auto& manager = ExtensionManager::instance();
        EXPECT_TRUE(manager.Register(std::make_unique<FileExtension>()));
        EXPECT_TRUE(manager.Register(std::make_unique<LayerExtension>()));
        EXPECT_TRUE(manager.Register(std::make_unique<OptionsExtension>()));
        manager.BootAll(host);
    }
    ~HostExtensions() { ExtensionManager::instance().Shutdown(); }
};
}  // namespace

TEST(HostExtensionsTest, 注册即时命令文件命令先结束全部命令)
{
    HostExtensions extensions;
    const CommandRegistry& registry = CommandRegistry::instance();
    for (const char* id : kFileCommands)
    {
        SCOPED_TRACE(id);
        EXPECT_EQ(registry.kind(id), CommandKind::Instant);
        // 原 Action 是排他的（isExclusive）
        EXPECT_EQ(registry.instantInterrupt(id), InstantInterrupt::EndAll);
    }
    for (const char* id : kOtherCommands)
    {
        SCOPED_TRACE(id);
        EXPECT_EQ(registry.kind(id), CommandKind::Instant);
        EXPECT_EQ(registry.instantInterrupt(id), InstantInterrupt::EndUninterruptible);
    }
}

TEST(HostExtensionsTest, 原内置ID不再存在)
{
    HostExtensions extensions;
    const CommandRegistry& registry = CommandRegistry::instance();
    for (const char* id : {"file.new", "file.open", "file.save", "file.save_as", "file.export_image",
                           "layers.freeze", "layers.add", "layers.unlock_all", "options.general", "options.drawing"})
    {
        SCOPED_TRACE(id);
        EXPECT_FALSE(registry.hasCommand(id));
    }
}

TEST(HostExtensionsTest, 按钮挂进宿主占位的面板)
{
    HostExtensions extensions;
    using namespace UIRibbonIds;
    EXPECT_EQ(extensions.host.ribbon.entriesOf(kPanelFileFile).size(), 4u);
    EXPECT_EQ(extensions.host.ribbon.entriesOf(kPanelFileExport).size(), 1u);
    EXPECT_EQ(extensions.host.ribbon.entriesOf(kPanelOptionsSettings).size(), 2u);
}

TEST(HostExtensionsTest, 文件命令经宿主管理的打开图纸执行)
{
    HostExtensions extensions;
    FakeDocumentManager documents;
    extensions.host.documents = &documents;
    const CommandRegistry& registry = CommandRegistry::instance();
    for (const char* id : kFileCommands)
    {
        SCOPED_TRACE(id);
        EXPECT_TRUE(registry.runInstant(QString::fromLatin1(id), CommandContext{}));
    }
    EXPECT_EQ(documents.calls, (QStringList{QStringLiteral("new"), QStringLiteral("open"), QStringLiteral("save"),
                                            QStringLiteral("saveAs"), QStringLiteral("exportImage")}));
}

TEST(HostExtensionsTest, 没有打开的图纸或文档时命令什么也不做)
{
    HostExtensions extensions;
    const CommandRegistry& registry = CommandRegistry::instance();
    // 假宿主不管理图纸（documentManager() 为空）
    EXPECT_TRUE(registry.runInstant(QStringLiteral("ext.file.save"), CommandContext{}));
    EXPECT_TRUE(registry.runInstant(QStringLiteral("ext.options.drawing"), CommandContext{}));
    // 没有文档，也没有触发的按钮
    for (const char* id : {"ext.layer.freeze", "ext.layer.lock", "ext.layer.print", "ext.layer.color",
                           "ext.layer.delete", "ext.layer.activate", "ext.layer.freeze_all", "ext.layer.lock_all"})
    {
        SCOPED_TRACE(id);
        EXPECT_TRUE(registry.runInstant(QString::fromLatin1(id), CommandContext{}));
    }
}

TEST(HostExtensionsTest, 新建与修改图层弹出图层对话框取消时图层表不变)
{
    HostExtensions extensions;
    DialogRecorder dialogs;
    std::vector<QString> names; // 对话框里的图层名
    dialogs.onShow = [&names](QDialog& dialog)
    {
        auto* name = dialog.findChild<QLineEdit*>(QStringLiteral("leName"));
        names.push_back(name ? name->text() : QString());
    };

    DmDocument doc;
    DmLayerTable* layers = doc.getLayerTable();
    ASSERT_TRUE(layers->add_direct(new DmLayer(QStringLiteral("墙体09"))));
    layers->activate_direct(QStringLiteral("墙体09"));
    const unsigned layerCount = layers->count();

    const CommandRegistry& registry = CommandRegistry::instance();
    EXPECT_TRUE(registry.runInstant(QStringLiteral("ext.layer.add"), CommandContext{&doc}));
    EXPECT_TRUE(registry.runInstant(QStringLiteral("ext.layer.rename"), CommandContext{&doc}));

    EXPECT_EQ(dialogs.shown, (std::vector<QString>{QStringLiteral("UILayerDialog"), QStringLiteral("UILayerDialog")}));
    // 新建时预填当前图层名末尾的数字加一（位数不变），修改时是当前图层名
    EXPECT_EQ(names, (std::vector<QString>{QStringLiteral("墙体10"), QStringLiteral("墙体09")}));
    EXPECT_EQ(layers->count(), layerCount);
    EXPECT_EQ(layers->getActive()->getName(), QStringLiteral("墙体09"));
}

TEST(HostExtensionsTest, 设置命令弹出设置对话框)
{
    HostExtensions extensions;
    DialogRecorder dialogs;
    DmDocument doc;
    const CommandRegistry& registry = CommandRegistry::instance();
    EXPECT_TRUE(registry.runInstant(QStringLiteral("ext.options.general"), CommandContext{}));
    EXPECT_TRUE(registry.runInstant(QStringLiteral("ext.options.drawing"), CommandContext{&doc}));
    EXPECT_EQ(dialogs.shown,
              (std::vector<QString>{QStringLiteral("UIDlgOptionsGeneral"), QStringLiteral("UIDlgOptionsDrawing")}));
}

TEST(HostExtensionsTest, Shutdown后命令注销)
{
    {
        HostExtensions extensions;
        EXPECT_TRUE(CommandRegistry::instance().hasCommand(QStringLiteral("ext.file.new")));
    }
    for (const char* id : kFileCommands)
    {
        EXPECT_FALSE(CommandRegistry::instance().hasCommand(id)) << id;
    }
    for (const char* id : kOtherCommands)
    {
        EXPECT_FALSE(CommandRegistry::instance().hasCommand(id)) << id;
    }
}

TEST(HostExtensionsTest, 图层命令经CommandArgs直接驱动且声明Document作用域)
{
    HostExtensions extensions;
    FakeDocumentManager documents;
    CommandDispatcher dispatcher(&documents);
    const CommandRegistry& registry = CommandRegistry::instance();

    const char* const kLayerCommands[] = {
        "ext.layer.activate",   "ext.layer.add",        "ext.layer.rename",   "ext.layer.color",
        "ext.layer.delete",     "ext.layer.freeze",     "ext.layer.lock",     "ext.layer.print",
        "ext.layer.freeze_all", "ext.layer.defreeze_all", "ext.layer.lock_all", "ext.layer.unlock_all",
    };

    for (const char* id : kLayerCommands)
    {
        SCOPED_TRACE(id);
        const QString cmdId = QString::fromLatin1(id);
        EXPECT_EQ(registry.scope(cmdId), CommandScope::Document);
        EXPECT_FALSE(registry.recordInHistory(cmdId));
        EXPECT_FALSE(dispatcher.canExecute(cmdId));
    }

    DmDocument doc;
    SelectionSet selection(doc);
    documents.current = &doc;
    documents.selections[&doc] = &selection;

    auto* walls = new DmLayer(QStringLiteral("Walls"));
    walls->setDocument(&doc);
    ASSERT_TRUE(doc.getLayerTable()->add_direct(walls));

    auto* temp = new DmLayer(QStringLiteral("Temp"));
    temp->setDocument(&doc);
    ASSERT_TRUE(doc.getLayerTable()->add_direct(temp));

    auto* line = new DmLine(nullptr, LineData(GePoint3d(0, 0, 0), GePoint3d(10, 0, 0)));
    line->setLayer(walls);
    ASSERT_TRUE(doc.activeSpace()->add_direct(line));
    selection.add(line);

    const CommandArgs wallsArgs{{QStringLiteral("layerName"), QStringLiteral("Walls")}};
    const CommandArgs tempArgs{{QStringLiteral("layerName"), QStringLiteral("Temp")}};

    // 缺失或不存在的 layerName 安全无副作用
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("ext.layer.freeze")), DispatchStatus::Executed);
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("ext.layer.freeze"),
                                  CommandArgs{{QStringLiteral("layerName"), QStringLiteral("Missing")}}),
              DispatchStatus::Executed);
    EXPECT_FALSE(walls->isFrozen());

    // freeze 切换冻结态
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("ext.layer.freeze"), wallsArgs), DispatchStatus::Executed);
    EXPECT_TRUE(walls->isFrozen());
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("ext.layer.freeze"), wallsArgs), DispatchStatus::Executed);
    EXPECT_FALSE(walls->isFrozen());

    // print 切换打印态
    const bool initialPrint = walls->isPrint();
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("ext.layer.print"), wallsArgs), DispatchStatus::Executed);
    EXPECT_EQ(walls->isPrint(), !initialPrint);

    // lock 切换锁定态并取消选中该图层上的实体
    ASSERT_TRUE(selection.contains(line));
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("ext.layer.lock"), wallsArgs), DispatchStatus::Executed);
    EXPECT_TRUE(walls->isLocked());
    EXPECT_FALSE(selection.contains(line));

    // 解锁 Walls 后再选中实体，验证 activate 激活目标图层并把选中实体移到该图层
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("ext.layer.lock"), wallsArgs), DispatchStatus::Executed);
    EXPECT_FALSE(walls->isLocked());
    selection.add(line);
    ASSERT_TRUE(selection.contains(line));
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("ext.layer.activate"), tempArgs), DispatchStatus::Executed);
    EXPECT_EQ(doc.getLayerTable()->getActive(), temp);
    EXPECT_EQ(line->getLayer(), temp);

    // 切回 Walls 后 delete 可删除无实体且非当前的 Temp 层
    ASSERT_EQ(dispatcher.dispatch(QStringLiteral("ext.layer.activate"), wallsArgs), DispatchStatus::Executed);
    EXPECT_EQ(doc.getLayerTable()->getActive(), walls);
    EXPECT_EQ(line->getLayer(), walls);
    ASSERT_NE(doc.getLayerTable()->find(QStringLiteral("Temp")), nullptr);
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("ext.layer.delete"), tempArgs), DispatchStatus::Executed);
    EXPECT_EQ(doc.getLayerTable()->find(QStringLiteral("Temp")), nullptr);

    // 全部图层命令不覆盖 lastCommandId
    EXPECT_TRUE(dispatcher.lastCommandId().isEmpty());
}

TEST(LayerComboboxTest, 改名或setByData后动态返回最新图层名)
{
    QWidget row;
    ComboBoxData data;
    data.btnOn = new QToolButton(&row);
    data.btnLock = new QToolButton(&row);
    data.btnPrint = new QToolButton(&row);
    data.btnColor = new QToolButton(&row);
    data.labelName = new QPushButton(&row);
    data.setLayerName(QStringLiteral("墙体"));
    EXPECT_EQ(data.getLayerName(), QStringLiteral("墙体"));

    // 改名后 getLayerName 实时反映新名字（供按钮点击 lambda 动态构造 CommandArgs）
    data.setLayerName(QStringLiteral("门窗"));
    EXPECT_EQ(data.getLayerName(), QStringLiteral("门窗"));

    ComboBoxData updated;
    updated.btnOn = new QToolButton(&row);
    updated.btnLock = new QToolButton(&row);
    updated.btnPrint = new QToolButton(&row);
    updated.btnColor = new QToolButton(&row);
    updated.labelName = new QPushButton(&row);
    updated.setLayerName(QStringLiteral("标注"));
    data.setByData(&updated);
    EXPECT_EQ(data.getLayerName(), QStringLiteral("标注"));
}

TEST(HostExtensionsTest, 块编辑期间删除图层仍检查模型空间引用)
{
    HostExtensions extensions;
    DialogRecorder dialogs;
    FakeDocumentManager documents;
    CommandDispatcher dispatcher(&documents);

    DmDocument doc;
    SelectionSet selection(doc);
    documents.current = &doc;
    documents.selections[&doc] = &selection;

    auto* usedLayer = new DmLayer(QStringLiteral("UsedInModel"));
    usedLayer->setDocument(&doc);
    ASSERT_TRUE(doc.getLayerTable()->add_direct(usedLayer));

    auto* modelLine = new DmLine(nullptr, LineData(GePoint3d(0, 0, 0), GePoint3d(10, 0, 0)));
    modelLine->setDocument(&doc);
    modelLine->setLayer(usedLayer);
    ASSERT_TRUE(doc.modelSpace()->add_direct(modelLine));

    DmBlockData blkData;
    blkData.name = QStringLiteral("EmptyBlock");
    auto* block = new DmBlock(&doc, blkData);
    doc.getBlockTable()->add_direct(block);

    // 进入不含 UsedInModel 实体的块编辑会话后，仍须拒绝删除该图层
    ASSERT_TRUE(doc.beginBlockEdit(block));
    EXPECT_EQ(doc.activeSpace(), &block->getEntityTable());
    const CommandArgs args{{QStringLiteral("layerName"), QStringLiteral("UsedInModel")}};
    EXPECT_EQ(dispatcher.dispatch(QStringLiteral("ext.layer.delete"), args), DispatchStatus::Executed);
    EXPECT_NE(doc.getLayerTable()->find(QStringLiteral("UsedInModel")), nullptr);
    EXPECT_EQ(dialogs.shown, std::vector<QString>{QStringLiteral("QMessageBox")});
    ASSERT_TRUE(doc.discardBlockEdit());
}
