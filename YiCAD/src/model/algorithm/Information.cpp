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

/// @file Information.cpp
/// @brief 实体信息查询类的实现，包含交点计算等功能

#include "Information.h"

#include <vector>

#include "DmEntityGroup.h"
#include "GeBox3d.h"
#include "GeVectorSolutions.h"
#include "DmCurve.h"
#include "DmArc.h"
#include "DmCircle.h"
#include "DmCustomEntity.h"
#include "DmDimension.h"
#include "DmEllipse.h"
#include "DmLine.h"
#include "DmMText.h"
#include "DmPolyline.h"
#include "DmSpline.h"
#include "DmText.h"
#include "Quadratic.h"
#include "Math2d.h"
#include "GeometryMethods.h"
#include "Debug.h"

/// @brief 交点判断容差
constexpr double INTERSECTION_TOLERANCE = 1.0e-4;

/// @brief 同心圆判定容差
constexpr double CONCENTRIC_TOLERANCE = 1.0e-6;

/// @brief 直线圆弧切点容差因子
constexpr double TANGENT_TOLERANCE_FACTOR = 2.0;

/// @brief 椭圆二次项容差缩放因子
constexpr double ELLIPSE_QUADRATIC_TOLERANCE = 1.0e3;

/// @brief 四边形边数
constexpr int QUADRILATERAL_EDGE_COUNT = 4;

/// @brief 完整圆角度（2*PI）
constexpr double FULL_CIRCLE_ANGLE = 2. * M_PI;

/// @brief 四边形中心计算权重
constexpr double QUADRILATERAL_CENTER_WEIGHT = 0.25;

/// @brief 直线平行判定容差倍数因子
constexpr double PARALLEL_TOLERANCE_FACTOR = 10.;

/// @brief 构造函数，绑定实体容器
/// @param container 实体容器引用（会将地址存入成员指针）
Information::Information(DmEntityGroup& container)
	: container(&container)
{
}

/// @brief 判断实体类型是否为标注类型
/// @param type 实体类型
/// @return true 是标注实体，false 不是
bool Information::isDimension(Type type)
{
	return !type.isBad() && type.isDerivedFrom(DmDimension::getClassTypeId());
}

