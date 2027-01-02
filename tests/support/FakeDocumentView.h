/// @file FakeDocumentView.h
/// @brief 测试用的 IDocumentView 最小实现
///
/// 交互层工具（PanZoomTool、ViewToolControl 等）只依赖 IDocumentView，
/// 不依赖具体的 GuiDocumentView（OpenGL 画布控件），这正是阶段1抽出
/// IDocumentView 接口的意义——阶段2得以脱离 Qt 界面组件对它们单独测试。
///
/// 本类只对测试真正用到的几个方法（setMouseCursor / zoomPan / redraw）
/// 记录调用，其余纯虚方法给出编译期需要的最小实现。

#ifndef YICAD_TEST_FAKE_DOCUMENT_VIEW_H
#define YICAD_TEST_FAKE_DOCUMENT_VIEW_H

#include <optional>
#include <vector>

#include <QCursor>

#include "DmEntityGroup.h"
#include "GuiGrid.h"
#include "IDocumentView.h"

class FakeDocumentView : public IDocumentView
{
public:
    // ---- 供测试断言的记录 ----
    std::vector<DM::CursorType> cursorHistory;
    std::optional<Qt::CursorShape> lastQtCursor;
    GeVector3d factor{1.0, 1.0, 0.0};
    int redrawCount = 0;
    int zoomPanCount = 0;
    int lastPanDx = 0;
    int lastPanDy = 0;
    std::vector<GuiOverlayItem> toolOverlays;
    int setToolOverlaysCount = 0;
    int clearToolOverlaysCount = 0;
    DmEntity* borrowedPreviewEntity = nullptr;
    int setBorrowedPreviewCount = 0;
    int clearBorrowedPreviewCount = 0;
    int specifyPreviewModifiedCount = 0;
    bool textInputActive = false;
    int setTextInputActiveCount = 0;
    int focusViewCount = 0;

    std::optional<DM::CursorType> lastCursor() const
    {
        return cursorHistory.empty() ? std::nullopt : std::optional<DM::CursorType>(cursorHistory.back());
    }

    // ---- IDocumentView ----
    void redraw() override { ++redrawCount; }
    void setMouseCursor(DM::CursorType c) override { cursorHistory.push_back(c); }
    void setCursor(const QCursor& cursor) override { lastQtCursor = cursor.shape(); }
    QObject* asQObject() override { return nullptr; }

    void zoomIn(double, const std::optional<GePoint3d>&) override {}
    void zoomOut(double, const std::optional<GePoint3d>&) override {}
    void zoomAuto() override {}
    void zoomPan(int dx, int dy) override
    {
        ++zoomPanCount;
        lastPanDx = dx;
        lastPanDy = dy;
    }

    void setOverlayCorners(const GePoint3d&, const GePoint3d&) override {}
    void disableOverlayBox() override {}

    void setToolOverlays(std::vector<GuiOverlayItem> items) override
    {
        toolOverlays = std::move(items);
        ++setToolOverlaysCount;
        ++redrawCount;
    }

    void clearToolOverlays() override
    {
        if (toolOverlays.empty())
        {
            return;
        }
        toolOverlays.clear();
        ++clearToolOverlaysCount;
        ++redrawCount;
    }

    // Snapper::getSnapRange()/init() 无条件解引用 getGrid() 的返回值，
    // 不能给 nullptr；用一个真实的默认构造 GuiGrid 满足它。
    GuiGrid* getGrid() const override { return &m_grid; }
    bool isGridOn() const override { return m_gridOn; }
    void setGridOn(bool on) override { m_gridOn = on; }

    void setDefaultSnapMode(SnapMode) override {}
    SnapMode getDefaultSnapMode() const override { return SnapMode{}; }
    void setSnapRestriction(DM::SnapRestriction) override {}

    GePoint3d toGui(GePoint3d v) const override { return v; }
    double toGuiDX(double d) const override { return d; }

    GePoint3d toGraph(GePoint3d v) const override { return v; }
    GePoint3d toGraph(int x, int y) const override { return GePoint3d(x, y, 0.0); }
    double toGraphX(int x) const override { return x; }
    double toGraphY(int y) const override { return y; }
    double toGraphDX(int d) const override { return d; }

    GePoint3d const& getRelativeZero() const override { return m_relativeZero; }
    void moveRelativeZero(const GePoint3d& pos) override { m_relativeZero = pos; }

    void setOrthogonalZero(const GePoint3d& pos) override { m_orthogonalZero = pos; }
    GePoint3d const& getOrthogonalZero() const override { return m_orthogonalZero; }

    bool isCleanUp() const override { return false; }

    DmEntityGroup* getPreviewContainer() override { return &m_previewContainer; }
    void specifyPreviewModified() override { ++specifyPreviewModifiedCount; }
    void setPreviewTransform(const GiTransform& transform) override { previewTransform = transform; }

    void setBorrowedPreviewEntity(DmEntity* entity) override
    {
        borrowedPreviewEntity = entity;
        ++setBorrowedPreviewCount;
        ++specifyPreviewModifiedCount;
        ++redrawCount;
    }

    void clearBorrowedPreview() override
    {
        if (!borrowedPreviewEntity)
        {
            return;
        }
        borrowedPreviewEntity = nullptr;
        ++clearBorrowedPreviewCount;
        ++specifyPreviewModifiedCount;
        ++redrawCount;
    }

    void setTextInputActive(bool active) override
    {
        textInputActive = active;
        ++setTextInputActiveCount;
    }

    bool isTextInputActive() const override { return textInputActive; }
    void focusView() override { ++focusViewCount; }
    std::shared_ptr<GsModel> graphicsModel() const override { return nullptr; }

    /// @brief 最近一次设置的预览变换（移动、复制等拖动时只改它）
    GiTransform previewTransform;

    GeBox3d getViewRect() override { return GeBox3d(); }

    void setIsDrawCursor(const bool&) override {}

    bool hasActiveCommand() const override { return false; }
    QString activeCommandId() const override { return QString(); }

    void enableCoordinateInput() override {}
    void disableCoordinateInput() override {}

    DmDocument* getDocument() const override { return nullptr; }
    GeVector3d getFactor() const override { return factor; }

private:
    GePoint3d m_relativeZero;
    GePoint3d m_orthogonalZero;
    mutable GuiGrid m_grid;               ///< getGrid() 是 const，需要 mutable 才能返回非 const 指针
    bool m_gridOn = true;                 ///< 网格显示状态
    DmEntityGroup m_previewContainer; ///< 预览实体组
};

#endif  // YICAD_TEST_FAKE_DOCUMENT_VIEW_H
