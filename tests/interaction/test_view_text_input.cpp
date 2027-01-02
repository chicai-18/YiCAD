/// @file test_view_text_input.cpp
/// @brief BasePlaceTool 与 UIView 文本输入模式、ShortcutOverride、IME 路由及命令结束兜底清理单测

#include <gtest/gtest.h>

#include <memory>
#include <vector>

#include <QColor>
#include <QCoreApplication>
#include <QEvent>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QRect>
#include <QString>

#include "AppDocument.h"
#include "BaseExclusiveCommand.h"
#include "BasePlaceTool.h"
#include "DmLine.h"
#include "GuiOverlayPrimitive.h"
#include "UIView.h"
#include "ViewToolControl.h"
#include "support/FakeDocumentManager.h"
#include "support/FakeDocumentView.h"

namespace
{
/// @brief 暴露受保护事件钩子以便在无 GPU 环境下测试 UIView 的文本输入路由
class TestableUIView : public UIView
{
public:
    using UIView::focusNextPrevChild;
    using UIView::inputMethodEvent;
    using UIView::inputMethodQuery;
    using UIView::UIView;
};

/// @brief 析构时置位的直线，用于验证兜底清理借用预览时不 delete 实体
struct TrackedLine : public DmLine
{
    bool& destroyed;

    TrackedLine(bool& flag)
        : DmLine(nullptr, LineData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0)))
        , destroyed(flag)
    {
    }

    ~TrackedLine() override { destroyed = true; }
};

/// @brief 记录键盘与 IME 事件的放置工具
class TextInputTestTool : public BasePlaceTool
{
public:
    using BasePlaceTool::BasePlaceTool;

    int keyPressCount = 0;
    int keyReleaseCount = 0;
    int imeCount = 0;
    int lastKey = 0;
    QString lastCommitText;
    bool acceptKeyPress = true;
    bool acceptKeyRelease = true;
    bool acceptIme = true;
    QVariant cursorRect;

protected:
    void updateHints() override {}

    void onKeyPress(QKeyEvent* e) override
    {
        ++keyPressCount;
        lastKey = e->key();
        if (acceptKeyPress)
        {
            e->accept();
        }
        else
        {
            e->ignore();
        }
    }

    void onKeyRelease(QKeyEvent* e) override
    {
        ++keyReleaseCount;
        if (acceptKeyRelease)
        {
            e->accept();
        }
        else
        {
            e->ignore();
        }
    }

    void onInputMethodEvent(QInputMethodEvent* e) override
    {
        ++imeCount;
        lastCommitText = e->commitString();
        if (acceptIme)
        {
            e->accept();
        }
        else
        {
            e->ignore();
        }
    }

    QVariant onInputMethodQuery(Qt::InputMethodQuery query) const override
    {
        if (query == Qt::ImCursorRectangle)
        {
            return cursorRect;
        }
        return QVariant();
    }
};

/// @brief 简单的默认 BasePlaceTool，用于测试默认 IME 钩子行为
class DefaultPlaceTool : public BasePlaceTool
{
public:
    using BasePlaceTool::BasePlaceTool;

protected:
    void updateHints() override {}
};

/// @brief 可配置是否在激活时开启文本输入、叠层和借用预览的测试命令
class TextInputTestCommand : public BaseExclusiveCommand
{
public:
    struct Config
    {
        bool enableTextInput = false;
        bool installOverlay = false;
        DmEntity* borrowedEntity = nullptr;
    };

    explicit TextInputTestCommand(Config config = {})
        : m_config(config)
    {
    }

    TextInputTestTool* tool() const { return m_tool.get(); }

protected:
    bool onActivate() override
    {
        m_tool = std::make_unique<TextInputTestTool>(*this, document(), view());
        viewToolControl()->activate(m_tool.get());
        if (m_config.enableTextInput)
        {
            view()->setTextInputActive(true);
        }
        if (m_config.installOverlay)
        {
            view()->setToolOverlays({{GuiOverlayLayer::Underlay, GuiOverlayKind::FillRect, GePoint3d(0.0, 0.0, 0.0),
                                      GePoint3d(10.0, 10.0, 0.0), QColor(100, 100, 100, 80)}});
        }
        if (m_config.borrowedEntity)
        {
            view()->setBorrowedPreviewEntity(m_config.borrowedEntity);
        }
        return true;
    }

