/// @file test_geometry_spatial_query.cpp
/// @brief 走空间搜索树的两处查询的单元测试（P10）
///
/// 框选与 EntityTable::getNearestVirtualIntersection 原先遍历全部实体，改为在
/// SpacialSearchTree 上取候选（框选）与做最近邻查询（虚拟交点）。框选的几何判断
/// 原在 Selection::selectWindow 里，现在是实体表的两个矩形查询 entitiesInsideRect、
/// entitiesCrossingRect（doc/SELECTION_SET_PLAN.md 3.1 节），用例直接断言查询结果；置位与
/// "可反选"属于选择集，在 test_interaction 的 test_selection_set.cpp。除针对性用例外，另有
/// 随机用例把结果与原全量扫描的算法逐一比对，锁定"只换查询方式、不改语义"；唯一的语义差异（圆弧
/// 圆心落在包围盒外）单独用一个用例写明。
///
/// 虚拟交点的两条既有语义直接决定了下面用例的构造方式，先写在这里：
/// - "最近"按 DmEntity::getDistanceToPoint 计，它取到曲线距离与到
///   getCenter() 距离中的较小者，圆、圆弧、椭圆的圆心也算近点；
/// - 与构造线求交用 onEntities=true，Information::getIntersection 会先要求
///   两者包围盒相交，而临时构造线的包围盒只是查询点到"查询点+单位方向"这一
///   小段。因此只有包围盒覆盖查询点附近的实体才可能求出交点，其余情况返回
///   查询点本身。
///
/// 实体用 EntityTable::add_direct 直接放进表：默认构造的 DmDocument 没有
/// 完整的应用上下文，走 add() 的 Cmd 路径会崩溃。

#include <gtest/gtest.h>

#include <cmath>
#include <list>
#include <random>
#include <set>
#include <vector>

#include "ArcData.h"
#include "CircleData.h"
#include "DmArc.h"
#include "DmBlock.h"
#include "DmBlockReference.h"
#include "DmBlockTable.h"
#include "DmCircle.h"
#include "DmFontList.h"
#include "DmFontManager.h"
#include "DmHatch.h"
#include "DmMText.h"
#include "DmPattern.h"
#include "DmRegion.h"
#include "DmText.h"
#include "DmTextStyleTable.h"
#include "DmXline.h"
#include "DmDocument.h"
#include "DmEntityGroup.h"
#include "DmLine.h"
#include "GePoint3d.h"
#include "GeVector3d.h"
#include "GeVectorSolutions.h"
#include "EntityTable.h"
#include "Information.h"
#include "SpacialSearchTree.h"

