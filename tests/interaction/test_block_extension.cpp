/// @file test_block_extension.cpp
/// @brief 块扩展（业务工具化第三步第⑥批）的单元测试
///
/// 覆盖：注册的命令类型与打断方式、原内置 ID 不再存在、按钮挂进宿主占位的
/// "绘图/块"面板；插入块的两个阶段（选块、放置）、选项条只在放置阶段出现、命令行改选项、
/// 右键回到选块、选块阶段单击画布结束；定义属性取消对话框时启动失败；创建块指定基点后
/// 弹出块对话框、取消时不建块。创建块的选择阶段、编辑块与块编辑模式见
/// test_select_first_commands。不执行提交（见 CommandTestFixture.h）。

#include <gtest/gtest.h>

#include <memory>

#include <QCoreApplication>
#include <QLabel>
#include <QMouseEvent>
#include <QPointer>
#include <QWidget>

#include "DmAttributeDefinition.h"
#include "BlockEditTool.h"
#include "BlockExtension.h"
#include "BlockInsertCommand.h"
#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmLine.h"
#include "EntityTable.h"
#include "ExtensionManager.h"
#include "Math2d.h"
#include "Transaction.h"
#include "UIBlockDelete.h"
#include "UIBlockEditOptions.h"
#include "UIBlockListWidget.h"
#include "UIRibbonRegistry.h"
#include "support/CommandTestFixture.h"
#include "support/FakeExtensionHost.h"

using namespace yicad_test;

namespace
{
/// @brief 启动块扩展的命令夹具
struct BlockFixture : CommandFixture
{
    FakeExtensionHost extensionHost;

    BlockFixture()
    {
        ExtensionManager::instance().Register(std::make_unique<BlockExtension>());
        ExtensionManager::instance().BootAll(extensionHost);
    }
    ~BlockFixture() override { ExtensionManager::instance().Shutdown(); }

    BlockInsertCommand* insertCommand() const { return dynamic_cast<BlockInsertCommand*>(bus.activeCommand()); }

    /// @brief 在文档的块表里加一个空块
    DmBlock* addBlock(const QString& name)
    {
        DmBlockData data;
        data.name = name;
        auto* block = new DmBlock(&doc, data);
        doc.getBlockTable()->add_direct(block);
        return block;
    }

    /// @brief 记录块编辑选项条（UIBlockEditOptions）与询问对话框的替身
    class BlockEditUiRecorder : public HostUiServiceAdapter
    {
    public:
        std::vector<QString> messages;
        int questions = 0;
        DialogAnswer answer = DialogAnswer::Cancel;
        std::unique_ptr<QWidget> optionsHost;
        QPointer<UIBlockEditOptions> optionsWidget;

        BlockEditUiRecorder()
            : optionsHost(std::make_unique<QWidget>())
        {
        }

        void commandMessage(const QString& message) override { messages.push_back(message); }

        DialogAnswer requestYesNoCancelDialog(const QString&, const QString&) override
        {
            ++questions;
            return answer;
        }

        void requestEditModeOptions(const std::function<QWidget*(QWidget*)>& build, bool on) override
        {
            if (optionsWidget)
            {
                delete optionsWidget;
                optionsWidget.clear();
            }
            if (on && build)
            {
                optionsWidget = qobject_cast<UIBlockEditOptions*>(build(optionsHost.get()));
            }
        }

        QString currentOptionsLabel() const
        {
            if (!optionsWidget)
            {
                return {};
            }
            auto* label = optionsWidget->findChild<QLabel*>();
            return label ? label->text() : QString();
        }
    };
};
}  // namespace

TEST_F(BlockFixture, 注册的命令类型与打断方式)
{
    const CommandRegistry& registry = CommandRegistry::instance();
    for (const char* id : {"ext.block.create", "ext.block.insert", "ext.block.edit", "ext.block.define_attributes"})
    {
        EXPECT_EQ(registry.kind(id), CommandKind::Exclusive) << id;
    }
    for (const char* id : {"ext.block.delete", "ext.block.save", "ext.block.import"})
    {
        EXPECT_EQ(registry.kind(id), CommandKind::Instant) << id;
        EXPECT_EQ(registry.instantInterrupt(id), InstantInterrupt::EndUninterruptible) << id;
    }
    // 原 ActionBlocksSaveAs 是排他的
    EXPECT_EQ(registry.instantInterrupt("ext.block.save_as"), InstantInterrupt::EndAll);
    // 块编辑已改为作用域式会话，不再注册重入伪命令
    EXPECT_FALSE(registry.hasCommand("ext.block.reenter_edit"));
}

