/// @file test_modify_commands.cpp
/// @brief 修改与查询命令（业务工具化第三步第④批）的单元测试
///
/// 对照原 Action 的行为：注册类型、第一步提示、选项条、右键结束、命令行
/// 选项、拾取实体后的提示与高亮，以及迁移时修正的"预览隐藏的实体结束后仍不可见"。
/// 不执行提交（见 CommandTestFixture.h）。

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include "DmSpline.h"
#include "DmPoint.h"
#include "DmImage.h"
#include "BaseExclusiveCommand.h"
#include "DmEntityGroup.h"
#include "CircleData.h"
#include "DmArc.h"
#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmCircle.h"
#include "DmClipboard.h"
#include "DmCurve.h"
#include "DmDimLinear.h"
#include "DmDimensionStyleTable.h"
#include "DmDocumentListener.h"
#include "DmEllipse.h"
#include "DmLayer.h"
#include "DmLayerTable.h"
#include "DmLeader.h"
#include "DmLine.h"
#include "DmLineTypeTable.h"
#include "DmMText.h"
#include "DmPolyline.h"
#include "DmProxyEntity.h"
#include "DmText.h"
#include "DmTextStyleTable.h"
#include "EllipseData.h"
#include "GiStream.h"
#include "LineData.h"
#include "ModifyBevelCommand.h"
#include "ModifyRoundCommand.h"
#include "ModifySingleOffsetCommand.h"
#include "PolylineData.h"
#include "Transaction.h"
#include "support/CommandTestFixture.h"

using namespace yicad_test;

namespace
{
struct FirstStep
{
    const char* id;
    const char* hint;  ///< 为空：原 Action 没有按键提示
    const char* right;
};

const FirstStep kCommands[] = {
    {"ext.measure.dist", "Specify first point of distance", "Cancel"},
    {"ext.measure.angle", "Specify first line", "Cancel"},
    {"ext.measure.area", "Specify first point of polygon", "Cancel"},
    {"ext.edit.paste", "Set reference point", "Cancel"},
    {"ext.modify.entity", "Click on entity to modify", "Cancel"},
    {"ext.modify.cut", "Specify entity to cut", "Cancel"},
    {"ext.modify.cut_2p", nullptr, nullptr},
    {"ext.modify.single_offset", "Choose the original entity", ""},
    {"ext.modify.polyline_add", "Specify polyline to add nodes", "Cancel"},
    {"ext.modify.polyline_append", "Specify the polyline somewhere near the beginning or end point",
     "Cancel"},
    {"ext.modify.polyline_del", "Specify polyline to delete node", "Cancel"},
    {"ext.modify.trim", "Select entitys", "Back"},
    {"ext.modify.bevel", "Specify first entity", "Back"},
    {"ext.modify.round", "Specify first entity", "Back"},
    {"ext.modify.extend", nullptr, nullptr},
};

/// @brief 什么也不做的交互命令，充当属性面板那样的交互式属性编辑命令
class PanelCommand : public BaseExclusiveCommand
{
protected:
    bool onActivate() override { return true; }
    void onDeactivate() override {}
};

struct ModifyFixture : BuiltinCommandFixture
{
    template <typename Command>
    Command* active() const
    {
        return dynamic_cast<Command*>(bus.activeCommand());
    }

    DmLine* addLine(const GePoint3d& p1, const GePoint3d& p2)
    {
        auto* line = new DmLine(nullptr, LineData(GePoint3d(p1.x, p1.y, p1.z), GePoint3d(p2.x, p2.y, p2.z)));
        line->calculateBorders();
        EXPECT_TRUE(doc.activeSpace()->add_direct(line));
        return line;
    }

    DmPolyline* addPolyline(const std::vector<GePoint3d>& pts, bool closed)
    {
        const size_t segments = closed ? pts.size() : pts.size() - 1;
        std::vector<double> bulges(segments, 0.0);
        std::vector<double> weights(segments * 2, 0.0);
        std::vector<GePoint3d> gePts;
        gePts.reserve(pts.size());
        for (const GePoint3d& p : pts)
        {
            gePts.emplace_back(p.x, p.y, p.z);
        }
        auto* poly = new DmPolyline(nullptr, PolylineData(gePts, bulges, weights, closed));
        poly->update(); // 由顶点生成各段子实体，拾取按子实体计算距离
        EXPECT_TRUE(doc.activeSpace()->add_direct(poly));
        return poly;
    }
};
}  // namespace

TEST_F(ModifyFixture, 注册为交互命令)
{
    for (const FirstStep& step : kCommands)
    {
        SCOPED_TRACE(step.id);
        EXPECT_EQ(CommandRegistry::instance().kind(step.id), CommandKind::Exclusive);
    }
}

TEST_F(ModifyFixture, 启动后给出第一步提示右键结束)
{
    for (const FirstStep& step : kCommands)
    {
        SCOPED_TRACE(step.id);
        ASSERT_TRUE(start(step.id));
        if (step.hint)
        {
            EXPECT_EQ(ui.lastHint(), QString::fromLatin1(step.hint));
            EXPECT_EQ(ui.lastRightHint(), QString::fromLatin1(step.right));
        }
        rightClick();
        EXPECT_FALSE(bus.hasActiveCommand());
    }
}

TEST_F(ModifyFixture, 倒角与圆角打开选项条结束时收起)
{
    for (const char* id : {"ext.modify.bevel", "ext.modify.round"})
    {
        SCOPED_TRACE(id);
        ASSERT_TRUE(start(id));
        ASSERT_NE(lastOptions(id), nullptr);
        EXPECT_TRUE(lastOptions(id)->on);
        EXPECT_FALSE(lastOptions(id)->update);
        endCommand();
        EXPECT_FALSE(lastOptions(id)->on);
    }
}

TEST_F(ModifyFixture, 倒角命令行设置长度)
{
    ASSERT_TRUE(start("ext.modify.bevel"));
    auto* bevel = active<ModifyBevelCommand>();
    ASSERT_NE(bevel, nullptr);

    EXPECT_TRUE(typeText(QStringLiteral("length1")));
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Enter length 1:"));
    EXPECT_TRUE(typeText(QStringLiteral("7")));
    EXPECT_DOUBLE_EQ(bevel->length1(), 7.0);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify first entity"));
    ASSERT_NE(lastOptions("ext.modify.bevel"), nullptr);
    EXPECT_TRUE(lastOptions("ext.modify.bevel")->update);

    // 输入无效时提示并回到原来的一步，长度不变
    EXPECT_TRUE(typeText(QStringLiteral("length1")));
    EXPECT_FALSE(typeText(QStringLiteral("abc")));
    EXPECT_EQ(ui.messages.back(), QStringLiteral("Not a valid expression"));
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify first entity"));
    EXPECT_DOUBLE_EQ(bevel->length1(), 7.0);

    // Commands::checkCommand 对 help/close/undo 以外的关键字都返回 true：
    // 排在前面的 "length1" 接住了所有文本，"length2" 与 "trim" 到不了（与原 Action 一致）
    EXPECT_TRUE(typeText(QStringLiteral("trim")));
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Enter length 1:"));
    EXPECT_TRUE(bevel->isTrimOn());
    endCommand();
}

TEST_F(ModifyFixture, 圆角命令行设置半径)
{
    ASSERT_TRUE(start("ext.modify.round"));
    auto* round = active<ModifyRoundCommand>();
    ASSERT_NE(round, nullptr);

    EXPECT_TRUE(typeText(QStringLiteral("radius")));
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Enter radius:"));
    EXPECT_TRUE(typeText(QStringLiteral("3")));
    EXPECT_DOUBLE_EQ(round->radius(), 3.0);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify first entity"));

    // 同上："radius" 接住了所有文本，"trim" 到不了
    EXPECT_TRUE(typeText(QStringLiteral("trim")));
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Enter radius:"));
    EXPECT_TRUE(round->isTrimOn());
    endCommand();
}

TEST_F(ModifyFixture, 圆角提交后取消全部高亮)
{
    DmLine* first = addLine(GePoint3d(0, 0), GePoint3d(10, 0));
    DmLine* second = addLine(GePoint3d(0, 0), GePoint3d(0, 10));
    ASSERT_TRUE(start("ext.modify.round"));
    auto* round = active<ModifyRoundCommand>();
    ASSERT_NE(round, nullptr);
    round->setRadius(2.0);
    // 不裁剪：两条线都不被修改。原先第一条线的高亮靠修改命令清位，这时就留下了
    round->setTrim(false);

    move(5, 0);
    click(5, 0);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify second entity"));
    move(0, 5);
    EXPECT_TRUE(highlight().contains(first));
    EXPECT_TRUE(highlight().contains(second));

    click(0, 5);
    EXPECT_EQ(doc.activeSpace()->count(), 3);  // 加了一段圆弧，两条线不变
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify first entity"));
    EXPECT_TRUE(highlight().entities().empty());
    endCommand();
}

