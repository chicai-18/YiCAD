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

/// @file MTextEditor.h
/// @brief 无控件的多行文字主画布就地编辑器核心（基于 MTextEditDocument 与安全值坐标 MTextPos）

#ifndef MTEXTEDITOR_H
#define MTEXTEDITOR_H

#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <QCursor>
#include <QObject>
#include <QString>
#include <QVariant>

#include "GePoint3d.h"
#include "MTextEditCmdManager.h"
#include "MTextEditDocument.h"

class DmMText;
class IDocumentView;
class MTextEditContext;
class QInputMethodEvent;
class QKeyEvent;
class QPoint;
class QSize;
class QTimer;

/// @brief 脱离 QWidget 的多行文字就地编辑核心，经 IDocumentView 借用预览与四层叠层就地编辑
class MTextEditor : public QObject
{
    Q_OBJECT

public:
    /// @brief 世界坐标点相对编辑框的命中区域
    enum class Position
    {
        Outside,      ///< 编辑框之外
        Inside,       ///< 编辑框内部文本区域
        Right,        ///< 右侧缩放边缘
        Bottom,       ///< 底部缩放边缘
        BottomRight   ///< 右下角缩放区域
    };

    /// @brief 编辑器交互状态
    enum class Status
    {
        Normal,       ///< 正常编辑状态
        Resizing,     ///< 拖拽缩放编辑框状态
        Selecting     ///< 拖拽框选文字状态
    };

    /// @brief 构造无控件多行文字编辑器
    /// @param mtext 正在编辑的多行文字（非持有）
    /// @param view 目标文档视图接口（非持有）
    /// @param context 编辑上下文（非持有）
    /// @param parent Qt 父对象
    MTextEditor(DmMText* mtext, IDocumentView* view, MTextEditContext* context, QObject* parent = nullptr);

    /// @brief 析构并幂等解除全部绑定与叠层
    ~MTextEditor() override;

    /// @brief 解除与文字、视图、上下文及内部命令栈的绑定（幂等）
    void detach();

    /// @brief 新建多行文字时初始化编辑框角点与空段落
    void setCornersForNew(const GePoint3d& leftTop, const GePoint3d& rightBottom);

    /// @brief 就地编辑已有文字时加载内容并设置编辑框角点与初始点击位置
    void setCornersForModify(const GePoint3d& leftTop, const GePoint3d& rightBottom,
                             const std::optional<GePoint3d>& clickPt);

    /// @brief 只读访问编辑期富文本文档
    const MTextEditDocument& document() const noexcept { return m_doc; }

    /// @brief 当前光标逻辑坐标
    MTextPos cursorPos() const noexcept { return m_cursorPos; }

    /// @brief 当前选区锚点
    MTextPos selectionAnchor() const noexcept { return m_selAnchor; }

    /// @brief 当前选区活动点
    MTextPos selectionActive() const noexcept { return m_selActive; }

    /// @brief 对称设置光标与选区（供内部撤销命令调用）
    void setCursorAndSelection(MTextPos cursor, MTextPos selAnchor, MTextPos selActive);

    /// @brief 当前编辑文档纯文本（段落间以 '\n' 分隔）
    QString plainText() const;

    /// @brief 当前编辑文档序列化后的紧凑 MText 控制串
    QString serializedContent() const;

    /// @brief 将当前编辑文档序列化结果写回 m_pMText（提交前调用）
    void syncContentToMText();

    /// @brief 对世界坐标点执行编辑框区域命中测试（边框按 10 逻辑像素容差）
    Position hitTestPosition(const GePoint3d& worldPos) const;

    /// @brief 当前交互状态
    Status getStatus() const;

    /// @brief 编辑框左上角世界坐标
    GePoint3d getLeftTop() const;

    /// @brief 编辑框右下角世界坐标
    GePoint3d getRightBottom() const;

    /// @brief 当前光标基准位置（字符基线位置，世界坐标）
    GePoint3d getCursorPos() const;

    /// @brief 光标当前是否处于可见闪烁相位
    bool isCursorVisible() const;

    /// @brief 当前是否处于格式刷状态
    bool isMatching() const;

    /// @brief 当前是否存在非零宽选区
    bool hasSelectedChar() const;

    /// @brief 当前选区的世界坐标矩形列表（每项为左下角与右上角）
    const std::vector<std::pair<GePoint3d, GePoint3d>>& selectionRects() const;

    /// @brief 处理鼠标按下事件；若落在编辑框外或非左键则返回 false
    bool handleMousePress(const GePoint3d& worldPos, Qt::MouseButton button);

    /// @brief 处理鼠标移动事件；若正在交互或命中框内/边缘则返回 true
    bool handleMouseMove(const GePoint3d& worldPos);

    /// @brief 处理鼠标释放事件；若结束了框选或缩放则返回 true
    bool handleMouseRelease(const GePoint3d& worldPos, Qt::MouseButton button);

    /// @brief 处理按键事件；被编辑器消费时返回 true 并 accept 事件
    bool handleKeyPress(QKeyEvent* e);

    /// @brief 处理输入法事件；被编辑器消费时返回 true 并 accept 事件
    bool handleInputMethodEvent(QInputMethodEvent* e);

