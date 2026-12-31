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

/// @file UISnapWidget.cpp
/// @brief 捕捉模式工具栏控件，仅做命令转发与状态展示

#include "UISnapWidget.h"

#include <utility>

#include <QHBoxLayout>
#include <QPixmap>
#include <QSignalBlocker>

#include "DraftingSettings.h"

namespace
{
/// @brief 同步单个捕捉按钮的勾选状态与打勾图标
void applyButtonState(QPushButton* button, QLabel* checkLabel, bool checked)
{
    if (button)
    {
        const QSignalBlocker blocker(button);
        button->setChecked(checked);
    }
    if (checkLabel)
    {
        checkLabel->setPixmap(checked ? QPixmap(QStringLiteral(":/ribbon/bottom/check_mark.svg")) : QPixmap());
    }
}
}  // namespace

UISnapWidget::UISnapWidget(QWidget* parent, DraftingSettings& draftingSettings, CommandActivator activateCommand)
    : QWidget(parent)
    , m_draftingSettings(draftingSettings)
    , m_activateCommand(std::move(activateCommand))
{
    this->resize(100, 150);

    layout1 = new QHBoxLayout();
    layout2 = new QHBoxLayout();
    layout3 = new QHBoxLayout();
    layout4 = new QHBoxLayout();
    layout5 = new QHBoxLayout();
    layout6 = new QHBoxLayout();

    //-------------------------------------------------------------------------------------------------------------------------
    m_pTextLable = new QLabel();
    m_pTextLable->setFixedSize(60, 20);
    m_pTextLable->setText(QObject::tr("SnapGrid"));
    m_pTextLable->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_pCheckGridLable = new QLabel;
    m_pCheckGridLable->setFixedSize(20, 20);

    m_pIconLable = new QLabel;
    m_pIconLable->setFixedSize(20, 20);

    m_pSnapGrid = new QPushButton();
    m_pSnapGrid->setCheckable(true);
    m_pSnapGrid->setFixedSize(100, 20);
    m_pSnapGrid->setObjectName(tr("SnapGrid"));
    bindSnapButton(m_pSnapGrid, "snap.grid");

    layout1->setContentsMargins(0, 0, 0, 0);
    layout1->setSpacing(0);
    layout1->addWidget(m_pCheckGridLable);
    layout1->addWidget(m_pIconLable);
    layout1->addWidget(m_pTextLable);
    layout1->addStretch();
    m_pSnapGrid->setLayout(layout1);

    //--------------------------------------------------------------------------------------------------------------------------
    m_pTextLable = new QLabel;
    m_pTextLable->setFixedSize(60, 20);
    m_pTextLable->setText(QObject::tr("SnapEnd"));
    m_pTextLable->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_pCheckEndLable = new QLabel;
    m_pCheckEndLable->setFixedSize(20, 20);

    m_pIconLable = new QLabel;
    m_pIconLable->setFixedSize(20, 20);
    QPixmap pixmapSnapEnd(":/ribbon/snap_point/snap_endpoint.svg");
    pixmapSnapEnd = pixmapSnapEnd.scaled(20, 20, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    m_pIconLable->setPixmap(pixmapSnapEnd);

    m_pSnapEnd = new QPushButton();
    m_pSnapEnd->setObjectName(QObject::tr("SnapEnd"));
    m_pSnapEnd->setCheckable(true);
    m_pSnapEnd->setFixedSize(100, 20);
    bindSnapButton(m_pSnapEnd, "snap.endpoint");

    layout2->setContentsMargins(0, 0, 0, 0);
    layout2->setSpacing(0);
    layout2->addWidget(m_pCheckEndLable);
    layout2->addWidget(m_pIconLable);
    layout2->addStretch(1);
    layout2->addWidget(m_pTextLable);
    m_pSnapEnd->setLayout(layout2);

    //-------------------------------------------------------------------------------------------------------------------------------------
    m_pTextLable = new QLabel;
    m_pTextLable->setFixedSize(60, 20);
    m_pTextLable->setText(QObject::tr("SnapEntity"));
    m_pTextLable->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_pCheckEntityLable = new QLabel;
    m_pCheckEntityLable->setFixedSize(20, 20);

    m_pIconLable = new QLabel;
    m_pIconLable->setFixedSize(20, 20);
    QPixmap pixmapSnapOnEntity(":/ribbon/snap_point/snap_on_entity.svg");
    pixmapSnapOnEntity = pixmapSnapOnEntity.scaled(20, 20, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    m_pIconLable->setPixmap(pixmapSnapOnEntity);

    m_pSnapOnEntity = new QPushButton();
    m_pSnapOnEntity->setObjectName(tr("SnapEntity"));
    m_pSnapOnEntity->setCheckable(true);
    m_pSnapOnEntity->setFixedSize(100, 20);
    bindSnapButton(m_pSnapOnEntity, "snap.on_entity");

    layout3->setContentsMargins(0, 0, 0, 0);
    layout3->setSpacing(0);
    layout3->addWidget(m_pCheckEntityLable);
    layout3->addWidget(m_pIconLable);
    layout3->addStretch(1);
    layout3->addWidget(m_pTextLable);
    m_pSnapOnEntity->setLayout(layout3);

    //-----------------------------------------------------------------------------------------------------------------------------
    m_pTextLable = new QLabel;
    m_pTextLable->setFixedSize(60, 20);
    m_pTextLable->setText(QObject::tr("SnapCenter"));
    m_pTextLable->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_pCheckCenterLable = new QLabel;
    m_pCheckCenterLable->setFixedSize(20, 20);

    m_pIconLable = new QLabel;
    m_pIconLable->setFixedSize(20, 20);
    QPixmap pixmapSnapCenter(":/ribbon/snap_point/snap_center.svg");
    pixmapSnapCenter = pixmapSnapCenter.scaled(20, 20, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    m_pIconLable->setPixmap(pixmapSnapCenter);

    m_pSnapCenter = new QPushButton();
    m_pSnapCenter->setObjectName(tr("SnapCenter"));
    m_pSnapCenter->setCheckable(true);
    m_pSnapCenter->setFixedSize(100, 20);
    bindSnapButton(m_pSnapCenter, "snap.center");

    layout4->setContentsMargins(0, 0, 0, 0);
    layout4->setSpacing(0);
    layout4->addWidget(m_pCheckCenterLable);
    layout4->addWidget(m_pIconLable);
    layout4->addStretch(1);
    layout4->addWidget(m_pTextLable);
    m_pSnapCenter->setLayout(layout4);

    //----------------------------------------------------------------------------------------------------------------------------
    m_pTextLable = new QLabel;
    m_pTextLable->setFixedSize(60, 20);
    m_pTextLable->setText(QObject::tr("SnapMiddle"));
    m_pTextLable->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_pCheckMiddleLable = new QLabel;
    m_pCheckMiddleLable->setFixedSize(20, 20);

    m_pIconLable = new QLabel;
    m_pIconLable->setFixedSize(20, 20);
    QPixmap pixmapSnapMiddle(":/ribbon/snap_point/snap_middle.svg");
    pixmapSnapMiddle = pixmapSnapMiddle.scaled(20, 20, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    m_pIconLable->setPixmap(pixmapSnapMiddle);

    m_pSnapMiddle = new QPushButton();
    m_pSnapMiddle->setObjectName(tr("SnapMiddle"));
    m_pSnapMiddle->setCheckable(true);
    m_pSnapMiddle->setFixedSize(100, 20);
    bindSnapButton(m_pSnapMiddle, "snap.middle");

    layout5->setContentsMargins(0, 0, 0, 0);
    layout5->setSpacing(0);
    layout5->addWidget(m_pCheckMiddleLable);
    layout5->addWidget(m_pIconLable);
    layout5->addStretch(1);
    layout5->addWidget(m_pTextLable);
    m_pSnapMiddle->setLayout(layout5);

    //-------------------------------------------------------------------------------------------------------------------------------------
    m_pTextLable = new QLabel;
    m_pTextLable->setFixedSize(60, 20);
    m_pTextLable->setText(QObject::tr("SnapIntersection"));
    m_pTextLable->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_pCheckIntersectionLable = new QLabel;
    m_pCheckIntersectionLable->setFixedSize(20, 20);

    m_pIconLable = new QLabel;
    m_pIconLable->setFixedSize(20, 20);
    QPixmap pixmapSnapIntersection(":/ribbon/snap_point/snap_intersection.svg");
    pixmapSnapIntersection = pixmapSnapIntersection.scaled(20, 20, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    m_pIconLable->setPixmap(pixmapSnapIntersection);

    m_pSnapIntersection = new QPushButton();
    m_pSnapIntersection->setObjectName(tr("SnapIntersection"));
    m_pSnapIntersection->setCheckable(true);
    m_pSnapIntersection->setFixedSize(100, 20);
    bindSnapButton(m_pSnapIntersection, "snap.intersection");

    layout6->setContentsMargins(0, 0, 0, 0);
    layout6->setSpacing(0);
    layout6->addWidget(m_pCheckIntersectionLable);
    layout6->addWidget(m_pIconLable);
    layout6->addStretch(1);
    layout6->addWidget(m_pTextLable);
    m_pSnapIntersection->setLayout(layout6);

    //-------------------------------------------------------------------------------------------------------------------------------------
    layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 5, 0, 5);
    layout->setSpacing(10);
    layout->addWidget(m_pSnapGrid);
    layout->addWidget(m_pSnapEnd);
    layout->addWidget(m_pSnapOnEntity);
    layout->addWidget(m_pSnapCenter);
    layout->addWidget(m_pSnapMiddle);
    layout->addWidget(m_pSnapIntersection);

    connect(&m_draftingSettings, &DraftingSettings::snapModeChanged, this, &UISnapWidget::syncFromSnapMode);
    syncFromSnapMode(m_draftingSettings.snapMode());
}

UISnapWidget::~UISnapWidget() = default;

void UISnapWidget::bindSnapButton(QPushButton* button, const char* commandId)
{
    const QString id = QString::fromLatin1(commandId);
    connect(button, &QPushButton::clicked, this, [this, id]()
    {
        if (m_activateCommand)
        {
            m_activateCommand(id);
        }
        // 若命令未注册或未改变状态，按当前真值兜底恢复勾选显示
        syncFromSnapMode(m_draftingSettings.snapMode());
    });
}

void UISnapWidget::syncFromSnapMode(const SnapMode& mode)
{
    applyButtonState(m_pSnapGrid, m_pCheckGridLable, mode.snapGrid);
    applyButtonState(m_pSnapEnd, m_pCheckEndLable, mode.snapEndpoint);
    applyButtonState(m_pSnapOnEntity, m_pCheckEntityLable, mode.snapOnEntity);
    applyButtonState(m_pSnapCenter, m_pCheckCenterLable, mode.snapCenter);
    applyButtonState(m_pSnapMiddle, m_pCheckMiddleLable, mode.snapMiddle);
    applyButtonState(m_pSnapIntersection, m_pCheckIntersectionLable, mode.snapIntersection);
}
