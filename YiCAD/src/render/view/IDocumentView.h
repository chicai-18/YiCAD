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

/// @file IDocumentView.h
/// @brief 命令、工具与 Snapper 实际依赖的文档视图能力接口
///
/// 从具体的 GuiDocumentView（OpenGL 画布控件）中抽出命令与工具真正
/// 需要的一组能力：坐标变换、重绘请求、光标设置、预览容器访问、相对零点、
/// 视口矩形等。GuiDocumentView 实现本接口；命令与工具只依赖本接口，不再
/// 需要包含拖有 OpenGL/Qt 具体渲染细节的 GuiDocumentView.h。见
/// doc/ARCHITECTURE_EVOLUTION_PLAN.md 阶段1。
///
/// 命令总线只经 hasActiveCommand()/activeCommandId() 两个只读查询暴露；启动、
/// 结束命令由交互视图 UIView 负责（doc/COMMAND_TOOL_MIGRATION_PLAN.md 第四步）。
///
/// 放在实现它的 Render 层（render/view/）。它曾因 Model 层的文档与历史编辑/选择类
/// 持有视图而下沉到 Model；分层重组 S3 让文档改经 DmDocumentListener 通知视图，
/// Model 不再认识本接口，它随之回到这里（doc/LAYER_RESTRUCTURE_PLAN.md 第 7 节）。

#ifndef IDOCUMENTVIEW_H
#define IDOCUMENTVIEW_H

#include <memory>
#include <optional>
#include <vector>

#include <QString>

#include "GeBox3d.h"
#include "GePoint3d.h"
#include "GeVector3d.h"
#include "GiTransform.h"
#include "GuiOverlayPrimitive.h"
#include "ISnapService.h"

class QCursor;
class QObject;
class DmDocument;
class DmEntity;
class DmEntityGroup;
class GsModel;
class GuiGrid;

/// @brief 命令、工具与 Snapper 视角下的文档视图接口
class IDocumentView
{
public:
    virtual ~IDocumentView() = default;

    /// @brief 刷新画布
    virtual void redraw() = 0;
    /// @brief 设置鼠标光标类型
    virtual void setMouseCursor(DM::CursorType c) = 0;
    /// @brief 直接设置 Qt 光标（脱离 setMouseCursor 的自绘光标语义时使用）
    virtual void setCursor(const QCursor& cursor) = 0;
    /// @brief 获取用于 Qt 信号槽连接的 QObject 视图
    virtual QObject* asQObject() = 0;

    /// @brief 放大视图
    virtual void zoomIn(double f = 1.5, const std::optional<GePoint3d>& center = std::nullopt) = 0;
    /// @brief 缩小视图
    virtual void zoomOut(double f = 1.5, const std::optional<GePoint3d>& center = std::nullopt) = 0;
    /// @brief 适屏显示
    virtual void zoomAuto() = 0;
    /// @brief 移动视图
    virtual void zoomPan(int dx, int dy) = 0;

    /// @brief 设置选择框角点
    virtual void setOverlayCorners(const GePoint3d& corner1, const GePoint3d& corner2) = 0;
    /// @brief 禁用选择框
    virtual void disableOverlayBox() = 0;

    /// @brief 设置工具叠层图元列表（按 Underlay / Overlay 分层绘制）并请求重绘
    virtual void setToolOverlays(std::vector<GuiOverlayItem> items) = 0;
    /// @brief 清空工具叠层图元（非空时请求重绘）
    virtual void clearToolOverlays() = 0;

    /// @brief 获取网格对象
    virtual GuiGrid* getGrid() const = 0;

    /// @brief 查询本视图是否显示网格
    virtual bool isGridOn() const = 0;
    /// @brief 设置本视图是否显示网格
    virtual void setGridOn(bool on) = 0;

    /// @brief 设置默认捕捉模式
    virtual void setDefaultSnapMode(SnapMode sm) = 0;
    virtual SnapMode getDefaultSnapMode() const = 0;
    /// @brief 设置捕捉限制
    virtual void setSnapRestriction(DM::SnapRestriction sr) = 0;

    /// @brief 实际坐标转屏幕坐标
    virtual GePoint3d toGui(GePoint3d v) const = 0;
    virtual double toGuiDX(double d) const = 0;

    /// @brief 屏幕坐标转实际坐标
    virtual GePoint3d toGraph(GePoint3d v) const = 0;
    virtual GePoint3d toGraph(int x, int y) const = 0;
    virtual double toGraphX(int x) const = 0;
    virtual double toGraphY(int y) const = 0;
    virtual double toGraphDX(int d) const = 0;

    /// @return 相对零点坐标
    virtual GePoint3d const& getRelativeZero() const = 0;
    virtual void moveRelativeZero(const GePoint3d& pos) = 0;

    virtual void setOrthogonalZero(const GePoint3d& pos) = 0;
    virtual GePoint3d const& getOrthogonalZero() const = 0;

    virtual bool isCleanUp() const = 0;

    virtual DmEntityGroup* getPreviewContainer() = 0;
    /// @brief 指示预览已修改
    virtual void specifyPreviewModified() = 0;
    /// @brief 预览的整体变换：移动、复制、旋转、缩放拖动时预览几何只生成一次，拖动只改变换（RENDER_PLAN.md 第 4.3.9 节）
    virtual void setPreviewTransform(const GiTransform& transform) = 0;

    /// @brief 设置非持有临时预览实体（不转移所有权，Preview::clear() 不会删除它）
    virtual void setBorrowedPreviewEntity(DmEntity* entity) = 0;
    /// @brief 清空非持有临时预览槽位（不 delete 实体，仅解除模型引用并标脏预览模型）
    virtual void clearBorrowedPreview() = 0;

    /// @brief 开启或关闭视图的文本输入与 IME 捕获模式
    virtual void setTextInputActive(bool active) = 0;
    /// @brief 当前是否处于文本输入与 IME 捕获模式
    virtual bool isTextInputActive() const = 0;
    /// @brief 将键盘焦点交还画布
    virtual void focusView() = 0;

    /// @brief 视图画的文档图形模型（块预览与画布共用块的几何）；没有时为空
    virtual std::shared_ptr<GsModel> graphicsModel() const = 0;

    /// @brief 获得视图范围（世界坐标）
    virtual GeBox3d getViewRect() = 0;

    virtual void setIsDrawCursor(const bool& isDrawCursor) = 0;

    /// @brief 是否有命令在运行：交互命令或编辑模式（块编辑）
    virtual bool hasActiveCommand() const = 0;
    /// @brief 活动命令的 ID（命令总线上的）；没有时返回空串
    virtual QString activeCommandId() const = 0;

    /// @brief 启用坐标输入
    virtual void enableCoordinateInput() = 0;
    /// @brief 禁用坐标输入
    virtual void disableCoordinateInput() = 0;

    /// @brief 获取关联的文档对象
    virtual DmDocument* getDocument() const = 0;
    /// @brief 获取缩放因子
    virtual GeVector3d getFactor() const = 0;
};

#endif // IDOCUMENTVIEW_H
