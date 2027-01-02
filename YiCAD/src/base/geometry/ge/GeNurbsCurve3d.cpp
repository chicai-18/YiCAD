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

/// @file GeNurbsCurve3d.cpp
/// @brief 3D 纯值非均匀有理 B 样条曲线实现（Piegl & Tiller 算法）

#include "GeNurbsCurve3d.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "GeMatrix3d.h"

namespace
{
constexpr std::array<double, 8> kGL8Nodes = {
    -0.96028985649753623168, -0.79666647741362673959,
    -0.52553240991632898582, -0.18343464249564980494,
     0.18343464249564980494,  0.52553240991632898582,
     0.79666647741362673959,  0.96028985649753623168,
};

constexpr std::array<double, 8> kGL8Weights = {
    0.10122853629037625915, 0.22238103445337447054,
    0.31370664587788728734, 0.36268378337836198297,
    0.36268378337836198297, 0.31370664587788728734,
    0.22238103445337447054, 0.10122853629037625915,
};

/// @brief 组合数 C(n, k)
double binomial(int n, int k) noexcept
{
    if (k < 0 || k > n)
    {
        return 0.0;
    }
    if (k == 0 || k == n)
    {
        return 1.0;
    }
    double res = 1.0;
    const int kk = (std::min)(k, n - k);
    for (int i = 1; i <= kk; ++i)
    {
        res *= static_cast<double>(n - kk + i) / static_cast<double>(i);
    }
    return res;
}
} // namespace

GeNurbsCurve3d::GeNurbsCurve3d(int degree,
                               std::vector<GePoint3d> controlPoints,
                               std::vector<double> knots,
                               std::vector<double> weights,
                               bool closed)
    : m_degree(degree)
    , m_controlPoints(std::move(controlPoints))
    , m_knots(std::move(knots))
    , m_weights(std::move(weights))
    , m_closed(closed)
{
}

GeNurbsCurve3d GeNurbsCurve3d::makeClampedUniform(int degree,
                                                  const std::vector<GePoint3d>& controlPoints,
                                                  const std::vector<double>& weights)
{
    const int n = static_cast<int>(controlPoints.size()) - 1;
    if (degree < 1 || n < degree)
    {
        return GeNurbsCurve3d{};
    }
    const int m = n + degree + 1;
    std::vector<double> knots(static_cast<std::size_t>(m + 1), 0.0);
    const int interior = n - degree;
    for (int i = degree + 1; i <= n; ++i)
    {
        knots[static_cast<std::size_t>(i)] = static_cast<double>(i - degree) / static_cast<double>(interior + 1);
    }
    for (int i = n + 1; i <= m; ++i)
    {
        knots[static_cast<std::size_t>(i)] = 1.0;
    }
    return GeNurbsCurve3d(degree, controlPoints, std::move(knots), weights, false);
}

bool GeNurbsCurve3d::isValid() const noexcept
{
    if (m_degree < 1)
    {
        return false;
    }
    const int nCtrl = static_cast<int>(m_controlPoints.size());
    if (nCtrl < m_degree + 1)
    {
        return false;
    }
    if (static_cast<int>(m_knots.size()) < nCtrl + m_degree + 1)
    {
        return false;
    }
    if (!m_weights.empty() && m_weights.size() != m_controlPoints.size())
    {
        return false;
    }
    const double t0 = m_knots[static_cast<std::size_t>(m_degree)];
    const double t1 = m_knots[static_cast<std::size_t>(nCtrl)];
    return t1 > t0;
}

bool GeNurbsCurve3d::domain(double& outT0, double& outT1) const noexcept
{
    if (!isValid())
    {
        return false;
    }
    outT0 = m_knots[static_cast<std::size_t>(m_degree)];
    outT1 = m_knots[m_controlPoints.size()];
    return true;
}

double GeNurbsCurve3d::startParam() const noexcept
{
    double t0 = 0.0, t1 = 0.0;
    domain(t0, t1);
    return t0;
}

double GeNurbsCurve3d::endParam() const noexcept
{
    double t0 = 0.0, t1 = 0.0;
    domain(t0, t1);
    return t1;
}