    void onDeactivate() override
    {
        // 故意不清理 textInput / toolOverlays / borrowedPreview，用于验证 UIView::onCommandFinished 兜底清理
        if (m_tool && viewToolControl())
        {
            viewToolControl()->deactivate(m_tool.get());
        }
        m_tool.reset();
    }

private:
    Config m_config;
    std::unique_ptr<TextInputTestTool> m_tool;
};

struct KeySpec
{
    int key = 0;
    Qt::KeyboardModifiers mods = Qt::NoModifier;
    QString text;
};
}  // namespace

TEST(ViewTextInputTest, BasePlaceTool默认与覆写IME钩子)
{
    FakeDocumentView view;
    TextInputTestCommand cmd;
    DefaultPlaceTool defaultTool(cmd, nullptr, &view);

    QInputMethodEvent ime;
    ime.setCommitString(QStringLiteral("测试"));
    ime.accept();
    EXPECT_EQ(defaultTool.inputMethodEvent(&ime), ViewToolResult::NotHandled);
    EXPECT_FALSE(ime.isAccepted());
    EXPECT_FALSE(defaultTool.inputMethodQuery(Qt::ImCursorRectangle).isValid());

    TextInputTestTool customTool(cmd, nullptr, &view);
    customTool.cursorRect = QRect(12, 34, 1, 18);
    customTool.acceptIme = true;
    EXPECT_EQ(customTool.inputMethodEvent(&ime), ViewToolResult::Handled);
    EXPECT_TRUE(ime.isAccepted());
    EXPECT_EQ(customTool.lastCommitText, QStringLiteral("测试"));
    EXPECT_EQ(customTool.inputMethodQuery(Qt::ImCursorRectangle).toRect(), QRect(12, 34, 1, 18));

    customTool.acceptIme = false;
    EXPECT_EQ(customTool.inputMethodEvent(&ime), ViewToolResult::NotHandled);
    EXPECT_FALSE(ime.isAccepted());
}

TEST(ViewTextInputTest, 文本输入模式状态切换与幂等恢复)
{
    yicad_test::FakeDocumentManager docMgr;
    AppDocument doc(docMgr);
    TestableUIView view(nullptr, Qt::WindowFlags(), &doc);

    view.setFocusPolicy(Qt::ClickFocus);
    view.setAttribute(Qt::WA_InputMethodEnabled, false);
    ASSERT_FALSE(view.isTextInputActive());
    ASSERT_EQ(view.focusPolicy(), Qt::ClickFocus);
    ASSERT_FALSE(view.testAttribute(Qt::WA_InputMethodEnabled));

    view.setTextInputActive(true);
    EXPECT_TRUE(view.isTextInputActive());
    EXPECT_EQ(view.focusPolicy(), Qt::StrongFocus);
    EXPECT_TRUE(view.testAttribute(Qt::WA_InputMethodEnabled));
    EXPECT_FALSE(view.focusNextPrevChild(true));
    EXPECT_FALSE(view.focusNextPrevChild(false));

    // 重复开启应幂等，不覆盖保存的原始焦点策略与 IME 属性
    view.setTextInputActive(true);
    EXPECT_TRUE(view.isTextInputActive());
    EXPECT_EQ(view.focusPolicy(), Qt::StrongFocus);
    EXPECT_TRUE(view.testAttribute(Qt::WA_InputMethodEnabled));

    view.setTextInputActive(false);
    EXPECT_FALSE(view.isTextInputActive());
    EXPECT_EQ(view.focusPolicy(), Qt::ClickFocus);
    EXPECT_FALSE(view.testAttribute(Qt::WA_InputMethodEnabled));

    // 重复关闭同样安全
    view.setTextInputActive(false);
    EXPECT_FALSE(view.isTextInputActive());
    EXPECT_EQ(view.focusPolicy(), Qt::ClickFocus);
    EXPECT_FALSE(view.testAttribute(Qt::WA_InputMethodEnabled));
}

