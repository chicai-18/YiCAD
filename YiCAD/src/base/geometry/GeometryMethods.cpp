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

/// @file GeometryMethods.cpp
/// @brief 计算几何方法工具类实现（基于 GePoint3d / GeVector3d）

#include "GeometryMethods.h"

#include <cassert>
#include <cmath>

#include "Datamodel.h"
#include "Math2d.h"

constexpr double COORD_TOLERANCE = 1e-8;  ///< 坐标比较容差
constexpr int MIN_POINTS_FOR_POLYGON = 3; ///< 多边形最少点数
constexpr double MIN_X_INIT = 1e10;       ///< 最小X初始值

bool GeometryMethods::isPtsClockwise(const std::vector<GePoint3d>& polyPts)
{
    if (polyPts.size() < MIN_POINTS_FOR_POLYGON)
    {
        return false;
    }
    int minIdx = -1;
    double minX = MIN_X_INIT;
    for (size_t i = 0; i < polyPts.size(); i++)
    {
        const GePoint3d& curPt = polyPts.at(i);
        if (curPt.x < minX)
        {
            minX = curPt.x;
            minIdx = static_cast<int>(i);
        }
    }

    int preIdx = -1;
    int postIdx = -1;
    if (minIdx == static_cast<int>(polyPts.size()) - 1)
    {
        preIdx = minIdx - 1;
        postIdx = 0;
    }
    else if (minIdx == 0)
    {
        preIdx = static_cast<int>(polyPts.size()) - 1;
        postIdx = minIdx + 1;
    }
    else
    {
        preIdx = minIdx - 1;
        postIdx = minIdx + 1;
    }

    const GeVector3d preVec = polyPts.at(minIdx) - polyPts.at(preIdx);
    const GeVector3d postVec = polyPts.at(postIdx) - polyPts.at(minIdx);
    const GeVector3d crossProduct = preVec.cross(postVec);
    return crossProduct.z <= 0.0;
}

bool GeometryMethods::isPtInside(const std::vector<GePoint3d>& polyPts, const GePoint3d& pt)
{
    int intersectNum = 0;
    if (polyPts.empty())
    {
        return false;
    }

    for (int i = 0; i < static_cast<int>(polyPts.size()) - 1; i++)
    {
        if (isXRayCrossLine(polyPts.at(i), polyPts.at(i + 1), pt))
        {
            intersectNum++;
        }
    }
    if (isXRayCrossLine(polyPts.back(), polyPts.front(), pt))
    {
        intersectNum++;
    }

    return (intersectNum % 2) == 1;
}

int GeometryMethods::toLeftTest(const GePoint3d& lineStart, const GePoint3d& lineEnd, const GePoint3d& testPt)
{
    const GeVector3d vecLine = lineEnd - lineStart;
    const GeVector3d testVec = testPt - lineStart;
    const double crossZ = vecLine.x * testVec.y - vecLine.y * testVec.x;
    if (std::abs(crossZ) < COORD_TOLERANCE)
    {
        return 0;
    }
    return crossZ > 0 ? 1 : -1;
}