int GeNurbsCurve3d::findSpan(double t) const noexcept
{
    // Piegl & Tiller 算法 A2.1
    const int n = static_cast<int>(m_controlPoints.size()) - 1;
    const int p = m_degree;
    if (t >= m_knots[static_cast<std::size_t>(n + 1)])
    {
        return n;
    }
    if (t <= m_knots[static_cast<std::size_t>(p)])
    {
        return p;
    }
    int low = p;
    int high = n + 1;
    int mid = (low + high) / 2;
    while (t < m_knots[static_cast<std::size_t>(mid)] || t >= m_knots[static_cast<std::size_t>(mid + 1)])
    {
        if (t < m_knots[static_cast<std::size_t>(mid)])
        {
            high = mid;
        }
        else
        {
            low = mid;
        }
        mid = (low + high) / 2;
    }
    return mid;
}

void GeNurbsCurve3d::computeBasisFuns(int span, double t, std::vector<double>& N) const
{
    // Piegl & Tiller 算法 A2.2
    const int p = m_degree;
    N.assign(static_cast<std::size_t>(p + 1), 0.0);
    std::vector<double> left(static_cast<std::size_t>(p + 1), 0.0);
    std::vector<double> right(static_cast<std::size_t>(p + 1), 0.0);

    N[0] = 1.0;
    for (int j = 1; j <= p; ++j)
    {
        left[static_cast<std::size_t>(j)] = t - m_knots[static_cast<std::size_t>(span + 1 - j)];
        right[static_cast<std::size_t>(j)] = m_knots[static_cast<std::size_t>(span + j)] - t;
        double saved = 0.0;
        for (int r = 0; r < j; ++r)
        {
            const double denom = right[static_cast<std::size_t>(r + 1)] + left[static_cast<std::size_t>(j - r)];
            const double temp = (denom != 0.0) ? (N[static_cast<std::size_t>(r)] / denom) : 0.0;
            N[static_cast<std::size_t>(r)] = saved + right[static_cast<std::size_t>(r + 1)] * temp;
            saved = left[static_cast<std::size_t>(j - r)] * temp;
        }
        N[static_cast<std::size_t>(j)] = saved;
    }
}

void GeNurbsCurve3d::computeBasisDerivs(int span, double t, int order, std::vector<std::vector<double>>& ders) const
{
    // Piegl & Tiller 算法 A2.3
    const int p = m_degree;
    const int du = (std::min)(order, p);
    ders.assign(static_cast<std::size_t>(order + 1), std::vector<double>(static_cast<std::size_t>(p + 1), 0.0));

    std::vector<std::vector<double>> ndu(static_cast<std::size_t>(p + 1), std::vector<double>(static_cast<std::size_t>(p + 1), 0.0));
    std::vector<double> left(static_cast<std::size_t>(p + 1), 0.0);
    std::vector<double> right(static_cast<std::size_t>(p + 1), 0.0);

    ndu[0][0] = 1.0;
    for (int j = 1; j <= p; ++j)
    {
        left[static_cast<std::size_t>(j)] = t - m_knots[static_cast<std::size_t>(span + 1 - j)];
        right[static_cast<std::size_t>(j)] = m_knots[static_cast<std::size_t>(span + j)] - t;
        double saved = 0.0;
        for (int r = 0; r < j; ++r)
        {
            const double denom = right[static_cast<std::size_t>(r + 1)] + left[static_cast<std::size_t>(j - r)];
            ndu[static_cast<std::size_t>(j)][static_cast<std::size_t>(r)] = denom;
            const double temp = (denom != 0.0) ? (ndu[static_cast<std::size_t>(r)][static_cast<std::size_t>(j - 1)] / denom) : 0.0;
            ndu[static_cast<std::size_t>(r)][static_cast<std::size_t>(j)] = saved + right[static_cast<std::size_t>(r + 1)] * temp;
            saved = left[static_cast<std::size_t>(j - r)] * temp;
        }
        ndu[static_cast<std::size_t>(j)][static_cast<std::size_t>(j)] = saved;
    }

    for (int j = 0; j <= p; ++j)
    {
        ders[0][static_cast<std::size_t>(j)] = ndu[static_cast<std::size_t>(j)][static_cast<std::size_t>(p)];
    }

    std::vector<std::vector<double>> a(2, std::vector<double>(static_cast<std::size_t>(p + 1), 0.0));
    for (int r = 0; r <= p; ++r)
    {
        int s1 = 0;
        int s2 = 1;
        a[0][0] = 1.0;
        for (int k = 1; k <= du; ++k)
        {
            double d = 0.0;
            const int rk = r - k;
            const int pk = p - k;
            if (r >= k)
            {
                const double denom = ndu[static_cast<std::size_t>(pk + 1)][static_cast<std::size_t>(rk)];
                a[static_cast<std::size_t>(s2)][0] = (denom != 0.0) ? (a[static_cast<std::size_t>(s1)][0] / denom) : 0.0;
                d = a[static_cast<std::size_t>(s2)][0] * ndu[static_cast<std::size_t>(rk)][static_cast<std::size_t>(pk)];
            }
            const int j1 = (rk >= -1) ? 1 : -rk;
            const int j2 = (r - 1 <= pk) ? (k - 1) : (p - r);
            for (int j = j1; j <= j2; ++j)
            {
                const double denom = ndu[static_cast<std::size_t>(pk + 1)][static_cast<std::size_t>(rk + j)];
                a[static_cast<std::size_t>(s2)][static_cast<std::size_t>(j)] =
                    (denom != 0.0)
                        ? ((a[static_cast<std::size_t>(s1)][static_cast<std::size_t>(j)]
                            - a[static_cast<std::size_t>(s1)][static_cast<std::size_t>(j - 1)]) / denom)
                        : 0.0;
                d += a[static_cast<std::size_t>(s2)][static_cast<std::size_t>(j)]
                     * ndu[static_cast<std::size_t>(rk + j)][static_cast<std::size_t>(pk)];
            }
            if (r <= pk)
            {
                const double denom = ndu[static_cast<std::size_t>(pk + 1)][static_cast<std::size_t>(r)];
                a[static_cast<std::size_t>(s2)][static_cast<std::size_t>(k)] =
                    (denom != 0.0) ? (-a[static_cast<std::size_t>(s1)][static_cast<std::size_t>(k - 1)] / denom) : 0.0;
                d += a[static_cast<std::size_t>(s2)][static_cast<std::size_t>(k)]
                     * ndu[static_cast<std::size_t>(r)][static_cast<std::size_t>(pk)];
            }
            ders[static_cast<std::size_t>(k)][static_cast<std::size_t>(r)] = d;
            std::swap(s1, s2);
        }
    }

    double factor = static_cast<double>(p);
    for (int k = 1; k <= du; ++k)
    {
        for (int j = 0; j <= p; ++j)
        {
            ders[static_cast<std::size_t>(k)][static_cast<std::size_t>(j)] *= factor;
        }
        factor *= static_cast<double>(p - k);
    }
}