namespace
{
constexpr double kPi = 3.14159265358979323846;

DmLine* addLine(DmDocument& doc, const GePoint3d& a, const GePoint3d& b)
{
    auto* line = new DmLine(a, b);
    line->calculateBorders();
    EXPECT_TRUE(doc.activeSpace()->add_direct(line));
    return line;
}

DmCircle* addCircle(DmDocument& doc, const GePoint3d& center, double radius)
{
    auto* circle = new DmCircle(nullptr, CircleData(center, radius));
    circle->calculateBorders();
    EXPECT_TRUE(doc.activeSpace()->add_direct(circle));
    return circle;
}

DmArc* addArc(DmDocument& doc, const GePoint3d& center, double radius, double startAngle, double endAngle)
{
    auto* arc = new DmArc(nullptr, ArcData(center, GeVector3d(0.0, 0.0, 1.0), radius, startAngle, endAngle));
    arc->calculateBorders();
    EXPECT_TRUE(doc.activeSpace()->add_direct(arc));
    return arc;
}

/// @brief 矩形查询的结果转成集合，并检查没有重复
std::set<DmEntity*> hitSet(const std::vector<DmEntity*>& hits)
{
    std::set<DmEntity*> result(hits.begin(), hits.end());
    EXPECT_EQ(result.size(), hits.size()) << "查询结果有重复";
    return result;
}

/// @brief 原全量扫描下交叉框选对无子实体、非三角形/Solid 实体的判定
bool crossWindowHit(DmEntity* e, const GePoint3d& v1, const GePoint3d& v2)
{
    if (e->isInWindow(v1, v2))
    {
        return true;
    }
    DmEntityGroup edges;
    edges.addRectangle(v1, v2);
    for (auto edge : edges)
    {
        if (Information::getIntersection(e, edge, true).hasValid())
        {
            return true;
        }
    }
    return false;
}

/// @brief 将实体表中的未删除实体填入临时容器（不接管所有权）
void fillContainer(EntityTable* table, DmEntityGroup& out)
{
    out.setOwner(false);
    out.clear();
    for (DmEntity* e : *table)
    {
        if (e && !e->isErased())
        {
            out.addEntity(e);
        }
    }
}

/// @brief 原实现：对临时容器全量求最近实体，再与构造线求交
GePoint3d bruteForceVirtualIntersection(const DmEntityGroup& container, const GePoint3d& coord, double angle)
{
    DmEntity* nearest = container.getNearestEntity(coord, nullptr, DM::ResolveAllButTextImage);
    if (!nearest)
    {
        return coord;
    }
    const GeVector3d direction = GeVector3d::polar(1.0, angle);
    DmXline line(nullptr, XLineData(coord, direction));
    GeVectorSolutions sol = Information::getIntersection(nearest, &line, true);
    if (sol.getVector().empty())
    {
        return coord;
    }
    return sol.getClosest(coord, nullptr, nullptr).value_or(coord);
}

void expectPoint(const GePoint3d& actual, double x, double y)
{
    EXPECT_NEAR(actual.x, x, 1e-9);
    EXPECT_NEAR(actual.y, y, 1e-9);
}

void expectPoint(const std::optional<GePoint3d>& actual, double x, double y)
{
    ASSERT_TRUE(actual.has_value());
    expectPoint(*actual, x, y);
}
}  // namespace

TEST(SpatialQueryTest, 窗选只取完全落在矩形内的实体)
{
    DmDocument doc;
    DmLine* inside = addLine(doc, GePoint3d(1.0, 1.0, 0.0), GePoint3d(2.0, 2.0, 0.0));
    addLine(doc, GePoint3d(1.0, 1.0, 0.0), GePoint3d(10.0, 1.0, 0.0));      // 跨出矩形
    addLine(doc, GePoint3d(100.0, 100.0, 0.0), GePoint3d(101.0, 101.0, 0.0));  // 远离矩形

    EXPECT_EQ(hitSet(doc.activeSpace()->entitiesInsideRect(GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 5.0, 0.0))),
        std::set<DmEntity*>{inside});
}

TEST(SpatialQueryTest, 交叉选按几何相交而非包围盒重叠判定)
{
    DmDocument doc;
    DmLine* inside = addLine(doc, GePoint3d(1.0, 1.0, 0.0), GePoint3d(2.0, 2.0, 0.0));
    DmLine* crossing = addLine(doc, GePoint3d(1.0, 1.0, 0.0), GePoint3d(10.0, 1.0, 0.0));
    // 包围盒 (4,4)-(10,10) 与矩形的右上角重叠，但线段 x+y=14 不经过矩形。
    addLine(doc, GePoint3d(4.0, 10.0, 0.0), GePoint3d(10.0, 4.0, 0.0));
    addLine(doc, GePoint3d(100.0, 100.0, 0.0), GePoint3d(101.0, 101.0, 0.0));

    EXPECT_EQ(hitSet(doc.activeSpace()->entitiesCrossingRect(GePoint3d(5.0, 5.0, 0.0), GePoint3d(0.0, 0.0, 0.0))),
        (std::set<DmEntity*>{inside, crossing}));
}