/// @brief 计算两实体的交点
/// @details 支持直线、圆、多段线、圆弧、椭圆、椭圆弧、过点样条
/// @param e1 实体1指针
/// @param e2 实体2指针
/// @param onEntities true仅返回同时在两实体上的交点，false返回曲线方程的交点
/// @return 交点集合
GeVectorSolutions Information::getIntersection(DmEntity const* e1, DmEntity const* e2, bool onEntities)
{
	// 求得可能的交点ret（比如在求圆弧与圆弧的交点时，把对应圆与圆的交点求出）
	GeVectorSolutions ret;
	const double tol = INTERSECTION_TOLERANCE;

	if (!(e1 && e2))
	{
		return ret;
	}

	// 同一实体不求交（样条线，多段线除外）
	const Type t1 = e1->getTypeId();
	const Type t2 = e2->getTypeId();
	if (e1 == e2 && t1 != DmSpline::getClassTypeId() && t1 != DmPolyline::getClassTypeId())
	{
		return ret;
	}

	if (t1 == DmMText::getClassTypeId() || t2 == DmMText::getClassTypeId() ||
		t1 == DmText::getClassTypeId() || t2 == DmText::getClassTypeId() ||
		isDimension(t1) || isDimension(t2))
	{
		return ret;
	}

	// 交点限定在实体上，如果boundingbox不相交，返回空
	if (onEntities)
	{
		const GeBox3d box1 = e1->boundingBox();
		const GeBox3d box2 = e2->boundingBox();
		if (!box1.intersects2d(box2, DM_TOLERANCE))
		{
			return ret;
		}
	}

	// 自定义实体自己求交（默认按它的基本图元，DmCustomEntity::intersectWith），结果已限定在实体上
	if (e1->isDerivedFrom(DmCustomEntity::getClassTypeId()))
	{
		return static_cast<const DmCustomEntity*>(e1)->intersectWith(e2, onEntities);
	}
	if (e2->isDerivedFrom(DmCustomEntity::getClassTypeId()))
	{
		return static_cast<const DmCustomEntity*>(e2)->intersectWith(e1, onEntities);
	}

	if (t1 == DmSpline::getClassTypeId() || t2 == DmSpline::getClassTypeId())
	{
		ret = DmSpline::getIntersection(e1, e2);
	}
	else if (t1 == DmPolyline::getClassTypeId() || t2 == DmPolyline::getClassTypeId())
	{
		ret = getIntersectionPolyline(e1, e2, onEntities);
	}
	else
	{
		auto isArc = [](DmEntity const* e)
		{
			const Type type = e->getTypeId();
			return type == DmCircle::getClassTypeId() || type == DmArc::getClassTypeId();
		};

		if (isArc(e1) && isArc(e2))
		{
			ret = getIntersectionArcArc(e1, e2);
		}
		else
		{
			const auto* c1 = yicad_dynamic_cast<const DmCurve>(e1);
			const auto* c2 = yicad_dynamic_cast<const DmCurve>(e2);
			if (c1 && c2)
			{
				const auto qf1 = c1->getQuadratic();
				const auto qf2 = c2->getQuadratic();
				ret = Quadratic::getIntersection(qf1, qf2);
			}
		}
	}

	// 在可能的交点中过滤出在实体上的
	GeVectorSolutions ret2;
	for (const GePoint3d& vp : ret)
	{
		if (onEntities)
		{
			if (!(e1->isPointOnEntity(vp, tol) && e2->isPointOnEntity(vp, tol)))
			{
				continue;
			}
		}

		// 求实体在交点处的切向
		const auto* c1 = yicad_dynamic_cast<const DmCurve>(e1);
		const auto* c2 = yicad_dynamic_cast<const DmCurve>(e2);
		const auto direction1 = c1 ? c1->getTangentDirection(vp) : std::nullopt;
		const auto direction2 = c2 ? c2->getTangentDirection(vp) : std::nullopt;

		// 2个切向平行
		if (direction1 && direction2)
		{
			double dotAbs = fabs(direction1->dot2d(*direction2));
			double magnitudeProduct = sqrt(direction1->length2dSq() * direction2->length2dSq());
			if (fabs(dotAbs - magnitudeProduct) < sqrt(tol) * tol)
			{
				ret2.setTangent(true);
			}
		}
		ret2.push_back(vp);
	}
	return ret2;
}