GePoint3d GeNurbsCurve3d::pointAtParam(double t) const
{
    double t0 = 0.0, t1 = 0.0;
    if (!domain(t0, t1))
    {
        return GePoint3d::kOrigin;
    }
    t = std::clamp(t, t0, t1);
    const int span = findSpan(t);
    std::vector<double> N;
    computeBasisFuns(span, t, N);

    GeVector3d num = GeVector3d::kZero;
    double den = 0.0;
    const bool rat = isRational();
    for (int j = 0; j <= m_degree; ++j)
    {
        const std::size_t idx = static_cast<std::size_t>(span - m_degree + j);
        const double w = rat ? m_weights[idx] : 1.0;
        const double basisW = N[static_cast<std::size_t>(j)] * w;
        num += m_controlPoints[idx].asVector() * basisW;
        den += basisW;
    }
    if (rat && std::fabs(den) > 1.0e-15)
    {
        num /= den;
    }
    return GePoint3d::fromVector(num);
}

GeVector3d GeNurbsCurve3d::firstDeriv(double t) const
{
    return derivative(t, 1);
}

GeVector3d GeNurbsCurve3d::derivative(double t, int order) const
{
    if (order < 0)
    {
        return GeVector3d::kZero;
    }
    double t0 = 0.0, t1 = 0.0;
    if (!domain(t0, t1))
    {
        return GeVector3d::kZero;
    }
    t = std::clamp(t, t0, t1);
    const int span = findSpan(t);
    std::vector<std::vector<double>> ders;
    computeBasisDerivs(span, t, order, ders);

    const bool rat = isRational();
    if (!rat)
    {
        GeVector3d res = GeVector3d::kZero;
        for (int j = 0; j <= m_degree; ++j)
        {
            const std::size_t idx = static_cast<std::size_t>(span - m_degree + j);
            res += m_controlPoints[idx].asVector() * ders[static_cast<std::size_t>(order)][static_cast<std::size_t>(j)];
        }
        return res;
    }

    // 有理曲线高阶导数递推（Piegl & Tiller 算法 A4.2）
    std::vector<GeVector3d> A(static_cast<std::size_t>(order + 1), GeVector3d::kZero);
    std::vector<double> W(static_cast<std::size_t>(order + 1), 0.0);
    for (int k = 0; k <= order; ++k)
    {
        for (int j = 0; j <= m_degree; ++j)
        {
            const std::size_t idx = static_cast<std::size_t>(span - m_degree + j);
            const double bw = ders[static_cast<std::size_t>(k)][static_cast<std::size_t>(j)] * m_weights[idx];
            A[static_cast<std::size_t>(k)] += m_controlPoints[idx].asVector() * bw;
            W[static_cast<std::size_t>(k)] += bw;
        }
    }
    if (std::fabs(W[0]) <= 1.0e-15)
    {
        return GeVector3d::kZero;
    }
    std::vector<GeVector3d> C(static_cast<std::size_t>(order + 1), GeVector3d::kZero);
    for (int k = 0; k <= order; ++k)
    {
        GeVector3d v = A[static_cast<std::size_t>(k)];
        for (int i = 1; i <= k; ++i)
        {
            v -= C[static_cast<std::size_t>(k - i)] * (binomial(k, i) * W[static_cast<std::size_t>(i)]);
        }
        C[static_cast<std::size_t>(k)] = v / W[0];
    }
    return C[static_cast<std::size_t>(order)];
}