TEST(SpatialQueryTest, 矩形查询跳过不可见实体)
{
    DmDocument doc;
    DmLine* visible = addLine(doc, GePoint3d(1.0, 1.0, 0.0), GePoint3d(2.0, 2.0, 0.0));
    DmLine* hidden = addLine(doc, GePoint3d(2.0, 2.0, 0.0), GePoint3d(3.0, 3.0, 0.0));
    hidden->setVisible(false);

    EntityTable* table = doc.activeSpace();
    EXPECT_EQ(hitSet(table->entitiesInsideRect(GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 5.0, 0.0))),
        std::set<DmEntity*>{visible});
    EXPECT_EQ(hitSet(table->entitiesCrossingRect(GePoint3d(0.0, 0.0, 0.0), GePoint3d(5.0, 5.0, 0.0))),
        std::set<DmEntity*>{visible});
}

TEST(SpatialQueryTest, 矩形查询按类型过滤并跳过已删除实体)
{
    DmDocument doc;
    DmLine* line = addLine(doc, GePoint3d(1.0, 1.0, 0.0), GePoint3d(2.0, 2.0, 0.0));
    DmCircle* circle = addCircle(doc, GePoint3d(3.0, 3.0, 0.0), 1.0);
    // 只打删除标记、不移出空间搜索树：走树的路径要靠查询自己过滤。
    DmLine* erased = addLine(doc, GePoint3d(2.0, 1.0, 0.0), GePoint3d(3.0, 2.0, 0.0));
    erased->setErased(true);

    EntityTable* table = doc.activeSpace();
    const GePoint3d origin(0.0, 0.0, 0.0);
    const std::vector<Type> linesOnly{DmLine::getClassTypeId()};

    // 盖住全部实体：顺序遍历实体表。
    const GePoint3d coverAll(100.0, 100.0, 0.0);
    EXPECT_EQ(hitSet(table->entitiesInsideRect(origin, coverAll)), (std::set<DmEntity*>{line, circle}));
    EXPECT_EQ(hitSet(table->entitiesInsideRect(origin, coverAll, linesOnly)), std::set<DmEntity*>{line});

    // 没盖住全部实体：走空间搜索树。圆的包围盒 (2,2)-(4,4) 跨出矩形，只有交叉选取得到。
    const GePoint3d partial(3.5, 3.5, 0.0);
    EXPECT_EQ(hitSet(table->entitiesInsideRect(origin, partial)), std::set<DmEntity*>{line});
    EXPECT_EQ(hitSet(table->entitiesCrossingRect(origin, partial)), (std::set<DmEntity*>{line, circle}));
    EXPECT_EQ(hitSet(table->entitiesCrossingRect(origin, partial, linesOnly)), std::set<DmEntity*>{line});
}

TEST(SpatialQueryTest, 盖住全部实体的框选与局部框选结果一致)
{
    // 矩形盖住全部实体的包围框时矩形查询改为顺序遍历实体表，
    // 两条路径对每个实体的判断相同。
    DmDocument doc;
    EntityTable* table = doc.activeSpace();
    GePoint3d allMin, allMax;
    EXPECT_FALSE(table->getSearchBounds(allMin, allMax));

    DmLine* a = addLine(doc, GePoint3d(1.0, 1.0, 0.0), GePoint3d(2.0, 2.0, 0.0));
    DmLine* b = addLine(doc, GePoint3d(-5.0, 3.0, 0.0), GePoint3d(8.0, 3.0, 0.0));
    DmCircle* c = addCircle(doc, GePoint3d(20.0, -4.0, 0.0), 2.0);
    DmLine* hidden = addLine(doc, GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 0.0, 0.0));
    hidden->setVisible(false);

    ASSERT_TRUE(table->getSearchBounds(allMin, allMax));
    expectPoint(allMin, -5.0, -6.0);
    expectPoint(allMax, 22.0, 3.0);

    // 恰好等于全部包围框的矩形（盖住全部）与只差一点的矩形（走树），窗选结果一致。
    EXPECT_EQ(hitSet(table->entitiesInsideRect(allMin, allMax)), (std::set<DmEntity*>{a, b, c}));
    EXPECT_EQ(hitSet(table->entitiesInsideRect(allMin, allMax - GeVector3d(0.5, 0.0, 0.0))), (std::set<DmEntity*>{a, b}));

    // 交叉选：盖住全部时同样跳过不可见实体。
    EXPECT_EQ(hitSet(table->entitiesCrossingRect(GePoint3d(100.0, 100.0, 0.0), GePoint3d(-100.0, -100.0, 0.0))),
        (std::set<DmEntity*>{a, b, c}));
}