/// @brief 计算多段线与实体的交点
/// @param e1 实体1指针
/// @param e2 实体2指针
/// @param onEntities 是否限定在实体上
/// @return 交点集合
GeVectorSolutions Information::getIntersectionPolyline(DmEntity const* e1, DmEntity const* e2, bool onEntities)
{
	GeVectorSolutions res;
	const Type type1 = e1->getTypeId();
	const Type type2 = e2->getTypeId();
	if (type1 == DmPolyline::getClassTypeId() && type2 == DmPolyline::getClassTypeId())
	{
		const DmPolyline* poly1 = static_cast<const DmPolyline*>(e1);
		const DmPolyline* poly2 = static_cast<const DmPolyline*>(e2);
		int segCount = poly1->getSegmentCount();
		double bulge;
		GePoint3d pt1, pt2, center;
		GeVector3d normal;
		double radius, startAngle, endAngle;
		for (int i = 0; i < segCount; i++)
		{
			poly1->getSegmentInfoAt(i, bulge, pt1, pt2);
			GeVectorSolutions subRes;
			if (bulge == 0.0)
			{
				DmLine line(pt1, pt2);
				subRes = getIntersectionPolyline(poly2, &line, onEntities);
			}
			else
			{
				GeometryMethods::getArcInfo(pt1, pt2, bulge, center, radius, startAngle, endAngle, normal);
				DmArc arc(nullptr, ArcData(center, normal, radius, startAngle, endAngle));
				subRes = getIntersectionPolyline(poly2, &arc, onEntities);
			}
			for (const auto& pt : subRes)
			{
				res.push_back(pt);
			}
		}
	}
	else if (type1 == DmPolyline::getClassTypeId())
	{
		const DmPolyline* poly1 = static_cast<const DmPolyline*>(e1);
		int segCount = poly1->getSegmentCount();
		double bulge;
		GePoint3d pt1, pt2, center;
		GeVector3d normal;
		double radius, startAngle, endAngle;
		for (int i = 0; i < segCount; i++)
		{
			poly1->getSegmentInfoAt(i, bulge, pt1, pt2);
			GeVectorSolutions subRes;
			if (bulge == 0.0)
			{
				DmLine line(pt1, pt2);
				subRes = getIntersection(e2, &line, onEntities);
			}
			else
			{
				GeometryMethods::getArcInfo(pt1, pt2, bulge, center, radius, startAngle, endAngle, normal);
				DmArc arc(nullptr, ArcData(center, normal, radius, startAngle, endAngle));
				subRes = getIntersection(e2, &arc, onEntities);
			}
			for (const auto& pt : subRes)
			{
				res.push_back(pt);
			}
		}
	}
	else if (type2 == DmPolyline::getClassTypeId())
	{
		res = getIntersectionPolyline(e2, e1, onEntities);
	}
	else
	{
		// 非多段线实体，返回空结果
	}

	// 去除重复
	res.distinct();
	return res;
}

/// @brief 计算两直线的交点
/// @param e1 直线1指针
/// @param e2 直线2指针
/// @return 交点集合（平行时为空）
GeVectorSolutions Information::getIntersectionLineLine(DmLine* e1, DmLine* e2)
{
	GeVectorSolutions ret;
	if (!(e1 && e2))
	{
		return ret;
	}

	const auto sp1 = e1->getStartpoint();
	const auto ep1 = e1->getEndpoint();
	const auto sp2 = e2->getStartpoint();
	const auto ep2 = e2->getEndpoint();
	if (!sp1 || !ep1 || !sp2 || !ep2)
	{
		return ret;
	}
	const GePoint3d& p1 = *sp1;
	const GePoint3d& p2 = *ep1;
	const GePoint3d& p3 = *sp2;
	const GePoint3d& p4 = *ep2;

	double num = ((p4.x - p3.x) * (p1.y - p3.y) - (p4.y - p3.y) * (p1.x - p3.x));
	double div = ((p4.y - p3.y) * (p2.x - p1.x) - (p4.x - p3.x) * (p2.y - p1.y));

	if (fabs(div) > DM_TOLERANCE && fabs(remainder(e1->getStartAngle() - e2->getStartAngle(), M_PI)) >= DM_TOLERANCE * PARALLEL_TOLERANCE_FACTOR)
	{
		double u = num / div;

		double xs = p1.x + u * (p2.x - p1.x);
		double ys = p1.y + u * (p2.y - p1.y);
		ret = GeVectorSolutions({ GePoint3d(xs, ys, 0.0) });
	}
	return ret;
}

