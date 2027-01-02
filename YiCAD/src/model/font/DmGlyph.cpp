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

/// @file DmGlyph.cpp
/// @brief 纯值 POD 字形几何计算实现（包围盒、Slug 一致绕数判定、零分配精确求距、轮廓炸开）

#include "DmGlyph.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

#include "ArcData.h"
#include "CircleData.h"
#include "Datamodel.h"
#include "DmArc.h"
#include "DmCircle.h"
#include "DmColor.h"
#include "DmEllipse.h"
#include "DmEntity.h"
#include "DmPolyline.h"
#include "EllipseData.h"
#include "IGiGeometry.h"
#include "IGiSubEntityTraits.h"
#include "Math2d.h"
#include "PolylineData.h"

namespace
{
constexpr double kPi = 3.1415926535897932384626433832795;
constexpr double kTwoPi = 2.0 * kPi;
constexpr double kHalfPi = 0.5 * kPi;
constexpr double kAngleTol = 1.0e-12;
constexpr double kExplodeFlatnessEm = 0.002;
constexpr int kExplodeMaxDepth = 6;
constexpr int kEllipseDistanceSamples = 32;

/// @brief 规范化非负模 [0, 2*pi)
double positiveModTwoPi(double a) noexcept
{
    double r = std::fmod(a, kTwoPi);
    if (r < 0.0)
    {
        r += kTwoPi;
    }
    return r;
}

/// @brief 判断角度 angle 是否落在 (startAngle, sweepAngle) 定义的圆弧扫掠范围内
bool isAngleOnArc(double angle, double startAngle, double sweepAngle) noexcept
{
    if (std::fabs(sweepAngle) >= kTwoPi - kAngleTol)
    {
        return true;
    }
    if (sweepAngle >= 0.0)
    {
        const double rel = positiveModTwoPi(angle - startAngle);
        return rel <= sweepAngle + kAngleTol || rel >= kTwoPi - kAngleTol;
    }
    const double rel = positiveModTwoPi(startAngle - angle);
    return rel <= -sweepAngle + kAngleTol || rel >= kTwoPi - kAngleTol;
}

/// @brief 二维叉积 (b - a) x (c - a)
double cross2D(const GePoint3d& a, const GePoint3d& b, const GePoint3d& c) noexcept
{
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

/// @brief Andrew 单调链构建二维凸包
std::vector<GePoint3d> buildConvexHull2D(std::vector<GePoint3d>& pts)
{
    if (pts.size() <= 1)
    {
        return pts;
    }
    std::sort(pts.begin(), pts.end(), [](const GePoint3d& a, const GePoint3d& b) {
        if (a.x != b.x)
        {
            return a.x < b.x;
        }
        return a.y < b.y;
    });
    pts.erase(std::unique(pts.begin(), pts.end(), [](const GePoint3d& a, const GePoint3d& b) {
        return a.x == b.x && a.y == b.y;
    }), pts.end());
    if (pts.size() <= 2)
    {
        return pts;
    }

    std::vector<GePoint3d> hull;
    hull.reserve(pts.size() * 2);
    for (const GePoint3d& p : pts)
    {
        while (hull.size() >= 2 && cross2D(hull[hull.size() - 2], hull.back(), p) <= 0.0)
        {
            hull.pop_back();
        }
        hull.push_back(p);
    }
    const std::size_t lowerSize = hull.size();
    for (std::size_t i = pts.size() - 1; i-- > 0;)
    {
        const GePoint3d& p = pts[i];
        while (hull.size() > lowerSize && cross2D(hull[hull.size() - 2], hull.back(), p) <= 0.0)
        {
            hull.pop_back();
        }
        hull.push_back(p);
    }
    hull.pop_back();
    return hull;
}

/// @brief 在参数 t 处求二次贝塞尔点
GePoint3d evalQuad(const GePoint3d& p0, const GePoint3d& p1, const GePoint3d& p2, double t) noexcept
{
    const double u = 1.0 - t;
    return GePoint3d(
        u * u * p0.x + 2.0 * u * t * p1.x + t * t * p2.x,
        u * u * p0.y + 2.0 * u * t * p1.y + t * t * p2.y,
        0.0);
}

/// @brief 将二次贝塞尔的解析紧致包围盒合并进 box
void addQuadBezierBounds(const GePoint3d& p0, const GePoint3d& p1, const GePoint3d& p2, GeBox3d& box) noexcept
{
    box.addPoint(GePoint3d(p0.x, p0.y, 0.0));
    box.addPoint(GePoint3d(p2.x, p2.y, 0.0));

    const double dx = p0.x - 2.0 * p1.x + p2.x;
    if (std::fabs(dx) > 1.0e-15)
    {
        const double tx = (p0.x - p1.x) / dx;
        if (tx > 0.0 && tx < 1.0)
        {
            box.addPoint(evalQuad(p0, p1, p2, tx));
        }
    }
    const double dy = p0.y - 2.0 * p1.y + p2.y;
    if (std::fabs(dy) > 1.0e-15)
    {
        const double ty = (p0.y - p1.y) / dy;
        if (ty > 0.0 && ty < 1.0)
        {
            box.addPoint(evalQuad(p0, p1, p2, ty));
        }
    }
}

/// @brief 与 Slug gs_glyph.frag 完全一致的二次贝塞尔根掩码计算（规避 -0.0 符号位歧义）
std::uint32_t calcRootCode(double y1, double y2, double y3) noexcept
{
    const std::uint32_t shift = (static_cast<std::uint32_t>(y3 < 0.0) << 2u)
                              | (static_cast<std::uint32_t>(y2 < 0.0) << 1u)
                              | static_cast<std::uint32_t>(y1 < 0.0);
    return (0x2E74u >> shift) & 0x0101u;
}

/// @brief 栈上零分配求解实系数三次方程 c3*t^3 + c2*t^2 + c1*t + c0 = 0
/// @return 实根个数（0..3），写入 outRoots
int solveCubicStack(double c3, double c2, double c1, double c0, double (&outRoots)[3]) noexcept
{
    if (std::fabs(c3) < 1.0e-15)
    {
        if (std::fabs(c2) < 1.0e-15)
        {
            if (std::fabs(c1) < 1.0e-15)
            {
                return 0;
            }
            outRoots[0] = -c0 / c1;
            return 1;
        }
        const double disc = c1 * c1 - 4.0 * c2 * c0;
        if (disc < 0.0)
        {
            return 0;
        }
        const double s = std::sqrt(disc);
        const double inv = 0.5 / c2;
        outRoots[0] = (-c1 - s) * inv;
        outRoots[1] = (-c1 + s) * inv;
        return disc > 0.0 ? 2 : 1;
    }

    const double invA = 1.0 / c3;
    const double a = c2 * invA;
    const double b = c1 * invA;
    const double c = c0 * invA;

    const double aOver3 = a / 3.0;
    const double p = b - a * aOver3;
    const double q = (2.0 * a * a * a - 9.0 * a * b + 27.0 * c) / 27.0;
    const double halfQ = 0.5 * q;
    const double thirdP = p / 3.0;
    const double disc = halfQ * halfQ + thirdP * thirdP * thirdP;

    if (disc > 1.0e-24)
    {
        const double s = std::sqrt(disc);
        const double u = std::cbrt(-halfQ + s);
        const double v = std::cbrt(-halfQ - s);
        outRoots[0] = u + v - aOver3;
        return 1;
    }
    if (disc >= -1.0e-24)
    {
        if (std::fabs(halfQ) < 1.0e-24)
        {
            outRoots[0] = -aOver3;
            return 1;
        }
        const double u = std::cbrt(-halfQ);
        outRoots[0] = 2.0 * u - aOver3;
        outRoots[1] = -u - aOver3;
        return 2;
    }

    const double r = std::sqrt(-thirdP);
    double cosArg = -halfQ / (r * r * r);
    cosArg = std::clamp(cosArg, -1.0, 1.0);
    const double phi = std::acos(cosArg) / 3.0;
    const double twoR = 2.0 * r;
    outRoots[0] = twoR * std::cos(phi) - aOver3;
    outRoots[1] = twoR * std::cos(phi + 2.0 * kPi / 3.0) - aOver3;
    outRoots[2] = twoR * std::cos(phi + 4.0 * kPi / 3.0) - aOver3;
    return 3;
}

/// @brief 零分配计算点 pt 到线段 (a, b) 的平方距离与最近点
double distSqPointToSegment(const GePoint3d& pt, const GePoint3d& a, const GePoint3d& b,
                            GePoint3d& outNearest) noexcept
{
    const double vx = b.x - a.x;
    const double vy = b.y - a.y;
    const double lenSq = vx * vx + vy * vy;
    double t = 0.0;
    if (lenSq > 1.0e-30)
    {
        t = ((pt.x - a.x) * vx + (pt.y - a.y) * vy) / lenSq;
        t = std::clamp(t, 0.0, 1.0);
    }
    outNearest = GePoint3d(a.x + t * vx, a.y + t * vy, 0.0);
    const double dx = pt.x - outNearest.x;
    const double dy = pt.y - outNearest.y;
    return dx * dx + dy * dy;
}

/// @brief 零分配精确计算点 pt 到二次贝塞尔 (p0, p1, p2) 的平方距离与最近点
double distSqPointToQuadBezier(const GePoint3d& pt,
                               const GePoint3d& p0, const GePoint3d& p1, const GePoint3d& p2,
                               GePoint3d& outNearest) noexcept
{
    const double mx = p0.x - pt.x;
    const double my = p0.y - pt.y;
    const double bx = p1.x - p0.x;
    const double by = p1.y - p0.y;
    const double ax = p2.x - 2.0 * p1.x + p0.x;
    const double ay = p2.y - 2.0 * p1.y + p0.y;

    const double c3 = ax * ax + ay * ay;
    const double c2 = 3.0 * (ax * bx + ay * by);
    const double c1 = 2.0 * (bx * bx + by * by) + (ax * mx + ay * my);
    const double c0 = bx * mx + by * my;

    double bestDistSq = (p0.x - pt.x) * (p0.x - pt.x) + (p0.y - pt.y) * (p0.y - pt.y);
    outNearest = GePoint3d(p0.x, p0.y, 0.0);

    auto testParam = [&](double t) noexcept {
        if (t < 0.0 || t > 1.0)
        {
            return;
        }
        const GePoint3d q = evalQuad(p0, p1, p2, t);
        const double dx = q.x - pt.x;
        const double dy = q.y - pt.y;
        const double dSq = dx * dx + dy * dy;
        if (dSq < bestDistSq)
        {
            bestDistSq = dSq;
            outNearest = q;
        }
    };

    testParam(1.0);
    double roots[3] = {};
    const int nRoots = solveCubicStack(c3, c2, c1, c0, roots);
    for (int i = 0; i < nRoots; ++i)
    {
        testParam(roots[i]);
    }
    return bestDistSq;
}

/// @brief 零分配计算点 pt 到圆弧的平方距离（支持正负扫角）
double distSqPointToArc(const GePoint3d& pt, const GePoint3d& center, double radius,
                        double startAngle, double sweepAngle, GePoint3d& outNearest) noexcept
{
    const double dx = pt.x - center.x;
    const double dy = pt.y - center.y;
    const double ang = std::atan2(dy, dx);
    if (isAngleOnArc(ang, startAngle, sweepAngle))
    {
        outNearest = GePoint3d(center.x + std::cos(ang) * radius,
                               center.y + std::sin(ang) * radius, 0.0);
        const double ex = pt.x - outNearest.x;
        const double ey = pt.y - outNearest.y;
        return ex * ex + ey * ey;
    }

    const double endAngle = startAngle + sweepAngle;
    const GePoint3d pStart(center.x + std::cos(startAngle) * radius,
                           center.y + std::sin(startAngle) * radius, 0.0);
    const GePoint3d pEnd(center.x + std::cos(endAngle) * radius,
                         center.y + std::sin(endAngle) * radius, 0.0);
    const double dStartSq = (pt.x - pStart.x) * (pt.x - pStart.x) + (pt.y - pStart.y) * (pt.y - pStart.y);
    const double dEndSq = (pt.x - pEnd.x) * (pt.x - pEnd.x) + (pt.y - pEnd.y) * (pt.y - pEnd.y);
    if (dStartSq <= dEndSq)
    {
        outNearest = pStart;
        return dStartSq;
    }
    outNearest = pEnd;
    return dEndSq;
}

/// @brief 零分配计算点 pt 到仿射变换后圆/圆弧的平方距离（固定 32 段粗采 + 2 步牛顿细化）
double distSqPointToTransformedArc(const GePoint3d& pt, const GiTransform& xf,
                                   const GePoint3d& center, double radius,
                                   double startAngle, double sweepAngle,
                                   GePoint3d& outNearest) noexcept
{
    const GePoint3d tc = xf.apply(center);
    const double ux = xf.a() * radius;
    const double uy = xf.b() * radius;
    const double vx = xf.c() * radius;
    const double vy = xf.d() * radius;

    auto eval = [&](double t) noexcept -> GePoint3d {
        const double cs = std::cos(t);
        const double sn = std::sin(t);
        return GePoint3d(tc.x + cs * ux + sn * vx, tc.y + cs * uy + sn * vy, 0.0);
    };

    const bool full = std::fabs(sweepAngle) >= kTwoPi - kAngleTol;
    const double tMin = sweepAngle >= 0.0 ? startAngle : startAngle + sweepAngle;
    const double tMax = sweepAngle >= 0.0 ? startAngle + sweepAngle : startAngle;

    double bestT = tMin;
    double bestDistSq = std::numeric_limits<double>::max();
    GePoint3d bestPt = eval(tMin);
    for (int i = 0; i <= kEllipseDistanceSamples; ++i)
    {
        const double f = static_cast<double>(i) / static_cast<double>(kEllipseDistanceSamples);
        const double t = tMin + (tMax - tMin) * f;
        const GePoint3d q = eval(t);
        const double dx = q.x - pt.x;
        const double dy = q.y - pt.y;
        const double dSq = dx * dx + dy * dy;
        if (dSq < bestDistSq)
        {
            bestDistSq = dSq;
            bestT = t;
            bestPt = q;
        }
    }

    // 2 步牛顿迭代细化最近参数
    double t = bestT;
    for (int iter = 0; iter < 2; ++iter)
    {
        const double cs = std::cos(t);
        const double sn = std::sin(t);
        const double rx = tc.x + cs * ux + sn * vx - pt.x;
        const double ry = tc.y + cs * uy + sn * vy - pt.y;
        const double dx = -sn * ux + cs * vx;
        const double dy = -sn * uy + cs * vy;
        const double ddx = -cs * ux - sn * vx;
        const double ddy = -cs * uy - sn * vy;
        const double grad = rx * dx + ry * dy;
        const double hess = dx * dx + dy * dy + rx * ddx + ry * ddy;
        if (std::fabs(hess) < 1.0e-18)
        {
            break;
        }
        double nextT = t - grad / hess;
        if (!full)
        {
            nextT = std::clamp(nextT, tMin, tMax);
        }
        const GePoint3d q = eval(nextT);
        const double ex = q.x - pt.x;
        const double ey = q.y - pt.y;
        const double dSq = ex * ex + ey * ey;
        if (dSq < bestDistSq)
        {
            bestDistSq = dSq;
            bestPt = q;
            t = nextT;
        }
        else
        {
            break;
        }
    }
    outNearest = bestPt;
    return bestDistSq;
}

/// @brief 递归平坦度细分二次贝塞尔轮廓（输出点不含起点 p0）
void flattenQuadBezier(const GePoint3d& p0, const GePoint3d& p1, const GePoint3d& p2,
                       double flatnessSq, int depth, std::vector<GePoint3d>& outPts)
{
    const double dx = p0.x - 2.0 * p1.x + p2.x;
    const double dy = p0.y - 2.0 * p1.y + p2.y;
    // 中点弦高偏差 <= 0.25 * ||p0 - 2*p1 + p2||
    const double errSq = 0.0625 * (dx * dx + dy * dy);
    if (errSq <= flatnessSq || depth >= kExplodeMaxDepth)
    {
        outPts.push_back(p2);
        return;
    }
    const GePoint3d p01(0.5 * (p0.x + p1.x), 0.5 * (p0.y + p1.y), 0.0);
    const GePoint3d p12(0.5 * (p1.x + p2.x), 0.5 * (p1.y + p2.y), 0.0);
    const GePoint3d mid(0.5 * (p01.x + p12.x), 0.5 * (p01.y + p12.y), 0.0);
    flattenQuadBezier(p0, p01, mid, flatnessSq, depth + 1, outPts);
    flattenQuadBezier(mid, p12, p2, flatnessSq, depth + 1, outPts);
}

/// @brief 仿射变换圆/圆弧并输出为 DmCircle/DmArc（相似变换）或 DmEllipse（非等比/切变）
std::unique_ptr<DmEntity> makeTransformedArcEntity(const GiTransform& xf,
                                                   const GePoint3d& center,
                                                   double radius,
                                                   double startAngle,
                                                   double sweepAngle)
{
    if (!(radius > 0.0))
    {
        return nullptr;
    }
    const bool full = std::fabs(sweepAngle) >= kTwoPi - kAngleTol;
    double ccwStart = startAngle;
    double ccwSweep = sweepAngle;
    if (ccwSweep < 0.0)
    {
        ccwStart += ccwSweep;
        ccwSweep = -ccwSweep;
    }

    double scale = 1.0;
    if (xf.isSimilarity(&scale))
    {
        const GePoint3d c = xf.apply(center);
        const double r = radius * scale;
        std::unique_ptr<DmEntity> entity;
        if (full)
        {
            entity = std::make_unique<DmCircle>(nullptr, CircleData(c, r));
        }
        else
        {
            const double theta = std::atan2(xf.b(), xf.a());
            const double start = Math2d::correctAngle(xf.determinant() >= 0.0
                ? ccwStart + theta
                : theta - ccwStart - ccwSweep);
            const double end = Math2d::correctAngle(start + ccwSweep);
            entity = std::make_unique<DmArc>(nullptr, ArcData(c, GeVector3d::kZAxis, r, start, end));
        }
        entity->update();
        entity->calculateBorders();
        return entity;
    }

    // 非等比缩放或切变：利用共轭半径转换为长短主轴椭圆/椭圆弧（同 DmGiExplode）
    const GeVector3d u = xf.applyVector(GeVector3d(radius, 0.0, 0.0));
    const GeVector3d v = xf.applyVector(GeVector3d(0.0, radius, 0.0));
    const double uu = u.x * u.x + u.y * u.y;
    const double vv = v.x * v.x + v.y * v.y;
    const double uv = u.x * v.x + u.y * v.y;
    double t0 = 0.5 * std::atan2(2.0 * uv, uu - vv);
    GeVector3d a = u * std::cos(t0) + v * std::sin(t0);
    GeVector3d b = u * (-std::sin(t0)) + v * std::cos(t0);
    if (a.x * a.x + a.y * a.y < b.x * b.x + b.y * b.y)
    {
        t0 += kHalfPi;
        const GeVector3d major = b;
        b = a * -1.0;
        a = major;
    }
    const double lenA = std::hypot(a.x, a.y);
    if (!(lenA > 1.0e-15))
    {
        return nullptr;
    }
    const double ratio = std::hypot(b.x, b.y) / lenA;
    const GePoint3d c = xf.apply(center);
    std::unique_ptr<DmEllipse> ellipse;
    if (full)
    {
        ellipse = std::make_unique<DmEllipse>(
            nullptr, EllipseData(c, a, GeVector3d::kZAxis, ratio, true, 0.0, kTwoPi));
    }
    else
    {
        const bool sameOrientation = a.x * b.y - a.y * b.x >= 0.0;
        const double startParam = ccwStart;
        const double endParam = ccwStart + ccwSweep;
        const double s = sameOrientation ? startParam - t0 : t0 - endParam;
        const double e = sameOrientation ? endParam - t0 : t0 - startParam;
        ellipse = std::make_unique<DmEllipse>(
            nullptr, EllipseData(c, a, GeVector3d::kZAxis, ratio, false,
                                 Math2d::correctAngle(s), Math2d::correctAngle(e)));
    }
    ellipse->update();
    ellipse->calculateBorders();
    return ellipse;
}
} // namespace

DmGlyph::DmGlyph(const DmGlyph& other)
    : m_metrics(other.m_metrics)
    , m_polylines(other.m_polylines)
    , m_arcs(other.m_arcs)
    , m_circles(other.m_circles)
    , m_outline(other.m_outline)
    , m_convexHull(other.m_convexHull)
    , m_bounds(other.m_bounds)
    , m_strokeDrawable(this)
{
}

DmGlyph& DmGlyph::operator=(const DmGlyph& other)
{
    if (this != &other)
    {
        m_metrics = other.m_metrics;
        m_polylines = other.m_polylines;
        m_arcs = other.m_arcs;
        m_circles = other.m_circles;
        m_outline = other.m_outline;
        m_convexHull = other.m_convexHull;
        m_bounds = other.m_bounds;
        m_strokeDrawable.setOwner(this);
    }
    return *this;
}

DmGlyph::DmGlyph(DmGlyph&& other) noexcept
    : m_metrics(other.m_metrics)
    , m_polylines(std::move(other.m_polylines))
    , m_arcs(std::move(other.m_arcs))
    , m_circles(std::move(other.m_circles))
    , m_outline(std::move(other.m_outline))
    , m_convexHull(std::move(other.m_convexHull))
    , m_bounds(other.m_bounds)
    , m_strokeDrawable(this)
{
}

DmGlyph& DmGlyph::operator=(DmGlyph&& other) noexcept
{
    if (this != &other)
    {
        m_metrics = other.m_metrics;
        m_polylines = std::move(other.m_polylines);
        m_arcs = std::move(other.m_arcs);
        m_circles = std::move(other.m_circles);
        m_outline = std::move(other.m_outline);
        m_convexHull = std::move(other.m_convexHull);
        m_bounds = other.m_bounds;
        m_strokeDrawable.setOwner(this);
    }
    return *this;
}

void DmGlyph::StrokeDrawable::setAttributes(IGiSubEntityTraits& traits) const
{
    traits.setColor(DmColor::byBlock());
    traits.setLineWeight(DM::Width00);
    traits.setLineType(DmTypedId<DmLineType>{});
    traits.setLayer(DmTypedId<DmLayer>{});
}

void DmGlyph::StrokeDrawable::worldDraw(IGiWorldDraw& wd) const
{
    if (!m_owner)
    {
        return;
    }
    IGiGeometry& geom = wd.geometry();
    for (const DmGlyphPolyline& poly : m_owner->m_polylines)
    {
        if (poly.points.size() >= 2)
        {
            const GiPolylineFlags flags = poly.closed ? GiPolylineFlags::Closed : GiPolylineFlags::None;
            geom.polyline(poly.points, {}, {}, flags);
        }
    }
    for (const DmGlyphArc& arc : m_owner->m_arcs)
    {
        if (arc.radius > 0.0)
        {
            geom.arc(arc.center, arc.radius, arc.startAngle, arc.sweepAngle);
        }
    }
    for (const DmGlyphCircle& circle : m_owner->m_circles)
    {
        if (circle.radius > 0.0)
        {
            geom.circle(circle.center, circle.radius);
        }
    }
}

const IGiDrawable* DmGlyph::asDrawable() const noexcept
{
    return hasStrokes() ? &m_strokeDrawable : nullptr;
}

void DmGlyph::finalize()
{
    m_bounds.reset();
    m_convexHull.clear();

    std::vector<GePoint3d> hullPts;
    for (const DmGlyphPolyline& poly : m_polylines)
    {
        for (const GePoint3d& p : poly.points)
        {
            const GePoint3d pt(p.x, p.y, 0.0);
            m_bounds.addPoint(pt);
            hullPts.push_back(pt);
        }
    }
    for (const DmGlyphCircle& circle : m_circles)
    {
        if (circle.radius > 0.0)
        {
            m_bounds.addPoint(GePoint3d(circle.center.x - circle.radius, circle.center.y - circle.radius, 0.0));
            m_bounds.addPoint(GePoint3d(circle.center.x + circle.radius, circle.center.y + circle.radius, 0.0));
        }
    }
    for (const DmGlyphArc& arc : m_arcs)
    {
        if (!(arc.radius > 0.0))
        {
            continue;
        }
        const double endAngle = arc.startAngle + arc.sweepAngle;
        const GePoint3d pStart(arc.center.x + std::cos(arc.startAngle) * arc.radius,
                               arc.center.y + std::sin(arc.startAngle) * arc.radius, 0.0);
        const GePoint3d pEnd(arc.center.x + std::cos(endAngle) * arc.radius,
                             arc.center.y + std::sin(endAngle) * arc.radius, 0.0);
        m_bounds.addPoint(pStart);
        m_bounds.addPoint(pEnd);
        hullPts.push_back(pStart);
        hullPts.push_back(pEnd);

        const std::array<double, 4> cardinalAngles = {0.0, kHalfPi, kPi, 3.0 * kHalfPi};
        for (const double ang : cardinalAngles)
        {
            if (isAngleOnArc(ang, arc.startAngle, arc.sweepAngle))
            {
                const GePoint3d ex(arc.center.x + std::cos(ang) * arc.radius,
                                   arc.center.y + std::sin(ang) * arc.radius, 0.0);
                m_bounds.addPoint(ex);
                hullPts.push_back(ex);
            }
        }
    }

    GeBox3d outlineBox;
    for (const GiQuadContour& contour : m_outline.contours)
    {
        for (const GiQuadBezier& c : contour.curves)
        {
            addQuadBezierBounds(c.p0, c.p1, c.p2, outlineBox);
            hullPts.emplace_back(c.p0.x, c.p0.y, 0.0);
            hullPts.emplace_back(c.p2.x, c.p2.y, 0.0);
            // 仅将解析极值点加入凸包，避免控制点外凸导致包围盒显著虚胖
            const double dx = c.p0.x - 2.0 * c.p1.x + c.p2.x;
            if (std::fabs(dx) > 1.0e-15)
            {
                const double tx = (c.p0.x - c.p1.x) / dx;
                if (tx > 0.0 && tx < 1.0)
                {
                    hullPts.push_back(evalQuad(c.p0, c.p1, c.p2, tx));
                }
            }
            const double dy = c.p0.y - 2.0 * c.p1.y + c.p2.y;
            if (std::fabs(dy) > 1.0e-15)
            {
                const double ty = (c.p0.y - c.p1.y) / dy;
                if (ty > 0.0 && ty < 1.0)
                {
                    hullPts.push_back(evalQuad(c.p0, c.p1, c.p2, ty));
                }
            }
        }
    }
    if (!outlineBox.isEmpty())
    {
        m_outline.minX = outlineBox.minPoint().x;
        m_outline.minY = outlineBox.minPoint().y;
        m_outline.maxX = outlineBox.maxPoint().x;
        m_outline.maxY = outlineBox.maxPoint().y;
        m_bounds.merge(outlineBox);
    }
    else
    {
        m_outline.minX = 0.0;
        m_outline.minY = 0.0;
        m_outline.maxX = 0.0;
        m_outline.maxY = 0.0;
    }

    if (!m_bounds.isEmpty())
    {
        m_metrics.minX = m_bounds.minPoint().x;
        m_metrics.minY = m_bounds.minPoint().y;
        m_metrics.maxX = m_bounds.maxPoint().x;
        m_metrics.maxY = m_bounds.maxPoint().y;
        m_metrics.width = m_bounds.width();
        m_metrics.height = m_bounds.height();
        m_metrics.bearingX = m_metrics.minX;
        m_metrics.bearingY = m_metrics.maxY;
        m_metrics.isWhitespace = false;
    }
    else
    {
        m_metrics.minX = 0.0;
        m_metrics.minY = 0.0;
        m_metrics.maxX = 0.0;
        m_metrics.maxY = 0.0;
        m_metrics.width = 0.0;
        m_metrics.height = 0.0;
        m_metrics.isWhitespace = true;
    }

    m_convexHull = buildConvexHull2D(hullPts);
}

void DmGlyph::expandTransformedBounds(const GiTransform& xf, GeBox3d& ioBounds) const
{
    if (isEmpty() || m_bounds.isEmpty())
    {
        return;
    }

    // 轴对齐快速路径（仅缩放与平移）
    if (std::fabs(xf.b()) <= 1.0e-15 && std::fabs(xf.c()) <= 1.0e-15)
    {
        ioBounds.addPoint(xf.apply(m_bounds.minPoint()));
        ioBounds.addPoint(xf.apply(m_bounds.maxPoint()));
        return;
    }

    // TTF 轮廓：变换控制点后解析求二次贝塞尔极值，得到精确紧致包围盒
    if (hasOutline())
    {
        for (const GiQuadContour& contour : m_outline.contours)
        {
            for (const GiQuadBezier& c : contour.curves)
            {
                addQuadBezierBounds(xf.apply(c.p0), xf.apply(c.p1), xf.apply(c.p2), ioBounds);
            }
        }
    }

    // SHX 笔画：变换凸包顶点 + 圆/圆弧在仿射像椭圆上的精确极值
    if (hasStrokes())
    {
        for (const GePoint3d& p : m_convexHull)
        {
            ioBounds.addPoint(xf.apply(p));
        }
        for (const DmGlyphCircle& circle : m_circles)
        {
            if (!(circle.radius > 0.0))
            {
                continue;
            }
            const GePoint3d tc = xf.apply(circle.center);
            const double rx = circle.radius * std::hypot(xf.a(), xf.c());
            const double ry = circle.radius * std::hypot(xf.b(), xf.d());
            ioBounds.addPoint(GePoint3d(tc.x - rx, tc.y - ry, tc.z));
            ioBounds.addPoint(GePoint3d(tc.x + rx, tc.y + ry, tc.z));
        }
        for (const DmGlyphArc& arc : m_arcs)
        {
            if (!(arc.radius > 0.0))
            {
                continue;
            }
            if (xf.a() != 0.0 || xf.c() != 0.0)
            {
                const double tx0 = std::atan2(xf.c(), xf.a());
                const std::array<double, 2> angles = {tx0, tx0 + kPi};
                for (const double ang : angles)
                {
                    if (isAngleOnArc(ang, arc.startAngle, arc.sweepAngle))
                    {
                        const GePoint3d p(arc.center.x + std::cos(ang) * arc.radius,
                                          arc.center.y + std::sin(ang) * arc.radius, 0.0);
                        ioBounds.addPoint(xf.apply(p));
                    }
                }
            }
            if (xf.b() != 0.0 || xf.d() != 0.0)
            {
                const double ty0 = std::atan2(xf.d(), xf.b());
                const std::array<double, 2> angles = {ty0, ty0 + kPi};
                for (const double ang : angles)
                {
                    if (isAngleOnArc(ang, arc.startAngle, arc.sweepAngle))
                    {
                        const GePoint3d p(arc.center.x + std::cos(ang) * arc.radius,
                                          arc.center.y + std::sin(ang) * arc.radius, 0.0);
                        ioBounds.addPoint(xf.apply(p));
                    }
                }
            }
        }
    }
}

bool DmGlyph::containsPointEm(const GePoint3d& emPt) const noexcept
{
    if (!hasOutline())
    {
        return false;
    }

    int winding = 0;
    for (const GiQuadContour& contour : m_outline.contours)
    {
        for (const GiQuadBezier& c : contour.curves)
        {
            const double p1x = c.p0.x - emPt.x;
            const double p1y = c.p0.y - emPt.y;
            const double p2x = c.p1.x - emPt.x;
            const double p2y = c.p1.y - emPt.y;
            const double p3x = c.p2.x - emPt.x;
            const double p3y = c.p2.y - emPt.y;

            const std::uint32_t code = calcRootCode(p1y, p2y, p3y);
            if (code == 0u)
            {
                continue;
            }

            const double ax = p1x - 2.0 * p2x + p3x;
            const double ay = p1y - 2.0 * p2y + p3y;
            const double bx = p1x - p2x;
            const double by = p1y - p2y;

            double t1 = 0.0;
            double t2 = 0.0;
            if (std::fabs(ay) < 1.0e-12)
            {
                if (std::fabs(by) < 1.0e-15)
                {
                    continue;
                }
                t1 = t2 = p1y / (2.0 * by);
            }
            else
            {
                const double disc = by * by - ay * p1y;
                if (disc < 0.0)
                {
                    continue;
                }
                const double d = std::sqrt(disc);
                const double ra = 1.0 / ay;
                t1 = (by - d) * ra;
                t2 = (by + d) * ra;
            }

            if ((code & 1u) != 0u)
            {
                const double rx = (ax * t1 - 2.0 * bx) * t1 + p1x;
                if (rx > 0.0)
                {
                    winding += 1;
                }
            }
            if (code > 1u)
            {
                const double rx = (ax * t2 - 2.0 * bx) * t2 + p1x;
                if (rx > 0.0)
                {
                    winding -= 1;
                }
            }
        }
    }
    return winding != 0;
}

double DmGlyph::distanceToPointEm(const GePoint3d& emPt, GePoint3d* outNearestEm) const noexcept
{
    if (isEmpty())
    {
        return std::numeric_limits<double>::max();
    }

    if (hasOutline() && containsPointEm(emPt))
    {
        if (outNearestEm)
        {
            *outNearestEm = GePoint3d(emPt.x, emPt.y, 0.0);
        }
        return 0.0;
    }

    double bestDistSq = std::numeric_limits<double>::max();
    GePoint3d bestPt;
    GePoint3d candidate;

    for (const GiQuadContour& contour : m_outline.contours)
    {
        for (const GiQuadBezier& c : contour.curves)
        {
            const double dSq = distSqPointToQuadBezier(emPt, c.p0, c.p1, c.p2, candidate);
            if (dSq < bestDistSq)
            {
                bestDistSq = dSq;
                bestPt = candidate;
            }
        }
    }

    for (const DmGlyphPolyline& poly : m_polylines)
    {
        const std::size_t n = poly.points.size();
        if (n < 2)
        {
            continue;
        }
        const std::size_t segCount = poly.closed ? n : (n - 1);
        for (std::size_t i = 0; i < segCount; ++i)
        {
            const double dSq = distSqPointToSegment(emPt, poly.points[i], poly.points[(i + 1) % n], candidate);
            if (dSq < bestDistSq)
            {
                bestDistSq = dSq;
                bestPt = candidate;
            }
        }
    }

    for (const DmGlyphCircle& circle : m_circles)
    {
        if (!(circle.radius > 0.0))
        {
            continue;
        }
        const double dx = emPt.x - circle.center.x;
        const double dy = emPt.y - circle.center.y;
        const double len = std::hypot(dx, dy);
        if (len > 1.0e-15)
        {
            candidate = GePoint3d(circle.center.x + dx / len * circle.radius,
                                  circle.center.y + dy / len * circle.radius, 0.0);
        }
        else
        {
            candidate = GePoint3d(circle.center.x + circle.radius, circle.center.y, 0.0);
        }
        const double dSq = (len - circle.radius) * (len - circle.radius);
        if (dSq < bestDistSq)
        {
            bestDistSq = dSq;
            bestPt = candidate;
        }
    }

    for (const DmGlyphArc& arc : m_arcs)
    {
        if (!(arc.radius > 0.0))
        {
            continue;
        }
        const double dSq = distSqPointToArc(emPt, arc.center, arc.radius, arc.startAngle, arc.sweepAngle, candidate);
        if (dSq < bestDistSq)
        {
            bestDistSq = dSq;
            bestPt = candidate;
        }
    }

    if (outNearestEm && bestDistSq < std::numeric_limits<double>::max())
    {
        *outNearestEm = bestPt;
    }
    return bestDistSq < std::numeric_limits<double>::max() ? std::sqrt(bestDistSq) : bestDistSq;
}

double DmGlyph::distanceToPoint(const GiTransform& xf, const GePoint3d& worldPt,
                                GePoint3d* outNearestWorld) const noexcept
{
    if (isEmpty())
    {
        return std::numeric_limits<double>::max();
    }

    if (hasOutline() && std::fabs(xf.determinant()) > 1.0e-24)
    {
        const GePoint3d emPt = xf.inverse().apply(worldPt);
        if (containsPointEm(emPt))
        {
            if (outNearestWorld)
            {
                *outNearestWorld = GePoint3d(worldPt.x, worldPt.y, 0.0);
            }
            return 0.0;
        }
    }

    double bestDistSq = std::numeric_limits<double>::max();
    GePoint3d bestPt;
    GePoint3d candidate;

    for (const GiQuadContour& contour : m_outline.contours)
    {
        for (const GiQuadBezier& c : contour.curves)
        {
            const double dSq = distSqPointToQuadBezier(
                worldPt, xf.apply(c.p0), xf.apply(c.p1), xf.apply(c.p2), candidate);
            if (dSq < bestDistSq)
            {
                bestDistSq = dSq;
                bestPt = candidate;
            }
        }
    }

    for (const DmGlyphPolyline& poly : m_polylines)
    {
        const std::size_t n = poly.points.size();
        if (n < 2)
        {
            continue;
        }
        const std::size_t segCount = poly.closed ? n : (n - 1);
        for (std::size_t i = 0; i < segCount; ++i)
        {
            const double dSq = distSqPointToSegment(
                worldPt, xf.apply(poly.points[i]), xf.apply(poly.points[(i + 1) % n]), candidate);
            if (dSq < bestDistSq)
            {
                bestDistSq = dSq;
                bestPt = candidate;
            }
        }
    }

    double simScale = 1.0;
    const bool isSim = xf.isSimilarity(&simScale);
    for (const DmGlyphCircle& circle : m_circles)
    {
        if (!(circle.radius > 0.0))
        {
            continue;
        }
        double dSq = 0.0;
        if (isSim)
        {
            const GePoint3d tc = xf.apply(circle.center);
            const double r = circle.radius * simScale;
            const double dx = worldPt.x - tc.x;
            const double dy = worldPt.y - tc.y;
            const double len = std::hypot(dx, dy);
            candidate = len > 1.0e-15
                ? GePoint3d(tc.x + dx / len * r, tc.y + dy / len * r, 0.0)
                : GePoint3d(tc.x + r, tc.y, 0.0);
            dSq = (len - r) * (len - r);
        }
        else
        {
            dSq = distSqPointToTransformedArc(worldPt, xf, circle.center, circle.radius, 0.0, kTwoPi, candidate);
        }
        if (dSq < bestDistSq)
        {
            bestDistSq = dSq;
            bestPt = candidate;
        }
    }

    for (const DmGlyphArc& arc : m_arcs)
    {
        if (!(arc.radius > 0.0))
        {
            continue;
        }
        double dSq = 0.0;
        if (isSim)
        {
            const GePoint3d tc = xf.apply(arc.center);
            const double r = arc.radius * simScale;
            const double theta = std::atan2(xf.b(), xf.a());
            const double start = xf.determinant() >= 0.0 ? arc.startAngle + theta : theta - arc.startAngle;
            const double sweep = xf.determinant() >= 0.0 ? arc.sweepAngle : -arc.sweepAngle;
            dSq = distSqPointToArc(worldPt, tc, r, start, sweep, candidate);
        }
        else
        {
            dSq = distSqPointToTransformedArc(worldPt, xf, arc.center, arc.radius,
                                              arc.startAngle, arc.sweepAngle, candidate);
        }
        if (dSq < bestDistSq)
        {
            bestDistSq = dSq;
            bestPt = candidate;
        }
    }

    if (outNearestWorld && bestDistSq < std::numeric_limits<double>::max())
    {
        *outNearestWorld = bestPt;
    }
    return bestDistSq < std::numeric_limits<double>::max() ? std::sqrt(bestDistSq) : bestDistSq;
}

void DmGlyph::explodeToEntities(const GiTransform& xf, std::vector<std::unique_ptr<DmEntity>>& out) const
{
    // SHX 折线、圆与圆弧
    for (const DmGlyphPolyline& poly : m_polylines)
    {
        if (poly.points.size() < 2)
        {
            continue;
        }
        std::vector<GePoint3d> pts;
        pts.reserve(poly.points.size());
        for (const GePoint3d& p : poly.points)
        {
            pts.push_back(xf.apply(p));
        }
        const std::size_t segCount = poly.closed ? pts.size() : (pts.size() - 1);
        std::vector<double> bulges(segCount, 0.0);
        std::vector<double> widths(segCount * 2, 0.0);
        auto entity = std::make_unique<DmPolyline>(nullptr, PolylineData(pts, bulges, widths, poly.closed));
        entity->update();
        entity->calculateBorders();
        out.push_back(std::move(entity));
    }

    for (const DmGlyphCircle& circle : m_circles)
    {
        if (auto entity = makeTransformedArcEntity(xf, circle.center, circle.radius, 0.0, kTwoPi))
        {
            out.push_back(std::move(entity));
        }
    }

    for (const DmGlyphArc& arc : m_arcs)
    {
        if (auto entity = makeTransformedArcEntity(xf, arc.center, arc.radius, arc.startAngle, arc.sweepAngle))
        {
            out.push_back(std::move(entity));
        }
    }

    // TTF/OTF 轮廓：按平坦度细分输出闭合 DmPolyline，绝不生成海量碎 DmSolid
    const double flatnessSq = kExplodeFlatnessEm * kExplodeFlatnessEm;
    for (const GiQuadContour& contour : m_outline.contours)
    {
        if (contour.curves.empty())
        {
            continue;
        }
        std::vector<GePoint3d> emPts;
        emPts.reserve(contour.curves.size() * 2);
        emPts.push_back(contour.curves.front().p0);
        for (const GiQuadBezier& c : contour.curves)
        {
            flattenQuadBezier(c.p0, c.p1, c.p2, flatnessSq, 0, emPts);
        }

        std::vector<GePoint3d> worldPts;
        worldPts.reserve(emPts.size());
        for (const GePoint3d& p : emPts)
        {
            const GePoint3d wp = xf.apply(p);
            if (worldPts.empty() || worldPts.back().distance2dSqTo(wp) > 1.0e-18)
            {
                worldPts.push_back(wp);
            }
        }
        if (worldPts.size() >= 2 && worldPts.back().distance2dSqTo(worldPts.front()) <= 1.0e-18)
        {
            worldPts.pop_back();
        }
        if (worldPts.size() < 2)
        {
            continue;
        }

        std::vector<double> bulges(worldPts.size(), 0.0);
        std::vector<double> widths(worldPts.size() * 2, 0.0);
        auto entity = std::make_unique<DmPolyline>(nullptr, PolylineData(worldPts, bulges, widths, true));
        entity->update();
        entity->calculateBorders();
        out.push_back(std::move(entity));
    }
}