TEST_F(ModifyFixture, 单个偏移选中实体后按选项条距离预览)
{
    DmLine* line = addLine(GePoint3d(0, 0), GePoint3d(10, 0));
    ASSERT_TRUE(start("ext.modify.single_offset"));
    ASSERT_NE(lastOptions("ext.modify.single_offset"), nullptr);
    EXPECT_TRUE(lastOptions("ext.modify.single_offset")->on);
    auto* offsetCommand = active<ModifySingleOffsetCommand>();
    ASSERT_NE(offsetCommand, nullptr);
    EXPECT_DOUBLE_EQ(offsetCommand->distance(), 30.0);

    click(5, 0);
    EXPECT_TRUE(highlight().contains(line));
    move(5, 5);
    ASSERT_EQ(previewCount(), 1);

    // 选项条（UIModifyOffsetOptions::updateDist）改写距离，下一次移动按新距离预览
    offsetCommand->setDistance(2.0);
    move(5, 6);
    ASSERT_EQ(previewCount(), 1);
    DmEntity* offset = view.getPreviewContainer()->entityAt(0);
    auto* offsetCurve = yicad_dynamic_cast<DmCurve>(offset);
    ASSERT_NE(offsetCurve, nullptr);
    ASSERT_TRUE(offsetCurve->getStartpoint().has_value());
    EXPECT_NEAR(offsetCurve->getStartpoint()->y, 2.0, 1e-9);

    // 只有一步：右键结束，取消高亮并收起选项条
    rightClick();
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_TRUE(highlight().entities().empty());
    EXPECT_FALSE(lastOptions("ext.modify.single_offset")->on);
}

TEST_F(ModifyFixture, 修剪只响应小键盘回车且不接受按键)
{
    ASSERT_TRUE(start("ext.modify.trim"));
    EXPECT_FALSE(pressKey(Qt::Key_Return));
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Select entitys"));
    EXPECT_FALSE(pressKey(Qt::Key_Enter));
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Select entity to be cut"));
    EXPECT_FALSE(pressKey(Qt::Key_Enter));
    EXPECT_FALSE(bus.hasActiveCommand());
}

TEST_F(ModifyFixture, 修剪预览隐藏的实体在退回和结束时恢复显示)
{
    DmLine* boundary = addLine(GePoint3d(0, -10), GePoint3d(0, 10));
    DmLine* target = addLine(GePoint3d(-10, 0), GePoint3d(10, 0));
    ASSERT_TRUE(start("ext.modify.trim"));
    click(0, 5);
    EXPECT_TRUE(highlight().contains(boundary));
    pressKey(Qt::Key_Enter);

    // 预览修剪：原实体放进视图的临时隐藏集，实体本身的可见性不变（RENDER_PLAN.md 第 4.3.9 节，P18）
    move(5, 0);
    EXPECT_TRUE(hidden().isHidden(*target));
    EXPECT_TRUE(target->isVisible());
    EXPECT_GT(previewCount(), 0);

    // 右键退回第一步：原 Action 不恢复，实体一直不可见
    rightClick();
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Select entitys"));
    EXPECT_FALSE(hidden().isHidden(*target));

    pressKey(Qt::Key_Enter);
    move(5, 0);
    EXPECT_TRUE(hidden().isHidden(*target));
    endCommand();
    EXPECT_TRUE(hidden().hiddenEntities().empty());
    EXPECT_TRUE(target->isVisible());
    EXPECT_TRUE(highlight().entities().empty());
}

TEST_F(ModifyFixture, 修剪掉一条边界后它不再高亮)
{
    DmLine* vertical = addLine(GePoint3d(0, -10), GePoint3d(0, 10));
    DmLine* horizontal = addLine(GePoint3d(-10, 0), GePoint3d(10, 0));
    DmLine* other = addLine(GePoint3d(20, -10), GePoint3d(20, 10));
    ASSERT_TRUE(start("ext.modify.trim"));
    click(0, 5);
    click(5, 0);
    EXPECT_TRUE(highlight().contains(vertical));
    EXPECT_TRUE(highlight().contains(horizontal));

    // 选完边界时光标下还没点选的实体，进入下一步后不再高亮
    move(20, 0);
    EXPECT_TRUE(highlight().contains(other));
    pressKey(Qt::Key_Enter);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Select entity to be cut"));
    EXPECT_FALSE(highlight().contains(other));

    // 以水平线为界剪掉竖线的上半段：竖线就地修改（id 不变），ModifyTrimTool 把它移出边界列表。
    // 原先由修改命令清位，现在工具按边界列表重设高亮集
    click(0, 5);
    ASSERT_TRUE(vertical->getStartpoint().has_value() && vertical->getEndpoint().has_value());
    EXPECT_NEAR(std::max(vertical->getStartpoint()->y, vertical->getEndpoint()->y), 0.0, 1e-9);
    EXPECT_EQ(doc.activeSpace()->find(vertical->getId()), vertical);
    EXPECT_FALSE(highlight().contains(vertical));
    EXPECT_TRUE(highlight().contains(horizontal));
    EXPECT_TRUE(bus.hasActiveCommand());

    endCommand();
    EXPECT_TRUE(highlight().entities().empty());
}

TEST_F(ModifyFixture, 延伸预览隐藏的实体在结束时恢复显示)
{
    DmLine* boundary = addLine(GePoint3d(10, -10), GePoint3d(10, 10));
    DmLine* target = addLine(GePoint3d(0, 0), GePoint3d(5, 0));
    // 命令开始时有选中的实体：以它们为边界
    selection.add(boundary);
    ASSERT_TRUE(start("ext.modify.extend"));

    move(4, 0);
    EXPECT_TRUE(hidden().isHidden(*target));
    EXPECT_TRUE(target->isVisible());
    ASSERT_EQ(previewCount(), 1);
    DmEntity* extended = view.getPreviewContainer()->entityAt(0);
    auto* extendedCurve = yicad_dynamic_cast<DmCurve>(extended);
    ASSERT_NE(extendedCurve, nullptr);
    ASSERT_TRUE(extendedCurve->getEndpoint().has_value());
    EXPECT_NEAR(extendedCurve->getEndpoint()->x, 10.0, 1e-9);

    endCommand();
    EXPECT_TRUE(hidden().hiddenEntities().empty());
}

TEST_F(ModifyFixture, 多段线节点命令只接受多段线)
{
    addLine(GePoint3d(0, 0), GePoint3d(10, 0));
    for (const char* id : {"ext.modify.polyline_add", "ext.modify.polyline_append", "ext.modify.polyline_del"})
    {
        SCOPED_TRACE(id);
        ASSERT_TRUE(start(id));
        click(50, 50);
        EXPECT_EQ(ui.messages.back(), QStringLiteral("No Entity found."));
        click(5, 0);
        EXPECT_EQ(ui.messages.back(), QStringLiteral("Entity must be a polyline."));
        EXPECT_TRUE(bus.hasActiveCommand());
        endCommand();
    }
}

TEST_F(ModifyFixture, 追加节点从近端开始预览右键结束)
{
    DmPolyline* poly = addPolyline({GePoint3d(0, 0), GePoint3d(10, 0), GePoint3d(10, 10)}, false);
    ASSERT_TRUE(start("ext.modify.polyline_append"));
    click(10, 8);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify next point"));
    EXPECT_EQ(view.getRelativeZero(), GePoint3d(10, 10, 0));
    move(20, 10);
    EXPECT_GT(previewCount(), 0);
    EXPECT_EQ(poly->getVertexCount(), 3);

    // 原 Action 右键在任何一步都直接结束
    rightClick();
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_EQ(previewCount(), 0);
}

TEST_F(ModifyFixture, 追加节点不接受闭合多段线)
{
    addPolyline({GePoint3d(0, 0), GePoint3d(10, 0), GePoint3d(10, 10)}, true);
    ASSERT_TRUE(start("ext.modify.polyline_append"));
    click(10, 5);
    EXPECT_EQ(ui.messages.back(), QStringLiteral("Can not append nodes in a closed polyline."));
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify the polyline somewhere near the beginning or end point"));
    endCommand();
}

TEST_F(ModifyFixture, 添加与删除节点选中多段线后高亮结束或退回时取消)
{
    DmPolyline* poly = addPolyline({GePoint3d(0, 0), GePoint3d(10, 0), GePoint3d(10, 10)}, false);

    ASSERT_TRUE(start("ext.modify.polyline_add"));
    click(5, 0);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify adding node's point"));
    EXPECT_TRUE(highlight().contains(poly));
    endCommand();
    EXPECT_FALSE(highlight().contains(poly));

    ASSERT_TRUE(start("ext.modify.polyline_del"));
    click(5, 0);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify deleting node's point"));
    EXPECT_TRUE(highlight().contains(poly));
    rightClick();
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify polyline to delete node"));
    EXPECT_FALSE(highlight().contains(poly));
    EXPECT_TRUE(bus.hasActiveCommand());
    endCommand();
}

TEST_F(ModifyFixture, 查询距离输出结果后回到第一步)
{
    ASSERT_TRUE(start("ext.measure.dist"));
    typeCoordinate(0, 0);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify second point of distance"));
    move(3, 4);
    EXPECT_EQ(previewCount(), 1);
    typeCoordinate(3, 4);
    ASSERT_FALSE(ui.messages.empty());
    EXPECT_TRUE(ui.messages.back().startsWith(QStringLiteral("Distance: 5")));
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify first point of distance"));
    EXPECT_EQ(previewCount(), 0);
    EXPECT_TRUE(bus.hasActiveCommand());
    endCommand();
}

TEST_F(ModifyFixture, 查询角度选两条线后输出夹角)
{
    DmLine* first = addLine(GePoint3d(0, 0), GePoint3d(10, 0));
    addLine(GePoint3d(0, 0), GePoint3d(0, 10));
    ASSERT_TRUE(start("ext.measure.angle"));
    move(5, 0);
    EXPECT_TRUE(highlight().contains(first));
    click(5, 0);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify second line"));
    click(0, 5);
    ASSERT_FALSE(ui.messages.empty());
    EXPECT_TRUE(ui.messages.back().startsWith(QStringLiteral("Angle: ")));
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify first line"));
    endCommand();
    EXPECT_TRUE(highlight().entities().empty());
}