std::optional<GePoint3d> GeometryMethods::getIntersectionOfTwoSegment(const GePoint3d& line1Start,
                                                                      const GePoint3d& line1End,
                                                                      const GePoint3d& line2Start,
                                                                      const GePoint3d& line2End)
{
    const int start1Side = toLeftTest(line2Start, line2End, line1Start);
    const int end1Side = toLeftTest(line2Start, line2End, line1End);
    const int start2Side = toLeftTest(line1Start, line1End, line2Start);
    const int end2Side = toLeftTest(line1Start, line1End, line2End);
    const bool isOnExt = (start2Side == 0 && end2Side == 0);
    double dotProduct = 0.0;

    const bool ssCoincide = std::abs(line1Start.x - line2Start.x) < COORD_TOLERANCE &&
                            std::abs(line1Start.y - line2Start.y) < COORD_TOLERANCE;
    const bool seCoincide = std::abs(line1Start.x - line2End.x) < COORD_TOLERANCE &&
                            std::abs(line1Start.y - line2End.y) < COORD_TOLERANCE;
    const bool esCoincide = std::abs(line1End.x - line2Start.x) < COORD_TOLERANCE &&
                            std::abs(line1End.y - line2Start.y) < COORD_TOLERANCE;
    const bool eeCoincide = std::abs(line1End.x - line2End.x) < COORD_TOLERANCE &&
                            std::abs(line1End.y - line2End.y) < COORD_TOLERANCE;

    if (isOnExt)
    {
        if ((ssCoincide || seCoincide) && (esCoincide || eeCoincide))
        {
            return std::nullopt;
        }
        else if (ssCoincide || seCoincide)
        {
            dotProduct = ssCoincide
                ? (line1End - line1Start).dot(line2End - line2Start)
                : (line1End - line1Start).dot(line2Start - line2End);
            if (isOnExt && dotProduct > 0)
            {
                return std::nullopt;
            }
            return line1Start;
        }
        else if (esCoincide || eeCoincide)
        {
            dotProduct = esCoincide
                ? (line1Start - line1End).dot(line2End - line2Start)
                : (line1Start - line1End).dot(line2Start - line2End);
            if (isOnExt && dotProduct > 0)
            {
                return std::nullopt;
            }
            return line1End;
        }
        return std::nullopt;
    }

    if (start1Side * end1Side <= 0 && start2Side * end2Side <= 0)
    {
        return getIntersectionOfTwoLinePrivate(line1Start, line1End, line2Start, line2End);
    }
    return std::nullopt;
}

std::optional<GePoint3d> GeometryMethods::getIntersectionOfTwoLine(const GePoint3d& line1Start,
                                                                   const GePoint3d& line1End,
                                                                   const GePoint3d& line2Start,
                                                                   const GePoint3d& line2End)
{
    if (isTwoVectorParallel(line1End - line1Start, line2End - line2Start))
    {
        return std::nullopt;
    }
    return getIntersectionOfTwoLinePrivate(line1Start, line1End, line2Start, line2End);
}

bool GeometryMethods::isTwoVectorParallel(const GeVector3d& vec1, const GeVector3d& vec2)
{
    const GeVector3d crossP = vec1.cross(vec2);
    return std::abs(crossP.z) < COORD_TOLERANCE;
}

std::optional<GeVector3d> GeometryMethods::getPerpendicularNormalizeVector(const GePoint3d& v1, const GePoint3d& v2)
{
    if (std::abs(v1.x - v2.x) < COORD_TOLERANCE && std::abs(v1.y - v2.y) < COORD_TOLERANCE)
    {
        return std::nullopt;
    }
    else if (std::abs(v1.x - v2.x) < COORD_TOLERANCE)
    {
        return GeVector3d(1.0, 0.0, 0.0);
    }
    else if (std::abs(v1.y - v2.y) < COORD_TOLERANCE)
    {
        return GeVector3d(0.0, 1.0, 0.0);
    }

    const GeVector3d vec = v2 - v1;
    const double angle = std::atan(std::abs(vec.y) / std::abs(vec.x));
    const double dx = std::tan(angle) * std::abs(vec.y);
    const double y = (v2.y > v1.y) ? -std::abs(vec.y) : std::abs(vec.y);
    const double x = (v2.x > v1.x) ? dx : -dx;
    const GeVector3d v(x, y, 0.0);
    return v.normalized();
}

std::optional<GePoint3d> GeometryMethods::getPerpendicularFoot(const GePoint3d& lineStart,
                                                               const GePoint3d& lineEnd,
                                                               const GePoint3d& testPt)
{
    const double x1 = lineStart.x;
    const double y1 = lineStart.y;
    const double x2 = lineEnd.x;
    const double y2 = lineEnd.y;
    const double x0 = testPt.x;
    const double y0 = testPt.y;

    if (std::abs(x1 - x2) < COORD_TOLERANCE && std::abs(y1 - y2) < COORD_TOLERANCE)
    {
        return std::nullopt;
    }

    const double kPart1 = (x1 - x0) * (x2 - x1) + (y1 - y0) * (y2 - y1);
    const double kPart2 = (x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1);
    const double k = -kPart1 / kPart2;
    const double xf = k * (x2 - x1) + x1;
    const double yf = k * (y2 - y1) + y1;
    return GePoint3d(xf, yf);
}

