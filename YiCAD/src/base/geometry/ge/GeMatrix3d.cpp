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

/// @file GeMatrix3d.cpp
/// @brief 4×4 行主序仿射/投影矩阵实现

#include "GeMatrix3d.h"

#include <algorithm>
#include <cmath>

#include "GePlane.h"

namespace
{
/// @brief 3×3 矩阵行列式（按列向量展开）
double det3(const double m[3][3]) noexcept
{
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1])
         - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
         + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
}

/// @brief 在线性部分前绕 center 应用平移：M = T(center) * L * T(-center)
GeMatrix3d aroundCenter(const GeMatrix3d& linear, const GePoint3d& center) noexcept
{
    if (center == GePoint3d::kOrigin)
    {
        return linear;
    }
    const GeVector3d c = center.asVector();
    GeMatrix3d m = linear;
    const GeVector3d lc = linear.transformVector(c);
    m.entry[0][3] = c.x - lc.x;
    m.entry[1][3] = c.y - lc.y;
    m.entry[2][3] = c.z - lc.z;
    return m;
}
} // namespace

GeMatrix3d GeAffineDecomp::toMatrix() const noexcept
{
    // Shear * diag(scale)
    const double s00 = scale.x;
    const double s01 = shearXY * scale.y;
    const double s02 = shearXZ * scale.z;
    const double s11 = scale.y;
    const double s12 = shearYZ * scale.z;
    const double s22 = scale.z;

    const double sh[3][3] = {
        {s00, s01, s02},
        {0.0, s11, s12},
        {0.0, 0.0, s22},
    };

    GeMatrix3d m;
    for (int r = 0; r < 3; ++r)
    {
        for (int c = 0; c < 3; ++c)
        {
            double sum = 0.0;
            for (int k = 0; k < 3; ++k)
            {
                sum += rotation[r][k] * sh[k][c];
            }
            m.entry[r][c] = sum;
        }
    }
    m.entry[0][3] = translation.x;
    m.entry[1][3] = translation.y;
    m.entry[2][3] = translation.z;
    return m;
}

GeMatrix3d GeMatrix3d::translation(const GeVector3d& delta) noexcept
{
    GeMatrix3d m;
    m.entry[0][3] = delta.x;
    m.entry[1][3] = delta.y;
    m.entry[2][3] = delta.z;
    return m;
}

GeMatrix3d GeMatrix3d::rotation(double angleRad, const GeVector3d& axis, const GePoint3d& center) noexcept
{
    const std::optional<GeVector3d> kOpt = axis.tryNormalized();
    if (!kOpt)
    {
        return identity();
    }
    const GeVector3d& k = *kOpt;
    const double c = std::cos(angleRad);
    const double s = std::sin(angleRad);
    const double t = 1.0 - c;

    GeMatrix3d m;
    m.entry[0][0] = t * k.x * k.x + c;
    m.entry[0][1] = t * k.x * k.y - s * k.z;
    m.entry[0][2] = t * k.x * k.z + s * k.y;

    m.entry[1][0] = t * k.x * k.y + s * k.z;
    m.entry[1][1] = t * k.y * k.y + c;
    m.entry[1][2] = t * k.y * k.z - s * k.x;

    m.entry[2][0] = t * k.x * k.z - s * k.y;
    m.entry[2][1] = t * k.y * k.z + s * k.x;
    m.entry[2][2] = t * k.z * k.z + c;

    return aroundCenter(m, center);
}

GeMatrix3d GeMatrix3d::rotationZ(double angleRad, const GePoint3d& center) noexcept
{
    const double c = std::cos(angleRad);
    const double s = std::sin(angleRad);
    GeMatrix3d m;
    m.entry[0][0] = c;
    m.entry[0][1] = -s;
    m.entry[1][0] = s;
    m.entry[1][1] = c;
    return aroundCenter(m, center);
}

GeMatrix3d GeMatrix3d::scaling(double factor, const GePoint3d& center) noexcept
{
    return scaling(factor, factor, factor, center);
}