TEST_F(ModifyFixture, 查询角度先悬停第二条线再点量完后取消高亮)
{
    DmLine* first = addLine(GePoint3d(0, 0), GePoint3d(10, 0));
    DmLine* second = addLine(GePoint3d(0, 0), GePoint3d(0, 10));
    ASSERT_TRUE(start("ext.measure.angle"));
    move(5, 0);
    click(5, 0);
    move(0, 5);
    EXPECT_TRUE(highlight().contains(first));
    EXPECT_TRUE(highlight().contains(second));

    // 原先量完回到第一步后第一条线一直高亮，结束命令也不恢复
    click(0, 5);
    EXPECT_TRUE(ui.messages.back().startsWith(QStringLiteral("Angle: ")));
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify first line"));
    EXPECT_TRUE(highlight().entities().empty());
    EXPECT_TRUE(bus.hasActiveCommand());

    // 光标还在第二条线上：不移动直接再点，它作为第一条线高亮
    click(0, 5);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify second line"));
    EXPECT_EQ(highlight().entities(), std::vector<DmEntity*>{second});
    endCommand();
}

TEST_F(ModifyFixture, 查询面积回到已有的点时闭合并回到第一步)
{
    ASSERT_TRUE(start("ext.measure.area"));
    typeCoordinate(0, 0);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify next point of polygon"));
    typeCoordinate(10, 0);
    typeCoordinate(10, 10);
    typeCoordinate(0, 0);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify first point of polygon"));
    bool closing = false;
    bool area = false;
    for (const QString& m : ui.messages)
    {
        closing = closing || m.startsWith(QStringLiteral("Closing Point: "));
        area = area || m.startsWith(QStringLiteral("Area: 50"));
    }
    EXPECT_TRUE(closing);
    EXPECT_TRUE(area);
    endCommand();
}

TEST_F(ModifyFixture, 打断选中实体后高亮结束时取消)
{
    DmLine* line = addLine(GePoint3d(0, 0), GePoint3d(10, 0));
    int changed = 0;
    QObject::connect(&highlight(), &HighlightSet::changed, [&changed]() { ++changed; });
    ASSERT_TRUE(start("ext.modify.cut"));
    // 原先只重绘、不重建缓存，选中的实体不立即变色；现在高亮集改变即通知视图（UIView 重建缓存并重绘）
    click(5, 0);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify cutting point"));
    EXPECT_EQ(highlight().entities(), std::vector<DmEntity*>{line});
    EXPECT_EQ(changed, 1);
    endCommand();
    EXPECT_TRUE(highlight().entities().empty());
    EXPECT_EQ(changed, 2);
}

TEST_F(ModifyFixture, 修改实体属性选中实体并弹出对话框)
{
    DmLine* line = addLine(GePoint3d(0, 0), GePoint3d(10, 0));
    auto* circle = new DmCircle(nullptr, CircleData(GePoint3d(50, 0, 0), 5));
    circle->calculateBorders();
    ASSERT_TRUE(doc.activeSpace()->add_direct(circle));

    ASSERT_TRUE(start("ext.modify.entity"));
    click(5, 0);
    EXPECT_TRUE(selection.contains(line));
    // 绘图扩展登记的属性编辑命令弹出直线的属性对话框；对话框是模态的，本命令留着
    EXPECT_EQ(dialogs.shown, std::vector<QString>{QStringLiteral("UIDlgLine")});
    EXPECT_TRUE(bus.hasActiveCommand());

    // 接着点下一个实体
    click(45, 0);
    EXPECT_EQ(dialogs.shown, (std::vector<QString>{QStringLiteral("UIDlgLine"), QStringLiteral("UIDlgCircle")}));
    EXPECT_TRUE(bus.hasActiveCommand());
    endCommand();
}

TEST_F(ModifyFixture, 修改实体属性由交互式属性编辑命令接替)
{
    // 多行文字的属性面板是交互命令（文字扩展不在本夹具里）：这里把直线的属性编辑换成一个交互命令
    CommandRegistry& registry = CommandRegistry::instance();
    // 用例中途失败也要注销，否则下一个用例里绘图扩展登记不上直线的属性编辑（ext.draw.properties
    // 随扩展在每个用例重新注册）
    struct Unregister
    {
        ~Unregister() { CommandRegistry::instance().unregisterCommand(QStringLiteral("test.modify.panel")); }
    } unregister;
    ASSERT_TRUE(registry.unregisterCommand(QStringLiteral("ext.draw.properties")));
    ASSERT_TRUE(registry.registerExclusiveCommand(QStringLiteral("test.modify.panel"),
                                                  [](const CommandContext&) { return std::make_unique<PanelCommand>(); }));
    ASSERT_TRUE(registry.registerPropertyEditor(DmLine::getClassTypeId(), QStringLiteral("test.modify.panel")));

    DmLine* line = addLine(GePoint3d(0, 0), GePoint3d(10, 0));
    ASSERT_TRUE(start("ext.modify.entity"));
    click(5, 0);
    EXPECT_TRUE(selection.contains(line));
    EXPECT_TRUE(dialogs.shown.empty());
    // 修改实体命令让位，由属性编辑命令接替
    EXPECT_EQ(bus.activeCommandId(), QStringLiteral("test.modify.panel"));

    endCommand();
}

TEST_F(ModifyFixture, 绘图扩展登记几类实体的属性对话框)
{
    const CommandRegistry& registry = CommandRegistry::instance();
    EXPECT_EQ(registry.kind(QStringLiteral("ext.draw.properties")), CommandKind::Instant);
    EXPECT_EQ(registry.instantInterrupt(QStringLiteral("ext.draw.properties")), InstantInterrupt::KeepAll);
    for (Type type : {DmPoint::getClassTypeId(), DmLine::getClassTypeId(), DmArc::getClassTypeId(), DmCircle::getClassTypeId(), DmEllipse::getClassTypeId(),
                                DmSpline::getClassTypeId(), DmPolyline::getClassTypeId(), DmImage::getClassTypeId()})
    {
        EXPECT_EQ(registry.propertyEditor(type), QStringLiteral("ext.draw.properties")) << type.getName();
    }

    // 没有实体时什么也不做
    EXPECT_TRUE(registry.runInstant(QStringLiteral("ext.draw.properties"), CommandContext{&doc, &view, &selection}));
    EXPECT_TRUE(dialogs.shown.empty());
}

TEST_F(ModifyFixture, 粘贴剪贴板为空时指定参考点即结束)
{
    ASSERT_TRUE(start("ext.edit.paste"));
    typeCoordinate(0, 0);
    EXPECT_FALSE(bus.hasActiveCommand());
}

TEST_F(ModifyFixture, 粘贴别的图纸复制来的标注时标注改归本文档)
{
    // 剪贴板把放进来的实体改归自己的文档（DmClipboard::addEntity），复制来源的图纸先关闭也能粘贴。
    // 粘贴预览改归本文档：同名的图层、标注样式用本文档的；标注更新时从所属文档取箭头块（S4a），
    // 箭头也取本文档的。这里只测预览（移动即更新），提交见下一个用例。
    {
        DmDocument source;
        auto* dim = new DmDimLinear(nullptr,
                                    DmDimensionData(GePoint3d(20.0, -10.0, 0.0), GePoint3d(10.0, -10.0, 0.0),
                                                    EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextCenter, 1.0,
                                                    QString(), 0.0, source.getDimStyleTable()->getActive()),
                                    DmDimLinearData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(20.0, 0.0, 0.0)));
        dim->setDocument(&source);
        dim->update();
        ASSERT_TRUE(source.activeSpace()->add_direct(dim));
        DMCLIPBOARD->clear();
        DMCLIPBOARD->addEntity(dim->clone());
    }  // 来源图纸在粘贴之前关闭

    ASSERT_TRUE(start("ext.edit.paste"));
    move(10, 10);

    DmDimLinear* pasted = nullptr;
    for (DmEntity* e : *view.getPreviewContainer())
    {
        if (e->getTypeId() == DmDimLinear::getClassTypeId())
        {
            pasted = static_cast<DmDimLinear*>(e);
        }
    }
    ASSERT_NE(pasted, nullptr);
    EXPECT_EQ(pasted->getDocument(), &doc);
    EXPECT_EQ(pasted->getLayer(false), doc.getLayerTable()->find(QStringLiteral("0"))) << "同名图层用本文档的";
    EXPECT_EQ(pasted->getStyle(), doc.getDimStyleTable()->find(QStringLiteral("ISO-25"))) << "同名标注样式用本文档的";
    std::vector<DmBlockReference*> arrows;
    for (DmEntity* sub : pasted->entities())
    {
        if (sub && sub->getTypeId() == DmBlockReference::getClassTypeId())
        {
            arrows.push_back(static_cast<DmBlockReference*>(sub));
        }
    }
    ASSERT_EQ(arrows.size(), 2u);
    for (DmBlockReference* arrow : arrows)
    {
        EXPECT_EQ(arrow->getData().blockSource, doc.getDimStyleTable()->getArrowBlocks());
    }

    endCommand();
    DMCLIPBOARD->clear();
}