TEST_F(BlockFixture, 原内置ID不再存在)
{
    const CommandRegistry& registry = CommandRegistry::instance();
    for (const char* id : {"blocks.create", "blocks.edit", "blocks.insert", "blocks.insert_prepare", "blocks.save",
                           "blocks.save_as", "blocks.delete", "blocks.import", "blocks.define_attributes"})
    {
        EXPECT_FALSE(registry.hasCommand(id)) << id;
    }
}

TEST_F(BlockFixture, 按钮挂进宿主占位的块面板)
{
    EXPECT_EQ(extensionHost.ribbon.entriesOf(UIRibbonIds::kPanelDraw2dBlock).size(), 7u);
}

TEST_F(BlockFixture, 插入块先选块再放置选项条只在放置阶段)
{
    DmBlock* block = addBlock(QStringLiteral("door"));
    ASSERT_TRUE(start("ext.block.insert"));
    BlockInsertCommand* insert = insertCommand();
    ASSERT_NE(insert, nullptr);
    EXPECT_EQ(insert->block(), nullptr);
    // 选块阶段没有选项条，提示清空
    EXPECT_EQ(lastOptions("ext.block.insert"), nullptr);
    EXPECT_TRUE(ui.lastHint().isEmpty());
    move(5, 5);
    EXPECT_EQ(previewCount(), 0);

    // 在块列表里点了一个块
    {
        ExclusiveCommandBus::DispatchScope scope(&bus);
        insert->chooseBlock(block);
    }
    EXPECT_EQ(insert->block(), block);
    EXPECT_EQ(doc.getBlockTable()->getActive(), block);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify reference point"));
    ASSERT_NE(lastOptions("ext.block.insert"), nullptr);
    EXPECT_TRUE(lastOptions("ext.block.insert")->on);
    move(10, 10);
    EXPECT_EQ(previewCount(), 1);

    // 右键回到选块：选项条收起，预览清除，块列表仍在
    rightClick();
    EXPECT_TRUE(bus.hasActiveCommand());
    EXPECT_EQ(insert->block(), nullptr);
    EXPECT_FALSE(lastOptions("ext.block.insert")->on);
    EXPECT_EQ(previewCount(), 0);

    // 选块阶段在画布上单击结束命令
    click(5, 5);
    EXPECT_FALSE(bus.hasActiveCommand());
}

TEST_F(BlockFixture, 插入块命令行改角度并刷新选项条)
{
    DmBlock* block = addBlock(QStringLiteral("window"));
    ASSERT_TRUE(start("ext.block.insert"));
    BlockInsertCommand* insert = insertCommand();
    ASSERT_NE(insert, nullptr);
    {
        ExclusiveCommandBus::DispatchScope scope(&bus);
        insert->chooseBlock(block);
    }

    // 原 Action 不接受这些文本（随后还会被当作新命令解析），这里只看状态
    typeText(QStringLiteral("angle"));
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Enter angle:"));
    typeText(QStringLiteral("30"));
    EXPECT_NEAR(insert->angle(), Math2d::deg2rad(30.0), 1e-9);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify reference point"));
    ASSERT_NE(lastOptions("ext.block.insert"), nullptr);
    EXPECT_TRUE(lastOptions("ext.block.insert")->update);

    // 换一个块重新开始放置：选项复位（随后由选项条按保存的设置写入）
    DmBlock* other = addBlock(QStringLiteral("table"));
    {
        ExclusiveCommandBus::DispatchScope scope(&bus);
        insert->chooseBlock(other);
    }
    EXPECT_EQ(insert->block(), other);
    EXPECT_DOUBLE_EQ(insert->angle(), 0.0);
    endCommand();
}