GeMatrix3d GeMatrix3d::scaling(double sx, double sy, double sz, const GePoint3d& center) noexcept
{
    GeMatrix3d m;
    m.entry[0][0] = sx;
    m.entry[1][1] = sy;
    m.entry[2][2] = sz;
    return aroundCenter(m, center);
}

GeMatrix3d GeMatrix3d::scaling(const GeVector3d& factors, const GePoint3d& center) noexcept
{
    return scaling(factors.x, factors.y, factors.z, center);
}

GeMatrix3d GeMatrix3d::mirroring(const GePlane& plane) noexcept
{
    const GeVector3d& n = plane.normal();
    const double d = n.dot(plane.origin().asVector());

    // Householder 反射：M = I - 2 * n * n^T, t = 2 * d * n
    GeMatrix3d m;
    m.entry[0][0] = 1.0 - 2.0 * n.x * n.x;
    m.entry[0][1] = -2.0 * n.x * n.y;
    m.entry[0][2] = -2.0 * n.x * n.z;
    m.entry[0][3] = 2.0 * d * n.x;

    m.entry[1][0] = -2.0 * n.y * n.x;
    m.entry[1][1] = 1.0 - 2.0 * n.y * n.y;
    m.entry[1][2] = -2.0 * n.y * n.z;
    m.entry[1][3] = 2.0 * d * n.y;

    m.entry[2][0] = -2.0 * n.z * n.x;
    m.entry[2][1] = -2.0 * n.z * n.y;
    m.entry[2][2] = 1.0 - 2.0 * n.z * n.z;
    m.entry[2][3] = 2.0 * d * n.z;

    return m;
}

GeMatrix3d GeMatrix3d::mirroring(const GePoint3d& p1,
                                 const GePoint3d& p2,
                                 const GeVector3d& planeNormal) noexcept
{
    const GeVector3d dir = p2 - p1;
    const GeVector3d mirrorNormal = planeNormal.cross(dir);
    const std::optional<GeVector3d> unitN = mirrorNormal.tryNormalized();
    if (!unitN)
    {
        return identity();
    }
    return mirroring(GePlane(p1, *unitN));
}

GeMatrix3d GeMatrix3d::mirroring(const GePoint3d& point) noexcept
{
    return scaling(-1.0, -1.0, -1.0, point);
}

GeMatrix3d GeMatrix3d::setCoordSystem(const GePoint3d& origin,
                                      const GeVector3d& xAxis,
                                      const GeVector3d& yAxis,
                                      const GeVector3d& zAxis) noexcept
{
    GeMatrix3d m;
    m.entry[0][0] = xAxis.x;
    m.entry[1][0] = xAxis.y;
    m.entry[2][0] = xAxis.z;

    m.entry[0][1] = yAxis.x;
    m.entry[1][1] = yAxis.y;
    m.entry[2][1] = yAxis.z;

    m.entry[0][2] = zAxis.x;
    m.entry[1][2] = zAxis.y;
    m.entry[2][2] = zAxis.z;

    m.entry[0][3] = origin.x;
    m.entry[1][3] = origin.y;
    m.entry[2][3] = origin.z;
    return m;
}

GeMatrix3d GeMatrix3d::alignCoordSys(const GePoint3d& fromOrigin,
                                     const GeVector3d& fromXAxis,
                                     const GeVector3d& fromYAxis,
                                     const GeVector3d& fromZAxis,
                                     const GePoint3d& toOrigin,
                                     const GeVector3d& toXAxis,
                                     const GeVector3d& toYAxis,
                                     const GeVector3d& toZAxis) noexcept
{
    const GeMatrix3d from = setCoordSystem(fromOrigin, fromXAxis, fromYAxis, fromZAxis);
    const GeMatrix3d to = setCoordSystem(toOrigin, toXAxis, toYAxis, toZAxis);
    const std::optional<GeMatrix3d> fromInv = from.tryInverse();
    if (!fromInv)
    {
        return identity();
    }
    return to * (*fromInv);
}