TEST_F(ModifyFixture, 粘贴提交时只复制用到的图层并随撤销移除)
{
    // 来源图纸有两个图层，只把其中一个图层上的直线放进剪贴板，来源图纸随后关闭。粘贴提交后本文档
    // 只多出这个图层，直线属于本文档、挂在它上面；撤销把直线与图层一起撤掉（图层经命令加入事务）。
    // 与夹具说明不同，这里走了事务：Transaction 先 start 再 add 没有问题，崩溃的是不开事务直接
    // 调 add()（CmdManager 没有当前命令，test_geometry_spatial_query 的情形）
    {
        DmDocument source;
        auto addLayer = [&source](const QString& name) {
            auto* layer = new DmLayer();
            layer->setDocument(&source);
            layer->setData(
                DmLayerData(name, DmPen(DmColor(255, 0, 0), DM::Width05, source.getLineTypeTable()->continuousId()), false, false));
            EXPECT_TRUE(source.getLayerTable()->add_direct(layer));
            return layer;
        };
        DmLayer* used = addLayer(QStringLiteral("用到"));
        addLayer(QStringLiteral("没用到"));
        auto* line = new DmLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
        line->setDocument(&source);
        line->setLayer(used);
        ASSERT_TRUE(source.activeSpace()->add_direct(line));
        DMCLIPBOARD->clear();
        DMCLIPBOARD->addEntity(line->clone());
    }

    ASSERT_TRUE(start("ext.edit.paste"));
    typeCoordinate(5, 5);
    EXPECT_FALSE(bus.hasActiveCommand());

    ASSERT_EQ(doc.activeSpace()->count(), 1);
    DmLayer* pastedLayer = doc.getLayerTable()->find(QStringLiteral("用到"));
    ASSERT_NE(pastedLayer, nullptr);
    EXPECT_EQ(pastedLayer->getPen().getColor().red(), 255);
    EXPECT_EQ(doc.getLayerTable()->find(QStringLiteral("没用到")), nullptr);
    DmEntity* pasted = *doc.activeSpace()->begin();
    auto* pastedCurve = yicad_dynamic_cast<DmCurve>(pasted);
    ASSERT_NE(pastedCurve, nullptr);
    EXPECT_EQ(pasted->getDocument(), &doc);
    EXPECT_EQ(pasted->getLayer(false), pastedLayer);
    ASSERT_TRUE(pastedCurve->getStartpoint().has_value());
    EXPECT_NEAR(pastedCurve->getStartpoint()->x, 5.0, 1e-9);
    EXPECT_NEAR(pastedCurve->getStartpoint()->y, 5.0, 1e-9);

    doc.undo();
    EXPECT_EQ(doc.activeSpace()->count(), 0);
    EXPECT_EQ(doc.getLayerTable()->find(QStringLiteral("用到")), nullptr);
    DMCLIPBOARD->clear();
}

// 删除、移动、复制与剪切由各自命令收集选中实体并直接提交事务或写入剪贴板，操作后的选中状态由
// 命令负责（doc/SELECTION_SET_PLAN.md 第 1 步）；下面几例锁定提交后的选中状态与改前一致。
// 与上一例相同，这里走了事务。

TEST_F(ModifyFixture, 删除提交只删选中实体撤销后恢复为未选中)
{
    DmLine* selected = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    DmLine* other = addLine(GePoint3d(0.0, 5.0), GePoint3d(10.0, 5.0));
    selection.add(selected);

    ASSERT_TRUE(start("ext.modify.delete"));
    // 删除总是先进入选择阶段（test_select_first_commands 的 P8），回车用已有的选择集
    pressKey(Qt::Key_Enter);
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_TRUE(selected->isErased());
    EXPECT_FALSE(other->isErased());

    doc.undo();
    EXPECT_FALSE(selected->isErased());
    EXPECT_FALSE(selection.contains(selected));
}

TEST_F(ModifyFixture, 移动提交只移动选中实体并取消选中)
{
    DmLine* selected = addLine(GePoint3d(10.0, 10.0), GePoint3d(50.0, 10.0));
    DmLine* other = addLine(GePoint3d(10.0, 30.0), GePoint3d(50.0, 30.0));
    selection.add(selected);

    ASSERT_TRUE(start("ext.modify.move"));
    typeCoordinate(0.0, 0.0);
    typeCoordinate(5.0, 5.0);
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_EQ(selected->getStartpoint(), GePoint3d(15.0, 15.0, 0.0));
    EXPECT_EQ(other->getStartpoint(), GePoint3d(10.0, 30.0, 0.0));
    EXPECT_FALSE(selection.contains(selected));

    doc.undo();
    EXPECT_EQ(selected->getStartpoint(), GePoint3d(10.0, 10.0, 0.0));
    EXPECT_FALSE(selection.contains(selected));
}

TEST_F(ModifyFixture, 移动预览只生成一次拖动只改变换)
{
    DmLine* line = addLine(GePoint3d(10.0, 10.0), GePoint3d(50.0, 10.0));
    selection.add(line);
    ASSERT_TRUE(start("ext.modify.move"));
    typeCoordinate(0.0, 0.0);

    // 预览实体留在原位，位移在视图的预览变换里（RENDER_PLAN.md 第 4.3.9 节）
    move(100, 200);
    ASSERT_EQ(previewCount(), 1);
    DmEntity* preview = view.getPreviewContainer()->entityAt(0);
    auto* previewCurve = yicad_dynamic_cast<DmCurve>(preview);
    ASSERT_NE(previewCurve, nullptr);
    ASSERT_TRUE(previewCurve->getStartpoint().has_value());
    EXPECT_EQ(*previewCurve->getStartpoint(), GePoint3d(10.0, 10.0, 0.0));
    GePoint3d moved = view.previewTransform.apply(*previewCurve->getStartpoint());
    EXPECT_NEAR(moved.x, 110.0, 1e-9);
    EXPECT_NEAR(moved.y, 210.0, 1e-9);

    // 再拖动：还是同一个预览实体，只有变换变了
    move(300, 100);
    ASSERT_EQ(previewCount(), 1);
    EXPECT_EQ(view.getPreviewContainer()->entityAt(0), preview);
    moved = view.previewTransform.apply(*previewCurve->getStartpoint());
    EXPECT_NEAR(moved.x, 310.0, 1e-9);
    EXPECT_NEAR(moved.y, 110.0, 1e-9);

    // 结束时预览清空，变换复位，下一个命令的预览不带着它
    endCommand();
    EXPECT_EQ(previewCount(), 0);
    EXPECT_TRUE(view.previewTransform.isIdentity());
}

TEST_F(ModifyFixture, 旋转与缩放预览用变换表达)
{
    DmLine* line = addLine(GePoint3d(10.0, 0.0), GePoint3d(50.0, 0.0));
    selection.add(line);
    ASSERT_TRUE(start("ext.modify.rotate"));
    typeCoordinate(0.0, 0.0);
    move(0, 100);
    ASSERT_EQ(previewCount(), 1);
    DmEntity* preview = view.getPreviewContainer()->entityAt(0);
    auto* previewCurve = yicad_dynamic_cast<DmCurve>(preview);
    ASSERT_NE(previewCurve, nullptr);
    ASSERT_TRUE(previewCurve->getStartpoint().has_value());
    EXPECT_EQ(*previewCurve->getStartpoint(), GePoint3d(10.0, 0.0, 0.0));
    // 光标在正上方：转 90 度
    const GePoint3d rotated = view.previewTransform.apply(*previewCurve->getStartpoint());
    EXPECT_NEAR(rotated.x, 0.0, 1e-9);
    EXPECT_NEAR(rotated.y, 10.0, 1e-9);
    endCommand();
    EXPECT_TRUE(view.previewTransform.isIdentity());

    selection.add(line);
    ASSERT_TRUE(start("ext.modify.scale"));
    typeCoordinate(0.0, 0.0);
    move(100, 0);
    ASSERT_EQ(previewCount(), 1);
    preview = view.getPreviewContainer()->entityAt(0);
    previewCurve = yicad_dynamic_cast<DmCurve>(preview);
    ASSERT_NE(previewCurve, nullptr);
    ASSERT_TRUE(previewCurve->getStartpoint().has_value());
    EXPECT_EQ(*previewCurve->getStartpoint(), GePoint3d(10.0, 0.0, 0.0));
    double scale = 0.0;
    EXPECT_TRUE(view.previewTransform.isSimilarity(&scale));
    EXPECT_GT(scale, 0.0);
    // 基点不动
    const GePoint3d base = view.previewTransform.apply(GePoint3d(0.0, 0.0, 0.0));
    EXPECT_NEAR(base.x, 0.0, 1e-9);
    EXPECT_NEAR(base.y, 0.0, 1e-9);
    endCommand();
}