    /// @brief 处理输入法查询（Qt::ImEnabled、Qt::ImCursorRectangle 等）
    QVariant handleInputMethodQuery(Qt::InputMethodQuery query) const;

    /// @brief 在当前光标位置插入字符串（自动替换选区并支持 Undo/Redo）
    void insertTextAtCursor(const QString& str);

    /// @brief 翻转一次光标闪烁显示相位并仅刷新叠层（供定时器与单元测试复用）
    void toggleCursorBlink();

    /// @brief 设置编辑框右下角世界坐标
    void setRightBottom(const GePoint3d& rightBottom);

    /// @brief 通知编辑器编辑框边界已变化，需要刷新叠层
    void onBoundsChanged();

public slots:
    /// @brief 视图缩放或平移后仅刷新叠层（不触发 preview 重建）
    void refreshViewOverlays();

private slots:
    void slotTimerTrigger();
    void slotTextStyleChanged();
    void slotJustificationChanged();
    void slotParaAlignmentChanged();
    void slotAddSymbol(const QString& symbol);
    void slotMatch();
    void slotUndo();
    void slotRedo();
    void slotCmdChanged();

private:
    static QCursor createSvgCursor(const QString& svgPath, const QSize& size, const QPoint& hotSpot);

    double currentUnitsPerPixel() const;
    DmTypedId<DmLineType> continuousLineTypeId() const;
    void normalizeCorners(const GePoint3d& leftTop, const GePoint3d& rightBottom);
    std::pair<GePoint3d, GePoint3d> computeCursorSegment() const;
    void rebuildOverlays();
    void notifyTextModified();
    void relayoutAndApplyPreview();
    void updateSelectRects();
    void updateCursorGeometryAndContext(bool updateToOption);
    void syncFormatToContext(const MTextCharFormat& fmt);
    MTextCharFormat currentContextFormat(const MTextEditContext* context) const;
    void applyFormatChange(std::uint32_t mask);
    void setCursorByPosition(Position pos);

    void drawEditCursorImmediately(bool draw);
    void drawSelectCoverImmediately();
    void drawCursorOrCoverBySelectStateImmediately();
    void removeEditCursor(bool stopTimer);
    void clearSelection();
    void increaseHeightIfNotEnough();

    void resizing(const GePoint3d& worldPos);
    void selecting(const GePoint3d& worldPos);

    void deleteSelectedIntoCurrentCmd();
    void saveSelectedCharsToClipboard() const;
    void matchSelectedChars(const MTextEditContext* context);

    void keyPressEvent_Undo();
    void keyPressEvent_Redo();
    void keyPressEvent_Copy();
    void keyPressEvent_Cut();
    void keyPressEvent_Paste();
    void keyPressEvent_Enter();
    void keyPressEvent_Left();
    void keyPressEvent_Right();
    void keyPressEvent_Down();
    void keyPressEvent_Up();
    void keyPressEvent_Delete();
    void keyPressEvent_Backspace();
    void keyPressEvent_Escape();

    IDocumentView* m_pView = nullptr;                                    ///< 视图接口（非持有）
    DmMText* m_pMText = nullptr;                                         ///< 编辑中的多行文字（非持有）
    MTextEditContext* m_pContext = nullptr;                              ///< 编辑上下文（非持有）
    std::unique_ptr<MTextEditContext> m_matchContext;                    ///< 格式刷快照上下文

    MTextEditDocument m_doc;                                             ///< 编辑期纯值富文本文档
    MTextPos m_cursorPos{0, 0};                                          ///< 光标安全值坐标
    bool m_cursorAtWrappedEnd = false;                                   ///< 软换行边界偏好
    MTextPos m_selAnchor{0, 0};                                          ///< 选区锚点
    MTextPos m_selActive{0, 0};                                          ///< 选区活动点

    GePoint3d m_leftTop = GePoint3d::kOrigin;                            ///< 编辑框左上角世界坐标
    GePoint3d m_rightBottom = GePoint3d::kOrigin;                        ///< 编辑框右下角世界坐标
    GePoint3d m_resizeStartRightBottom = GePoint3d::kOrigin;             ///< 拖拽缩放起始右下角世界坐标
    double m_resizeStartWidth = 0.0;                                     ///< 拖拽缩放起始定义宽度
    double m_resizeStartHeight = 0.0;                                    ///< 拖拽缩放起始定义高度

    Status m_curStatus = Status::Normal;                                 ///< 当前交互状态
    Position m_lastPos = Position::Outside;                              ///< 拖拽缩放起始命中的边缘

    std::unique_ptr<QTimer> m_timer;                                     ///< 光标 500ms 闪烁定时器
    bool m_cursorVisible = false;                                        ///< 当前光标闪烁可见状态
    QCursor m_matchCursor;                                               ///< 格式刷光标

    GePoint3d m_currentCursorPos = GePoint3d::kOrigin;                   ///< 当前光标基线位置（世界坐标）
    double m_currentCursorHeight = DEFAULT_TEXT_HEIGHT;                  ///< 当前光标高度

    std::vector<std::pair<GePoint3d, GePoint3d>> m_selectRects;          ///< 当前选区遮罩矩形（左下、右上）
    MTextEditCmdManager m_cmdManager;                                    ///< 编辑器内部撤销管理器
};

#endif // MTEXTEDITOR_H
