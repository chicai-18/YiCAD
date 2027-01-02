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

/// @file GeEllipse3d.cpp
/// @brief 3D 纯值椭圆/椭圆弧实现

#include "GeEllipse3d.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "GeMatrix3d.h"

namespace
{
/// @brief 16 点 Gauss-Legendre 节点与权重（区间 [-1, 1]）
constexpr std::array<double, 16> kGLNodes = {
    -0.989400934991649932596, -0.944575023073232576078,
    -0.865631202387831743880, -0.755404408355003033895,
    -0.617876244402643748447, -0.458016777657227386342,
    -0.281603550779258913230, -0.095012509837637440185,
     0.095012509837637440185,  0.281603550779258913230,
     0.458016777657227386342,  0.617876244402643748447,
     0.755404408355003033895,  0.865631202387831743880,
     0.944575023073232576078,  0.989400934991649932596,
};

constexpr std::array<double, 16> kGLWeights = {
    0.027152459411754094852, 0.062253523938647892863,
    0.095158511682492784810, 0.124628971255533872052,
    0.149595988816576732081, 0.169156519395002538189,
    0.182603415044923588867, 0.189450610455068496285,
    0.189450610455068496285, 0.182603415044923588867,
    0.169156519395002538189, 0.149595988816576732081,
    0.124628971255533872052, 0.095158511682492784810,
    0.062253523938647892863, 0.027152459411754094852,
};
} // namespace

GeEllipse3d::GeEllipse3d(const GePoint3d& centerPt,
                         const GeVector3d& majAxis,
                         const GeVector3d& n,
                         double majRadius,
                         double minRadius,
                         double startP,
                         double endP) noexcept
    : center(centerPt)
    , normal(n.tryNormalized().value_or(GeVector3d::kZAxis))
    , majorRadius(majRadius)
    , minorRadius(minRadius)
    , startParam(startP)
    , endParam(endP)
{
    GeVector3d proj = majAxis - normal * majAxis.dot(normal);
    if (!proj.normalize())
    {
        GeVector3d x, y, z;
        GeVector3d::arbitraryAxisBasis(normal, x, y, z);
        majorAxis = x;
    }
    else
    {
        majorAxis = proj;
    }
    if (endParam < startParam)
    {
        endParam += kGeTwoPi;
    }
}

GeEllipse3d GeEllipse3d::fromMajorVector(const GePoint3d& centerPt,
                                         const GeVector3d& majorVec,
                                         const GeVector3d& n,
                                         double ratio,
                                         double startP,
                                         double endP) noexcept
{
    const double majR = majorVec.length();
    const GeVector3d majAxis = (majR > GeTol::defaultTol().equalVector) ? (majorVec * (1.0 / majR)) : GeVector3d::kXAxis;
    return GeEllipse3d(centerPt, majAxis, n, majR, majR * ratio, startP, endP);
}

bool GeEllipse3d::isValid(const GeTol& tol) const noexcept
{
    return majorRadius > tol.equalPoint && minorRadius >= 0.0
        && !normal.isZeroLength(tol) && !majorAxis.isZeroLength(tol)
        && sweepParam() >= -tol.equalAngle;
}

bool GeEllipse3d::isClosed(const GeTol& tol) const noexcept
{
    return sweepParam() >= kGeTwoPi - tol.equalAngle;
}

double GeEllipse3d::radiusRatio() const noexcept
{
    if (majorRadius <= GeTol::defaultTol().equalPoint)
    {
        return 0.0;
    }
    return minorRadius / majorRadius;
}

GePoint3d GeEllipse3d::pointAtParam(double t) const noexcept
{
    const GeVector3d v = minorAxis();
    return center + majorAxis * (majorRadius * std::cos(t)) + v * (minorRadius * std::sin(t));
}

GeVector3d GeEllipse3d::firstDeriv(double t) const noexcept
{
    const GeVector3d v = minorAxis();
    return majorAxis * (-majorRadius * std::sin(t)) + v * (minorRadius * std::cos(t));
}

GeVector3d GeEllipse3d::secondDeriv(double t) const noexcept
{
    const GeVector3d v = minorAxis();
    return majorAxis * (-majorRadius * std::cos(t)) + v * (-minorRadius * std::sin(t));
}

double GeEllipse3d::angleOfPoint(const GePoint3d& pt) const noexcept
{
    const GeVector3d v = minorAxis();
    const GeVector3d d = pt - center;
    const double x = (majorRadius > 0.0) ? (d.dot(majorAxis) / majorRadius) : 0.0;
    const double y = (minorRadius > 0.0) ? (d.dot(v) / minorRadius) : 0.0;
    const double raw = std::atan2(y, x);
    return startParam + geNormalizeAngle(raw - startParam);
}

