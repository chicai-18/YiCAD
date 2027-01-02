/// @file test_meta_type.cpp
/// @brief Type O(1) DFS 继承判定、动态注册重建、DmTypeRegistry 幂等初始化与 DmResourceLocator 空提供者安全性测试

#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <type_traits>
#include <vector>

#include "DmArc.h"
#include "DmBlock.h"
#include "DmCircle.h"
#include "DmCurve.h"
#include "DmCustomEntity.h"
#include "DmEntity.h"
#include "DmLayer.h"
#include "DmLine.h"
#include "DmObject.h"
#include "DmPolyline.h"
#include "DmProxyEntity.h"
#include "DmResourceLocator.h"
#include "DmSpline.h"
#include "DmSymbolTableRecord.h"
#include "DmTypeRegistry.h"
#include "Type.h"

static_assert(!std::is_polymorphic_v<Type>);
static_assert(std::is_trivially_copyable_v<Type>);
static_assert(sizeof(Type) == sizeof(unsigned int));

namespace
{
/// @brief 检查派生类 DFS 区间严格嵌套在基类闭区间内且满足 O(1) isDerivedFrom
void expectIntervalNested(const Type derived, const Type base)
{
    EXPECT_TRUE(derived.isDerivedFrom(base)) << derived.getName() << " -> " << base.getName();
    EXPECT_GE(derived.dfsIn(), base.dfsIn());
    EXPECT_LE(derived.dfsOut(), base.dfsOut());
}
}  // namespace

TEST(MetaTypeDfs, StaticLayoutAndBadTypeBoundaries)
{
    const Type bad = Type::badType();
    const Type obj = DmObject::getClassTypeId();

    EXPECT_TRUE(bad.isBad());
    EXPECT_FALSE(obj.isBad());
    EXPECT_EQ(bad.dfsIn(), 0u);
    EXPECT_EQ(bad.dfsOut(), 0u);

    EXPECT_TRUE(bad.isDerivedFrom(bad));
    EXPECT_FALSE(obj.isDerivedFrom(bad));
    EXPECT_FALSE(bad.isDerivedFrom(obj));
    EXPECT_TRUE(obj.isDerivedFrom(obj));
}

TEST(MetaTypeDfs, BuiltinHierarchyIntervalsAndSiblings)
{
    const Type obj = DmObject::getClassTypeId();
    const Type ent = DmEntity::getClassTypeId();
    const Type curve = DmCurve::getClassTypeId();
    const Type line = DmLine::getClassTypeId();
    const Type arc = DmArc::getClassTypeId();
    const Type circle = DmCircle::getClassTypeId();
    const Type poly = DmPolyline::getClassTypeId();
    const Type spline = DmSpline::getClassTypeId();
    const Type rec = DmSymbolTableRecord::getClassTypeId();
    const Type layer = DmLayer::getClassTypeId();
    const Type block = DmBlock::getClassTypeId();
    const Type custom = DmCustomEntity::getClassTypeId();
    const Type proxy = DmProxyEntity::getClassTypeId();

    expectIntervalNested(ent, obj);
    expectIntervalNested(curve, ent);
    expectIntervalNested(curve, obj);
    for (const Type leaf : {line, arc, circle, poly, spline})
    {
        expectIntervalNested(leaf, curve);
        expectIntervalNested(leaf, ent);
        expectIntervalNested(leaf, obj);
        EXPECT_FALSE(curve.isDerivedFrom(leaf));
    }

    EXPECT_FALSE(line.isDerivedFrom(arc));
    EXPECT_FALSE(arc.isDerivedFrom(circle));
    EXPECT_FALSE(poly.isDerivedFrom(spline));

    expectIntervalNested(rec, obj);
    expectIntervalNested(layer, rec);
    expectIntervalNested(block, rec);
    EXPECT_FALSE(layer.isDerivedFrom(block));
    EXPECT_FALSE(layer.isDerivedFrom(ent));

    expectIntervalNested(custom, ent);
    expectIntervalNested(proxy, custom);
    expectIntervalNested(proxy, ent);
    EXPECT_FALSE(custom.isDerivedFrom(proxy));

    std::vector<Type> derivedFromCurve;
    const int count = Type::getAllDerivedFrom(curve, derivedFromCurve);
    EXPECT_EQ(count, static_cast<int>(derivedFromCurve.size()));
    EXPECT_NE(std::find(derivedFromCurve.begin(), derivedFromCurve.end(), line), derivedFromCurve.end());
    EXPECT_NE(std::find(derivedFromCurve.begin(), derivedFromCurve.end(), arc), derivedFromCurve.end());
    EXPECT_NE(std::find(derivedFromCurve.begin(), derivedFromCurve.end(), circle), derivedFromCurve.end());
    EXPECT_NE(std::find(derivedFromCurve.begin(), derivedFromCurve.end(), poly), derivedFromCurve.end());
    EXPECT_NE(std::find(derivedFromCurve.begin(), derivedFromCurve.end(), spline), derivedFromCurve.end());
    EXPECT_EQ(std::find(derivedFromCurve.begin(), derivedFromCurve.end(), layer), derivedFromCurve.end());
}

TEST(MetaTypeDfs, DynamicCreateTypeRebuildsIntervalsImmediately)
{
    const Type root = Type::createType(Type::badType(), "TestDfsRoot_S12B");
    const Type midA = Type::createType(root, "TestDfsMidA_S12B");
    const Type midB = Type::createType(root, "TestDfsMidB_S12B");
    const Type leafA = Type::createType(midA, "TestDfsLeafA_S12B");

    expectIntervalNested(midA, root);
    expectIntervalNested(midB, root);
    expectIntervalNested(leafA, midA);
    expectIntervalNested(leafA, root);

    EXPECT_FALSE(midA.isDerivedFrom(midB));
    EXPECT_FALSE(leafA.isDerivedFrom(midB));
    EXPECT_FALSE(midB.isDerivedFrom(leafA));
    EXPECT_FALSE(root.isDerivedFrom(leafA));
    EXPECT_FALSE(leafA.isDerivedFrom(DmEntity::getClassTypeId()));
}

TEST(DmTypeRegistryTest, IdempotentInitAndInstantiation)
{
    EXPECT_TRUE(DmTypeRegistry::isInitialized());
    const int countBefore = Type::getNumTypes();
    DmTypeRegistry::initialize();
    DmTypeRegistry::registerNativeFilters();
    EXPECT_TRUE(DmTypeRegistry::isInitialized());
    EXPECT_EQ(Type::getNumTypes(), countBefore);

    void* lineObj = Type::createInstanceByName("DmLine");
    ASSERT_NE(lineObj, nullptr);
    auto* line = static_cast<DmLine*>(lineObj);
    EXPECT_EQ(line->getTypeId(), DmLine::getClassTypeId());
    delete line;

    EXPECT_EQ(DmEntity::getClassTypeId().createInstance(), nullptr);
    EXPECT_EQ(Type::createInstanceByName("NonExistentType_S12B"), nullptr);
}

TEST(DmResourceLocatorTest, NullProviderReturnsEmptyListsSafely)
{
    IDmResourceLocator* const prev = DmResourceLocator::provider();
    DmResourceLocator::setProvider(nullptr);
    EXPECT_EQ(DmResourceLocator::provider(), nullptr);
    EXPECT_TRUE(DmResourceLocator::fontFiles().isEmpty());
    EXPECT_TRUE(DmResourceLocator::patternFiles().isEmpty());
    DmResourceLocator::setProvider(prev);
}