TEST(SpatialQueryTest, 重复插入同一实体只更新不重复)
{
    // EntityTable::searchEntities 依赖"树中每个实体只有一份"跳过去重。
    DmDocument doc;
    DmLine* line = addLine(doc, GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 1.0, 0.0));

    SpacialSearchTree tree;
    tree.insert(line);
    line->move(GeVector3d(10.0, 0.0, 0.0));
    tree.insert(line);

    std::vector<DmEntity*> found;
    tree.search(GeBox3d(GePoint3d(-100.0, -100.0, 0.0), GePoint3d(100.0, 100.0, 0.0)), found);
    EXPECT_EQ(found, std::vector<DmEntity*>{line});

    // 第二次插入更新了包围框：旧位置查不到，新位置查得到。
    found.clear();
    tree.search(GeBox3d(GePoint3d(0.0, 0.0, 0.0), GePoint3d(1.0, 1.0, 0.0)), found);
    EXPECT_TRUE(found.empty());

    // 一次 remove 就移除干净，不留残余条目。
    tree.remove(line);
    found.clear();
    tree.search(GeBox3d(GePoint3d(-100.0, -100.0, 0.0), GePoint3d(100.0, 100.0, 0.0)), found);
    EXPECT_TRUE(found.empty());
}

TEST(SpatialQueryTest, 虚拟交点的最近实体不限搜索半径)
{
    DmDocument doc;
    EntityTable* table = doc.activeSpace();

    // 空表：原样返回查询点。
    expectPoint(table->getNearestVirtualIntersection(GePoint3d(0.0, 0.0, 0.0), kPi / 2.0, nullptr), 0.0, 0.0);

    // 唯一的实体离查询点约 141，照样被找到：竖直构造线 x=0 交 y=x+200 于 (0,200)。
    addLine(doc, GePoint3d(-300.0, -100.0, 0.0), GePoint3d(100.0, 300.0, 0.0));
    double dist = -1.0;
    expectPoint(table->getNearestVirtualIntersection(GePoint3d(0.0, 0.0, 0.0), kPi / 2.0, &dist), 0.0, 200.0);
    EXPECT_NEAR(dist, 200.0, 1e-9);

    // 更近的 y=x+20（距离约 14）胜出。
    addLine(doc, GePoint3d(-50.0, -30.0, 0.0), GePoint3d(50.0, 70.0, 0.0));
    expectPoint(table->getNearestVirtualIntersection(GePoint3d(0.0, 0.0, 0.0), kPi / 2.0, nullptr), 0.0, 20.0);
}

TEST(SpatialQueryTest, 虚拟交点按精确距离而非包围盒距离取最近)
{
    DmDocument doc;
    EntityTable* table = doc.activeSpace();

    // 对角线 y=x 的包围盒包含查询点 (50,-40)（包围盒距离为 0），精确距离约 63.6；
    // 短线 (45,-50)-(55,-20) 精确距离约 1.6。水平构造线与两者的交点分别是
    // (-40,-40) 与 (48.33,-40)。
    addLine(doc, GePoint3d(-100.0, -100.0, 0.0), GePoint3d(100.0, 100.0, 0.0));
    addLine(doc, GePoint3d(45.0, -50.0, 0.0), GePoint3d(55.0, -20.0, 0.0));

    expectPoint(table->getNearestVirtualIntersection(GePoint3d(50.0, -40.0, 0.0), 0.0, nullptr), 45.0 + 10.0 / 3.0, -40.0);
}

TEST(SpatialQueryTest, 虚拟交点跳过不可见实体)
{
    DmDocument doc;
    EntityTable* table = doc.activeSpace();

    // 最近的 y=x+5 不可见，取次近的 y=x+20。
    DmLine* hidden = addLine(doc, GePoint3d(-10.0, -5.0, 0.0), GePoint3d(10.0, 15.0, 0.0));
    hidden->setVisible(false);
    addLine(doc, GePoint3d(-50.0, -30.0, 0.0), GePoint3d(50.0, 70.0, 0.0));

    expectPoint(table->getNearestVirtualIntersection(GePoint3d(0.0, 0.0, 0.0), kPi / 2.0, nullptr), 0.0, 20.0);
}