GePoint3d GeNurbsCurve3d::startPoint() const
{
    return pointAtParam(startParam());
}

GePoint3d GeNurbsCurve3d::endPoint() const
{
    return pointAtParam(endParam());
}

double GeNurbsCurve3d::length() const
{
    double t0 = 0.0, t1 = 0.0;
    if (!domain(t0, t1))
    {
        return 0.0;
    }
    double total = 0.0;
    const std::size_t lastSpan = m_controlPoints.size();
    for (std::size_t i = static_cast<std::size_t>(m_degree); i < lastSpan; ++i)
    {
        const double a = m_knots[i];
        const double b = m_knots[i + 1];
        if (b - a <= 1.0e-15)
        {
            continue;
        }
        const double half = 0.5 * (b - a);
        const double mid = 0.5 * (a + b);
        double segSum = 0.0;
        for (int g = 0; g < 8; ++g)
        {
            const double t = mid + half * kGL8Nodes[static_cast<std::size_t>(g)];
            segSum += kGL8Weights[static_cast<std::size_t>(g)] * firstDeriv(t).length();
        }
        total += half * segSum;
    }
    return total;
}

void GeNurbsCurve3d::sampleAdaptive(double t0, const GePoint3d& p0, double t1, const GePoint3d& p1,
                                    double chordTol, int depth, std::vector<GePoint3d>& outPts) const
{
    if (depth >= 12)
    {
        outPts.push_back(p1);
        return;
    }
    const double tm = 0.5 * (t0 + t1);
    const GePoint3d pm = pointAtParam(tm);
    const GeVector3d chord = p1 - p0;
    const double chordLen = chord.length();
    double sag = 0.0;
    if (chordLen > 1.0e-15)
    {
        sag = (pm - p0).cross(chord).length() / chordLen;
    }
    else
    {
        sag = pm.distanceTo(p0);
    }
    if (sag <= chordTol)
    {
        outPts.push_back(p1);
        return;
    }
    sampleAdaptive(t0, p0, tm, pm, chordTol, depth + 1, outPts);
    sampleAdaptive(tm, pm, t1, p1, chordTol, depth + 1, outPts);
}

void GeNurbsCurve3d::sample(std::vector<GePoint3d>& outPts, double chordTol) const
{
    double t0 = 0.0, t1 = 0.0;
    if (!domain(t0, t1))
    {
        return;
    }
    const double tol = (std::max)(chordTol, 1.0e-8);
    if (m_degree == 1)
    {
        for (const GePoint3d& p : m_controlPoints)
        {
            outPts.push_back(p);
        }
        return;
    }

    GePoint3d prev = pointAtParam(t0);
    outPts.push_back(prev);
    const std::size_t lastSpan = m_controlPoints.size();
    const int initSub = (std::max)(2, m_degree * 2);
    for (std::size_t i = static_cast<std::size_t>(m_degree); i < lastSpan; ++i)
    {
        const double a = m_knots[i];
        const double b = m_knots[i + 1];
        if (b - a <= 1.0e-15)
        {
            continue;
        }
        for (int s = 1; s <= initSub; ++s)
        {
            const double ta = a + (b - a) * (static_cast<double>(s - 1) / initSub);
            const double tb = a + (b - a) * (static_cast<double>(s) / initSub);
            const GePoint3d pb = pointAtParam(tb);
            sampleAdaptive(ta, prev, tb, pb, tol, 0, outPts);
            prev = pb;
        }
    }
}