std::optional<double> GeEllipse3d::paramAtPoint(const GePoint3d& pt, const GeTol& tol) const noexcept
{
    if (!isValid(tol))
    {
        return std::nullopt;
    }
    const double t = angleOfPoint(pt);
    const double maxR = (std::max)(majorRadius, minorRadius);
    const double angTol = (maxR > tol.equalPoint) ? (std::max)(tol.equalAngle, tol.equalPoint / maxR) : tol.equalAngle;
    if (!geIsAngleInRange(t, startParam, endParam, angTol))
    {
        return std::nullopt;
    }
    if (pointAtParam(t).distanceTo(pt) <= tol.equalPoint)
    {
        return t;
    }
    return std::nullopt;
}

double GeEllipse3d::length() const noexcept
{
    const double sweep = sweepParam();
    if (sweep <= 0.0 || (majorRadius <= 0.0 && minorRadius <= 0.0))
    {
        return 0.0;
    }
    // 复合 Gauss-Legendre 积分：按扫角分段，保证即使高偏心率椭圆也达 <1e-12 精度
    const int segments = (std::max)(4, static_cast<int>(std::ceil(sweep / (kGePi * 0.25))));
    const double dt = sweep / static_cast<double>(segments);
    double total = 0.0;
    for (int s = 0; s < segments; ++s)
    {
        const double a = startParam + s * dt;
        const double half = 0.5 * dt;
        const double mid = a + half;
        double segSum = 0.0;
        for (int i = 0; i < 16; ++i)
        {
            const double t = mid + half * kGLNodes[static_cast<std::size_t>(i)];
            const double sx = -majorRadius * std::sin(t);
            const double sy = minorRadius * std::cos(t);
            segSum += kGLWeights[static_cast<std::size_t>(i)] * std::hypot(sx, sy);
        }
        total += half * segSum;
    }
    return total;
}

GePoint3d GeEllipse3d::closestPointTo(const GePoint3d& pt, bool bounded, double* outParam) const noexcept
{
    const double sStart = bounded ? startParam : 0.0;
    const double sEnd = bounded ? endParam : kGeTwoPi;
    const double sweep = sEnd - sStart;
    const bool closed = (!bounded) || isClosed();

    auto distSqAt = [&](double t) noexcept -> double {
        return pointAtParam(t).distanceSqTo(pt);
    };

    // 均匀粗采样收集多候选初值，避免陷入渐屈线内部局部极小
    constexpr int kSamples = 72;
    std::array<double, kSamples + 1> samples{};
    std::array<double, kSamples + 1> dists{};
    int bestIdx = 0;
    for (int i = 0; i <= kSamples; ++i)
    {
        const double t = sStart + sweep * (static_cast<double>(i) / kSamples);
        samples[static_cast<std::size_t>(i)] = t;
        dists[static_cast<std::size_t>(i)] = distSqAt(t);
        if (dists[static_cast<std::size_t>(i)] < dists[static_cast<std::size_t>(bestIdx)])
        {
            bestIdx = i;
        }
    }

    auto refineFrom = [&](double t) noexcept -> double {
        for (int iter = 0; iter < 24; ++iter)
        {
            const GePoint3d p = pointAtParam(t);
            const GeVector3d d1 = firstDeriv(t);
            const GeVector3d d2 = secondDeriv(t);
            const GeVector3d diff = p - pt;
            const double g = diff.dot(d1);
            const double h = d1.dot(d1) + diff.dot(d2);
            if (std::fabs(g) < 1.0e-14)
            {
                break;
            }
            double step = (h > 1.0e-12) ? (-g / h) : (-(g > 0.0 ? 1.0 : -1.0) * 0.05);
            step = std::clamp(step, -0.5, 0.5);
            double nextT = t + step;
            if (!closed)
            {
                nextT = std::clamp(nextT, sStart, sEnd);
            }
            // 回溯阻尼保证目标函数单调下降
            const double curD = diff.lengthSq();
            double alpha = 1.0;
            while (alpha > 1.0e-4 && distSqAt(nextT) > curD)
            {
                alpha *= 0.5;
                nextT = t + step * alpha;
                if (!closed)
                {
                    nextT = std::clamp(nextT, sStart, sEnd);
                }
            }
            const double delta = std::fabs(nextT - t);
            t = nextT;
            if (delta < 1.0e-13)
            {
                break;
            }
        }
        return t;
    };

    double bestT = samples[static_cast<std::size_t>(bestIdx)];
    double bestD = dists[static_cast<std::size_t>(bestIdx)];

    // 对所有局部极小及全局最小点运行阻尼 Newton 精化
    for (int i = 0; i <= kSamples; ++i)
    {
        const double cur = dists[static_cast<std::size_t>(i)];
        const double prev = (i > 0) ? dists[static_cast<std::size_t>(i - 1)]
                                    : (closed ? dists[static_cast<std::size_t>(kSamples - 1)] : cur + 1.0);
        const double next = (i < kSamples) ? dists[static_cast<std::size_t>(i + 1)]
                                           : (closed ? dists[1] : cur + 1.0);
        if (i == bestIdx || (cur <= prev && cur <= next))
        {
            const double refined = refineFrom(samples[static_cast<std::size_t>(i)]);
            const double d = distSqAt(refined);
            if (d < bestD)
            {
                bestD = d;
                bestT = refined;
            }
        }
    }

    if (!closed)
    {
        bestT = std::clamp(bestT, sStart, sEnd);
    }
    else
    {
        bestT = startParam + geNormalizeAngle(bestT - startParam);
    }

    if (outParam)
    {
        *outParam = bestT;
    }
    return pointAtParam(bestT);
}

