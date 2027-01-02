/**
 * Copyright (c) 2011-2018 by Andrew Mustun. All rights reserved.
 * Copyright (C) 2024-2026 YiCAD Contributors
 *
 * This file is part of the YiCAD project.
 *
 * YiCAD is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * YiCAD is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */


/// @file DmAttributeDefinition.cpp
/// @brief DmAttributeDefinition 块属性定义类的实现

#include "DmAttributeDefinition.h"
#include "IDmFiler.h"
#include "DmMemento.h"
#include "DmTextStyle.h"
#include "Debug.h"
#include <cassert>

TYPESYSTEM_SOURCE(DmAttributeDefinition, DmText, 0);

namespace
{
struct DmAttributeDefinitionMemento final : IDmMemento
{
	DmEntityBaseState base;
	TextData textData;
	AttributeDefinitionData attrDefData;

	DmAttributeDefinitionMemento(DmEntityBaseState b,
								 TextData td,
								 AttributeDefinitionData ad)
		: base(std::move(b))
		, textData(std::move(td))
		, attrDefData(std::move(ad))
	{
	}
};
}  // namespace

std::unique_ptr<IDmMemento> DmAttributeDefinition::captureMemento() const
{
	TextData textSnapshot;
	captureTextState(textSnapshot);
	return std::make_unique<DmAttributeDefinitionMemento>(
		captureEntityBase(), std::move(textSnapshot), data);
}

void DmAttributeDefinition::swapMemento(IDmMemento& memento)
{
	auto* m = dynamic_cast<DmAttributeDefinitionMemento*>(&memento);
	assert(m != nullptr);
	if (!m)
	{
		return;
	}
	swapEntityBase(m->base);
	swapTextState(m->textData);
	std::swap(data, m->attrDefData);
	if (m_data && m_data->getTextStyle())
	{
		update();
	}
	else
	{
		clear();
		resetBorders();
		bumpRevision();
	}
}

DmAttributeDefinition::DmAttributeDefinition(DmEntity* parent, const TextData& textData, const AttributeDefinitionData& attrData)
	: DmText(parent, textData)
	, data(attrData)
{
}

DmEntity* DmAttributeDefinition::clone() const
{
	DmAttributeDefinition* t = new DmAttributeDefinition(*this);
	t->update();
	return t;
}

DM::EntityType DmAttributeDefinition::getEntityType() const
{
	return DM::EntityAttributeDefinition;
}

AttributeDefinitionData& DmAttributeDefinition::getAttributeDataRef()
{
	return data;
}

AttributeDefinitionData DmAttributeDefinition::getAttributeData() const
{
	return data;
}

void DmAttributeDefinition::update()
{
    bumpRevision();
	clear();

	QString text = getTag().toUpper();
	addEntitiesOfText(text);
}

QString DmAttributeDefinition::getTag() const
{
	return data.getTag();
}

void DmAttributeDefinition::setTag(const QString& tag)
{
	data.setTag(tag);
}

QString DmAttributeDefinition::getPrompt() const
{
	return data.getPrompt();
}

void DmAttributeDefinition::setPrompt(const QString& prompt)
{
	data.setPrompt(prompt);
}

void DmAttributeDefinition::filerOut(IDmFiler& filer) const
{
	DmText::filerOut(filer);
	filer.writeQString(data.getTag());
	filer.writeQString(data.getPrompt());
}

void DmAttributeDefinition::filerIn(IDmFiler& filer)
{
	DmText::filerIn(filer);
	data.setTag(filer.readQString());
	data.setPrompt(filer.readQString());
	if (!filer.deferPostLoad())
	{
		postLoadFinalize();
	}
}