GeMatrix3d GeMatrix3d::planeToWorld(const GeVector3d& normal) noexcept
{
    GeVector3d xAxis, yAxis, zAxis;
    GeVector3d::arbitraryAxisBasis(normal, xAxis, yAxis, zAxis);
    return setCoordSystem(GePoint3d::kOrigin, xAxis, yAxis, zAxis);
}

GeMatrix3d GeMatrix3d::worldToPlane(const GeVector3d& normal) noexcept
{
    GeVector3d xAxis, yAxis, zAxis;
    GeVector3d::arbitraryAxisBasis(normal, xAxis, yAxis, zAxis);
    // 正交矩阵的逆等于转置
    GeMatrix3d m;
    m.entry[0][0] = xAxis.x;
    m.entry[0][1] = xAxis.y;
    m.entry[0][2] = xAxis.z;

    m.entry[1][0] = yAxis.x;
    m.entry[1][1] = yAxis.y;
    m.entry[1][2] = yAxis.z;

    m.entry[2][0] = zAxis.x;
    m.entry[2][1] = zAxis.y;
    m.entry[2][2] = zAxis.z;
    return m;
}

GeMatrix3d GeMatrix3d::planeToWorld(const GePlane& plane) noexcept
{
    GeVector3d xAxis, yAxis, zAxis;
    GeVector3d::arbitraryAxisBasis(plane.normal(), xAxis, yAxis, zAxis);
    return setCoordSystem(plane.origin(), xAxis, yAxis, zAxis);
}

GeMatrix3d GeMatrix3d::worldToPlane(const GePlane& plane) noexcept
{
    GeVector3d xAxis, yAxis, zAxis;
    GeVector3d::arbitraryAxisBasis(plane.normal(), xAxis, yAxis, zAxis);
    const GeVector3d o = plane.origin().asVector();
    GeMatrix3d m;
    m.entry[0][0] = xAxis.x;
    m.entry[0][1] = xAxis.y;
    m.entry[0][2] = xAxis.z;
    m.entry[0][3] = -xAxis.dot(o);

    m.entry[1][0] = yAxis.x;
    m.entry[1][1] = yAxis.y;
    m.entry[1][2] = yAxis.z;
    m.entry[1][3] = -yAxis.dot(o);

    m.entry[2][0] = zAxis.x;
    m.entry[2][1] = zAxis.y;
    m.entry[2][2] = zAxis.z;
    m.entry[2][3] = -zAxis.dot(o);
    return m;
}

GeMatrix3d GeMatrix3d::operator*(const GeMatrix3d& rhs) const noexcept
{
    GeMatrix3d out;
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            out.entry[r][c] = entry[r][0] * rhs.entry[0][c]
                              + entry[r][1] * rhs.entry[1][c]
                              + entry[r][2] * rhs.entry[2][c]
                              + entry[r][3] * rhs.entry[3][c];
        }
    }
    return out;
}

GeMatrix3d& GeMatrix3d::operator*=(const GeMatrix3d& rhs) noexcept
{
    *this = (*this) * rhs;
    return *this;
}

GePoint3d GeMatrix3d::transformPoint(const GePoint3d& pt) const noexcept
{
    const double px = entry[0][0] * pt.x + entry[0][1] * pt.y + entry[0][2] * pt.z + entry[0][3];
    const double py = entry[1][0] * pt.x + entry[1][1] * pt.y + entry[1][2] * pt.z + entry[1][3];
    const double pz = entry[2][0] * pt.x + entry[2][1] * pt.y + entry[2][2] * pt.z + entry[2][3];
    const double pw = entry[3][0] * pt.x + entry[3][1] * pt.y + entry[3][2] * pt.z + entry[3][3];
    if (pw != 1.0 && std::fabs(pw) > GeTol::defaultTol().equalVector)
    {
        const double invW = 1.0 / pw;
        return GePoint3d(px * invW, py * invW, pz * invW);
    }
    return GePoint3d(px, py, pz);
}

GeVector3d GeMatrix3d::transformVector(const GeVector3d& v) const noexcept
{
    return GeVector3d(
        entry[0][0] * v.x + entry[0][1] * v.y + entry[0][2] * v.z,
        entry[1][0] * v.x + entry[1][1] * v.y + entry[1][2] * v.z,
        entry[2][0] * v.x + entry[2][1] * v.y + entry[2][2] * v.z);
}