TEST_F(ModifyFixture, 复制到剪贴板后取消选中并通知视图剪切还删掉实体)
{
    DmLine* line = addLine(GePoint3d(10.0, 10.0), GePoint3d(50.0, 10.0));
    addLine(GePoint3d(10.0, 30.0), GePoint3d(50.0, 30.0));
    selection.add(line);

    ASSERT_TRUE(start("ext.edit.copy"));
    // 复制不经事务，也不改文档：取消选中经选择集的 changed() 通知视图重建缓存，文档不发通知
    struct ModifiedCounter : DmDocumentListener
    {
        int modified = 0;
        void documentModified() override { ++modified; }
        void redrawRequested() override {}
    } counter;
    int changed = 0;
    const QMetaObject::Connection connection =
        QObject::connect(&selection, &SelectionSet::changed, [&changed](SelectionChangeReason) { ++changed; });
    doc.addListener(&counter);
    typeCoordinate(10.0, 10.0);
    doc.removeListener(&counter);
    QObject::disconnect(connection);
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_EQ(DMCLIPBOARD->count(), 1u);
    EXPECT_FALSE(selection.contains(line));
    EXPECT_FALSE(line->isErased());
    EXPECT_GT(changed, 0);
    EXPECT_EQ(counter.modified, 0);

    selection.add(line);
    ASSERT_TRUE(start("ext.edit.cut"));
    typeCoordinate(10.0, 10.0);
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_EQ(DMCLIPBOARD->count(), 1u);
    EXPECT_TRUE(line->isErased());
    EXPECT_EQ(doc.activeSpace()->count(), 1);
    DMCLIPBOARD->clear();
}

TEST_F(ModifyFixture, 剪切支持撤销重做且仅含不可剪切代理时不提交空事务)
{
    DmLine* line = addLine(GePoint3d(10.0, 10.0), GePoint3d(50.0, 10.0));
    selection.add(line);

    ASSERT_TRUE(start("ext.edit.cut"));
    typeCoordinate(10.0, 10.0);
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_EQ(doc.undoManager().undoCount(), 1u);

    bool hasUndo = false;
    std::string undoName;
    bool hasRedo = false;
    std::string redoName;
    doc.getCmdData(hasUndo, undoName, hasRedo, redoName);
    EXPECT_TRUE(hasUndo);
    EXPECT_EQ(undoName, "Cut");
    EXPECT_EQ(DMCLIPBOARD->count(), 1u);
    EXPECT_TRUE(line->isErased());

    doc.undo();
    EXPECT_FALSE(line->isErased());
    doc.redo();
    EXPECT_TRUE(line->isErased());

    ui.messages.clear();
    DmLine source(GePoint3d(0.0, 0.0, 0.0), GePoint3d(40.0, 0.0, 0.0));
    auto* proxy = new DmProxyEntity(QStringLiteral("ext.sample.Pipe"), DmProxyFlags::None);
    proxy->setDocument(&doc);
    proxy->setProxyGraphics(GiStreamRecorder::record(source, GiRegenType::ProxyGraphics));
    proxy->update();
    ASSERT_TRUE(doc.activeSpace()->add_direct(proxy));
    selection.clear();
    selection.add(proxy);

    const size_t undoBefore = doc.undoManager().undoCount();
    ASSERT_TRUE(start("ext.edit.cut"));
    typeCoordinate(0.0, 0.0);
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_EQ(DMCLIPBOARD->count(), 0u);
    EXPECT_FALSE(proxy->isErased());
    EXPECT_TRUE(selection.isEmpty());
    EXPECT_EQ(doc.undoManager().undoCount(), undoBefore);

    bool hasProxyMsg = false;
    for (const QString& message : ui.messages)
    {
        if (message.contains(QStringLiteral("proxy")))
        {
            hasProxyMsg = true;
            break;
        }
    }
    EXPECT_TRUE(hasProxyMsg);
    DMCLIPBOARD->clear();
}

TEST_F(ModifyFixture, 删除与移动撤销名称正确且仅含受限代理时不提交空事务)
{
    DmLine* line = addLine(GePoint3d(10.0, 10.0), GePoint3d(50.0, 10.0));
    selection.add(line);

    ASSERT_TRUE(start("ext.modify.move"));
    typeCoordinate(0.0, 0.0);
    typeCoordinate(5.0, 5.0);
    EXPECT_FALSE(bus.hasActiveCommand());

    bool hasUndo = false;
    std::string undoName;
    bool hasRedo = false;
    std::string redoName;
    doc.getCmdData(hasUndo, undoName, hasRedo, redoName);
    EXPECT_TRUE(hasUndo);
    EXPECT_EQ(undoName, "Move");
    EXPECT_EQ(line->getStartpoint(), GePoint3d(15.0, 15.0, 0.0));

    doc.undo();
    EXPECT_EQ(line->getStartpoint(), GePoint3d(10.0, 10.0, 0.0));
    doc.redo();
    EXPECT_EQ(line->getStartpoint(), GePoint3d(15.0, 15.0, 0.0));

    selection.add(line);
    ASSERT_TRUE(start("ext.modify.delete"));
    pressKey(Qt::Key_Enter);
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_TRUE(line->isErased());

    doc.getCmdData(hasUndo, undoName, hasRedo, redoName);
    EXPECT_TRUE(hasUndo);
    EXPECT_EQ(undoName, "Delete Entities");

    doc.undo();
    EXPECT_FALSE(line->isErased());
    doc.redo();
    EXPECT_TRUE(line->isErased());

    DmLine source(GePoint3d(0.0, 0.0, 0.0), GePoint3d(40.0, 0.0, 0.0));
    auto* proxy = new DmProxyEntity(QStringLiteral("ext.sample.Pipe"), DmProxyFlags::None);
    proxy->setDocument(&doc);
    proxy->setProxyGraphics(GiStreamRecorder::record(source, GiRegenType::ProxyGraphics));
    proxy->update();
    ASSERT_TRUE(doc.activeSpace()->add_direct(proxy));

    const size_t undoBefore = doc.undoManager().undoCount();
    selection.clear();
    selection.add(proxy);
    ASSERT_TRUE(start("ext.modify.move"));
    typeCoordinate(0.0, 0.0);
    typeCoordinate(5.0, 5.0);
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_TRUE(proxy->transform().isIdentity());
    EXPECT_EQ(doc.undoManager().undoCount(), undoBefore);

    selection.clear();
    selection.add(proxy);
    ASSERT_TRUE(start("ext.modify.delete"));
    pressKey(Qt::Key_Enter);
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_FALSE(proxy->isErased());
    EXPECT_EQ(doc.undoManager().undoCount(), undoBefore);
}

TEST_F(ModifyFixture, 单点打断第一步拒绝圆闭合椭圆与锁定实体)
{
    auto* circle = new DmCircle(nullptr, CircleData(GePoint3d(0.0, 0.0, 0.0), 10.0));
    circle->calculateBorders();
    ASSERT_TRUE(doc.activeSpace()->add_direct(circle));

    auto* ellipse = new DmEllipse(
        nullptr,
        EllipseData(GePoint3d(50.0, 0.0, 0.0), GeVector3d(10.0, 0.0, 0.0), GeVector3d(0.0, 0.0, 1.0), 0.5, true, 0.0, 2.0 * M_PI));
    ellipse->calculateBorders();
    ASSERT_TRUE(doc.activeSpace()->add_direct(ellipse));

    auto* lockedLayer = new DmLayer();
    lockedLayer->setDocument(&doc);
    lockedLayer->setData(
        DmLayerData(QStringLiteral("锁定层"), DmPen(DmColor(255, 0, 0), DM::Width05, doc.getLineTypeTable()->continuousId()), false, false));
    lockedLayer->lock(true);
    ASSERT_TRUE(doc.getLayerTable()->add_direct(lockedLayer));

    DmLine* lockedLine = addLine(GePoint3d(0.0, 30.0), GePoint3d(20.0, 30.0));
    lockedLine->setLayer(lockedLayer);

    ASSERT_TRUE(start("ext.modify.cut"));

    ui.messages.clear();
    click(10, 0);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify entity to cut"));
    EXPECT_TRUE(highlight().entities().empty());
    ASSERT_FALSE(ui.messages.empty());
    EXPECT_EQ(ui.messages.back(), QStringLiteral("Entity must be a line, arc, ellipse or polyline."));

    // 避开椭圆长轴点（y0 == 0 时既有 DmEllipse::getNearestPointOnEntity 的四次方程首项为 0）
    ui.messages.clear();
    click(50, 5);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify entity to cut"));
    EXPECT_TRUE(highlight().entities().empty());
    ASSERT_FALSE(ui.messages.empty());
    EXPECT_EQ(ui.messages.back(), QStringLiteral("Entity must be a line, arc, ellipse or polyline."));

    ui.messages.clear();
    click(10, 30);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify entity to cut"));
    EXPECT_TRUE(highlight().entities().empty());
    ASSERT_FALSE(ui.messages.empty());
    EXPECT_EQ(ui.messages.back(), QStringLiteral("Entity must be a line, arc, ellipse or polyline."));

    endCommand();
}