TEST(ViewTextInputTest, ShortcutOverride按文本输入模式拦截编辑快捷键)
{
    yicad_test::FakeDocumentManager docMgr;
    AppDocument doc(docMgr);
    TestableUIView view(nullptr, Qt::WindowFlags(), &doc);

    auto sendShortcutOverride = [&view](const KeySpec& spec) -> bool
    {
        QKeyEvent ev(QEvent::ShortcutOverride, spec.key, spec.mods, spec.text);
        ev.ignore();
        QCoreApplication::sendEvent(&view, &ev);
        return ev.isAccepted();
    };

    // 关闭态：一律不拦截
    const std::vector<KeySpec> inactiveKeys = {
        {Qt::Key_Z, Qt::ControlModifier, {}},
        {Qt::Key_Return, Qt::NoModifier, {}},
        {Qt::Key_Delete, Qt::NoModifier, {}},
        {Qt::Key_Tab, Qt::NoModifier, {}},
        {Qt::Key_A, Qt::NoModifier, QStringLiteral("a")},
    };
    for (const KeySpec& spec : inactiveKeys)
    {
        EXPECT_FALSE(sendShortcutOverride(spec)) << "inactive key=" << spec.key;
    }

    // 开启态：编辑快捷键与可打印键应被接受
    view.setTextInputActive(true);
    const std::vector<KeySpec> acceptedKeys = {
        {Qt::Key_Z, Qt::ControlModifier, {}},
        {Qt::Key_Y, Qt::ControlModifier, {}},
        {Qt::Key_C, Qt::ControlModifier, {}},
        {Qt::Key_X, Qt::ControlModifier, {}},
        {Qt::Key_V, Qt::ControlModifier, {}},
        {Qt::Key_A, Qt::ControlModifier, {}},
        {Qt::Key_Return, Qt::NoModifier, {}},
        {Qt::Key_Enter, Qt::NoModifier, {}},
        {Qt::Key_Delete, Qt::NoModifier, {}},
        {Qt::Key_Backspace, Qt::NoModifier, {}},
        {Qt::Key_Escape, Qt::NoModifier, {}},
        {Qt::Key_Tab, Qt::NoModifier, {}},
        {Qt::Key_Left, Qt::NoModifier, {}},
        {Qt::Key_Right, Qt::NoModifier, {}},
        {Qt::Key_Up, Qt::NoModifier, {}},
        {Qt::Key_Down, Qt::NoModifier, {}},
        {Qt::Key_A, Qt::NoModifier, QStringLiteral("a")},
    };
    for (const KeySpec& spec : acceptedKeys)
    {
        EXPECT_TRUE(sendShortcutOverride(spec)) << "active key=" << spec.key;
    }

    // 文件/窗口级快捷键不应被拦截
    const std::vector<KeySpec> passthroughKeys = {
        {Qt::Key_S, Qt::ControlModifier, {}},
        {Qt::Key_O, Qt::ControlModifier, {}},
        {Qt::Key_N, Qt::ControlModifier, {}},
        {Qt::Key_F4, Qt::AltModifier, {}},
    };
    for (const KeySpec& spec : passthroughKeys)
    {
        EXPECT_FALSE(sendShortcutOverride(spec)) << "passthrough key=" << spec.key;
    }
}