GeVector3d GeMatrix3d::transformNormal(const GeVector3d& n) const noexcept
{
    // 伴随矩阵转置（余子式矩阵）乘以法向：正比于 (A^{-1})^T * n
    // 这样在保持法向与变换后切向正交的同时无需显式求逆
    const GeVector3d c0(entry[0][0], entry[1][0], entry[2][0]);
    const GeVector3d c1(entry[0][1], entry[1][1], entry[2][1]);
    const GeVector3d c2(entry[0][2], entry[1][2], entry[2][2]);

    const GeVector3d r0 = c1.cross(c2);
    const GeVector3d r1 = c2.cross(c0);
    const GeVector3d r2 = c0.cross(c1);

    // 符号修正：det(A) < 0 时伴随矩阵与逆矩阵反号，维持右手系法向语义
    const double det = c0.dot(r0);
    const double sign = (det < 0.0) ? -1.0 : 1.0;

    GeVector3d res = (r0 * n.x + r1 * n.y + r2 * n.z) * sign;
    if (!res.normalize())
    {
        return GeVector3d::kZero;
    }
    return res;
}

double GeMatrix3d::determinant() const noexcept
{
    // 按第 0 行余子式展开
    double det = 0.0;
    for (int col = 0; col < 4; ++col)
    {
        double minor[3][3];
        for (int r = 1; r < 4; ++r)
        {
            int mc = 0;
            for (int c = 0; c < 4; ++c)
            {
                if (c == col)
                {
                    continue;
                }
                minor[r - 1][mc++] = entry[r][c];
            }
        }
        const double sign = (col % 2 == 0) ? 1.0 : -1.0;
        det += sign * entry[0][col] * det3(minor);
    }
    return det;
}

double GeMatrix3d::linearDeterminant() const noexcept
{
    const double m[3][3] = {
        {entry[0][0], entry[0][1], entry[0][2]},
        {entry[1][0], entry[1][1], entry[1][2]},
        {entry[2][0], entry[2][1], entry[2][2]},
    };
    return det3(m);
}

bool GeMatrix3d::isSingular(const GeTol& tol) const noexcept
{
    return std::fabs(determinant()) <= tol.equalVector * 1.0e-6;
}

std::optional<GeMatrix3d> GeMatrix3d::tryInverse(const GeTol& tol) const noexcept
{
    double aug[4][8];
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            aug[r][c] = entry[r][c];
            aug[r][c + 4] = (r == c) ? 1.0 : 0.0;
        }
    }

    // 列主元高斯-若尔当消元
    const double pivotTol = tol.equalVector * 1.0e-6;
    for (int col = 0; col < 4; ++col)
    {
        int pivotRow = col;
        double maxAbs = std::fabs(aug[col][col]);
        for (int r = col + 1; r < 4; ++r)
        {
            const double val = std::fabs(aug[r][col]);
            if (val > maxAbs)
            {
                maxAbs = val;
                pivotRow = r;
            }
        }
        if (maxAbs <= pivotTol)
        {
            return std::nullopt;
        }
        if (pivotRow != col)
        {
            for (int c = 0; c < 8; ++c)
            {
                std::swap(aug[col][c], aug[pivotRow][c]);
            }
        }
        const double invPivot = 1.0 / aug[col][col];
        for (int c = 0; c < 8; ++c)
        {
            aug[col][c] *= invPivot;
        }
        for (int r = 0; r < 4; ++r)
        {
            if (r == col)
            {
                continue;
            }
            const double factor = aug[r][col];
            if (factor == 0.0)
            {
                continue;
            }
            for (int c = 0; c < 8; ++c)
            {
                aug[r][c] -= factor * aug[col][c];
            }
        }
    }

    GeMatrix3d inv;
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            inv.entry[r][c] = aug[r][c + 4];
        }
    }
    return inv;
}

