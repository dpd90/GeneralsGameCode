/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

// FILE: SupplyTruckAIUpdateV2.cpp ///////////////////////////////////////////////////////////////
//
//	GeneralsMod @feature Dimitar 02/12/2026
//	SupplyTruckAIUpdate + box slots + UnloadBoxesOneByOne. See SupplyTruckAIUpdateV2.h.

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/Xfer.h"
#include "GameLogic/LogicRandomValue.h"
#include "GameLogic/Object.h"
#include "GameLogic/Module/SupplyTruckAIUpdateV2.h"

//-------------------------------------------------------------------------------------------------
SupplyTruckAIUpdateV2ModuleData::SupplyTruckAIUpdateV2ModuleData()
{
	m_unloadBoxesOneByOne = FALSE;
	m_randomizeBoxes = FALSE;
}

//-------------------------------------------------------------------------------------------------
/*static*/ void SupplyTruckAIUpdateV2ModuleData::buildFieldParse(MultiIniFieldParse& p)
{
	SupplyTruckAIUpdateModuleData::buildFieldParse(p);

	static const FieldParse dataFieldParse[] =
	{
		{ "UnloadBoxesOneByOne",	INI::parseBool,	nullptr, offsetof( SupplyTruckAIUpdateV2ModuleData, m_unloadBoxesOneByOne ) },
		{ "RandomizeBoxes",				INI::parseBool,	nullptr, offsetof( SupplyTruckAIUpdateV2ModuleData, m_randomizeBoxes ) },
		{ nullptr, nullptr, nullptr, 0 }
	};
	p.add(dataFieldParse);
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
SupplyTruckAIUpdateV2::SupplyTruckAIUpdateV2( Thing *thing, const ModuleData* moduleData ) : SupplyTruckAIUpdate( thing, moduleData )
{
	m_lastUnloadedSlot = 0;
}

//-------------------------------------------------------------------------------------------------
SupplyTruckAIUpdateV2::~SupplyTruckAIUpdateV2()
{
}

//-------------------------------------------------------------------------------------------------
/*static*/ SupplyTruckAIUpdateV2* SupplyTruckAIUpdateV2::findOn( const Object* obj )
{
	if( obj == nullptr )
		return nullptr;

	static const NameKeyType key_truckV2 = NAMEKEY("SupplyTruckAIUpdateV2");
	return (SupplyTruckAIUpdateV2*)obj->findUpdateModule( key_truckV2 );
}

//-------------------------------------------------------------------------------------------------
Bool SupplyTruckAIUpdateV2::isBoxSlotFilled( Int slot ) const
{
	for( std::vector<Int>::const_iterator it = m_filledSlots.begin(); it != m_filledSlots.end(); ++it )
	{
		if( *it == slot )
			return TRUE;
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
Int SupplyTruckAIUpdateV2::pickSlotToFill() const
{
	const Int maxBoxes = getMaxBoxes();
	const Int emptyCount = maxBoxes - (Int)m_filledSlots.size();
	if( emptyCount <= 0 )
		return 0;

	// ordered: lowest empty slot. random: the n-th empty slot.
	Int skip = getSupplyTruckAIUpdateV2ModuleData()->m_randomizeBoxes ? GameLogicRandomValue( 0, emptyCount - 1 ) : 0;
	for( Int slot = 1; slot <= maxBoxes; ++slot )
	{
		if( isBoxSlotFilled( slot ) )
			continue;
		if( skip == 0 )
			return slot;
		--skip;
	}
	return 0;
}

//-------------------------------------------------------------------------------------------------
Int SupplyTruckAIUpdateV2::pickSlotToEmpty() const
{
	if( m_filledSlots.empty() )
		return -1;

	// ordered: last filled goes first. random: any filled slot.
	if( getSupplyTruckAIUpdateV2ModuleData()->m_randomizeBoxes )
		return GameLogicRandomValue( 0, (Int)m_filledSlots.size() - 1 );
	return (Int)m_filledSlots.size() - 1;
}

//-------------------------------------------------------------------------------------------------
void SupplyTruckAIUpdateV2::syncSlotsToBoxCount()
{
	// Box count only changes through gainOneBox/loseOneBox, so this should never do anything;
	// it just guarantees the slot list can never disagree with the real box count.
	while( (Int)m_filledSlots.size() > getNumberBoxes() )
		m_filledSlots.pop_back();
	while( (Int)m_filledSlots.size() < getNumberBoxes() )
	{
		Int slot = 0;
		for( Int s = 1; s <= getMaxBoxes() && slot == 0; ++s )
			if( !isBoxSlotFilled( s ) )
				slot = s;
		if( slot == 0 )
			break;
		m_filledSlots.push_back( slot );
	}
}

//-------------------------------------------------------------------------------------------------
Bool SupplyTruckAIUpdateV2::gainOneBox( Int remainingStock )
{
	syncSlotsToBoxCount();

	// Fill the slot BEFORE the base class runs: it notifies the draw modules, and W3DCargoDraw
	// reads the slot list right then.
	const Int slot = pickSlotToFill();
	if( slot != 0 )
		m_filledSlots.push_back( slot );

	if( !SupplyTruckAIUpdate::gainOneBox( remainingStock ) )
	{
		if( slot != 0 )
			m_filledSlots.pop_back();
		return FALSE;
	}
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
Bool SupplyTruckAIUpdateV2::loseOneBox()
{
	syncSlotsToBoxCount();

	if( getNumberBoxes() == 0 )
		return FALSE;

	// Empty the slot BEFORE the base class notifies the draw modules (see gainOneBox).
	const Int index = pickSlotToEmpty();
	Int slot = 0;
	if( index >= 0 )
	{
		slot = m_filledSlots[index];
		m_filledSlots.erase( m_filledSlots.begin() + index );
	}

	if( !SupplyTruckAIUpdate::loseOneBox() )
	{
		if( slot != 0 )
			m_filledSlots.insert( m_filledSlots.begin() + index, slot );
		return FALSE;
	}

	m_lastUnloadedSlot = slot;
	return TRUE;
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void SupplyTruckAIUpdateV2::crc( Xfer *xfer )
{
	// extend base class
	SupplyTruckAIUpdate::crc( xfer );
}

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version */
// ------------------------------------------------------------------------------------------------
void SupplyTruckAIUpdateV2::xfer( Xfer *xfer )
{
	// version
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// extend base class
	SupplyTruckAIUpdate::xfer( xfer );

	// box slots
	Int slotCount = (Int)m_filledSlots.size();
	xfer->xferInt( &slotCount );
	if( xfer->getXferMode() == XFER_SAVE )
	{
		for( std::vector<Int>::iterator it = m_filledSlots.begin(); it != m_filledSlots.end(); ++it )
		{
			Int slot = *it;
			xfer->xferInt( &slot );
		}
	}
	else
	{
		m_filledSlots.clear();
		for( Int i = 0; i < slotCount; ++i )
		{
			Int slot = 0;
			xfer->xferInt( &slot );
			m_filledSlots.push_back( slot );
		}
	}

	xfer->xferInt( &m_lastUnloadedSlot );
}

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void SupplyTruckAIUpdateV2::loadPostProcess()
{
	// extend base class
	SupplyTruckAIUpdate::loadPostProcess();
}