TEST_F(BlockFixture, 定义属性取消对话框时启动失败)
{
    // 对话框工厂的默认实现返回"取消"
    EXPECT_FALSE(start("ext.block.define_attributes"));
    EXPECT_EQ(dialogs.shown, std::vector<QString>{QStringLiteral("UIDlgDefineAttribute")});
    EXPECT_FALSE(bus.hasActiveCommand());
}

TEST_F(BlockFixture, 块参照的属性对话框)
{
    const CommandRegistry& registry = CommandRegistry::instance();
    EXPECT_EQ(registry.propertyEditor(DmBlockReference::getClassTypeId()), QStringLiteral("ext.block.properties"));
    EXPECT_EQ(registry.propertyEditor(DmAttributeDefinition::getClassTypeId()), QStringLiteral("ext.block.properties"));
    EXPECT_EQ(registry.kind(QStringLiteral("ext.block.properties")), CommandKind::Instant);

    DmBlock* block = addBlock(QStringLiteral("门"));
    auto* insert = new DmBlockReference(nullptr, DmBlockReferenceData(block->getName(), GePoint3d(0, 0, 0), GeVector3d(1, 1, 1),
                                                                      0.0, 1, 1, GeVector3d(0, 0, 0)));
    insert->setDocument(&doc);
    ASSERT_TRUE(doc.activeSpace()->add_direct(insert));
    EXPECT_TRUE(registry.runInstant(QStringLiteral("ext.block.properties"),
                                    CommandContext{&doc, &view, &selection, insert}));
    EXPECT_EQ(dialogs.shown, std::vector<QString>{QStringLiteral("UIDlgInsert")});
}

TEST_F(BlockFixture, 创建块指定基点后弹出块对话框取消时不建块)
{
    auto* line = new DmLine(GePoint3d(0, 0, 0), GePoint3d(10, 0, 0));
    line->calculateBorders();
    ASSERT_TRUE(doc.activeSpace()->add_direct(line));
    selection.add(line);
    const unsigned blocks = doc.getBlockTable()->count();

    ASSERT_TRUE(start("ext.block.create"));
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify reference point"));
    typeCoordinate(5, 5);

    EXPECT_EQ(dialogs.shown, std::vector<QString>{QStringLiteral("UIBlockDialog")});
    EXPECT_EQ(doc.getBlockTable()->count(), blocks);
    EXPECT_FALSE(bus.hasActiveCommand());
}

TEST_F(BlockFixture, 没有文档时即时命令什么也不做)
{
    const CommandRegistry& registry = CommandRegistry::instance();
    for (const char* id : {"ext.block.delete", "ext.block.save", "ext.block.save_as", "ext.block.import"})
    {
        EXPECT_TRUE(registry.runInstant(QString::fromLatin1(id), CommandContext{})) << id;
    }
    // 空事件或有文档但不在块编辑中：不进入编辑模式
    extensionHost.events.publish(DocumentHistoryChangedEvent{});
    extensionHost.events.publish(DocumentHistoryChangedEvent{&doc});
    EXPECT_EQ(bus.editMode(), nullptr);
}

TEST_F(BlockFixture, 块编辑放弃修改彻底回滚且主栈零污染)
{
    BlockEditUiRecorder editUi;
    HostUiService::instance()->setService(&editUi);

    DmBlock* block = addBlock(QStringLiteral("Box"));
    auto* origLine = new DmLine(nullptr, LineData(GePoint3d(0, 0, 0), GePoint3d(10, 0, 0)));
    origLine->setDocument(&doc);
    ASSERT_TRUE(block->getEntityTable().add_direct(origLine));
    auto* ref = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("Box"), GePoint3d(0, 0, 0), GeVector3d(1, 1, 1), 0.0, 1, 1, GeVector3d(0, 0, 0)));
    ref->setDocument(&doc);
    ASSERT_TRUE(doc.modelSpace()->add_direct(ref));
    doc.markSaved();

    selection.add(ref);
    ASSERT_TRUE(start("ext.block.edit"));
    auto* mode = dynamic_cast<BlockEditTool*>(bus.editMode());
    ASSERT_NE(mode, nullptr);
    EXPECT_EQ(doc.editSessionDepth(), 1u);
    EXPECT_EQ(editUi.currentOptionsLabel(), QStringLiteral("Editing Block: Box"));

    // 块内同时执行修改与新增
    {
        Transaction tx("Edit box", &doc);
        tx.start();
        tx.modify(origLine);
        origLine->move(GeVector3d(5, 0, 0));
        auto* added = new DmLine(nullptr, LineData(GePoint3d(0, 5, 0), GePoint3d(10, 5, 0)));
        added->setDocument(&doc);
        doc.activeSpace()->add(added);
        tx.commit();
    }
    EXPECT_EQ(block->getEntityTable().count(), 2u);
    EXPECT_TRUE(mode->hasModifications());

    // 放弃修改：彻底回滚且主栈零污染
    mode->completeEditing(false);
    for (int i = 0; i < 5 && bus.editMode(); ++i)
    {
        QCoreApplication::processEvents();
    }
    EXPECT_EQ(bus.editMode(), nullptr);
    EXPECT_EQ(doc.editSessionDepth(), 0u);
    EXPECT_EQ(block->getEntityTable().count(), 1u);
    EXPECT_EQ(origLine->getStartpoint(), GePoint3d(0, 0, 0));
    EXPECT_FALSE(doc.canUndo());
    EXPECT_FALSE(doc.isModified());

    HostUiService::instance()->setService(&ui);
}

