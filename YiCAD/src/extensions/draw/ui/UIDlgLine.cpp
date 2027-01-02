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

/// @file UIDlgLine.cpp
/// @brief 直线属性编辑对话框

#include "UIDlgLine.h"

#include <QPushButton>

#include "DmLine.h"
#include "DmDocument.h"
#include "Math2d.h"
#include "Transaction.h"

UIDlgLine::UIDlgLine(QWidget* parent, bool modal, Qt::WindowFlags fl)
    : QDialog(parent, fl)
{
    setModal(modal);
    setupUi(this);

    this->buttonBox->button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
    this->buttonBox->button(QDialogButtonBox::Ok)->setText(tr("OK"));
}

UIDlgLine::~UIDlgLine()
{
}

void UIDlgLine::languageChange()
{
    retranslateUi(this);
}

void UIDlgLine::setLine(DmLine& l)
{
    m_pLine = &l;
    wPen->setPen(m_pLine->getPen(false), true, tr("Pen"));
    wPen->setLineTypeScale(m_pLine->getLineTypeScale());
    DmDocument* document = m_pLine->getDocument();
    if (document != nullptr)
    {
        cbLayer->init(*(document->getLayerTable()), false);
    }
    DmLayer* lay = m_pLine->getLayer(false);
    if (lay != nullptr)
    {
        cbLayer->setLayer(*lay);
    }
    QString s;
    const GePoint3d startPt = m_pLine->getStartpoint().value_or(GePoint3d::kOrigin);
    const GePoint3d endPt = m_pLine->getEndpoint().value_or(GePoint3d::kOrigin);
    s.setNum(startPt.x);
    leStartX->setText(s);
    s.setNum(startPt.y);
    leStartY->setText(s);
    s.setNum(endPt.x);
    leEndX->setText(s);
    s.setNum(endPt.y);
    leEndY->setText(s);
}

void UIDlgLine::updateLine()
{
    Transaction t(tr("Modify line").toStdString(), m_pLine->getDocument());
    t.start();
    m_pLine->getDocument()->activeSpace()->startModify(m_pLine);
    m_pLine->setStartpoint(GePoint3d(Math2d::eval(leStartX->text()), Math2d::eval(leStartY->text()), 0.0));
    m_pLine->setEndpoint(GePoint3d(Math2d::eval(leEndX->text()), Math2d::eval(leEndY->text()), 0.0));
    m_pLine->setPen(wPen->getPen());
    m_pLine->setLineTypeScale(wPen->getLineTypeScale());
    m_pLine->setLayer(cbLayer->currentText());
    t.commit();
}