/// @brief 计算直线与圆弧的交点
/// @param line 直线指针
/// @param arc 圆弧指针
/// @return 交点集合（相切时含切点标记）
GeVectorSolutions Information::getIntersectionLineArc(DmLine* line, DmArc* arc)
{
	GeVectorSolutions ret;

	if (!(line && arc))
	{
		return ret;
	}

	const auto cOpt = arc->getCenter();
	const auto spOpt = line->getStartpoint();
	const auto epOpt = line->getEndpoint();
	if (!cOpt || !spOpt || !epOpt)
	{
		return ret;
	}
	const GePoint3d& c = *cOpt;
	const GePoint3d& p = *spOpt;
	double dist = 0.0;
	const auto nearest = line->getNearestPointOnEntity(c, false, &dist);

	if (nearest && fabs(dist - arc->getRadius()) < INTERSECTION_TOLERANCE)
	{
		ret = GeVectorSolutions({ *nearest });
		ret.setTangent(true);
		return ret;
	}

	GeVector3d d = *epOpt - p;
	double d2 = d.length2dSq();
	double r = arc->getRadius();
	GeVector3d delta = p - c;
	if (d2 < DM_TOLERANCE2)
	{
		if (fabs(delta.length2dSq() - r * r) < TANGENT_TOLERANCE_FACTOR * DM_TOLERANCE * r)
		{
			if (const auto mid = line->getMiddlePoint())
			{
				return GeVectorSolutions({ *mid });
			}
		}
		return ret;
	}

	double a1 = delta.dot(d);
	double term1 = a1 * a1 - d2 * (delta.length2dSq() - r * r);
	if (term1 < -DM_TOLERANCE)
	{
		return ret;
	}
	else
	{
		term1 = fabs(term1);
		if (term1 < DM_TOLERANCE * d2)
		{
			if (const auto n = line->getNearestPointOnEntity(c, false))
			{
				ret = GeVectorSolutions({ *n });
				ret.setTangent(true);
			}
			return ret;
		}
		else
		{
			double t = sqrt(fabs(term1));
			return GeVectorSolutions({ p + d * ((t - a1) / d2), p - d * ((t + a1) / d2) });
		}
	}
}

/// @brief 计算两圆/圆弧的交点
/// @details 圆弧当作圆处理，所以圆弧得到的交点不一定在圆弧上
/// @param e1 实体1指针（必须是圆或圆弧类型）
/// @param e2 实体2指针（必须是圆或圆弧类型）
/// @return 相切返回1个交点，相交返回2个，不相交返回0个
GeVectorSolutions Information::getIntersectionArcArc(DmEntity const* e1, DmEntity const* e2)
{
	GeVectorSolutions ret;

	if (!(e1 && e2))
	{
		return ret;
	}

	if (e1->getTypeId() != DmArc::getClassTypeId() && e1->getTypeId() != DmCircle::getClassTypeId())
	{
		return ret;
	}
	if (e2->getTypeId() != DmArc::getClassTypeId() && e2->getTypeId() != DmCircle::getClassTypeId())
	{
		return ret;
	}

	const auto c1Opt = e1->getCenter();
	const auto c2Opt = e2->getCenter();
	if (!c1Opt || !c2Opt)
	{
		return ret;
	}
	const GePoint3d& c1 = *c1Opt;
	const GePoint3d& c2 = *c2Opt;
	double r1 = e1->getRadius();
	double r2 = e2->getRadius();

	// c1到c2的向量
	GeVector3d u = c2 - c1;
	const double uLen = u.length2d();

	// 同心圆/圆弧
	if (uLen < CONCENTRIC_TOLERANCE)
	{
		return ret;
	}

	GeVector3d v(u.y, -u.x, 0.0);
	const double uLenSq = uLen * uLen;
	double s = 0.5 * ((r1 * r1 - r2 * r2) / uLenSq + 1.0);
	double term = (r1 * r1) / uLenSq - s * s;

	// 没有交点
	if (term >= 0.0)
	{
		double t1 = sqrt(term);
		double t2 = -sqrt(term);
		bool tangent = false;
		GePoint3d sol1 = c1 + u * s + v * t1;
		GePoint3d sol2 = c1 + u * s + v * t2;

		// 两个圆相切
		if (sol1.distance2dTo(sol2) < INTERSECTION_TOLERANCE)
		{
			ret = GeVectorSolutions({ sol1 });
			tangent = true;
		}
		else
		{
			ret = GeVectorSolutions({ sol1, sol2 });
		}

		ret.setTangent(tangent);
	}

	return ret;
}