TEST(SpatialQueryTest, 圆心在包围盒外的圆弧不再凭圆心成为最近实体)
{
    // 与原全量扫描唯一的语义差异：最近邻按空间搜索树里的包围盒剪枝，而
    // getDistanceToPoint 把圆心也算作近点；圆弧（含多段线、块参照里的圆弧段）
    // 的圆心可能落在包围盒之外，这时凭圆心算出的距离不再被考虑。点选
    // （Snapper::catchEntity）早已按包围盒取候选，对这类圆心同样不可达。
    DmDocument doc;
    EntityTable* table = doc.activeSpace();

    // 圆心在原点、半径 100、80°~100° 的圆弧，包围盒在 y≈98.5~100。
    addArc(doc, GePoint3d(0.0, 0.0, 0.0), 100.0, 80.0 * kPi / 180.0, 100.0 * kPi / 180.0);
    addLine(doc, GePoint3d(-50.0, -30.0, 0.0), GePoint3d(50.0, 70.0, 0.0));
    DmEntityGroup container;
    fillContainer(table, container);

    // 原实现（全量扫描）：圆弧凭圆心（距离 0）成为最近实体；改用无限构造线 DmXline 后，
    // 无限构造线包围盒覆盖整条直线（而非仅两个定义点），竖直构造线真正求得与圆弧的交点 (0,100)。
    expectPoint(bruteForceVirtualIntersection(container, GePoint3d(0.0, 0.0, 0.0), kPi / 2.0), 0.0, 100.0);
    // 现实现：取精确距离约 14 的 y=x+20，交于 (0,20)。
    expectPoint(table->getNearestVirtualIntersection(GePoint3d(0.0, 0.0, 0.0), kPi / 2.0, nullptr), 0.0, 20.0);
}