GeMatrix3d GeMatrix3d::inverse(const GeTol& tol) const noexcept
{
    return tryInverse(tol).value_or(identity());
}

GeMatrix3d GeMatrix3d::transpose() const noexcept
{
    GeMatrix3d t;
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            t.entry[r][c] = entry[c][r];
        }
    }
    return t;
}

void GeMatrix3d::getCoordSystem(GePoint3d& outOrigin,
                                GeVector3d& outXAxis,
                                GeVector3d& outYAxis,
                                GeVector3d& outZAxis) const noexcept
{
    outOrigin = GePoint3d(entry[0][3], entry[1][3], entry[2][3]);
    outXAxis = GeVector3d(entry[0][0], entry[1][0], entry[2][0]);
    outYAxis = GeVector3d(entry[0][1], entry[1][1], entry[2][1]);
    outZAxis = GeVector3d(entry[0][2], entry[1][2], entry[2][2]);
}

bool GeMatrix3d::isIdentity(const GeTol& tol) const noexcept
{
    return isEqualTo(identity(), tol);
}

bool GeMatrix3d::isAffine(const GeTol& tol) const noexcept
{
    return std::fabs(entry[3][0]) <= tol.equalVector
        && std::fabs(entry[3][1]) <= tol.equalVector
        && std::fabs(entry[3][2]) <= tol.equalVector
        && std::fabs(entry[3][3] - 1.0) <= tol.equalVector;
}

bool GeMatrix3d::hasMirroring(const GeTol& tol) const noexcept
{
    return linearDeterminant() < -tol.equalVector * 1.0e-6;
}

bool GeMatrix3d::isEqualTo(const GeMatrix3d& other, const GeTol& tol) const noexcept
{
    for (int r = 0; r < 4; ++r)
    {
        for (int c = 0; c < 4; ++c)
        {
            if (std::fabs(entry[r][c] - other.entry[r][c]) > tol.equalPoint)
            {
                return false;
            }
        }
    }
    return true;
}

bool GeMatrix3d::isScaledOrtho(const GeTol& tol) const noexcept
{
    if (!isAffine(tol))
    {
        return false;
    }
    const GeVector3d c0(entry[0][0], entry[1][0], entry[2][0]);
    const GeVector3d c1(entry[0][1], entry[1][1], entry[2][1]);
    const GeVector3d c2(entry[0][2], entry[1][2], entry[2][2]);
    const double l0 = c0.length();
    const double l1 = c1.length();
    const double l2 = c2.length();
    if (l0 <= tol.equalVector || l1 <= tol.equalVector || l2 <= tol.equalVector)
    {
        return false;
    }
    const double orthoTol = (std::max)(tol.equalVector, 1.0e-9);
    return std::fabs(c0.dot(c1)) <= orthoTol * l0 * l1
        && std::fabs(c0.dot(c2)) <= orthoTol * l0 * l2
        && std::fabs(c1.dot(c2)) <= orthoTol * l1 * l2;
}

bool GeMatrix3d::isUniScaledOrtho(double* outScale, const GeTol& tol) const noexcept
{
    if (!isScaledOrtho(tol))
    {
        return false;
    }
    const GeVector3d c0(entry[0][0], entry[1][0], entry[2][0]);
    const GeVector3d c1(entry[0][1], entry[1][1], entry[2][1]);
    const GeVector3d c2(entry[0][2], entry[1][2], entry[2][2]);
    const double l0 = c0.length();
    const double l1 = c1.length();
    const double l2 = c2.length();
    const double scaleTol = (std::max)(tol.equalVector, 1.0e-9) * (std::max)({1.0, l0, l1, l2});
    if (std::fabs(l0 - l1) > scaleTol || std::fabs(l0 - l2) > scaleTol)
    {
        return false;
    }
    if (outScale)
    {
        *outScale = (l0 + l1 + l2) / 3.0;
    }
    return true;
}

bool GeMatrix3d::isSimilarity(double* outScale, const GeTol& tol) const noexcept
{
    return isUniScaledOrtho(outScale, tol);
}