/// @brief 计算两椭圆的交点
/// @param e1 椭圆1指针
/// @param e2 椭圆2指针
/// @return 交点集合
GeVectorSolutions Information::getIntersectionEllipseEllipse(DmEllipse const* e1, DmEllipse const* e2)
{
	GeVectorSolutions ret;

	if (!(e1 && e2))
	{
		return ret;
	}
	const GePoint3d c1 = e1->getData().center();
	const GePoint3d c2 = e2->getData().center();
	if (c1.distance2dSqTo(c2) < DM_TOLERANCE2 &&
		(e1->getMajorP() - e2->getMajorP()).length2dSq() < DM_TOLERANCE2 &&
		fabs(e1->getRatio() - e2->getRatio()) < DM_TOLERANCE)
	{
		return ret;
	}
	DmEllipse ellipse01(nullptr, e1->getData());

	DmEllipse* e01 = &ellipse01;
	if (e01->getMajorRadius() < e01->getMinorRadius())
	{
		e01->switchMajorMinor();
	}

	DmEllipse ellipse02(nullptr, e2->getData());
	DmEllipse* e02 = &ellipse02;

	if (e02->getMajorRadius() < e02->getMinorRadius())
	{
		e02->switchMajorMinor();
	}
	GeVector3d shiftc1 = -e01->getData().center().asVector();
	double shifta1 = -e01->getAngle();
	e02->move(shiftc1);
	e02->rotate(shifta1);

	double a1 = e01->getMajorRadius();
	double b1 = e01->getMinorRadius();
	const GePoint3d e02c = e02->getData().center();
	double x2 = e02c.x;
	double y2 = e02c.y;
	double a2 = e02->getMajorRadius();
	double b2 = e02->getMinorRadius();

	if (e01->getMinorRadius() < DM_TOLERANCE || e01->getRatio() < DM_TOLERANCE)
	{
		DmLine line(nullptr, LineData(GePoint3d(-a1, 0., 0.), GePoint3d(a1, 0., 0.)));
		ret = getIntersectionEllipseLine(&line, e02);
		ret.rotate(GePoint3d::kOrigin, -shifta1);
		ret.move(-shiftc1);
		return ret;
	}
	if (e02->getMinorRadius() < DM_TOLERANCE || e02->getRatio() < DM_TOLERANCE)
	{
		DmLine line(nullptr, LineData(GePoint3d(-a2, 0., 0.), GePoint3d(a2, 0., 0.)));
		line.rotateAngle(GePoint3d::kOrigin, e02->getAngle());
		line.move(e02c.asVector());
		ret = getIntersectionEllipseLine(&line, e01);
		ret.rotate(GePoint3d::kOrigin, -shifta1);
		ret.move(-shiftc1);
		return ret;
	}

	double t2 = -e02->getAngle();

	double cs = cos(t2), si = sin(t2);
	double ucs = x2 * cs, usi = x2 * si;
	double vcs = y2 * cs, vsi = y2 * si;
	double cs2 = cs * cs, si2 = 1 - cs2;
	double tcssi = 2. * cs * si;
	double ia2 = 1. / (a2 * a2), ib2 = 1. / (b2 * b2);
	std::vector<double> m(0, 0.);
	m.push_back(1. / (a1 * a1));                  // ma000
	m.push_back(1. / (b1 * b1));                  // ma011
	m.push_back(cs2 * ia2 + si2 * ib2);           // ma100
	m.push_back(cs * si * (ib2 - ia2));           // ma101
	m.push_back(si2 * ia2 + cs2 * ib2);           // ma111
	m.push_back((y2 * tcssi - 2. * x2 * cs2) * ia2 - (y2 * tcssi + 2 * x2 * si2) * ib2); // mb10
	m.push_back((x2 * tcssi - 2. * y2 * si2) * ia2 - (x2 * tcssi + 2 * y2 * cs2) * ib2); // mb11
	m.push_back((ucs - vsi) * (ucs - vsi) * ia2 + (usi + vcs) * (usi + vcs) * ib2 - 1.); // mc1
	auto vs0 = Math2d::simultaneousQuadraticSolver(m);
	shifta1 = -shifta1;
	shiftc1 = -shiftc1;
	for (const GePoint3d& vp : vs0)
	{
		GeVector3d rv = vp.asVector().rotateBy(shifta1) + shiftc1;
		ret.push_back(GePoint3d(rv.x, rv.y, rv.z));
	}
	return ret;
}