TEST_F(ModifyFixture, 修剪与两点打断预览以灰色标出待删段且保留段维持原属性)
{
    auto* colorLayer = new DmLayer();
    colorLayer->setDocument(&doc);
    colorLayer->setData(
        DmLayerData(QStringLiteral("随层测试"), DmPen(DmColor(255, 0, 0), DM::Width05, doc.getLineTypeTable()->continuousId()), false, false));
    ASSERT_TRUE(doc.getLayerTable()->add_direct(colorLayer));

    const DmPen byLayerPen(DmColor::byLayer(), DM::WidthByLayer, doc.getLineTypeTable()->getLineTypeByLayer());
    DmLine* target = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    target->setLayer(colorLayer);
    target->setPen(byLayerPen);

    DmLine* b1 = addLine(GePoint3d(2.0, -5.0), GePoint3d(2.0, 5.0));
    DmLine* b2 = addLine(GePoint3d(8.0, -5.0), GePoint3d(8.0, 5.0));

    auto checkPreviewPens = [colorLayer](DmEntityGroup* container) {
        ASSERT_NE(container, nullptr);
        ASSERT_EQ(container->size(), 3);
        int removedCount = 0;
        int remainingCount = 0;
        for (DmEntity* seg : *container)
        {
            ASSERT_NE(seg, nullptr);
            EXPECT_EQ(seg->getLayer(false), colorLayer);
            const DmPen pen = seg->getPen(false);
            if (!pen.getColor().isByLayer() && pen.getColor() == DmColor(70, 70, 70))
            {
                ++removedCount;
                EXPECT_EQ(pen.getWidth(), DM::WidthByLayer);
                EXPECT_TRUE(DmLineTypeTable::isByLayer(pen.getLineType()));
            }
            else
            {
                ++remainingCount;
                EXPECT_TRUE(pen.getColor().isByLayer());
                EXPECT_EQ(pen.getWidth(), DM::WidthByLayer);
                EXPECT_TRUE(DmLineTypeTable::isByLayer(pen.getLineType()));
            }
        }
        EXPECT_EQ(removedCount, 1);
        EXPECT_EQ(remainingCount, 2);
    };

    {
        SCOPED_TRACE("trim");
        ASSERT_TRUE(start("ext.modify.trim"));
        click(2, 3);
        click(8, 3);
        EXPECT_TRUE(highlight().contains(b1));
        EXPECT_TRUE(highlight().contains(b2));
        pressKey(Qt::Key_Enter);
        move(5, 0);
        checkPreviewPens(view.getPreviewContainer());
        endCommand();
    }

    DmLine* cutTarget = addLine(GePoint3d(0.0, 30.0), GePoint3d(10.0, 30.0));
    cutTarget->setLayer(colorLayer);
    cutTarget->setPen(byLayerPen);

    {
        SCOPED_TRACE("cut_2p");
        ASSERT_TRUE(start("ext.modify.cut_2p"));
        click(3, 30);
        move(7, 30);
        checkPreviewPens(view.getPreviewContainer());
        endCommand();
    }
}

TEST_F(ModifyFixture, 延伸提交就地更新几何并支持撤销重做)
{
    DmLine* boundary = addLine(GePoint3d(10.0, -10.0), GePoint3d(10.0, 10.0));
    DmLine* target = addLine(GePoint3d(0.0, 0.0), GePoint3d(5.0, 0.0));
    const DmObjectId originalId = target->getId();
    selection.add(boundary);

    ASSERT_TRUE(start("ext.modify.extend"));
    click(4, 0);
    EXPECT_EQ(target->getId(), originalId);
    EXPECT_EQ(doc.activeSpace()->find(originalId), target);
    ASSERT_TRUE(target->getEndpoint().has_value());
    EXPECT_NEAR(target->getEndpoint()->x, 10.0, 1e-9);

    bool hasUndo = false;
    std::string undoName;
    bool hasRedo = false;
    std::string redoName;
    doc.getCmdData(hasUndo, undoName, hasRedo, redoName);
    EXPECT_TRUE(hasUndo);
    EXPECT_EQ(undoName, "extend entity");

    doc.undo();
    EXPECT_NEAR(target->getEndpoint()->x, 5.0, 1e-9);
    doc.redo();
    EXPECT_NEAR(target->getEndpoint()->x, 10.0, 1e-9);
    endCommand();
}

TEST_F(ModifyFixture, 单点打断直线保留原实体ID并支持撤销重做)
{
    DmLine* line = addLine(GePoint3d(0.0, 0.0), GePoint3d(10.0, 0.0));
    const DmObjectId originalId = line->getId();

    ASSERT_TRUE(start("ext.modify.cut"));
    click(2, 0);
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify cutting point"));
    EXPECT_EQ(highlight().entities(), std::vector<DmEntity*>{line});

    click(4, 0);
    EXPECT_TRUE(bus.hasActiveCommand());
    EXPECT_EQ(ui.lastHint(), QStringLiteral("Specify entity to cut"));
    EXPECT_TRUE(highlight().entities().empty());
    ASSERT_EQ(doc.activeSpace()->count(), 2);
    EXPECT_EQ(doc.activeSpace()->find(originalId), line);
    EXPECT_FALSE(line->isErased());

    DmLine* second = nullptr;
    for (DmEntity* ent : *doc.activeSpace())
    {
        if (ent && ent->getId() != originalId)
        {
            second = dynamic_cast<DmLine*>(ent);
        }
    }
    ASSERT_NE(second, nullptr);
    EXPECT_EQ(line->getStartpoint(), GePoint3d(0.0, 0.0, 0.0));
    EXPECT_EQ(line->getEndpoint(), GePoint3d(4.0, 0.0, 0.0));
    EXPECT_EQ(second->getStartpoint(), GePoint3d(4.0, 0.0, 0.0));
    EXPECT_EQ(second->getEndpoint(), GePoint3d(10.0, 0.0, 0.0));

    bool hasUndo = false;
    std::string undoName;
    bool hasRedo = false;
    std::string redoName;
    doc.getCmdData(hasUndo, undoName, hasRedo, redoName);
    EXPECT_TRUE(hasUndo);
    EXPECT_EQ(undoName, "cut entity");

    doc.undo();
    EXPECT_EQ(doc.activeSpace()->count(), 1);
    EXPECT_EQ(doc.activeSpace()->find(originalId), line);
    EXPECT_FALSE(line->isErased());
    EXPECT_TRUE(second->isErased());
    EXPECT_EQ(line->getStartpoint(), GePoint3d(0.0, 0.0, 0.0));
    EXPECT_EQ(line->getEndpoint(), GePoint3d(10.0, 0.0, 0.0));

    doc.redo();
    EXPECT_EQ(doc.activeSpace()->count(), 2);
    EXPECT_FALSE(second->isErased());
    EXPECT_EQ(line->getStartpoint(), GePoint3d(0.0, 0.0, 0.0));
    EXPECT_EQ(line->getEndpoint(), GePoint3d(4.0, 0.0, 0.0));
    EXPECT_EQ(second->getStartpoint(), GePoint3d(4.0, 0.0, 0.0));
    EXPECT_EQ(second->getEndpoint(), GePoint3d(10.0, 0.0, 0.0));

    endCommand();
}

TEST_F(ModifyFixture, 两点打断圆替换为圆弧并支持撤销重做)
{
    auto* circle = new DmCircle(nullptr, CircleData(GePoint3d(0.0, 0.0, 0.0), 10.0));
    circle->calculateBorders();
    ASSERT_TRUE(doc.activeSpace()->add_direct(circle));
    const DmObjectId circleId = circle->getId();

    ASSERT_TRUE(start("ext.modify.cut_2p"));
    click(10, 0);
    move(0, 10);
    EXPECT_GT(previewCount(), 0);
    EXPECT_TRUE(hidden().isHidden(*circle));

    click(0, 10);
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_TRUE(hidden().hiddenEntities().empty());
    EXPECT_TRUE(circle->isErased());
    ASSERT_EQ(doc.activeSpace()->count(), 1);

    DmEntity* replaced = *doc.activeSpace()->begin();
    ASSERT_NE(replaced, nullptr);
    EXPECT_NE(replaced->getId(), circleId);
    EXPECT_EQ(replaced->getTypeId(), DmArc::getClassTypeId());
    auto* arc = dynamic_cast<DmArc*>(replaced);
    ASSERT_NE(arc, nullptr);
    EXPECT_EQ(arc->getCenter(), GePoint3d(0.0, 0.0, 0.0));
    EXPECT_NEAR(arc->getRadius(), 10.0, 1e-9);
    EXPECT_NEAR(arc->getAngleLength(), 1.5 * M_PI, 1e-9);
    EXPECT_FALSE(arc->isPointOnEntity(GePoint3d(10.0 * std::cos(M_PI / 4.0), 10.0 * std::sin(M_PI / 4.0), 0.0)));
    EXPECT_TRUE(arc->isPointOnEntity(GePoint3d(-10.0, 0.0, 0.0)));

    bool hasUndo = false;
    std::string undoName;
    bool hasRedo = false;
    std::string redoName;
    doc.getCmdData(hasUndo, undoName, hasRedo, redoName);
    EXPECT_TRUE(hasUndo);
    EXPECT_EQ(undoName, "cut entity 2P");

    doc.undo();
    EXPECT_EQ(doc.activeSpace()->count(), 1);
    EXPECT_FALSE(circle->isErased());
    EXPECT_EQ(doc.activeSpace()->find(circleId), circle);
    EXPECT_TRUE(arc->isErased());
    EXPECT_NEAR(circle->getRadius(), 10.0, 1e-9);

    doc.redo();
    EXPECT_EQ(doc.activeSpace()->count(), 1);
    EXPECT_TRUE(circle->isErased());
    EXPECT_FALSE(arc->isErased());
    EXPECT_EQ(*doc.activeSpace()->begin(), arc);
}