TEST(SpatialQueryTest, 随机图纸上与原全量扫描结果一致)
{
    DmDocument doc;
    EntityTable* table = doc.activeSpace();
    std::vector<DmEntity*> all;

    std::mt19937 rng(20260924);
    std::uniform_real_distribution<double> coord(-1000.0, 1000.0);
    std::uniform_real_distribution<double> extent(1.0, 80.0);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    std::uniform_real_distribution<double> jitter(-0.3, 0.3);
    std::uniform_real_distribution<double> angle(0.0, 2.0 * kPi);
    // 逐个取随机数：同一表达式里多次调用的求值顺序未指定。
    auto randomPoint = [&]()
    {
        double x = coord(rng);
        double y = coord(rng);
        return GePoint3d(x, y, 0.0);
    };
    auto randomOffset = [&](double shiftY)
    {
        double dx = extent(rng);
        double dy = extent(rng) + shiftY;
        return GeVector3d(dx, dy, 0.0);
    };

    // 只用直线与整圆：它们的圆心（若有）都在包围盒内，树上的剪枝是精确的。
    std::vector<DmLine*> lines;
    for (int i = 0; i < 400; ++i)
    {
        GePoint3d base = randomPoint();
        if (i % 4 == 0)
        {
            all.push_back(addCircle(doc, base, extent(rng)));
        }
        else
        {
            DmLine* line = addLine(doc, base, base + randomOffset(-40.0));
            lines.push_back(line);
            all.push_back(line);
        }
    }
    // 原实现读的是临时实体容器，按实体表填入一次。
    DmEntityGroup container;
    fillContainer(table, container);

    // 最近邻本身：在同样的实体上建一棵树，与临时容器上的全量求最近逐一比对。
    SpacialSearchTree tree;
    for (auto e : all)
    {
        tree.insert(e);
    }
    for (int i = 0; i < 300; ++i)
    {
        GePoint3d q = randomPoint();
        DmEntity* expected = container.getNearestEntity(q, nullptr, DM::ResolveAllButTextImage);
        const DmEntity* actual = tree.nearest(q, [&q](DmEntity* e)
        {
            DmEntity* sub = nullptr;
            return e->getDistanceToPoint(q, &sub, DM::ResolveAllButTextImage);
        });
        EXPECT_EQ(actual, expected) << "query " << i;
    }

    // 端到端：查询点取在随机直线附近，使构造线与实体包围盒相交、真能求出交点。
    int nonTrivial = 0;
    for (int i = 0; i < 200; ++i)
    {
        DmLine* line = lines[static_cast<size_t>(unit(rng) * (lines.size() - 1))];
        double t = unit(rng);
        double jx = jitter(rng);
        double jy = jitter(rng);
        GePoint3d q = *line->getStartpoint() + (*line->getEndpoint() - *line->getStartpoint()) * t + GeVector3d(jx, jy, 0.0);
        double a = angle(rng);
        GePoint3d expected = bruteForceVirtualIntersection(container, q, a);
        const auto actualOpt = table->getNearestVirtualIntersection(q, a, nullptr);
        ASSERT_TRUE(actualOpt.has_value()) << "query " << i;
        const GePoint3d actual = *actualOpt;
        EXPECT_NEAR(actual.x, expected.x, 1e-9) << "query " << i;
        EXPECT_NEAR(actual.y, expected.y, 1e-9) << "query " << i;
        if (expected.distanceTo(q) > 1e-9)
        {
            ++nonTrivial;
        }
    }
    // 防止比对退化成"两边都原样返回查询点"。
    EXPECT_GT(nonTrivial, 100);

    for (int i = 0; i < 100; ++i)
    {
        GePoint3d v1 = randomPoint();
        GePoint3d v2 = v1 + randomOffset(0.0) * 5.0;
        if (i % 5 == 0)
        {
            // 盖住全部实体：矩形查询走顺序遍历实体表的路径（窗选、交叉选各半）。
            v1 = GePoint3d(-2000.0, -2000.0, 0.0);
            v2 = GePoint3d(2000.0, 2000.0, 0.0);
        }
        bool cross = (i % 2 == 0);

        std::set<DmEntity*> expected;
        for (auto e : all)
        {
            if (cross ? crossWindowHit(e, v1, v2) : e->isInWindow(v1, v2))
            {
                expected.insert(e);
            }
        }

        std::vector<DmEntity*> hits = cross ? table->entitiesCrossingRect(v1, v2) : table->entitiesInsideRect(v1, v2);
        EXPECT_EQ(hitSet(hits), expected) << "window " << i << (cross ? " cross" : " window");
    }
}

TEST(SpatialQueryTest, 空间搜索树在移动或无效包围盒恢复后同步getSearchBounds)
{
    DmDocument doc;
    EntityTable* table = doc.activeSpace();
    GePoint3d allMin;
    GePoint3d allMax;
    EXPECT_FALSE(table->getSearchBounds(allMin, allMax));

    // 加入时包围盒有效，随后移动并经 notifyEntityModified 更新
    DmLine* line = addLine(doc, GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 5.0, 0.0));
    ASSERT_TRUE(table->getSearchBounds(allMin, allMax));
    expectPoint(allMin, 0.0, 0.0);
    expectPoint(allMax, 10.0, 5.0);

    line->move(GeVector3d(20.0, -3.0, 0.0));
    line->update();
    table->notifyEntityModified(line);
    ASSERT_TRUE(table->getSearchBounds(allMin, allMax));
    expectPoint(allMin, 20.0, -3.0);
    expectPoint(allMax, 30.0, 2.0);

    // 初始包围盒无效的实体加入时不进树，后续变为有效后经 notifyEntityModified 自动补入
    auto* deferred = new DmLine(GePoint3d(100.0, 200.0, 0.0), GePoint3d(110.0, 210.0, 0.0));
    deferred->setDocument(&doc);
    deferred->resetBorders();
    ASSERT_TRUE(table->add_direct(deferred));
    ASSERT_TRUE(table->getSearchBounds(allMin, allMax));
    expectPoint(allMin, 20.0, -3.0);
    expectPoint(allMax, 30.0, 2.0);

    deferred->calculateBorders();
    table->notifyEntityModified(deferred);
    ASSERT_TRUE(table->getSearchBounds(allMin, allMax));
    expectPoint(allMin, 20.0, -3.0);
    expectPoint(allMax, 110.0, 210.0);

    // 包围盒重新失效后自动移出空间树，不污染总范围
    deferred->resetBorders();
    table->notifyEntityModified(deferred);
    ASSERT_TRUE(table->getSearchBounds(allMin, allMax));
    expectPoint(allMin, 20.0, -3.0);
    expectPoint(allMax, 30.0, 2.0);
}