void GeometryMethods::getArcInfo(const GePoint3d& pt1,
                                 const GePoint3d& pt2,
                                 double bulge,
                                 GePoint3d& center,
                                 double& radius,
                                 double& startAngle,
                                 double& endAngle,
                                 GeVector3d& normal)
{
    assert(bulge != 0.0);
    const double alpha = std::atan(std::abs(bulge)) * 4.0;
    const GePoint3d middle = pt1.midPoint(pt2);
    const double dist = pt2.distanceTo(pt1) / 2.0;
    double angle = (pt2 - pt1).angle2d();
    radius = dist / std::sin(alpha / 2.0);
    const double temp = std::fabs(radius * radius - dist * dist);
    double h = std::sqrt(temp);
    if (bulge < 0.0)
    {
        angle -= M_PI_2;
        normal = GeVector3d(0.0, 0.0, -1.0);
    }
    else
    {
        angle += M_PI_2;
        normal = GeVector3d(0.0, 0.0, 1.0);
    }
    if (std::fabs(alpha) > M_PI)
    {
        h *= -1.0;
    }
    center = middle + GeVector3d::polar(h, angle);
    startAngle = (pt1 - center).angle2d();
    endAngle = (pt2 - center).angle2d();
    if (bulge < 0.0)
    {
        startAngle = Math2d::correctAngle(M_PI - startAngle);
        endAngle = Math2d::correctAngle(M_PI - endAngle);
    }
}

bool GeometryMethods::createArcInfoTangentialFree(const GePoint3d& tangentPt,
                                                  const GeVector3d& tangentDir,
                                                  const GePoint3d& mousePt,
                                                  GePoint3d& arcCenter,
                                                  GeVector3d& arcNormal,
                                                  double& arcRadius,
                                                  double& arcStartAngle,
                                                  double& arcEndAngle)
{
    const GeVector3d chordVec = mousePt - tangentPt;
    const double chordLength = chordVec.length();
    if (std::fabs(chordLength) < DM_MINDOUBLE)
    {
        return false;
    }
    const GeVector3d chordDir = chordVec / chordLength;
    if (std::fabs(chordDir.dot(tangentDir) - 1.0) < DM_MINDOUBLE)
    {
        return false;
    }

    const GeVector3d crossP = tangentDir.cross(chordDir);
    const GeVector3d normal = (crossP.z > 0.0)
        ? tangentDir.rotateBy(M_PI_2, GeVector3d::kZAxis)
        : tangentDir.rotateBy(-M_PI_2, GeVector3d::kZAxis);
    const double cosa = chordDir.dot(normal);
    const double radius = chordLength / (2.0 * cosa);
    const GePoint3d center = tangentPt + normal * radius;
    const double startAngle = (tangentPt - center).angle2d();
    const double endAngle = (mousePt - center).angle2d();

    if (crossP.z > 0.0)
    {
        arcCenter = center;
        arcRadius = radius;
        arcStartAngle = startAngle;
        arcEndAngle = endAngle;
        arcNormal = GeVector3d(0.0, 0.0, 1.0);
    }
    else
    {
        arcCenter = center;
        arcRadius = radius;
        arcStartAngle = Math2d::correctAngle(M_PI - startAngle);
        arcEndAngle = Math2d::correctAngle(M_PI - endAngle);
        arcNormal = GeVector3d(0.0, 0.0, -1.0);
    }
    return true;
}