TEST_F(BlockFixture, 多层嵌套块编辑与选项条层级显示及循环编辑拦截)
{
    BlockEditUiRecorder editUi;
    HostUiService::instance()->setService(&editUi);

    DmBlock* assembly = addBlock(QStringLiteral("Assembly"));
    DmBlock* door = addBlock(QStringLiteral("Door"));
    auto* doorLine = new DmLine(nullptr, LineData(GePoint3d(0, 0, 0), GePoint3d(5, 0, 0)));
    doorLine->setDocument(&doc);
    ASSERT_TRUE(door->getEntityTable().add_direct(doorLine));

    auto* doorRefInAssembly = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("Door"), GePoint3d(0, 0, 0), GeVector3d(1, 1, 1), 0.0, 1, 1, GeVector3d(0, 0, 0)));
    doorRefInAssembly->setDocument(&doc);
    ASSERT_TRUE(assembly->getEntityTable().add_direct(doorRefInAssembly));

    // 在 Door 内放一个指向 Assembly 的循环参照用于拦截测试
    auto* cyclicRef = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("Assembly"), GePoint3d(0, 0, 0), GeVector3d(1, 1, 1), 0.0, 1, 1, GeVector3d(0, 0, 0)));
    cyclicRef->setDocument(&doc);
    ASSERT_TRUE(door->getEntityTable().add_direct(cyclicRef));

    auto* assemblyRef = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("Assembly"), GePoint3d(0, 0, 0), GeVector3d(1, 1, 1), 0.0, 1, 1, GeVector3d(0, 0, 0)));
    assemblyRef->setDocument(&doc);
    ASSERT_TRUE(doc.modelSpace()->add_direct(assemblyRef));
    doc.markSaved();

    // 对话框默认选第 0 项（Assembly），确认进入第一层
    dialogs.result = QDialog::Accepted;
    selection.add(assemblyRef);
    ASSERT_TRUE(start("ext.block.edit"));
    auto* mode = dynamic_cast<BlockEditTool*>(bus.editMode());
    ASSERT_NE(mode, nullptr);
    EXPECT_EQ(mode->sessionDepth(), 1u);
    EXPECT_EQ(mode->blockDisplayPath(), QStringLiteral("Assembly"));
    EXPECT_EQ(editUi.currentOptionsLabel(), QStringLiteral("Editing Block: Assembly"));

    // 在 Assembly 内再次运行 ext.block.edit 进入嵌套块 Door（复用同一个 BlockEditTool）
    selection.add(doorRefInAssembly);
    ASSERT_TRUE(start("ext.block.edit"));
    EXPECT_EQ(bus.editMode(), mode);
    EXPECT_EQ(mode->sessionDepth(), 2u);
    EXPECT_EQ(mode->blockDisplayPath(), QStringLiteral("Assembly > Door"));
    EXPECT_EQ(editUi.currentOptionsLabel(), QStringLiteral("Editing Block: Assembly > Door"));

    // 尝试编辑已在编辑栈中的 Assembly：应被阻止且深度不变
    selection.add(cyclicRef);
    EXPECT_FALSE(start("ext.block.edit"));
    EXPECT_EQ(bus.editMode(), mode);
    EXPECT_EQ(mode->sessionDepth(), 2u);
    ASSERT_FALSE(editUi.messages.empty());
    EXPECT_EQ(editUi.messages.back(), QStringLiteral("Block \"Assembly\" is already being edited."));

    // 在 Door 内新增一条线并保存退出最内层，回到 Assembly
    {
        Transaction tx("Add line in door", &doc);
        tx.start();
        auto* extra = new DmLine(nullptr, LineData(GePoint3d(0, 2, 0), GePoint3d(5, 2, 0)));
        extra->setDocument(&doc);
        doc.activeSpace()->add(extra);
        tx.commit();
    }
    EXPECT_EQ(door->getEntityTable().count(), 3u);

    mode->completeEditing(true);
    EXPECT_EQ(bus.editMode(), mode);
    EXPECT_EQ(mode->sessionDepth(), 1u);
    EXPECT_EQ(mode->blockDisplayPath(), QStringLiteral("Assembly"));
    EXPECT_EQ(editUi.currentOptionsLabel(), QStringLiteral("Editing Block: Assembly"));
    EXPECT_TRUE(doc.canUndo());
    EXPECT_EQ(doc.undoManager().undoCount(), 1u);
    EXPECT_EQ(doc.undoManager().undoName(), "Edit Block: Door");

    // 放弃外层 Assembly：连同刚才提交的 Door 修改一并回滚
    mode->completeEditing(false);
    for (int i = 0; i < 5 && bus.editMode(); ++i)
    {
        QCoreApplication::processEvents();
    }
    EXPECT_EQ(bus.editMode(), nullptr);
    EXPECT_EQ(doc.editSessionDepth(), 0u);
    EXPECT_EQ(door->getEntityTable().count(), 2u);
    EXPECT_FALSE(doc.canUndo());
    EXPECT_FALSE(doc.isModified());

    HostUiService::instance()->setService(&ui);
}