/// @brief 计算圆与椭圆的交点
/// @details 将圆转换为椭圆后调用椭圆-椭圆交点计算
/// @param c1 圆指针
/// @param e1 椭圆指针
/// @return 交点集合
GeVectorSolutions Information::getIntersectionCircleEllipse(DmCircle* c1, DmEllipse* e1)
{
	GeVectorSolutions ret;
	if (!(c1 && e1))
	{
		return ret;
	}

	DmEllipse const e2(nullptr, { c1->getData().center(), GeVector3d(c1->getRadius(), 0., 0.), GeVector3d(0.0, 0.0, 1.0), 1.0, true, 0., FULL_CIRCLE_ANGLE });
	return getIntersectionEllipseEllipse(e1, &e2);
}

/// @brief 计算圆弧与椭圆的交点
/// @details 将圆弧转换为椭圆后调用椭圆-椭圆交点计算
/// @param a1 圆弧指针
/// @param e1 椭圆指针
/// @return 交点集合
GeVectorSolutions Information::getIntersectionArcEllipse(DmArc* a1, DmEllipse* e1)
{
	GeVectorSolutions ret;
	if (!(a1 && e1))
	{
		return ret;
	}
	// TODO : 圆弧reverse去除了，需要改逻辑
	DmEllipse const e2(nullptr, { a1->getData().center(), GeVector3d(a1->getRadius(), 0., 0.), GeVector3d(0.0, 0.0, 1.0), 1.0, false, a1->getStartAngle(), a1->getEndAngle() });
	return getIntersectionEllipseEllipse(e1, &e2);
}

/// @brief 计算直线与椭圆的交点
/// @param line 直线指针
/// @param ellipse 椭圆指针
/// @return 交点集合（0~2个交点）
GeVectorSolutions Information::getIntersectionEllipseLine(DmLine* line, DmEllipse* ellipse)
{
	GeVectorSolutions ret;

	if (!(line && ellipse))
	{
		return ret;
	}

	const GePoint3d center = ellipse->getData().center();
	// rotate into normal position:
	double rx = ellipse->getMajorRadius();
	if (rx < DM_TOLERANCE)
	{
		if (const auto vp = line->getNearestPointOnEntity(center, true))
		{
			if (vp->distance2dSqTo(center) < DM_TOLERANCE2)
			{
				ret.push_back(*vp);
			}
		}
		return ret;
	}
	const auto spOpt = line->getStartpoint();
	const auto epOpt = line->getEndpoint();
	if (!spOpt || !epOpt)
	{
		return ret;
	}
	const double majorAng = ellipse->getAngle();
	double ry = rx * ellipse->getRatio();
	GePoint3d a1 = center + (*spOpt - center).rotateBy(-majorAng);
	GePoint3d a2 = center + (*epOpt - center).rotateBy(-majorAng);
	GeVector3d dir = a2 - a1;
	GeVector3d diff = a1 - center;
	GeVector3d mDir(dir.x / (rx * rx), dir.y / (ry * ry), 0.0);
	GeVector3d mDiff(diff.x / (rx * rx), diff.y / (ry * ry), 0.0);

	double a = dir.dot(mDir);
	double b = dir.dot(mDiff);
	double c = diff.dot(mDiff) - 1.0;
	double d = b * b - a * c;

	if (d < -ELLIPSE_QUADRATIC_TOLERANCE * DM_TOLERANCE * sqrt(DM_TOLERANCE))
	{
		return ret;
	}
	if (d < 0.)
	{
		d = 0.;
	}
	double root = sqrt(d);
	double t_a = -b / a;
	double t_b = root / a;

	const double t1 = t_a + t_b;
	const double t2 = t_a - t_b;
	const GePoint3d p1(a1.x + (a2.x - a1.x) * t1, a1.y + (a2.y - a1.y) * t1, a1.z + (a2.z - a1.z) * t1);
	const GePoint3d p2(a1.x + (a2.x - a1.x) * t2, a1.y + (a2.y - a1.y) * t2, a1.z + (a2.z - a1.z) * t2);
	ret.push_back(p1);
	if (p1.distance2dSqTo(p2) > DM_TOLERANCE2)
	{
		ret.push_back(p2);
	}
	ret.rotate(center, majorAng);
	return ret;
}