bool GeometryMethods::createArcInfoTangentialLockAngle(const GePoint3d& tangentPt,
                                                       const GeVector3d& tangentDir,
                                                       const GePoint3d& mousePt,
                                                       double lockAngle,
                                                       GePoint3d& arcCenter,
                                                       GeVector3d& arcNormal,
                                                       double& arcRadius,
                                                       double& arcStartAngle,
                                                       double& arcEndAngle)
{
    const GeVector3d mouseVec = mousePt - tangentPt;
    const double chordLength = mouseVec.length();
    if (std::fabs(chordLength) < DM_MINDOUBLE)
    {
        return false;
    }
    if (std::fabs(lockAngle - M_PI * 2) < DM_MINDOUBLE)
    {
        arcCenter = tangentPt;
        arcNormal = GeVector3d(0.0, 0.0, 1.0);
        arcRadius = chordLength / 2.0;
        arcStartAngle = 0.0;
        arcEndAngle = M_PI * 2.0;
        return true;
    }
    const GeVector3d mouseDir = mouseVec / chordLength;
    bool isClockwise = false;
    if (std::fabs(mouseDir.dot(tangentDir) - 1.0) >= DM_MINDOUBLE)
    {
        isClockwise = (tangentDir.cross(mouseDir).z <= 0.0);
    }

    double theta = lockAngle;
    if (theta > M_PI)
    {
        theta = M_PI * 2.0 - theta;
    }
    const double radius = chordLength / (2.0 * std::sin(theta / 2.0));
    arcRadius = radius;
    if (isClockwise)
    {
        arcNormal = GeVector3d(0.0, 0.0, -1.0);
        arcCenter = tangentDir.rotateBy(-M_PI_2, GeVector3d::kZAxis) * radius + tangentPt;
        arcStartAngle = Math2d::correctAngle(M_PI - (tangentPt - arcCenter).angle2d());
        arcEndAngle = Math2d::correctAngle(arcStartAngle + lockAngle);
    }
    else
    {
        arcNormal = GeVector3d(0.0, 0.0, 1.0);
        arcCenter = tangentDir.rotateBy(M_PI_2, GeVector3d::kZAxis) * radius + tangentPt;
        arcStartAngle = (tangentPt - arcCenter).angle2d();
        arcEndAngle = Math2d::correctAngle(arcStartAngle + lockAngle);
    }
    return true;
}

bool GeometryMethods::createArcInfoTangentialLockRadius(const GePoint3d& tangentPt,
                                                        const GeVector3d& tangentDir,
                                                        const GePoint3d& mousePt,
                                                        double lockRadius,
                                                        GePoint3d& arcCenter,
                                                        GeVector3d& arcNormal,
                                                        double& arcRadius,
                                                        double& arcStartAngle,
                                                        double& arcEndAngle)
{
    const GeVector3d mouseVec = mousePt - tangentPt;
    const double chordLength = mouseVec.length();
    GeVector3d normal;
    if (std::fabs(chordLength) < DM_MINDOUBLE)
    {
        arcStartAngle = 0.0;
        arcEndAngle = M_PI * 2.0;
        normal = tangentDir.rotateBy(M_PI / 2.0, GeVector3d::kZAxis);
        arcCenter = tangentPt + normal * lockRadius;
        arcNormal = GeVector3d(0.0, 0.0, 1.0);
    }
    else
    {
        const GeVector3d mouseDir = mouseVec / chordLength;
        if (std::fabs(mouseDir.dot(tangentDir) - 1.0) < DM_MINDOUBLE)
        {
            arcStartAngle = 0.0;
            arcEndAngle = M_PI * 2.0;
            normal = tangentDir.rotateBy(M_PI / 2.0, GeVector3d::kZAxis);
            arcCenter = tangentPt + normal * lockRadius;
            arcNormal = GeVector3d(0.0, 0.0, 1.0);
        }
        else if (tangentDir.cross(mouseDir).z > 0.0)
        {
            normal = tangentDir.rotateBy(M_PI / 2.0, GeVector3d::kZAxis);
            arcCenter = tangentPt + normal * lockRadius;
            arcStartAngle = (tangentPt - arcCenter).angle2d();
            arcEndAngle = (mousePt - arcCenter).angle2d();
            arcNormal = GeVector3d(0.0, 0.0, 1.0);
        }
        else
        {
            normal = tangentDir.rotateBy(-M_PI / 2.0, GeVector3d::kZAxis);
            arcCenter = tangentPt + normal * lockRadius;
            arcStartAngle = Math2d::correctAngle(M_PI - (tangentPt - arcCenter).angle2d());
            arcEndAngle = Math2d::correctAngle(M_PI - (mousePt - arcCenter).angle2d());
            arcNormal = GeVector3d(0.0, 0.0, -1.0);
        }
    }
    arcRadius = lockRadius;
    return true;
}