TEST_F(BlockFixture, 视图关闭时安全丢弃嵌套块编辑栈)
{
    BlockEditUiRecorder editUi;
    HostUiService::instance()->setService(&editUi);

    DmBlock* outer = addBlock(QStringLiteral("Outer"));
    DmBlock* inner = addBlock(QStringLiteral("Inner"));
    auto* innerRef = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("Inner"), GePoint3d(0, 0, 0), GeVector3d(1, 1, 1), 0.0, 1, 1, GeVector3d(0, 0, 0)));
    innerRef->setDocument(&doc);
    ASSERT_TRUE(outer->getEntityTable().add_direct(innerRef));
    auto* outerRef = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("Outer"), GePoint3d(0, 0, 0), GeVector3d(1, 1, 1), 0.0, 1, 1, GeVector3d(0, 0, 0)));
    outerRef->setDocument(&doc);
    ASSERT_TRUE(doc.modelSpace()->add_direct(outerRef));
    doc.markSaved();

    dialogs.result = QDialog::Accepted;
    selection.add(outerRef);
    ASSERT_TRUE(start("ext.block.edit"));
    selection.add(innerRef);
    ASSERT_TRUE(start("ext.block.edit"));
    ASSERT_EQ(doc.editSessionDepth(), 2u);

    {
        Transaction tx("Add line in inner", &doc);
        tx.start();
        auto* line = new DmLine(nullptr, LineData(GePoint3d(0, 0, 0), GePoint3d(3, 0, 0)));
        line->setDocument(&doc);
        doc.activeSpace()->add(line);
        tx.commit();
    }
    ASSERT_EQ(inner->getEntityTable().count(), 1u);

    EXPECT_TRUE(bus.endAll(CommandEndReason::ViewClosing));
    EXPECT_EQ(editUi.questions, 0);
    EXPECT_EQ(doc.editSessionDepth(), 0u);
    EXPECT_EQ(doc.activeEditBlock(), nullptr);
    EXPECT_EQ(bus.editMode(), nullptr);
    EXPECT_EQ(inner->getEntityTable().count(), 0u);
    EXPECT_FALSE(doc.isModified());

    HostUiService::instance()->setService(&ui);
}