TEST_F(ModifyFixture, 修剪提交后随层实体保留段维持ByLayer并支持撤销重做)
{
    auto* colorLayer = new DmLayer();
    colorLayer->setDocument(&doc);
    colorLayer->setData(
        DmLayerData(QStringLiteral("随层修剪"), DmPen(DmColor(255, 0, 0), DM::Width05, doc.getLineTypeTable()->continuousId()), false, false));
    ASSERT_TRUE(doc.getLayerTable()->add_direct(colorLayer));

    const DmPen byLayerPen(DmColor::byLayer(), DM::WidthByLayer, doc.getLineTypeTable()->getLineTypeByLayer());
    DmLine* target = addLine(GePoint3d(0.0, 0.0), GePoint3d(20.0, 0.0));
    target->setDocument(&doc);
    target->setLayer(colorLayer);
    target->setPen(byLayerPen);
    const DmObjectId originalId = target->getId();

    DmLine* b1 = addLine(GePoint3d(5.0, -10.0), GePoint3d(5.0, 10.0));
    DmLine* b2 = addLine(GePoint3d(15.0, -10.0), GePoint3d(15.0, 10.0));

    auto checkSegments = [&]() {
        std::vector<DmLine*> segs;
        for (DmEntity* ent : *doc.activeSpace())
        {
            if (ent == b1 || ent == b2)
            {
                continue;
            }
            auto* seg = dynamic_cast<DmLine*>(ent);
            ASSERT_NE(seg, nullptr);
            EXPECT_EQ(seg->getLayer(false), colorLayer);
            const DmPen pen = seg->getPen(false);
            EXPECT_TRUE(pen.getColor().isByLayer());
            EXPECT_EQ(pen.getWidth(), DM::WidthByLayer);
            EXPECT_TRUE(DmLineTypeTable::isByLayer(pen.getLineType()));
            segs.push_back(seg);
        }
        ASSERT_EQ(segs.size(), 2u);
        std::sort(segs.begin(), segs.end(), [](const DmLine* a, const DmLine* b) {
            return std::min(a->getStartpoint()->x, a->getEndpoint()->x) <
                   std::min(b->getStartpoint()->x, b->getEndpoint()->x);
        });
        EXPECT_NEAR(std::min(segs[0]->getStartpoint()->x, segs[0]->getEndpoint()->x), 0.0, 1e-9);
        EXPECT_NEAR(std::max(segs[0]->getStartpoint()->x, segs[0]->getEndpoint()->x), 5.0, 1e-9);
        EXPECT_NEAR(std::min(segs[1]->getStartpoint()->x, segs[1]->getEndpoint()->x), 15.0, 1e-9);
        EXPECT_NEAR(std::max(segs[1]->getStartpoint()->x, segs[1]->getEndpoint()->x), 20.0, 1e-9);
    };

    ASSERT_TRUE(start("ext.modify.trim"));
    click(5, 6);
    click(15, 6);
    EXPECT_TRUE(highlight().contains(b1));
    EXPECT_TRUE(highlight().contains(b2));
    pressKey(Qt::Key_Enter);

    click(10, 0);
    ASSERT_EQ(doc.activeSpace()->count(), 4);
    EXPECT_EQ(doc.activeSpace()->find(originalId), target);
    checkSegments();

    bool hasUndo = false;
    std::string undoName;
    bool hasRedo = false;
    std::string redoName;
    doc.getCmdData(hasUndo, undoName, hasRedo, redoName);
    EXPECT_TRUE(hasUndo);
    EXPECT_EQ(undoName, "Trim");

    doc.undo();
    EXPECT_EQ(doc.activeSpace()->count(), 3);
    EXPECT_NEAR(std::min(target->getStartpoint()->x, target->getEndpoint()->x), 0.0, 1e-9);
    EXPECT_NEAR(std::max(target->getStartpoint()->x, target->getEndpoint()->x), 20.0, 1e-9);
    EXPECT_EQ(target->getLayer(false), colorLayer);
    EXPECT_TRUE(target->getPen(false).getColor().isByLayer());
    EXPECT_EQ(target->getPen(false).getWidth(), DM::WidthByLayer);
    EXPECT_TRUE(DmLineTypeTable::isByLayer(target->getPen(false).getLineType()));

    doc.redo();
    ASSERT_EQ(doc.activeSpace()->count(), 4);
    checkSegments();

    endCommand();
}

TEST_F(ModifyFixture, 复制嵌套块参照正常提交并支持撤销重做)
{
    auto* block1 = new DmBlock(&doc, DmBlockData(QStringLiteral("1"), GePoint3d(0.0, 0.0, 0.0), false));
    doc.getBlockTable()->add_direct(block1);
    auto* circle = new DmCircle(nullptr, CircleData(GePoint3d(0.0, 0.0, 0.0), 10.0));
    circle->setDocument(&doc);
    ASSERT_TRUE(block1->getEntityTable().add_direct(circle));

    auto* block2 = new DmBlock(&doc, DmBlockData(QStringLiteral("2"), GePoint3d(0.0, 0.0, 0.0), false));
    doc.getBlockTable()->add_direct(block2);
    auto* nestedRef = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("1"), GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1,
                             GeVector3d(0.0, 0.0, 0.0)));
    nestedRef->setDocument(&doc);
    nestedRef->update();
    ASSERT_TRUE(block2->getEntityTable().add_direct(nestedRef));

    auto* line = new DmLine(nullptr, LineData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(20.0, 0.0, 0.0)));
    line->setDocument(&doc);
    ASSERT_TRUE(block2->getEntityTable().add_direct(line));

    auto* origRef = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("2"), GePoint3d(0.0, 0.0, 0.0), GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1,
                             GeVector3d(0.0, 0.0, 0.0)));
    origRef->setDocument(&doc);
    origRef->update();
    ASSERT_TRUE(doc.activeSpace()->add_direct(origRef));
    const DmObjectId origId = origRef->getId();
    ASSERT_TRUE(origId.isValid());
    ASSERT_EQ(doc.activeSpace()->count(), 1);

    doc.undoManager().resetVerifyViolations();
    selection.add(origRef);
    ASSERT_TRUE(start("ext.modify.copy"));
    ASSERT_TRUE(typeText(QStringLiteral("1")));
    click(0.0, 0.0);
    click(50.0, 30.0);

    ASSERT_EQ(doc.activeSpace()->count(), 2);
    std::vector<DmBlockReference*> refs;
    for (DmEntity* ent : *doc.activeSpace())
    {
        if (auto* br = dynamic_cast<DmBlockReference*>(ent))
        {
            refs.push_back(br);
        }
    }
    ASSERT_EQ(refs.size(), 2u);
    DmBlockReference* copiedRef = refs[0] == origRef ? refs[1] : refs[0];
    EXPECT_TRUE(copiedRef->getId().isValid());
    EXPECT_NE(copiedRef->getId(), origId);
    EXPECT_NEAR(copiedRef->getInsertionPoint().x, 50.0, 1e-9);
    EXPECT_NEAR(copiedRef->getInsertionPoint().y, 30.0, 1e-9);

    bool hasUndo = false;
    std::string undoName;
    bool hasRedo = false;
    std::string redoName;
    doc.getCmdData(hasUndo, undoName, hasRedo, redoName);
    EXPECT_TRUE(hasUndo);
    EXPECT_EQ(undoName, "Copy");

    doc.undo();
    EXPECT_EQ(doc.activeSpace()->count(), 1);
    EXPECT_FALSE(origRef->isErased());
    EXPECT_TRUE(copiedRef->isErased());

    doc.redo();
    EXPECT_EQ(doc.activeSpace()->count(), 2);
    EXPECT_FALSE(origRef->isErased());
    EXPECT_FALSE(copiedRef->isErased());

    endCommand();
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}

TEST_F(ModifyFixture, 克隆复杂实体重置对象ID与删除标记且镜像不冲突)
{
    auto* block = new DmBlock(&doc, DmBlockData(QStringLiteral("CloneBlk"), GePoint3d(0.0, 0.0, 0.0), false));
    doc.getBlockTable()->add_direct(block);
    auto* blkLine = new DmLine(nullptr, LineData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0)));
    blkLine->setDocument(&doc);
    ASSERT_TRUE(block->getEntityTable().add_direct(blkLine));

    auto* ref = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("CloneBlk"), GePoint3d(10.0, 0.0, 0.0), GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1,
                             GeVector3d(0.0, 0.0, 0.0)));
    ref->setDocument(&doc);
    ref->update();
    ASSERT_TRUE(doc.activeSpace()->add_direct(ref));

    DmTextStyle* ts = doc.getTextStyleTable()->getActive();
    TextData td(GePoint3d(0.0, 0.0, 0.0), 2.5, ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                QStringLiteral("Hi"), ts, 0.0);
    auto* text = new DmText(nullptr, td);
    text->setDocument(&doc);
    ASSERT_TRUE(doc.activeSpace()->add_direct(text));

    MTextData mtd(GePoint3d(0.0, 0.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft, 3.0, 20.0,
                  QStringLiteral("Multi"), ts, 0.0);
    auto* mtext = new DmMText(nullptr, mtd);
    mtext->setDocument(&doc);
    ASSERT_TRUE(doc.activeSpace()->add_direct(mtext));

    DmDimensionStyle* ds = doc.getDimStyleTable()->getActive();
    const DmDimensionData dimData(GePoint3d(0.0, 5.0, 0.0), GePoint3d(5.0, 5.0, 0.0),
                                  EMTextVertMode::kTextVertMid, EMTextHorzMode::kTextCenter,
                                  1.0, QStringLiteral("<>"), 0.0, ds);
    auto* dim = new DmDimLinear(nullptr, dimData, DmDimLinearData(GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0)));
    dim->setDocument(&doc);
    ASSERT_TRUE(doc.activeSpace()->add_direct(dim));

    DmLeaderData leaderData;
    leaderData.setDimStyle(ds);
    leaderData.vertextes = {GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 5.0, 0.0)};
    auto* leader = new DmLeader(nullptr, leaderData);
    leader->setDocument(&doc);
    ASSERT_TRUE(doc.activeSpace()->add_direct(leader));

    const std::vector<DmEntity*> entities{ref, text, mtext, dim, leader};
    for (DmEntity* src : entities)
    {
        ASSERT_TRUE(src->getId().isValid());
        std::unique_ptr<DmEntity> copy(src->clone());
        ASSERT_NE(copy, nullptr);
        EXPECT_FALSE(copy->getId().isValid());
        EXPECT_EQ(copy->ownerTable(), nullptr);
        EXPECT_FALSE(copy->isErased());
    }

    // 镜像（保留原对象）同样走 clone() -> add()
    doc.undoManager().resetVerifyViolations();
    const unsigned beforeCount = doc.activeSpace()->count();
    selection.add(ref);
    ASSERT_TRUE(start("ext.modify.mirror"));
    ASSERT_TRUE(typeText(QStringLiteral("y")));
    click(0.0, 0.0);
    click(0.0, 10.0);
    EXPECT_FALSE(bus.hasActiveCommand());
    EXPECT_EQ(doc.activeSpace()->count(), beforeCount + 1);
    DmBlockReference* mirroredRef = nullptr;
    for (DmEntity* ent : *doc.activeSpace())
    {
        if (auto* br = dynamic_cast<DmBlockReference*>(ent); br && br != ref)
        {
            mirroredRef = br;
            break;
        }
    }
    ASSERT_NE(mirroredRef, nullptr);
    EXPECT_TRUE(mirroredRef->getId().isValid());
    EXPECT_NE(mirroredRef->getId(), ref->getId());

    DmEntity* clonedRef = ref->clone();
    clonedRef->move(GeVector3d(20.0, 0.0, 0.0));
    {
        Transaction tx("Add cloned ref", &doc);
        tx.start();
        doc.activeSpace()->add(clonedRef);
        tx.commit();
    }
    EXPECT_EQ(doc.activeSpace()->count(), beforeCount + 2);
    EXPECT_TRUE(clonedRef->getId().isValid());
    EXPECT_NE(clonedRef->getId(), ref->getId());
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}