GePoint3d GeNurbsCurve3d::closestPointTo(const GePoint3d& pt, double* outParam) const
{
    double t0 = 0.0, t1 = 0.0;
    if (!domain(t0, t1))
    {
        if (outParam)
        {
            *outParam = 0.0;
        }
        return GePoint3d::kOrigin;
    }

    double bestT = t0;
    double bestDistSq = pointAtParam(t0).distanceSqTo(pt);

    const std::size_t lastSpan = m_controlPoints.size();
    const int spanSamples = (std::max)(8, m_degree * 4);
    for (std::size_t i = static_cast<std::size_t>(m_degree); i < lastSpan; ++i)
    {
        const double a = m_knots[i];
        const double b = m_knots[i + 1];
        if (b - a <= 1.0e-15)
        {
            continue;
        }
        for (int s = 0; s <= spanSamples; ++s)
        {
            const double t = a + (b - a) * (static_cast<double>(s) / spanSamples);
            const double dSq = pointAtParam(t).distanceSqTo(pt);
            if (dSq < bestDistSq)
            {
                bestDistSq = dSq;
                bestT = t;
            }
        }
    }

    // 阻尼 Newton 精化
    double t = bestT;
    const double spanRange = t1 - t0;
    for (int iter = 0; iter < 24; ++iter)
    {
        const GePoint3d p = pointAtParam(t);
        const GeVector3d d1 = firstDeriv(t);
        const GeVector3d d2 = derivative(t, 2);
        const GeVector3d diff = p - pt;
        const double g = diff.dot(d1);
        const double h = d1.dot(d1) + diff.dot(d2);
        if (std::fabs(g) < 1.0e-13)
        {
            break;
        }
        double step = (h > 1.0e-12) ? (-g / h) : (-(g > 0.0 ? 1.0 : -1.0) * 0.01 * spanRange);
        step = std::clamp(step, -0.1 * spanRange, 0.1 * spanRange);
        double nextT = std::clamp(t + step, t0, t1);
        double alpha = 1.0;
        const double curD = diff.lengthSq();
        while (alpha > 1.0e-4 && pointAtParam(nextT).distanceSqTo(pt) > curD)
        {
            alpha *= 0.5;
            nextT = std::clamp(t + step * alpha, t0, t1);
        }
        const double delta = std::fabs(nextT - t);
        t = nextT;
        if (delta < 1.0e-12 * (std::max)(1.0, spanRange))
        {
            break;
        }
    }

    const double refinedD = pointAtParam(t).distanceSqTo(pt);
    if (refinedD < bestDistSq)
    {
        bestT = t;
    }
    if (outParam)
    {
        *outParam = bestT;
    }
    return pointAtParam(bestT);
}

double GeNurbsCurve3d::distanceTo(const GePoint3d& pt) const
{
    return closestPointTo(pt).distanceTo(pt);
}

bool GeNurbsCurve3d::isOn(const GePoint3d& pt, const GeTol& tol) const
{
    return distanceTo(pt) <= tol.equalPoint;
}

GeBox3d GeNurbsCurve3d::controlPolygonBox() const noexcept
{
    GeBox3d box;
    for (const GePoint3d& p : m_controlPoints)
    {
        box.addPoint(p);
    }
    return box;
}

GeBox3d GeNurbsCurve3d::boundingBox(double chordTol) const
{
    std::vector<GePoint3d> pts;
    sample(pts, chordTol);
    GeBox3d box;
    for (const GePoint3d& p : pts)
    {
        box.addPoint(p);
    }
    return box;
}

GeNurbsCurve3d GeNurbsCurve3d::transformBy(const GeMatrix3d& xform) const
{
    std::vector<GePoint3d> newCtrl;
    newCtrl.reserve(m_controlPoints.size());
    for (const GePoint3d& p : m_controlPoints)
    {
        newCtrl.push_back(xform.transformPoint(p));
    }
    return GeNurbsCurve3d(m_degree, std::move(newCtrl), m_knots, m_weights, m_closed);
}