bool GeMatrix3d::isPlanarSimilarity(const GeVector3d& planeNormal,
                                    double* outScale,
                                    const GeTol& tol) const noexcept
{
    if (!isAffine(tol))
    {
        return false;
    }
    GeVector3d u, v, w;
    GeVector3d::arbitraryAxisBasis(planeNormal, u, v, w);
    const GeVector3d tu = transformVector(u);
    const GeVector3d tv = transformVector(v);
    const double lu = tu.length();
    const double lv = tv.length();
    if (lu <= tol.equalVector || lv <= tol.equalVector)
    {
        return false;
    }
    const double orthoTol = (std::max)(tol.equalVector, 1.0e-9);
    if (std::fabs(tu.dot(tv)) > orthoTol * lu * lv)
    {
        return false;
    }
    const double scaleTol = orthoTol * (std::max)({1.0, lu, lv});
    if (std::fabs(lu - lv) > scaleTol)
    {
        return false;
    }
    if (outScale)
    {
        *outScale = 0.5 * (lu + lv);
    }
    return true;
}

std::optional<GeAffineDecomp> GeMatrix3d::decomposeAffine(const GeTol& tol) const noexcept
{
    if (!isAffine(tol))
    {
        return std::nullopt;
    }
    const double det = linearDeterminant();
    if (std::fabs(det) <= tol.equalVector * 1.0e-9)
    {
        return std::nullopt;
    }

    GeAffineDecomp d;
    d.translation = translationPart();

    const GeVector3d col0(entry[0][0], entry[1][0], entry[2][0]);
    const GeVector3d col1(entry[0][1], entry[1][1], entry[2][1]);
    const GeVector3d col2(entry[0][2], entry[1][2], entry[2][2]);

    // Gram-Schmidt QR 分解：A = Q * R（R 上三角，对角线为正缩放）
    double sx = col0.length();
    if (sx <= tol.equalVector * 1.0e-6)
    {
        return std::nullopt;
    }
    GeVector3d q0 = col0 / sx;

    const double r01 = q0.dot(col1);
    GeVector3d u1 = col1 - q0 * r01;
    const double sy = u1.length();
    if (sy <= tol.equalVector * 1.0e-6)
    {
        return std::nullopt;
    }
    GeVector3d q1 = u1 / sy;

    const double r02 = q0.dot(col2);
    const double r12 = q1.dot(col2);
    GeVector3d u2 = col2 - q0 * r02 - q1 * r12;
    const double sz = u2.length();
    if (sz <= tol.equalVector * 1.0e-6)
    {
        return std::nullopt;
    }
    GeVector3d q2 = u2 / sz;

    // 错切系数按对应列缩放归一化，使 R = Shear * diag(scale)
    d.shearXY = r01 / sy;
    d.shearXZ = r02 / sz;
    d.shearYZ = r12 / sz;
    d.scale = GeVector3d(sx, sy, sz);

    // 若 det(Q) < 0，翻转第 0 列并取反 sx，使 rotation 严格保持 det = +1
    // 注意：A = q0*r00 + q1*r01 + ...，翻转 q0 时需同步翻转 r01 与 r02 保持重构精确一致
    if (q0.cross(q1).dot(q2) < 0.0)
    {
        q0 = -q0;
        d.scale.x = -d.scale.x;
        d.shearXY = -d.shearXY;
        d.shearXZ = -d.shearXZ;
        d.hasReflection = true;
    }

    const double shearTol = (std::max)(tol.equalVector, 1.0e-9);
    d.hasShear = std::fabs(d.shearXY) > shearTol
              || std::fabs(d.shearXZ) > shearTol
              || std::fabs(d.shearYZ) > shearTol;

    d.rotation[0][0] = q0.x;
    d.rotation[1][0] = q0.y;
    d.rotation[2][0] = q0.z;

    d.rotation[0][1] = q1.x;
    d.rotation[1][1] = q1.y;
    d.rotation[2][1] = q1.z;

    d.rotation[0][2] = q2.x;
    d.rotation[1][2] = q2.y;
    d.rotation[2][2] = q2.z;

    return d;
}