/// @brief 从4条直线构造四边形
/// @param container 包含4条直线的实体容器
/// @return 按角度排序的四边形顶点集合，非4条直线时返回空
GeVectorSolutions Information::createQuadrilateral(const DmEntityGroup& container)
{
	GeVectorSolutions ret;
	if (container.size() != QUADRILATERAL_EDGE_COUNT)
	{
		return ret;
	}
	std::vector<DmLine*> lines;
	for (auto e : container)
	{
		if (e->getTypeId() != DmLine::getClassTypeId())
		{
			return ret;
		}
		lines.push_back(static_cast<DmLine*>(e));
	}
	if (lines.size() != QUADRILATERAL_EDGE_COUNT)
	{
		return ret;
	}

	// find intersections
	std::vector<GePoint3d> vertices;
	for (auto it = lines.begin() + 1; it != lines.end(); ++it)
	{
		for (auto jt = lines.begin(); jt != it; ++jt)
		{
			GeVectorSolutions const& sol = Information::getIntersectionLineLine(*it, *jt);
			if (sol.size())
			{
				vertices.push_back(sol.at(0));
			}
		}
	}

	switch (vertices.size())
	{
	default:
		return ret;
	case QUADRILATERAL_EDGE_COUNT:
		break;
	case 5:
	case 6:
		for (DmLine* pl : lines)
		{
			const double a0 = pl->getDirection1();
			std::vector<std::vector<GePoint3d>::iterator> left;
			std::vector<std::vector<GePoint3d>::iterator> right;
			for (auto it = vertices.begin(); it != vertices.end(); ++it)
			{
				const auto nearOpt = pl->getNearestPointOnEntity(*it, false);
				if (!nearOpt)
				{
					continue;
				}
				GeVector3d const dir = *it - *nearOpt;
				if (dir.length2dSq() < DM_TOLERANCE15)
				{
					continue;
				}
				if (remainder(std::atan2(dir.y, dir.x) - a0, FULL_CIRCLE_ANGLE) > 0.)
				{
					left.push_back(it);
				}
				else
				{
					right.push_back(it);
				}

				if (left.size() == 2 && right.size() == 1)
				{
					vertices.erase(right[0]);
					break;
				}
				else if (left.size() == 1 && right.size() == 2)
				{
					vertices.erase(left[0]);
					break;
				}
			}
			if (vertices.size() == QUADRILATERAL_EDGE_COUNT)
			{
				break;
			}
		}
		break;
	}

	double cx = 0.0, cy = 0.0, cz = 0.0;
	for (const GePoint3d& vp : vertices)
	{
		cx += vp.x;
		cy += vp.y;
		cz += vp.z;
	}
	const GePoint3d center(cx * QUADRILATERAL_CENTER_WEIGHT, cy * QUADRILATERAL_CENTER_WEIGHT, cz * QUADRILATERAL_CENTER_WEIGHT);
	std::sort(vertices.begin(), vertices.end(), [&center](const GePoint3d& a, const GePoint3d& b)->bool {
		return geNormalizeAngle(std::atan2(a.y - center.y, a.x - center.x)) < geNormalizeAngle(std::atan2(b.y - center.y, b.x - center.x));
	});
	for (const GePoint3d& vp : vertices)
	{
		ret.push_back(vp);
	}
	return ret;
}