TEST_F(ModifyFixture, ExplodeCommand分解块参照与含弧多段线并支持UndoRedo)
{
    auto* blk = new DmBlock(&doc, DmBlockData(QStringLiteral("ExpBlk"), GePoint3d(0.0, 0.0, 0.0), false));
    auto* bLine1 = new DmLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 0.0, 0.0));
    bLine1->setDocument(&doc);
    auto* bLine2 = new DmLine(GePoint3d(5.0, 0.0, 0.0), GePoint3d(5.0, 5.0, 0.0));
    bLine2->setDocument(&doc);
    blk->getEntityTable().add_direct(bLine1);
    blk->getEntityTable().add_direct(bLine2);
    ASSERT_TRUE(doc.getBlockTable()->add_direct(blk));

    auto* ref = new DmBlockReference(
        nullptr,
        DmBlockReferenceData(QStringLiteral("ExpBlk"), GePoint3d(10.0, 0.0, 0.0),
                             GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1, GeVector3d(0.0, 0.0, 0.0),
                             doc.getBlockTable(), DM::Update));
    ref->setDocument(&doc);
    ref->setLayer(QStringLiteral("0"));
    ref->setBlock(blk);
    ref->update();
    ASSERT_TRUE(doc.activeSpace()->add_direct(ref));

    std::vector<double> polyWidths(4, 0.0);
    auto* poly = new DmPolyline(
        nullptr,
        PolylineData({ GePoint3d(0.0, 20.0, 0.0), GePoint3d(10.0, 20.0, 0.0), GePoint3d(20.0, 20.0, 0.0) },
                     { 0.0, 1.0 }, polyWidths, false));
    poly->setDocument(&doc);
    poly->setLayer(QStringLiteral("0"));
    poly->update();
    ASSERT_TRUE(doc.activeSpace()->add_direct(poly));

    ASSERT_EQ(doc.activeSpace()->count(), 2u);
    selection.clear();
    selection.add(ref);
    selection.add(poly);
    ASSERT_TRUE(start("ext.modify.explode"));
    EXPECT_FALSE(bus.hasActiveCommand());

    // 块参照炸成 2 条直线，多段线炸成 1 条直线 + 1 条圆弧
    int lineCount = 0;
    int arcCount = 0;
    for (DmEntity* e : *doc.activeSpace())
    {
        if (e->isErased())
        {
            continue;
        }
        if (e->getTypeId() == DmLine::getClassTypeId())
        {
            ++lineCount;
        }
        else if (e->getTypeId() == DmArc::getClassTypeId())
        {
            ++arcCount;
        }
    }
    EXPECT_EQ(lineCount, 3);
    EXPECT_EQ(arcCount, 1);
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);

    doc.undo();
    int aliveAfterUndo = 0;
    for (DmEntity* e : *doc.activeSpace())
    {
        if (!e->isErased())
        {
            ++aliveAfterUndo;
        }
    }
    EXPECT_EQ(aliveAfterUndo, 2);
    EXPECT_FALSE(ref->isErased());
    EXPECT_FALSE(poly->isErased());
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);

    doc.redo();
    int aliveAfterRedo = 0;
    for (DmEntity* e : *doc.activeSpace())
    {
        if (!e->isErased())
        {
            ++aliveAfterRedo;
        }
    }
    EXPECT_EQ(aliveAfterRedo, 4);
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}

TEST_F(ModifyFixture, ExplodeCommand分解多行文字为保留样式宽因子与倾斜角的单行文字并支持UndoRedo)
{
    DmTextStyle* ts = doc.getTextStyleTable()->getActive();
    ASSERT_NE(ts, nullptr);

    constexpr double kAngle = 30.0 * 3.14159265358979323846 / 180.0;
    constexpr double kSlash = -15.0 * 3.14159265358979323846 / 180.0;
    const QString rich = QStringLiteral("AB{\\C1;\\H2x;\\W1.6;\\Q-15;\\LCD}EF");
    MTextData mtd(GePoint3d(10.0, 20.0, 0.0), 2.5, EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                  2.5 * LINE_HEIGHT_PER_CHAR_HEIGHT, 120.0, rich, ts, kAngle);
    auto* mtext = new DmMText(nullptr, mtd);
    mtext->setDocument(&doc);
    mtext->update();
    ASSERT_TRUE(doc.activeSpace()->add_direct(mtext));

    doc.undoManager().resetVerifyViolations();
    selection.clear();
    selection.add(mtext);
    ASSERT_TRUE(start("ext.modify.explode"));
    EXPECT_FALSE(bus.hasActiveCommand());

    std::vector<DmText*> parts;
    for (DmEntity* e : *doc.activeSpace())
    {
        if (!e->isErased() && e->getTypeId() == DmText::getClassTypeId())
        {
            parts.push_back(static_cast<DmText*>(e));
        }
    }
    // 应按连续同样式段聚合为 3 个 DmText（"AB"、"%%uCD%%u"、"EF"），而非逐字拆碎为 6 个
    ASSERT_EQ(parts.size(), 3u);
    EXPECT_EQ(parts[0]->getText(), QStringLiteral("AB"));
    EXPECT_NEAR(parts[0]->getHeight(), 2.5, 1.0e-6);
    EXPECT_NEAR(parts[0]->getWidthFactor(), 1.0, 1.0e-6);
    EXPECT_NEAR(parts[0]->getSlashAngle(), 0.0, 1.0e-6);
    EXPECT_NEAR(parts[0]->getAngle(), kAngle, 1.0e-6);

    EXPECT_EQ(parts[1]->getText(), QStringLiteral("%%uCD%%u"));
    EXPECT_NEAR(parts[1]->getHeight(), 5.0, 1.0e-6);
    EXPECT_NEAR(parts[1]->getWidthFactor(), 1.6, 1.0e-6);
    EXPECT_NEAR(parts[1]->getSlashAngle(), kSlash, 1.0e-6);
    EXPECT_NEAR(parts[1]->getAngle(), kAngle, 1.0e-6);
    EXPECT_EQ(parts[1]->getPen(false).getColor(), DM::indexColors[1]);

    EXPECT_EQ(parts[2]->getText(), QStringLiteral("EF"));
    EXPECT_NEAR(parts[2]->getHeight(), 2.5, 1.0e-6);
    EXPECT_NEAR(parts[2]->getWidthFactor(), 1.0, 1.0e-6);
    EXPECT_NEAR(parts[2]->getSlashAngle(), 0.0, 1.0e-6);
    EXPECT_NEAR(parts[2]->getAngle(), kAngle, 1.0e-6);

    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);

    doc.undo();
    EXPECT_FALSE(mtext->isErased());
    int aliveAfterUndo = 0;
    for (DmEntity* e : *doc.activeSpace())
    {
        if (!e->isErased())
        {
            ++aliveAfterUndo;
        }
    }
    EXPECT_EQ(aliveAfterUndo, 1);
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);

    doc.redo();
    EXPECT_TRUE(mtext->isErased());
    int aliveAfterRedo = 0;
    for (DmEntity* e : *doc.activeSpace())
    {
        if (!e->isErased())
        {
            ++aliveAfterRedo;
        }
    }
    EXPECT_EQ(aliveAfterRedo, 3);
    EXPECT_EQ(doc.undoManager().verifyViolations(), 0u);
}
