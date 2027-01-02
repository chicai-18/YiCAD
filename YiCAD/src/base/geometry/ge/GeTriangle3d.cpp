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

/// @file GeTriangle3d.cpp
/// @brief 3D 纯值三角形几何基元实现

#include "GeTriangle3d.h"

#include "GeMatrix3d.h"

GeVector3d GeTriangle3d::normal(const GeTol& tol) const noexcept
{
    return rawNormal().normalized(tol);
}

bool GeTriangle3d::isDegenerate(const GeTol& tol) const noexcept
{
    return rawNormal().length() <= tol.equalPoint * tol.equalVector;
}

double GeTriangle3d::area() const noexcept
{
    return 0.5 * rawNormal().length();
}

double GeTriangle3d::perimeter() const noexcept
{
    return a.distanceTo(b) + b.distanceTo(c) + c.distanceTo(a);
}

std::optional<GePlane> GeTriangle3d::plane(const GeTol& tol) const noexcept
{
    return GePlane::fromThreePoints(a, b, c, tol);
}

GeBox3d GeTriangle3d::boundingBox() const noexcept
{
    GeBox3d box;
    box.addPoint(a);
    box.addPoint(b);
    box.addPoint(c);
    return box;
}

bool GeTriangle3d::barycentric(const GePoint3d& pt, double& outU, double& outV, double& outW,
                               const GeTol& tol) const noexcept
{
    const GeVector3d v0 = b - a;
    const GeVector3d v1 = c - a;
    const GeVector3d v2 = pt - a;
    const double d00 = v0.dot(v0);
    const double d01 = v0.dot(v1);
    const double d11 = v1.dot(v1);
    const double d20 = v2.dot(v0);
    const double d21 = v2.dot(v1);
    const double denom = d00 * d11 - d01 * d01;
    if (std::fabs(denom) <= tol.equalPointSq() * tol.equalPointSq())
    {
        return false;
    }
    outV = (d11 * d20 - d01 * d21) / denom;
    outW = (d00 * d21 - d01 * d20) / denom;
    outU = 1.0 - outV - outW;
    return true;
}

bool GeTriangle3d::contains(const GePoint3d& pt, const GeTol& tol) const noexcept
{
    const auto p = plane(tol);
    if (!p || !p->contains(pt, tol))
    {
        return false;
    }
    double u = 0.0, v = 0.0, w = 0.0;
    if (!barycentric(pt, u, v, w, tol))
    {
        return false;
    }
    const double eps = tol.equalVector;
    return u >= -eps && v >= -eps && w >= -eps;
}

GePoint3d GeTriangle3d::closestPointTo(const GePoint3d& pt) const noexcept
{
    // Real-Time Collision Detection (Ericson) Voronoi 区域精确最近点算法
    const GeVector3d ab = b - a;
    const GeVector3d ac = c - a;
    const GeVector3d ap = pt - a;
    const double d1 = ab.dot(ap);
    const double d2 = ac.dot(ap);
    if (d1 <= 0.0 && d2 <= 0.0)
    {
        return a;
    }

    const GeVector3d bp = pt - b;
    const double d3 = ab.dot(bp);
    const double d4 = ac.dot(bp);
    if (d3 >= 0.0 && d4 <= d3)
    {
        return b;
    }

    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0)
    {
        const double v = d1 / (d1 - d3);
        return a + ab * v;
    }

    const GeVector3d cp = pt - c;
    const double d5 = ab.dot(cp);
    const double d6 = ac.dot(cp);
    if (d6 >= 0.0 && d5 <= d6)
    {
        return c;
    }

    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0)
    {
        const double w = d2 / (d2 - d6);
        return a + ac * w;
    }

    const double va = d3 * d6 - d5 * d4;
    if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0)
    {
        const double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return b + (c - b) * w;
    }

    const double denom = 1.0 / (va + vb + vc);
    const double v = vb * denom;
    const double w = vc * denom;
    return a + ab * v + ac * w;
}

double GeTriangle3d::distanceTo(const GePoint3d& pt) const noexcept
{
    return closestPointTo(pt).distanceTo(pt);
}

GeTriangle3d GeTriangle3d::transformBy(const GeMatrix3d& xform) const noexcept
{
    return GeTriangle3d(xform.transformPoint(a), xform.transformPoint(b), xform.transformPoint(c));
}