TEST(ViewTextInputTest, 键盘与IME事件按文本输入模式路由)
{
    yicad_test::FakeDocumentManager docMgr;
    AppDocument doc(docMgr);
    TestableUIView view(nullptr, Qt::WindowFlags(), &doc);

    auto command = std::make_unique<TextInputTestCommand>();
    TextInputTestCommand* rawCmd = command.get();
    ASSERT_TRUE(view.startCommand(std::move(command)));
    TextInputTestTool* tool = rawCmd->tool();
    ASSERT_NE(tool, nullptr);
    tool->cursorRect = QRect(45, 67, 2, 20);

    // 关闭态：有文档时按键直接忽略，IME 不进入工具，ImCursorRectangle 无效
    QKeyEvent pressInactive(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
    QKeyEvent releaseInactive(QEvent::KeyRelease, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
    QCoreApplication::sendEvent(&view, &pressInactive);
    QCoreApplication::sendEvent(&view, &releaseInactive);
    EXPECT_FALSE(pressInactive.isAccepted());
    EXPECT_FALSE(releaseInactive.isAccepted());
    EXPECT_EQ(tool->keyPressCount, 0);
    EXPECT_EQ(tool->keyReleaseCount, 0);

    QInputMethodEvent imeInactive;
    imeInactive.setCommitString(QStringLiteral("中"));
    view.inputMethodEvent(&imeInactive);
    EXPECT_EQ(tool->imeCount, 0);
    // QWidget::inputMethodQuery(ImCursorRectangle) 默认返回控件矩形，这里断言未取到工具光标矩形且 ImEnabled 为 false
    EXPECT_NE(view.inputMethodQuery(Qt::ImCursorRectangle).toRect(), QRect(45, 67, 2, 20));
    EXPECT_FALSE(view.inputMethodQuery(Qt::ImEnabled).toBool());

    // 开启态：按键与 IME 直达业务工具，ImCursorRectangle 与 ImEnabled 有效
    view.setTextInputActive(true);
    QKeyEvent pressActive(QEvent::KeyPress, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
    QKeyEvent releaseActive(QEvent::KeyRelease, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
    QCoreApplication::sendEvent(&view, &pressActive);
    QCoreApplication::sendEvent(&view, &releaseActive);
    EXPECT_TRUE(pressActive.isAccepted());
    EXPECT_TRUE(releaseActive.isAccepted());
    EXPECT_EQ(tool->keyPressCount, 1);
    EXPECT_EQ(tool->keyReleaseCount, 1);
    EXPECT_EQ(tool->lastKey, Qt::Key_A);

    // 工具忽略按键时事件保持未接受
    tool->acceptKeyPress = false;
    QKeyEvent ignoredPress(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QCoreApplication::sendEvent(&view, &ignoredPress);
    EXPECT_FALSE(ignoredPress.isAccepted());
    EXPECT_EQ(tool->keyPressCount, 2);

    QInputMethodEvent imeActive;
    imeActive.setCommitString(QStringLiteral("中文"));
    view.inputMethodEvent(&imeActive);
    EXPECT_EQ(tool->imeCount, 1);
    EXPECT_EQ(tool->lastCommitText, QStringLiteral("中文"));
    EXPECT_EQ(view.inputMethodQuery(Qt::ImCursorRectangle).toRect(), QRect(45, 67, 2, 20));
    EXPECT_TRUE(view.inputMethodQuery(Qt::ImEnabled).toBool());

    EXPECT_TRUE(view.killAllActions());
}

TEST(ViewTextInputTest, 命令结束统一兜底复位文本输入叠层与借用预览)
{
    yicad_test::FakeDocumentManager docMgr;
    AppDocument doc(docMgr);
    TestableUIView view(nullptr, Qt::WindowFlags(), &doc);
    view.setFocusPolicy(Qt::NoFocus);
    view.setAttribute(Qt::WA_InputMethodEnabled, false);

    bool destroyed = false;
    auto borrowed = std::make_unique<TrackedLine>(destroyed);

    TextInputTestCommand::Config cfg;
    cfg.enableTextInput = true;
    cfg.installOverlay = true;
    cfg.borrowedEntity = borrowed.get();
    ASSERT_TRUE(view.startCommand(std::make_unique<TextInputTestCommand>(cfg)));

    EXPECT_TRUE(view.isTextInputActive());
    EXPECT_TRUE(view.hasToolOverlays());
    EXPECT_TRUE(view.hasBorrowedPreview());
    EXPECT_EQ(view.focusPolicy(), Qt::StrongFocus);
    EXPECT_TRUE(view.testAttribute(Qt::WA_InputMethodEnabled));

    ASSERT_TRUE(view.killAllActions());

    EXPECT_FALSE(view.isTextInputActive());
    EXPECT_FALSE(view.hasToolOverlays());
    EXPECT_FALSE(view.hasBorrowedPreview());
    EXPECT_EQ(view.focusPolicy(), Qt::NoFocus);
    EXPECT_FALSE(view.testAttribute(Qt::WA_InputMethodEnabled));
    EXPECT_FALSE(destroyed);
}