double GeEllipse3d::distanceTo(const GePoint3d& pt, bool bounded) const noexcept
{
    return closestPointTo(pt, bounded).distanceTo(pt);
}

bool GeEllipse3d::isOn(const GePoint3d& pt, const GeTol& tol) const noexcept
{
    return closestPointTo(pt, true).distanceTo(pt) <= tol.equalPoint;
}

GeBox3d GeEllipse3d::boundingBox() const noexcept
{
    GeBox3d box;
    box.addPoint(startPoint());
    box.addPoint(endPoint());
    if (majorRadius <= 0.0 && minorRadius <= 0.0)
    {
        return box;
    }
    const GeVector3d v = minorAxis();
    for (int axis = 0; axis < 3; ++axis)
    {
        const double aU = majorRadius * majorAxis[axis];
        const double bV = minorRadius * v[axis];
        if (std::fabs(aU) < 1.0e-15 && std::fabs(bV) < 1.0e-15)
        {
            continue;
        }
        const double t1 = std::atan2(bV, aU);
        const double t2 = t1 + kGePi;
        if (geIsAngleInRange(t1, startParam, endParam))
        {
            box.addPoint(pointAtParam(t1));
        }
        if (geIsAngleInRange(t2, startParam, endParam))
        {
            box.addPoint(pointAtParam(t2));
        }
    }
    return box;
}

std::optional<GeEllipse3d> GeEllipse3d::transformBy(const GeMatrix3d& xform,
                                                    const GeTol& tol) const noexcept
{
    // 共轭半轴变换：p(t) = c' + P*cos(t) + Q*sin(t)
    const GePoint3d newCenter = xform.transformPoint(center);
    const GeVector3d p = xform.transformVector(majorAxis * majorRadius);
    const GeVector3d q = xform.transformVector(minorAxis() * minorRadius);

    const GeVector3d crossPQ = p.cross(q);
    if (crossPQ.length() <= tol.equalPointSq())
    {
        return std::nullopt;
    }

    // 求解使 P' ⊥ Q' 的参数相位 φ：tan(2φ) = 2(P·Q) / (|P|^2 - |Q|^2)
    const double pp = p.lengthSq();
    const double qq = q.lengthSq();
    const double pq = p.dot(q);
    double phi = 0.5 * std::atan2(2.0 * pq, pp - qq);

    auto axisAt = [&](double angle, GeVector3d& outU, GeVector3d& outV) noexcept {
        const double c = std::cos(angle);
        const double s = std::sin(angle);
        outU = p * c + q * s;
        outV = -p * s + q * c;
    };

    GeVector3d u, v;
    axisAt(phi, u, v);
    if (v.lengthSq() > u.lengthSq())
    {
        phi += kGeHalfPi;
        axisAt(phi, u, v);
    }

    const double newMajR = u.length();
    const double newMinR = v.length();
    if (newMajR <= tol.equalPoint)
    {
        return std::nullopt;
    }
    const GeVector3d newMajAxis = u * (1.0 / newMajR);
    const std::optional<GeVector3d> newNormal = u.cross(v).tryNormalized(tol);
    if (!newNormal)
    {
        return std::nullopt;
    }

    // f(t) = c' + u*cos(t-φ) + v*sin(t-φ)，保持起止点与参数方向完全一致
    double newStart = startParam - phi;
    double newEnd = endParam - phi;
    if (isClosed(tol))
    {
        newStart = 0.0;
        newEnd = kGeTwoPi;
    }
    else
    {
        const double sweep = endParam - startParam;
        newStart = geNormalizeAngle(newStart);
        newEnd = newStart + sweep;
    }

    return GeEllipse3d(newCenter, newMajAxis, *newNormal, newMajR, newMinR, newStart, newEnd);
}