bool GeometryMethods::createArcInfoTangentialLockRadiusAngle(const GePoint3d& tangentPt,
                                                             const GeVector3d& tangentDir,
                                                             const GePoint3d& mousePt,
                                                             double lockRadius,
                                                             double lockAngle,
                                                             GePoint3d& arcCenter,
                                                             GeVector3d& arcNormal,
                                                             double& arcRadius,
                                                             double& arcStartAngle,
                                                             double& arcEndAngle)
{
    const GeVector3d mouseVec = mousePt - tangentPt;
    const double chordLength = mouseVec.length();
    GeVector3d normal;
    if (std::fabs(chordLength) < DM_MINDOUBLE)
    {
        arcNormal = GeVector3d(0.0, 0.0, 1.0);
        normal = tangentDir.rotateBy(M_PI / 2.0, GeVector3d::kZAxis);
    }
    else
    {
        const GeVector3d mouseDir = mouseVec / chordLength;
        if (std::fabs(mouseDir.dot(tangentDir) - 1.0) < DM_MINDOUBLE)
        {
            arcNormal = GeVector3d(0.0, 0.0, 1.0);
            normal = tangentDir.rotateBy(M_PI / 2.0, GeVector3d::kZAxis);
        }
        else if (tangentDir.cross(mouseDir).z > 0.0)
        {
            normal = tangentDir.rotateBy(M_PI / 2.0, GeVector3d::kZAxis);
            arcNormal = GeVector3d(0.0, 0.0, 1.0);
        }
        else
        {
            normal = tangentDir.rotateBy(-M_PI / 2.0, GeVector3d::kZAxis);
            arcNormal = GeVector3d(0.0, 0.0, -1.0);
        }
    }

    arcCenter = tangentPt + normal * lockRadius;
    if (arcNormal.z > 0.0)
    {
        arcStartAngle = (tangentPt - arcCenter).angle2d();
    }
    else
    {
        arcStartAngle = Math2d::correctAngle(M_PI - (tangentPt - arcCenter).angle2d());
    }
    arcEndAngle = Math2d::correctAngle(arcStartAngle + lockAngle);
    arcRadius = lockRadius;
    return true;
}

bool GeometryMethods::isXRayCrossLine(const GePoint3d& lineStartPt, const GePoint3d& lineEndPt, const GePoint3d& rayStartPt)
{
    if (lineStartPt.x + COORD_TOLERANCE < rayStartPt.x && lineEndPt.x + COORD_TOLERANCE < rayStartPt.x)
    {
        return false;
    }
    if (lineStartPt.y > rayStartPt.y + COORD_TOLERANCE && lineEndPt.y > rayStartPt.y + COORD_TOLERANCE)
    {
        return false;
    }
    if (lineStartPt.y < rayStartPt.y - COORD_TOLERANCE && lineEndPt.y < rayStartPt.y - COORD_TOLERANCE)
    {
        return false;
    }

    const GeVector3d dir = lineEndPt - lineStartPt;
    if (std::abs(dir.y) < COORD_TOLERANCE)
    {
        return false;
    }

    const double deltaY = lineEndPt.y - lineStartPt.y;
    const double dy = rayStartPt.y - lineStartPt.y;
    const double t = dy / deltaY;
    const GePoint3d intersectPt = lineStartPt.lerp(lineEndPt, t);
    return intersectPt.distanceSqTo(lineEndPt) >= COORD_TOLERANCE;
}

GePoint3d GeometryMethods::getIntersectionOfTwoLinePrivate(const GePoint3d& line1Start,
                                                           const GePoint3d& line1End,
                                                           const GePoint3d& line2Start,
                                                           const GePoint3d& line2End)
{
    const double a0 = line1Start.y - line1End.y;
    const double b0 = line1End.x - line1Start.x;
    const double c0 = line1Start.x * line1End.y - line1End.x * line1Start.y;
    const double a1 = line2Start.y - line2End.y;
    const double b1 = line2End.x - line2Start.x;
    const double c1 = line2Start.x * line2End.y - line2End.x * line2Start.y;
    const double D = a0 * b1 - a1 * b0;
    const double x = (b0 * c1 - b1 * c0) / D;
    const double y = (a1 * c0 - a0 * c1) / D;
    return GePoint3d(x, y);
}