TEST(SpatialQueryTest, 交叉框选正确命中实心填充图案填充块参照与文字)
{
    DmDocument doc;
    EntityTable* table = doc.activeSpace();

    // 1. 实心填充 [0, 20] x [0, 20]
    auto solidBoundary = std::make_shared<DmEntityGroup>(true);
    solidBoundary->addRectangle(GePoint3d(0.0, 0.0, 0.0), GePoint3d(20.0, 20.0, 0.0));
    HatchData solidData(true, 1.0, 0.0, std::wstring(L"SOLID"));
    solidData.setBoundary(std::make_shared<DmRegion>(nullptr, RegionData(solidBoundary, {})));
    auto* solidHatch = new DmHatch(nullptr, solidData);
    solidHatch->setDocument(&doc);
    solidHatch->update();
    ASSERT_TRUE(table->add_direct(solidHatch));
    ASSERT_FALSE(solidHatch->solidTriangles().empty());

    // 2. 图案填充 [100, 120] x [0, 20]（水平线间距 2）
    DmPattern pattern;
    pattern.setPatternData({{0.0, 100.0, 0.0, 0.0, 2.0, 4.0, -1.0}});
    auto patBoundary = std::make_shared<DmEntityGroup>(true);
    patBoundary->addRectangle(GePoint3d(100.0, 0.0, 0.0), GePoint3d(120.0, 20.0, 0.0));
    HatchData patData(false, 1.0, 0.0, &pattern);
    patData.setBoundary(std::make_shared<DmRegion>(nullptr, RegionData(patBoundary, {})));
    auto* patHatch = new DmHatch(nullptr, patData);
    patHatch->setDocument(&doc);
    patHatch->update();
    ASSERT_TRUE(table->add_direct(patHatch));

    // 3. 块参照，定义含一条 [0, 0] -> [10, 0] 线段，插在 (200, 0)
    auto* blk = new DmBlock(&doc, DmBlockData(QStringLiteral("CrossBlk"), GePoint3d(0.0, 0.0, 0.0), false));
    auto* blkLine = new DmLine(GePoint3d(0.0, 0.0, 0.0), GePoint3d(10.0, 0.0, 0.0));
    blkLine->setDocument(&doc);
    blk->getEntityTable().add_direct(blkLine);
    ASSERT_TRUE(doc.getBlockTable()->add_direct(blk));
    DmBlockReferenceData refData(QStringLiteral("CrossBlk"), GePoint3d(200.0, 0.0, 0.0),
                                 GeVector3d(1.0, 1.0, 1.0), 0.0, 1, 1, GeVector3d(0.0, 0.0, 0.0),
                                 doc.getBlockTable(), DM::Update);
    auto* ref = new DmBlockReference(nullptr, refData);
    ref->setDocument(&doc);
    ref->setBlock(blk);
    ref->update();
    ASSERT_TRUE(table->add_direct(ref));

    auto hasHit = [](const std::vector<DmEntity*>& hits, const DmEntity* target) {
        return std::find(hits.begin(), hits.end(), target) != hits.end();
    };

    // 实心填充：窗口全落在三角形内部
    EXPECT_TRUE(hasHit(table->entitiesCrossingRect(GePoint3d(5.0, 5.0, 0.0), GePoint3d(7.0, 7.0, 0.0)), solidHatch));
    // 实心填充：窗口穿过边界
    EXPECT_TRUE(hasHit(table->entitiesCrossingRect(GePoint3d(-2.0, 8.0, 0.0), GePoint3d(2.0, 12.0, 0.0)), solidHatch));
    // 实心填充：窗口在外部
    EXPECT_FALSE(hasHit(table->entitiesCrossingRect(GePoint3d(30.0, 30.0, 0.0), GePoint3d(40.0, 40.0, 0.0)), solidHatch));

    // 图案填充：穿过填充线命中，空白处未相交不命中
    EXPECT_TRUE(hasHit(table->entitiesCrossingRect(GePoint3d(101.0, 1.5, 0.0), GePoint3d(103.0, 2.5, 0.0)), patHatch));
    EXPECT_FALSE(hasHit(table->entitiesCrossingRect(GePoint3d(101.0, 0.5, 0.0), GePoint3d(103.0, 1.5, 0.0)), patHatch));

    // 块参照：穿过子线段命中，远离未命中
    EXPECT_TRUE(hasHit(table->entitiesCrossingRect(GePoint3d(204.0, -2.0, 0.0), GePoint3d(206.0, 2.0, 0.0)), ref));
    EXPECT_FALSE(hasHit(table->entitiesCrossingRect(GePoint3d(204.0, 5.0, 0.0), GePoint3d(206.0, 8.0, 0.0)), ref));

    // 4. 文字（新字体子系统 + DmGiExplode 闭合轮廓）与多行文字（若系统有 Arial 字体）
    auto* style = doc.getTextStyleTable()->getActive();
    if (DmFontManager::instance().requestFontByFile(QStringLiteral("arial.ttf"), 0, false))
    {
        auto* text = new DmText(nullptr, TextData(GePoint3d(300.0, 0.0, 0.0), 10.0,
                                                  ETextVertMode::kTextBase, ETextHorzMode::kTextLeft,
                                                  QStringLiteral("AB"), style, 0.0));
        text->setDocument(&doc);
        text->update();
        ASSERT_TRUE(table->add_direct(text));
        const GePoint3d tMin = text->getMin();
        const GePoint3d tMax = text->getMax();
        const double tMidY = (tMin.y + tMax.y) * 0.5;
        // 跨越单行文字左半笔画的窄水平交叉窗应命中
        EXPECT_TRUE(hasHit(table->entitiesCrossingRect(GePoint3d(tMin.x - 1.0, tMidY - 1.0, 0.0),
                                                       GePoint3d(tMin.x + (tMax.x - tMin.x) * 0.4, tMidY + 1.0, 0.0)), text));
        EXPECT_FALSE(hasHit(table->entitiesCrossingRect(GePoint3d(300.0, 50.0, 0.0), GePoint3d(320.0, 70.0, 0.0)), text));
    }
    if (DmFontManager::instance().requestFontByFile(QStringLiteral("arial.ttf"), 0, false))
    {
        auto* mtext = new DmMText(nullptr, MTextData(GePoint3d(400.0, 20.0, 0.0), 10.0,
                                                     EMTextVertMode::kTextTop, EMTextHorzMode::kTextLeft,
                                                     16.0, 100.0, QStringLiteral("XY"), style, 0.0));
        mtext->setDocument(&doc);
        mtext->update();
        ASSERT_TRUE(table->add_direct(mtext));
        const GePoint3d mtMin = mtext->getMin();
        const GePoint3d mtMax = mtext->getMax();
        const double mtMidY = (mtMin.y + mtMax.y) * 0.5;
        // 跨越首字符笔画的窄交叉窗应命中
        EXPECT_TRUE(hasHit(table->entitiesCrossingRect(GePoint3d(mtMin.x - 1.0, mtMidY - 1.0, 0.0),
                                                       GePoint3d(mtMin.x + (mtMax.x - mtMin.x) * 0.4, mtMidY + 1.0, 0.0)), mtext));
        EXPECT_FALSE(hasHit(table->entitiesCrossingRect(GePoint3d(400.0, 80.0, 0.0), GePoint3d(420.0, 100.0, 0.0)), mtext));
    }
}
