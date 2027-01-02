/*
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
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

/// @file GeIntersect.cpp
/// @brief 3D 纯数学曲线与平面求交算法实现

#include "GeIntersect.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace
{
/// @brief 去重追加交点（保留相切标志）
void appendUniquePoint(GeIntersectResult& res,
                       const GeIntersectPoint& cand,
                       const GeTol& tol)
{
    for (GeIntersectPoint& existing : res.points)
    {
        if (existing.point.distanceTo(cand.point) <= tol.equalPoint * 10.0)
        {
            existing.isTangent = existing.isTangent || cand.isTangent;
            return;
        }
    }
    res.points.push_back(cand);
}

/// @brief 交换交点结果的 param1 与 param2
GeIntersectResult swapParams(GeIntersectResult res)
{
    for (GeIntersectPoint& p : res.points)
    {
        std::swap(p.param1, p.param2);
    }
    return res;
}

/// @brief 归一化两直线最小夹角（弧度）判断两切向量是否平行/相切
bool areTangentsParallel(const GeVector3d& t1, const GeVector3d& t2, const GeTol& tol) noexcept
{
    const double l1 = t1.length();
    const double l2 = t2.length();
    if (l1 <= tol.equalVector || l2 <= tol.equalVector)
    {
        return false;
    }
    return t1.cross(t2).length() <= (std::max)(std::sin(tol.equalAngle), 1.0e-5) * l1 * l2;
}

/// @brief 将圆弧视作整圆并按角度范围过滤（保留精确参数）
GeIntersectResult filterByArc1(const GeCircArc3d& arc,
                               const GeIntersectResult& full,
                               const GeTol& tol)
{
    GeIntersectResult out;
    out.isOverlap = full.isOverlap;
    const double angTol = (arc.radius > tol.equalPoint)
                              ? (std::max)(tol.equalAngle, tol.equalPoint / arc.radius)
                              : tol.equalAngle;
    for (const GeIntersectPoint& p : full.points)
    {
        const double ang = arc.angleOfPoint(p.point);
        if (geIsAngleInRange(ang, arc.startAngle, arc.endAngle, angTol))
        {
            GeIntersectPoint np = p;
            np.param1 = ang;
            appendUniquePoint(out, np, tol);
        }
    }
    return out;
}

GeIntersectResult filterByArc2(const GeCircArc3d& arc,
                               const GeIntersectResult& full,
                               const GeTol& tol)
{
    GeIntersectResult out;
    out.isOverlap = full.isOverlap;
    const double angTol = (arc.radius > tol.equalPoint)
                              ? (std::max)(tol.equalAngle, tol.equalPoint / arc.radius)
                              : tol.equalAngle;
    for (const GeIntersectPoint& p : full.points)
    {
        const double ang = arc.angleOfPoint(p.point);
        if (geIsAngleInRange(ang, arc.startAngle, arc.endAngle, angTol))
        {
            GeIntersectPoint np = p;
            np.param2 = ang;
            appendUniquePoint(out, np, tol);
        }
    }
    return out;
}

/// @brief 将线性参数过滤为射线范围 [0, +∞)
GeIntersectResult filterByRay2(const GeRay3d& ray,
                               const GeIntersectResult& full,
                               const GeTol& tol)
{
    GeIntersectResult out;
    out.isOverlap = full.isOverlap;
    for (const GeIntersectPoint& p : full.points)
    {
        const double t = ray.projectedParam(p.point);
        if (t >= -tol.equalPoint)
        {
            GeIntersectPoint np = p;
            np.param2 = (t < 0.0) ? 0.0 : t;
            appendUniquePoint(out, np, tol);
        }
    }
    return out;
}

/// @brief 将线性参数过滤为有限线段范围 [0, 1]
GeIntersectResult filterBySeg2(const GeLineSeg3d& seg,
                               const GeIntersectResult& full,
                               const GeTol& tol)
{
    GeIntersectResult out;
    out.isOverlap = full.isOverlap;
    const double len = seg.length();
    const double pTol = (len > tol.equalPoint) ? (tol.equalPoint / len) : 0.0;
    for (const GeIntersectPoint& p : full.points)
    {
        if (const auto t = seg.paramAtPoint(p.point, tol))
        {
            if (*t >= -pTol && *t <= 1.0 + pTol)
            {
                GeIntersectPoint np = p;
                np.param2 = std::clamp(*t, 0.0, 1.0);
                appendUniquePoint(out, np, tol);
            }
        }
    }
    return out;
}

/// @brief 线性 × 无限直线核心实现
bool intersectTwoLines(const GeLine3d& a,
                       const GeLine3d& b,
                       const GeTol& tol,
                       double& outT1,
                       double& outT2,
                       bool& outParallel,
                       bool& outCollinear) noexcept
{
    const GeVector3d u = a.direction;
    const GeVector3d v = b.direction;
    const GeVector3d w0 = a.origin - b.origin;
    const double crossLen = u.cross(v).length();
    if (crossLen <= std::sin(tol.equalAngle) * u.length() * v.length())
    {
        outParallel = true;
        outCollinear = a.distanceTo(b.origin) <= tol.equalPoint;
        return false;
    }
    outParallel = false;
    outCollinear = false;

    const double uu = u.dot(u);
    const double uv = u.dot(v);
    const double vv = v.dot(v);
    const double uw = u.dot(w0);
    const double vw = v.dot(w0);
    const double denom = uu * vv - uv * uv;
    if (std::fabs(denom) <= 1.0e-18)
    {
        outParallel = true;
        outCollinear = a.distanceTo(b.origin) <= tol.equalPoint;
        return false;
    }
    outT1 = (uv * vw - vv * uw) / denom;
    outT2 = (uu * vw - uv * uw) / denom;
    const GePoint3d p1 = a.pointAtParam(outT1);
    const GePoint3d p2 = b.pointAtParam(outT2);
    return p1.distanceTo(p2) <= tol.equalPoint;
}

/// @brief 检查两共线线段/射线的 1D 区间是否重叠
bool intervalsOverlap(double a0, double a1, double b0, double b1, double tol) noexcept
{
    return (std::max)(a0, b0) <= (std::min)(a1, b1) + tol;
}

/// @brief 将 3D 椭圆转换为其在某局部坐标 (center, u, v) 下的二次型系数
/// A*x^2 + 2*B*x*y + C*y^2 + 2*D*x + 2*E*y + F = 0
/// 其中 (x, y) 是点在第一椭圆归一化平面（第一椭圆为 x^2 + y^2 = 1）下的坐标
struct Conic2d
{
    double A = 0.0;
    double B = 0.0;
    double C = 0.0;
    double D = 0.0;
    double E = 0.0;
    double F = 0.0;

    double eval(double theta) const noexcept
    {
        const double c = std::cos(theta);
        const double s = std::sin(theta);
        return A * c * c + 2.0 * B * c * s + C * s * s + 2.0 * D * c + 2.0 * E * s + F;
    }

    double deriv(double theta) const noexcept
    {
        const double c = std::cos(theta);
        const double s = std::sin(theta);
        // d/dθ (A c^2 + 2B cs + C s^2 + 2D c + 2E s + F)
        return (C - A) * 2.0 * s * c + 2.0 * B * (c * c - s * s) - 2.0 * D * s + 2.0 * E * c;
    }

    double deriv2(double theta) const noexcept
    {
        const double c = std::cos(theta);
        const double s = std::sin(theta);
        return 2.0 * (C - A) * (c * c - s * s) - 8.0 * B * s * c - 2.0 * D * c - 2.0 * E * s;
    }
};

/// @brief 在第一椭圆单位圆坐标系中构建第二共面椭圆的隐式二次型
Conic2d buildRelativeConic(const GeEllipse3d& e1, const GeEllipse3d& e2) noexcept
{
    const GeVector3d u1 = e1.majorAxis;
    const GeVector3d v1 = e1.minorAxis();
    const GeVector3d u2 = e2.majorAxis;
    const GeVector3d v2 = e2.minorAxis();

    // e1 上的点 p = e1.center + x * (a1*u1) + y * (b1*v1)
    // 映射到 e2 局部坐标：(px, py) = M * (x, y) + offset
    const GeVector3d diff = e1.center - e2.center;
    const double invA2 = 1.0 / e2.majorRadius;
    const double invB2 = 1.0 / e2.minorRadius;

    const double m00 = u1.dot(u2) * e1.majorRadius * invA2;
    const double m01 = v1.dot(u2) * e1.minorRadius * invA2;
    const double m10 = u1.dot(v2) * e1.majorRadius * invB2;
    const double m11 = v1.dot(v2) * e1.minorRadius * invB2;
    const double ox = diff.dot(u2) * invA2;
    const double oy = diff.dot(v2) * invB2;

    Conic2d q;
    q.A = m00 * m00 + m10 * m10;
    q.B = m00 * m01 + m10 * m11;
    q.C = m01 * m01 + m11 * m11;
    q.D = m00 * ox + m10 * oy;
    q.E = m01 * ox + m11 * oy;
    q.F = ox * ox + oy * oy - 1.0;
    return q;
}

/// @brief 通用共面两椭圆求交（涵盖圆×椭圆与椭圆×椭圆，精确处理相切与重合）
GeIntersectResult intersectCoplanarEllipses(const GeEllipse3d& e1,
                                            const GeEllipse3d& e2,
                                            const GeTol& tol)
{
    GeIntersectResult res;
    if (!e1.isValid(tol) || !e2.isValid(tol)
        || e1.minorRadius <= tol.equalPoint || e2.minorRadius <= tol.equalPoint)
    {
        return res;
    }

    const Conic2d q = buildRelativeConic(e1, e2);

    // 判别完全重合：e2 在 e1 单位圆坐标系下恰好为 x^2 + y^2 - 1 = 0
    const double scale = (std::max)({1.0, std::fabs(q.A), std::fabs(q.C), std::fabs(q.D), std::fabs(q.E), std::fabs(q.F)});
    const double coefTol = (std::max)(tol.equalPoint * 10.0, 1.0e-9) * scale;
    if (std::fabs(q.A - 1.0) <= coefTol && std::fabs(q.C - 1.0) <= coefTol
        && std::fabs(q.B) <= coefTol && std::fabs(q.D) <= coefTol
        && std::fabs(q.E) <= coefTol && std::fabs(q.F + 1.0) <= coefTol)
    {
        res.isOverlap = true;
        return res;
    }

    // 细密扫描 [0, 2π)：同时捕捉变号单根与极值重根（精确相切）
    constexpr int kSamples = 720;
    constexpr double kStep = kGeTwoPi / kSamples;
    std::vector<double> candidateThetas;

    auto refineRoot = [&](double a, double b) noexcept -> double {
        double fa = q.eval(a);
        double lo = a, hi = b;
        for (int iter = 0; iter < 60; ++iter)
        {
            const double mid = 0.5 * (lo + hi);
            const double fm = q.eval(mid);
            if (std::fabs(fm) < 1.0e-15 || (hi - lo) < 1.0e-14)
            {
                return mid;
            }
            if ((fa <= 0.0 && fm <= 0.0) || (fa >= 0.0 && fm >= 0.0))
            {
                lo = mid;
                fa = fm;
            }
            else
            {
                hi = mid;
            }
        }
        return 0.5 * (lo + hi);
    };

    auto refineExtremum = [&](double a, double b) noexcept -> double {
        double da = q.deriv(a);
        double lo = a, hi = b;
        for (int iter = 0; iter < 60; ++iter)
        {
            const double mid = 0.5 * (lo + hi);
            const double dm = q.deriv(mid);
            if (std::fabs(dm) < 1.0e-15 || (hi - lo) < 1.0e-14)
            {
                return mid;
            }
            if ((da <= 0.0 && dm <= 0.0) || (da >= 0.0 && dm >= 0.0))
            {
                lo = mid;
                da = dm;
            }
            else
            {
                hi = mid;
            }
        }
        return 0.5 * (lo + hi);
    };

    const double rootTol = (std::max)(1.0e-7, tol.equalPoint * 100.0) * scale;
    const double tangentFuncTol = (std::max)(1.0e-6, tol.equalPoint * 1.0e4) * scale;

    double prevT = 0.0;
    double prevF = q.eval(prevT);
    double prevD = q.deriv(prevT);

    for (int i = 1; i <= kSamples; ++i)
    {
        const double curT = i * kStep;
        const double curF = q.eval(curT);
        const double curD = q.deriv(curT);

        if (std::fabs(prevF) < 1.0e-13 * scale)
        {
            candidateThetas.push_back(prevT);
        }
        else if ((prevF < 0.0 && curF > 0.0) || (prevF > 0.0 && curF < 0.0))
        {
            candidateThetas.push_back(refineRoot(prevT, curT));
        }

        // 捕捉重根/切点：f'(t) 变号且 |f(t*)| 极小
        if ((prevD < 0.0 && curD > 0.0) || (prevD > 0.0 && curD < 0.0))
        {
            const double extT = refineExtremum(prevT, curT);
            const double extF = q.eval(extT);
            if (std::fabs(extF) <= tangentFuncTol)
            {
                candidateThetas.push_back(extT);
            }
        }

        prevT = curT;
        prevF = curF;
        prevD = curD;
    }

    const double e1AngTol = (std::max)(tol.equalAngle, tol.equalPoint / e1.majorRadius);
    const double e2AngTol = (std::max)(tol.equalAngle, tol.equalPoint / e2.majorRadius);

    for (double theta : candidateThetas)
    {
        // 若 |f(theta)| 不够小则跳过误报
        if (std::fabs(q.eval(theta)) > rootTol && std::fabs(q.eval(theta)) > tangentFuncTol)
        {
            continue;
        }
        const GePoint3d pt = e1.pointAtParam(theta);
        const double dist2 = e2.distanceTo(pt, false);
        if (dist2 > (std::max)(tol.equalPoint * 100.0, 1.0e-6))
        {
            continue;
        }
        const double t1 = e1.startParam + geNormalizeAngle(theta - e1.startParam);
        const double t2 = e2.angleOfPoint(pt);
        if (!geIsAngleInRange(t1, e1.startParam, e1.endParam, e1AngTol))
        {
            continue;
        }
        if (!geIsAngleInRange(t2, e2.startParam, e2.endParam, e2AngTol))
        {
            continue;
        }
        const bool isTan = areTangentsParallel(e1.firstDeriv(t1), e2.firstDeriv(t2), tol);
        appendUniquePoint(res, GeIntersectPoint{pt, t1, t2, isTan}, tol);
    }

    return res;
}

/// @brief 辅助：把 GeCircle3d 视作等半轴 GeEllipse3d
GeEllipse3d circleToEllipse(const GeCircle3d& c) noexcept
{
    return GeEllipse3d(c.center, c.refAxis(), c.normal, c.radius, c.radius, 0.0, kGeTwoPi);
}

/// @brief 辅助：把 GeCircArc3d 视作等半轴 GeEllipse3d
GeEllipse3d arcToEllipse(const GeCircArc3d& a) noexcept
{
    return GeEllipse3d(a.center, a.refVec, a.normal, a.radius, a.radius, a.startAngle, a.endAngle);
}
} // namespace

// ---------------------------------------------------------------------------
// 线性 × 线性
// ---------------------------------------------------------------------------

GeIntersectResult GeIntersect::intersect(const GeLine3d& a, const GeLine3d& b, const GeTol& tol)
{
    GeIntersectResult res;
    if (!a.isValid(tol) || !b.isValid(tol))
    {
        return res;
    }
    double t1 = 0.0, t2 = 0.0;
    bool parallel = false, collinear = false;
    if (intersectTwoLines(a, b, tol, t1, t2, parallel, collinear))
    {
        res.points.push_back(GeIntersectPoint{a.pointAtParam(t1), t1, t2, false});
    }
    else if (collinear)
    {
        res.isOverlap = true;
    }
    return res;
}

GeIntersectResult GeIntersect::intersect(const GeLine3d& a, const GeRay3d& b, const GeTol& tol)
{
    GeIntersectResult res;
    if (!a.isValid(tol) || !b.isValid(tol))
    {
        return res;
    }
    double t1 = 0.0, t2 = 0.0;
    bool parallel = false, collinear = false;
    if (intersectTwoLines(a, b.asInfiniteLine(), tol, t1, t2, parallel, collinear))
    {
        if (t2 >= -tol.equalPoint)
        {
            const double ct2 = (t2 < 0.0) ? 0.0 : t2;
            res.points.push_back(GeIntersectPoint{b.pointAtParam(ct2), t1, ct2, false});
        }
    }
    else if (collinear)
    {
        res.isOverlap = true;
    }
    return res;
}

GeIntersectResult GeIntersect::intersect(const GeLine3d& a, const GeLineSeg3d& b, const GeTol& tol)
{
    GeIntersectResult res;
    if (!a.isValid(tol) || !b.isValid(tol))
    {
        return res;
    }
    const double len = b.length();
    double t1 = 0.0, t2 = 0.0;
    bool parallel = false, collinear = false;
    if (intersectTwoLines(a, b.asInfiniteLine(), tol, t1, t2, parallel, collinear))
    {
        const double u = t2 / len;
        const double uTol = tol.equalPoint / len;
        if (u >= -uTol && u <= 1.0 + uTol)
        {
            const double cu = std::clamp(u, 0.0, 1.0);
            res.points.push_back(GeIntersectPoint{b.pointAtParam(cu), t1, cu, false});
        }
    }
    else if (collinear)
    {
        res.isOverlap = true;
    }
    return res;
}

GeIntersectResult GeIntersect::intersect(const GeRay3d& a, const GeRay3d& b, const GeTol& tol)
{
    GeIntersectResult res;
    if (!a.isValid(tol) || !b.isValid(tol))
    {
        return res;
    }
    double t1 = 0.0, t2 = 0.0;
    bool parallel = false, collinear = false;
    if (intersectTwoLines(a.asInfiniteLine(), b.asInfiniteLine(), tol, t1, t2, parallel, collinear))
    {
        if (t1 >= -tol.equalPoint && t2 >= -tol.equalPoint)
        {
            const double ct1 = (t1 < 0.0) ? 0.0 : t1;
            const double ct2 = (t2 < 0.0) ? 0.0 : t2;
            res.points.push_back(GeIntersectPoint{a.pointAtParam(ct1), ct1, ct2, false});
        }
    }
    else if (collinear)
    {
        const bool codir = a.direction.dot(b.direction) > 0.0;
        const double tb = a.projectedParam(b.origin);
        if (codir || tb >= -tol.equalPoint)
        {
            res.isOverlap = true;
        }
    }
    return res;
}

GeIntersectResult GeIntersect::intersect(const GeRay3d& a, const GeLineSeg3d& b, const GeTol& tol)
{
    GeIntersectResult res;
    if (!a.isValid(tol) || !b.isValid(tol))
    {
        return res;
    }
    const double len = b.length();
    double t1 = 0.0, t2 = 0.0;
    bool parallel = false, collinear = false;
    if (intersectTwoLines(a.asInfiniteLine(), b.asInfiniteLine(), tol, t1, t2, parallel, collinear))
    {
        const double u = t2 / len;
        const double uTol = tol.equalPoint / len;
        if (t1 >= -tol.equalPoint && u >= -uTol && u <= 1.0 + uTol)
        {
            const double ct1 = (t1 < 0.0) ? 0.0 : t1;
            const double cu = std::clamp(u, 0.0, 1.0);
            res.points.push_back(GeIntersectPoint{b.pointAtParam(cu), ct1, cu, false});
        }
    }
    else if (collinear)
    {
        const double p0 = a.projectedParam(b.startPoint);
        const double p1 = a.projectedParam(b.endPoint);
        if ((std::max)(p0, p1) >= -tol.equalPoint)
        {
            res.isOverlap = true;
        }
    }
    return res;
}

GeIntersectResult GeIntersect::intersect(const GeLineSeg3d& a, const GeLineSeg3d& b, const GeTol& tol)
{
    GeIntersectResult res;
    if (!a.isValid(tol) || !b.isValid(tol))
    {
        return res;
    }
    const double len1 = a.length();
    const double len2 = b.length();
    double t1 = 0.0, t2 = 0.0;
    bool parallel = false, collinear = false;
    if (intersectTwoLines(a.asInfiniteLine(), b.asInfiniteLine(), tol, t1, t2, parallel, collinear))
    {
        const double u1 = t1 / len1;
        const double u2 = t2 / len2;
        const double u1Tol = tol.equalPoint / len1;
        const double u2Tol = tol.equalPoint / len2;
        if (u1 >= -u1Tol && u1 <= 1.0 + u1Tol && u2 >= -u2Tol && u2 <= 1.0 + u2Tol)
        {
            const double cu1 = std::clamp(u1, 0.0, 1.0);
            const double cu2 = std::clamp(u2, 0.0, 1.0);
            res.points.push_back(GeIntersectPoint{a.pointAtParam(cu1), cu1, cu2, false});
        }
    }
    else if (collinear)
    {
        const GeLine3d line = a.asInfiniteLine();
        const double b0 = line.projectedParam(b.startPoint);
        const double b1 = line.projectedParam(b.endPoint);
        if (intervalsOverlap(0.0, len1, (std::min)(b0, b1), (std::max)(b0, b1), tol.equalPoint))
        {
            res.isOverlap = true;
        }
    }
    return res;
}

// ---------------------------------------------------------------------------
// 线性 × 平面、平面 × 平面
// ---------------------------------------------------------------------------

GeIntersectResult GeIntersect::intersect(const GeLine3d& line, const GePlane& plane, const GeTol& tol)
{
    GeIntersectResult res;
    if (!line.isValid(tol))
    {
        return res;
    }
    const double denom = line.direction.dot(plane.normal());
    const double num = (plane.origin() - line.origin).dot(plane.normal());
    if (std::fabs(denom) <= std::sin(tol.equalAngle))
    {
        if (std::fabs(num) <= tol.equalPoint)
        {
            res.isOverlap = true;
        }
        return res;
    }
    const double t = num / denom;
    res.points.push_back(GeIntersectPoint{line.pointAtParam(t), t, 0.0, false});
    return res;
}

GeIntersectResult GeIntersect::intersect(const GeRay3d& ray, const GePlane& plane, const GeTol& tol)
{
    GeIntersectResult full = intersect(ray.asInfiniteLine(), plane, tol);
    GeIntersectResult out;
    out.isOverlap = full.isOverlap;
    for (const GeIntersectPoint& p : full.points)
    {
        if (p.param1 >= -tol.equalPoint)
        {
            GeIntersectPoint np = p;
            np.param1 = (p.param1 < 0.0) ? 0.0 : p.param1;
            out.points.push_back(np);
        }
    }
    return out;
}

GeIntersectResult GeIntersect::intersect(const GeLineSeg3d& seg, const GePlane& plane, const GeTol& tol)
{
    GeIntersectResult out;
    if (!seg.isValid(tol))
    {
        return out;
    }
    const double len = seg.length();
    const GeIntersectResult full = intersect(seg.asInfiniteLine(), plane, tol);
    out.isOverlap = full.isOverlap;
    const double uTol = tol.equalPoint / len;
    for (const GeIntersectPoint& p : full.points)
    {
        const double u = p.param1 / len;
        if (u >= -uTol && u <= 1.0 + uTol)
        {
            GeIntersectPoint np = p;
            np.param1 = std::clamp(u, 0.0, 1.0);
            out.points.push_back(np);
        }
    }
    return out;
}

std::optional<GeLine3d> GeIntersect::intersect(const GePlane& a, const GePlane& b, const GeTol& tol)
{
    const GeVector3d dir = a.normal().cross(b.normal());
    const double dirLen = dir.length();
    if (dirLen <= std::sin(tol.equalAngle))
    {
        return std::nullopt;
    }
    const GeVector3d unitDir = dir * (1.0 / dirLen);
    const double d1 = a.normal().dot(a.origin().asVector());
    const double d2 = b.normal().dot(b.origin().asVector());

    // 选择交线方向绝对值最大的分量置 0，解 2×2 线性方程组求交线上一点
    const double ax = std::fabs(unitDir.x);
    const double ay = std::fabs(unitDir.y);
    const double az = std::fabs(unitDir.z);
    GePoint3d pt;
    if (az >= ax && az >= ay)
    {
        const double det = a.normal().x * b.normal().y - a.normal().y * b.normal().x;
        pt.x = (d1 * b.normal().y - d2 * a.normal().y) / det;
        pt.y = (a.normal().x * d2 - b.normal().x * d1) / det;
        pt.z = 0.0;
    }
    else if (ay >= ax)
    {
        const double det = a.normal().x * b.normal().z - a.normal().z * b.normal().x;
        pt.x = (d1 * b.normal().z - d2 * a.normal().z) / det;
        pt.y = 0.0;
        pt.z = (a.normal().x * d2 - b.normal().x * d1) / det;
    }
    else
    {
        const double det = a.normal().y * b.normal().z - a.normal().z * b.normal().y;
        pt.x = 0.0;
        pt.y = (d1 * b.normal().z - d2 * a.normal().z) / det;
        pt.z = (a.normal().y * d2 - b.normal().y * d1) / det;
    }
    return GeLine3d(pt, unitDir);
}

// ---------------------------------------------------------------------------
// 线性 × 圆 / 圆弧
// ---------------------------------------------------------------------------

GeIntersectResult GeIntersect::intersect(const GeLine3d& line, const GeCircle3d& circle, const GeTol& tol)
{
    GeIntersectResult res;
    if (!line.isValid(tol) || !circle.isValid(tol))
    {
        return res;
    }
    const GePlane plane = circle.plane();
    // 非共面情况：直线穿透圆平面，检验交点是否在圆周上
    if (!line.direction.isPerpendicularTo(circle.normal, tol))
    {
        const GeIntersectResult planeHit = intersect(line, plane, tol);
        if (!planeHit.empty())
        {
            const GePoint3d pt = planeHit.points[0].point;
            if (const auto ang = circle.paramAtPoint(pt, tol))
            {
                res.points.push_back(GeIntersectPoint{pt, planeHit.points[0].param1, *ang, false});
            }
        }
        return res;
    }
    if (!plane.contains(line.origin, tol))
    {
        return res;
    }

    const double tCenter = line.projectedParam(circle.center);
    const GePoint3d foot = line.pointAtParam(tCenter);
    const double d = foot.distanceTo(circle.center);
    if (d > circle.radius + tol.equalPoint)
    {
        return res;
    }
    if (std::fabs(d - circle.radius) <= tol.equalPoint)
    {
        const double ang = circle.angleOfPoint(foot);
        res.points.push_back(GeIntersectPoint{foot, tCenter, ang, true});
        return res;
    }

    const double h = std::sqrt((std::max)(0.0, circle.radius * circle.radius - d * d));
    const double t1 = tCenter - h;
    const double t2 = tCenter + h;
    const GePoint3d p1 = line.pointAtParam(t1);
    const GePoint3d p2 = line.pointAtParam(t2);
    res.points.push_back(GeIntersectPoint{p1, t1, circle.angleOfPoint(p1), false});
    res.points.push_back(GeIntersectPoint{p2, t2, circle.angleOfPoint(p2), false});
    return res;
}

GeIntersectResult GeIntersect::intersect(const GeRay3d& ray, const GeCircle3d& circle, const GeTol& tol)
{
    return swapParams(filterByRay2(ray, swapParams(intersect(ray.asInfiniteLine(), circle, tol)), tol));
}

GeIntersectResult GeIntersect::intersect(const GeLineSeg3d& seg, const GeCircle3d& circle, const GeTol& tol)
{
    return swapParams(filterBySeg2(seg, swapParams(intersect(seg.asInfiniteLine(), circle, tol)), tol));
}

GeIntersectResult GeIntersect::intersect(const GeLine3d& line, const GeCircArc3d& arc, const GeTol& tol)
{
    return filterByArc2(arc, intersect(line, arc.asCircle(), tol), tol);
}

GeIntersectResult GeIntersect::intersect(const GeRay3d& ray, const GeCircArc3d& arc, const GeTol& tol)
{
    return filterByArc2(arc, intersect(ray, arc.asCircle(), tol), tol);
}

GeIntersectResult GeIntersect::intersect(const GeLineSeg3d& seg, const GeCircArc3d& arc, const GeTol& tol)
{
    return filterByArc2(arc, intersect(seg, arc.asCircle(), tol), tol);
}

// ---------------------------------------------------------------------------
// 圆 / 圆弧 × 圆 / 圆弧
// ---------------------------------------------------------------------------

GeIntersectResult GeIntersect::intersect(const GeCircle3d& a, const GeCircle3d& b, const GeTol& tol)
{
    GeIntersectResult res;
    if (!a.isValid(tol) || !b.isValid(tol))
    {
        return res;
    }
    const GePlane pa = a.plane();
    const GePlane pb = b.plane();
    if (!pa.isParallelTo(pb, tol))
    {
        // 非共面两圆：交线 ∩ 圆 a，再检验是否落在圆 b 上
        const auto line = intersect(pa, pb, tol);
        if (!line)
        {
            return res;
        }
        const GeIntersectResult hits = intersect(*line, a, tol);
        for (const GeIntersectPoint& h : hits.points)
        {
            if (const auto angB = b.paramAtPoint(h.point, tol))
            {
                appendUniquePoint(res, GeIntersectPoint{h.point, h.param2, *angB, false}, tol);
            }
        }
        return res;
    }
    if (!pa.contains(b.center, tol))
    {
        return res;
    }

    const GeVector3d c2c = b.center - a.center;
    const double d = c2c.length();
    if (d <= tol.equalPoint)
    {
        if (std::fabs(a.radius - b.radius) <= tol.equalPoint)
        {
            res.isOverlap = true;
        }
        return res;
    }

    const double sumR = a.radius + b.radius;
    const double diffR = std::fabs(a.radius - b.radius);
    if (d > sumR + tol.equalPoint || d < diffR - tol.equalPoint)
    {
        return res;
    }

    const GeVector3d dir = c2c * (1.0 / d);
    // 外切或内切
    if (std::fabs(d - sumR) <= tol.equalPoint)
    {
        const GePoint3d pt = a.center + dir * a.radius;
        res.points.push_back(GeIntersectPoint{pt, a.angleOfPoint(pt), b.angleOfPoint(pt), true});
        return res;
    }
    if (std::fabs(d - diffR) <= tol.equalPoint)
    {
        const GePoint3d pt = (a.radius >= b.radius) ? (a.center + dir * a.radius) : (a.center - dir * a.radius);
        res.points.push_back(GeIntersectPoint{pt, a.angleOfPoint(pt), b.angleOfPoint(pt), true});
        return res;
    }

    // 常规两交点
    const double x = (a.radius * a.radius - b.radius * b.radius + d * d) / (2.0 * d);
    const double hSq = (std::max)(0.0, a.radius * a.radius - x * x);
    const double h = std::sqrt(hSq);
    const GeVector3d perp = a.normal.cross(dir);
    const GePoint3d mid = a.center + dir * x;
    const GePoint3d p1 = mid + perp * h;
    const GePoint3d p2 = mid - perp * h;
    res.points.push_back(GeIntersectPoint{p1, a.angleOfPoint(p1), b.angleOfPoint(p1), false});
    res.points.push_back(GeIntersectPoint{p2, a.angleOfPoint(p2), b.angleOfPoint(p2), false});
    return res;
}

GeIntersectResult GeIntersect::intersect(const GeCircle3d& a, const GeCircArc3d& b, const GeTol& tol)
{
    return filterByArc2(b, intersect(a, b.asCircle(), tol), tol);
}

GeIntersectResult GeIntersect::intersect(const GeCircArc3d& a, const GeCircArc3d& b, const GeTol& tol)
{
    return filterByArc1(a, filterByArc2(b, intersect(a.asCircle(), b.asCircle(), tol), tol), tol);
}

// ---------------------------------------------------------------------------
// 线性 × 椭圆
// ---------------------------------------------------------------------------

GeIntersectResult GeIntersect::intersect(const GeLine3d& line, const GeEllipse3d& ellipse, const GeTol& tol)
{
    GeIntersectResult res;
    if (!line.isValid(tol) || !ellipse.isValid(tol))
    {
        return res;
    }
    const GePlane plane = ellipse.plane();
    if (!line.direction.isPerpendicularTo(ellipse.normal, tol))
    {
        const GeIntersectResult planeHit = intersect(line, plane, tol);
        if (!planeHit.empty())
        {
            const GePoint3d pt = planeHit.points[0].point;
            if (const auto t = ellipse.paramAtPoint(pt, tol))
            {
                res.points.push_back(GeIntersectPoint{pt, planeHit.points[0].param1, *t, false});
            }
        }
        return res;
    }
    if (!plane.contains(line.origin, tol) || ellipse.minorRadius <= tol.equalPoint)
    {
        return res;
    }

    // 映射到椭圆单位圆空间求解 |p0 + t*dir|^2 = 1
    const GeVector3d u = ellipse.majorAxis;
    const GeVector3d v = ellipse.minorAxis();
    const GeVector3d rel = line.origin - ellipse.center;
    const double ox = rel.dot(u) / ellipse.majorRadius;
    const double oy = rel.dot(v) / ellipse.minorRadius;
    const double dx = line.direction.dot(u) / ellipse.majorRadius;
    const double dy = line.direction.dot(v) / ellipse.minorRadius;

    const double A = dx * dx + dy * dy;
    const double B = 2.0 * (ox * dx + oy * dy);
    const double C = ox * ox + oy * oy - 1.0;
    if (A <= 1.0e-18)
    {
        return res;
    }

    const double disc = B * B - 4.0 * A * C;
    const double discTol = (std::max)(tol.equalPoint * 100.0, 1.0e-8) * A;
    const double angTol = (std::max)(tol.equalAngle, tol.equalPoint / ellipse.majorRadius);

    auto tryAdd = [&](double tLine, bool isTan) {
        const GePoint3d pt = line.pointAtParam(tLine);
        const double te = ellipse.angleOfPoint(pt);
        if (geIsAngleInRange(te, ellipse.startParam, ellipse.endParam, angTol))
        {
            appendUniquePoint(res, GeIntersectPoint{pt, tLine, te, isTan}, tol);
        }
    };

    if (disc < -discTol)
    {
        return res;
    }
    if (std::fabs(disc) <= discTol)
    {
        tryAdd(-B / (2.0 * A), true);
        return res;
    }

    const double sqrtD = std::sqrt((std::max)(0.0, disc));
    tryAdd((-B - sqrtD) / (2.0 * A), false);
    tryAdd((-B + sqrtD) / (2.0 * A), false);
    return res;
}

GeIntersectResult GeIntersect::intersect(const GeRay3d& ray, const GeEllipse3d& ellipse, const GeTol& tol)
{
    return swapParams(filterByRay2(ray, swapParams(intersect(ray.asInfiniteLine(), ellipse, tol)), tol));
}

GeIntersectResult GeIntersect::intersect(const GeLineSeg3d& seg, const GeEllipse3d& ellipse, const GeTol& tol)
{
    return swapParams(filterBySeg2(seg, swapParams(intersect(seg.asInfiniteLine(), ellipse, tol)), tol));
}

// ---------------------------------------------------------------------------
// 圆 / 圆弧 / 椭圆 × 椭圆
// ---------------------------------------------------------------------------

GeIntersectResult GeIntersect::intersect(const GeEllipse3d& a, const GeEllipse3d& b, const GeTol& tol)
{
    GeIntersectResult res;
    if (!a.isValid(tol) || !b.isValid(tol))
    {
        return res;
    }
    const GePlane pa = a.plane();
    const GePlane pb = b.plane();
    if (!pa.isParallelTo(pb, tol))
    {
        const auto line = intersect(pa, pb, tol);
        if (!line)
        {
            return res;
        }
        const GeIntersectResult hits = intersect(*line, a, tol);
        for (const GeIntersectPoint& h : hits.points)
        {
            if (const auto tb = b.paramAtPoint(h.point, tol))
            {
                appendUniquePoint(res, GeIntersectPoint{h.point, h.param2, *tb, false}, tol);
            }
        }
        return res;
    }
    if (!pa.contains(b.center, tol))
    {
        return res;
    }
    return intersectCoplanarEllipses(a, b, tol);
}

GeIntersectResult GeIntersect::intersect(const GeCircle3d& circle, const GeEllipse3d& ellipse, const GeTol& tol)
{
    return intersect(circleToEllipse(circle), ellipse, tol);
}

GeIntersectResult GeIntersect::intersect(const GeCircArc3d& arc, const GeEllipse3d& ellipse, const GeTol& tol)
{
    return intersect(arcToEllipse(arc), ellipse, tol);
}

// ---------------------------------------------------------------------------
// 多段线 × 其它曲线
// ---------------------------------------------------------------------------

GeIntersectResult GeIntersect::intersect(const GePolyline2d& poly, const GeLine3d& line, const GeTol& tol)
{
    GeIntersectResult out;
    const std::size_t segs = poly.segmentCount();
    for (std::size_t i = 0; i < segs; ++i)
    {
        GeIntersectResult part;
        if (const auto arc = poly.arcSegmentAt(i, tol))
        {
            part = swapParams(intersect(line, *arc, tol));
            const double sweep = arc->sweepAngle();
            for (GeIntersectPoint& p : part.points)
            {
                const double u = (sweep > 0.0) ? ((p.param1 - arc->startAngle) / sweep) : 0.0;
                p.param1 = static_cast<double>(i) + std::clamp(u, 0.0, 1.0);
                appendUniquePoint(out, p, tol);
            }
        }
        else
        {
            part = swapParams(intersect(line, poly.lineSegmentAt(i), tol));
            for (GeIntersectPoint& p : part.points)
            {
                p.param1 = static_cast<double>(i) + std::clamp(p.param1, 0.0, 1.0);
                appendUniquePoint(out, p, tol);
            }
        }
        out.isOverlap = out.isOverlap || part.isOverlap;
    }
    return out;
}

GeIntersectResult GeIntersect::intersect(const GePolyline2d& poly, const GeRay3d& ray, const GeTol& tol)
{
    GeIntersectResult out;
    const std::size_t segs = poly.segmentCount();
    for (std::size_t i = 0; i < segs; ++i)
    {
        GeIntersectResult part;
        if (const auto arc = poly.arcSegmentAt(i, tol))
        {
            part = swapParams(intersect(ray, *arc, tol));
            const double sweep = arc->sweepAngle();
            for (GeIntersectPoint& p : part.points)
            {
                const double u = (sweep > 0.0) ? ((p.param1 - arc->startAngle) / sweep) : 0.0;
                p.param1 = static_cast<double>(i) + std::clamp(u, 0.0, 1.0);
                appendUniquePoint(out, p, tol);
            }
        }
        else
        {
            part = swapParams(intersect(ray, poly.lineSegmentAt(i), tol));
            for (GeIntersectPoint& p : part.points)
            {
                p.param1 = static_cast<double>(i) + std::clamp(p.param1, 0.0, 1.0);
                appendUniquePoint(out, p, tol);
            }
        }
        out.isOverlap = out.isOverlap || part.isOverlap;
    }
    return out;
}

GeIntersectResult GeIntersect::intersect(const GePolyline2d& poly, const GeLineSeg3d& seg, const GeTol& tol)
{
    GeIntersectResult out;
    const std::size_t segs = poly.segmentCount();
    for (std::size_t i = 0; i < segs; ++i)
    {
        GeIntersectResult part;
        if (const auto arc = poly.arcSegmentAt(i, tol))
        {
            part = swapParams(intersect(seg, *arc, tol));
            const double sweep = arc->sweepAngle();
            for (GeIntersectPoint& p : part.points)
            {
                const double u = (sweep > 0.0) ? ((p.param1 - arc->startAngle) / sweep) : 0.0;
                p.param1 = static_cast<double>(i) + std::clamp(u, 0.0, 1.0);
                appendUniquePoint(out, p, tol);
            }
        }
        else
        {
            part = swapParams(intersect(seg, poly.lineSegmentAt(i), tol));
            for (GeIntersectPoint& p : part.points)
            {
                p.param1 = static_cast<double>(i) + std::clamp(p.param1, 0.0, 1.0);
                appendUniquePoint(out, p, tol);
            }
        }
        out.isOverlap = out.isOverlap || part.isOverlap;
    }
    return out;
}

GeIntersectResult GeIntersect::intersect(const GePolyline2d& poly, const GeCircle3d& circle, const GeTol& tol)
{
    GeIntersectResult out;
    const std::size_t segs = poly.segmentCount();
    for (std::size_t i = 0; i < segs; ++i)
    {
        GeIntersectResult part;
        if (const auto arc = poly.arcSegmentAt(i, tol))
        {
            part = swapParams(intersect(circle, *arc, tol));
            const double sweep = arc->sweepAngle();
            for (GeIntersectPoint& p : part.points)
            {
                const double u = (sweep > 0.0) ? ((p.param1 - arc->startAngle) / sweep) : 0.0;
                p.param1 = static_cast<double>(i) + std::clamp(u, 0.0, 1.0);
                appendUniquePoint(out, p, tol);
            }
        }
        else
        {
            part = intersect(poly.lineSegmentAt(i), circle, tol);
            for (GeIntersectPoint& p : part.points)
            {
                p.param1 = static_cast<double>(i) + std::clamp(p.param1, 0.0, 1.0);
                appendUniquePoint(out, p, tol);
            }
        }
        out.isOverlap = out.isOverlap || part.isOverlap;
    }
    return out;
}

GeIntersectResult GeIntersect::intersect(const GePolyline2d& poly, const GeCircArc3d& arc2, const GeTol& tol)
{
    GeIntersectResult out;
    const std::size_t segs = poly.segmentCount();
    for (std::size_t i = 0; i < segs; ++i)
    {
        GeIntersectResult part;
        if (const auto arc1 = poly.arcSegmentAt(i, tol))
        {
            part = intersect(*arc1, arc2, tol);
            const double sweep = arc1->sweepAngle();
            for (GeIntersectPoint& p : part.points)
            {
                const double u = (sweep > 0.0) ? ((p.param1 - arc1->startAngle) / sweep) : 0.0;
                p.param1 = static_cast<double>(i) + std::clamp(u, 0.0, 1.0);
                appendUniquePoint(out, p, tol);
            }
        }
        else
        {
            part = intersect(poly.lineSegmentAt(i), arc2, tol);
            for (GeIntersectPoint& p : part.points)
            {
                p.param1 = static_cast<double>(i) + std::clamp(p.param1, 0.0, 1.0);
                appendUniquePoint(out, p, tol);
            }
        }
        out.isOverlap = out.isOverlap || part.isOverlap;
    }
    return out;
}

GeIntersectResult GeIntersect::intersect(const GePolyline2d& poly, const GeEllipse3d& ellipse, const GeTol& tol)
{
    GeIntersectResult out;
    const std::size_t segs = poly.segmentCount();
    for (std::size_t i = 0; i < segs; ++i)
    {
        GeIntersectResult part;
        if (const auto arc = poly.arcSegmentAt(i, tol))
        {
            part = intersect(*arc, ellipse, tol);
            const double sweep = arc->sweepAngle();
            for (GeIntersectPoint& p : part.points)
            {
                const double u = (sweep > 0.0) ? ((p.param1 - arc->startAngle) / sweep) : 0.0;
                p.param1 = static_cast<double>(i) + std::clamp(u, 0.0, 1.0);
                appendUniquePoint(out, p, tol);
            }
        }
        else
        {
            part = intersect(poly.lineSegmentAt(i), ellipse, tol);
            for (GeIntersectPoint& p : part.points)
            {
                p.param1 = static_cast<double>(i) + std::clamp(p.param1, 0.0, 1.0);
                appendUniquePoint(out, p, tol);
            }
        }
        out.isOverlap = out.isOverlap || part.isOverlap;
    }
    return out;
}

GeIntersectResult GeIntersect::intersect(const GePolyline2d& a, const GePolyline2d& b, const GeTol& tol)
{
    GeIntersectResult out;
    const std::size_t segsA = a.segmentCount();
    const std::size_t segsB = b.segmentCount();
    for (std::size_t i = 0; i < segsA; ++i)
    {
        const auto arcA = a.arcSegmentAt(i, tol);
        const GeLineSeg3d lineA = a.lineSegmentAt(i);
        for (std::size_t j = 0; j < segsB; ++j)
        {
            const auto arcB = b.arcSegmentAt(j, tol);
            const GeLineSeg3d lineB = b.lineSegmentAt(j);
            GeIntersectResult part;
            if (arcA && arcB)
            {
                part = intersect(*arcA, *arcB, tol);
            }
            else if (arcA)
            {
                part = swapParams(intersect(lineB, *arcA, tol));
            }
            else if (arcB)
            {
                part = intersect(lineA, *arcB, tol);
            }
            else
            {
                part = intersect(lineA, lineB, tol);
            }

            out.isOverlap = out.isOverlap || part.isOverlap;
            for (GeIntersectPoint& p : part.points)
            {
                if (arcA)
                {
                    const double sw = arcA->sweepAngle();
                    p.param1 = static_cast<double>(i) + ((sw > 0.0) ? std::clamp((p.param1 - arcA->startAngle) / sw, 0.0, 1.0) : 0.0);
                }
                else
                {
                    p.param1 = static_cast<double>(i) + std::clamp(p.param1, 0.0, 1.0);
                }
                if (arcB)
                {
                    const double sw = arcB->sweepAngle();
                    p.param2 = static_cast<double>(j) + ((sw > 0.0) ? std::clamp((p.param2 - arcB->startAngle) / sw, 0.0, 1.0) : 0.0);
                }
                else
                {
                    p.param2 = static_cast<double>(j) + std::clamp(p.param2, 0.0, 1.0);
                }
                appendUniquePoint(out, p, tol);
            }
        }
    }
    return out;
}