TEST_F(BlockFixture, 块列表控件生成缩略图并支持选择嵌套块)
{
    DmBlock* block1 = addBlock(QStringLiteral("1"));
    auto* line1 = new DmLine(nullptr, LineData(GePoint3d(0, 0, 0), GePoint3d(20, 0, 0)));
    line1->setDocument(&doc);
    ASSERT_TRUE(block1->getEntityTable().add_direct(line1));

    DmBlock* block2 = addBlock(QStringLiteral("2"));
    auto* nested = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("1"), GePoint3d(5, 5, 0), GeVector3d(1, 1, 1), 0.0, 1, 1, GeVector3d(0, 0, 0)));
    nested->setDocument(&doc);
    nested->update();
    ASSERT_TRUE(block2->getEntityTable().add_direct(nested));

    DmBlock* chosen = nullptr;
    QWidget host;
    UIBlockListWidget list([&](DmBlock* blk) { chosen = blk; }, &host);
    list.resize(300, 600);
    list.setBlockList(doc.getBlockTable(), nullptr);

    const QList<ModelWidget*> items = list.findChildren<ModelWidget*>();
    ASSERT_EQ(items.size(), 2);
    auto* item2 = list.findChild<ModelWidget*>(QStringLiteral("blockItem_2"));
    ASSERT_NE(item2, nullptr);
    auto* preview2 = list.findChild<QLabel*>(QStringLiteral("blockPreview_2"));
    ASSERT_NE(preview2, nullptr);
    EXPECT_FALSE(preview2->pixmap().isNull());
    EXPECT_EQ(preview2->pixmap().deviceIndependentSize().toSize(), QSize(140, 125));

    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(10, 10), QPointF(10, 10), Qt::LeftButton, Qt::NoButton,
                        Qt::NoModifier);
    QCoreApplication::sendEvent(item2, &release);
    EXPECT_EQ(chosen, block2);
    EXPECT_EQ(doc.getBlockTable()->getActive(), block2);
}

TEST_F(BlockFixture, 块列表与块删除对话框不展示保留空间块)
{
    addBlock(QStringLiteral("UserBlock"));
    ASSERT_NE(doc.createLayout(QStringLiteral("Sheet2")), nullptr);
    ASSERT_NE(doc.getBlockTable()->find(DmBlockTable::kModelSpaceName), nullptr);
    ASSERT_NE(doc.getBlockTable()->find(DmBlockTable::kPaperSpaceName), nullptr);
    ASSERT_NE(doc.getBlockTable()->find(QStringLiteral("*Paper_Space0")), nullptr);

    // 1. UIBlockListWidget 不展示 *Model_Space / *Paper_Space / *Paper_Space0
    QWidget host;
    UIBlockListWidget list([](DmBlock*) {}, &host);
    list.resize(300, 600);
    list.setBlockList(doc.getBlockTable(), nullptr);

    const QList<ModelWidget*> items = list.findChildren<ModelWidget*>();
    ASSERT_EQ(items.size(), 1);
    EXPECT_NE(list.findChild<ModelWidget*>(QStringLiteral("blockItem_UserBlock")), nullptr);
    EXPECT_EQ(list.findChild<ModelWidget*>(QStringLiteral("blockItem_*Model_Space")), nullptr);
    EXPECT_EQ(list.findChild<ModelWidget*>(QStringLiteral("blockItem_*Paper_Space")), nullptr);
    EXPECT_EQ(list.findChild<ModelWidget*>(QStringLiteral("blockItem_*Paper_Space0")), nullptr);

    // 2. UIBlockDelete 不展示保留空间块与用户布局空间块
    UIBlockDelete deleteDialog;
    deleteDialog.setDocument(&doc, nullptr);
    deleteDialog.setBlockTable(doc.getBlockTable());
    auto* listWidget = deleteDialog.findChild<QListWidget*>(QStringLiteral("blockListWidget"));
    ASSERT_NE(listWidget, nullptr);
    ASSERT_EQ(listWidget->count(), 1);
    EXPECT_EQ(listWidget->item(0)->text(), QStringLiteral("UserBlock"));
}
