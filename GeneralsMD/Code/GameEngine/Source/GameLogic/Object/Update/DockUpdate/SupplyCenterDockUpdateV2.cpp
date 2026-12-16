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

// FILE: SupplyCenterDockUpdateV2.cpp ////////////////////////////////////////////////////////////
//
//	GeneralsMod @feature Dimitar 02/12/2026
//	One-box-per-action supply center. See SupplyCenterDockUpdateV2.h for the full description.

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/Player.h"
#include "Common/Xfer.h"
#include "GameLogic/Object.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/StealthUpdate.h"
#include "GameLogic/Module/SupplyCenterDockUpdateV2.h"
#include "GameLogic/Module/SupplyTruckAIUpdate.h"
#include "GameLogic/Module/SupplyTruckAIUpdateV2.h"
#include "GameClient/Color.h"
#include "GameClient/Drawable.h"
#include "GameClient/InGameUI.h"
#include "GameClient/GameText.h"

// ------------------------------------------------------------------------------------------------
static ModelConditionFlagType getUnloadBoxFlag( Int boxNumber )	///< boxNumber is 1-based, wraps every UNLOAD_BOX_FLAG_COUNT
{
	const Int slot = (boxNumber - 1) % SupplyCenterDockUpdateV2::UNLOAD_BOX_FLAG_COUNT;
	return (ModelConditionFlagType)( MODELCONDITION_UNLOAD_BOX01 + slot );
}

// ------------------------------------------------------------------------------------------------
static ModelConditionFlags getAllUnloadBoxFlags()
{
	ModelConditionFlags flags;
	for( Int i = 1; i <= SupplyCenterDockUpdateV2::UNLOAD_BOX_FLAG_COUNT; ++i )
		flags.set( getUnloadBoxFlag( i ) );
	return flags;
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
SupplyCenterDockUpdateV2ModuleData::SupplyCenterDockUpdateV2ModuleData()
{
}

// ------------------------------------------------------------------------------------------------
/*static*/ void SupplyCenterDockUpdateV2ModuleData::buildFieldParse(MultiIniFieldParse& p)
{
	SupplyCenterDockUpdateModuleData::buildFieldParse( p );

	// no own fields yet: whether boxes come one by one is decided by the docker (SupplyTruckAIUpdateV2)
}

///////////////////////////////////////////////////////////////////////////////////////////////////

// ------------------------------------------------------------------------------------------------
SupplyCenterDockUpdateV2::SupplyCenterDockUpdateV2( Thing *thing, const ModuleData* moduleData ) : SupplyCenterDockUpdate( thing, moduleData )
{
	m_boxesThisDock = 0;
}

// ------------------------------------------------------------------------------------------------
SupplyCenterDockUpdateV2::~SupplyCenterDockUpdateV2()
{
}

// ------------------------------------------------------------------------------------------------
void SupplyCenterDockUpdateV2::clearUnloadBoxFlags()
{
	getObject()->clearModelConditionFlags( getAllUnloadBoxFlags() );
}

// ------------------------------------------------------------------------------------------------
void SupplyCenterDockUpdateV2::setUnloadBoxFlag( Int boxNumber )
{
	// one exclusive UNLOAD_BOXnn flag per delivered box, so per-box animations restart
	getObject()->clearAndSetModelConditionFlags( getAllUnloadBoxFlags(), MAKE_MODELCONDITION_MASK( getUnloadBoxFlag( boxNumber ) ) );
}

// ------------------------------------------------------------------------------------------------
void SupplyCenterDockUpdateV2::onDockReached( Object* docker )
{
	SupplyCenterDockUpdate::onDockReached( docker );
	m_boxesThisDock = 0;
	clearUnloadBoxFlags();
}

// ------------------------------------------------------------------------------------------------
void SupplyCenterDockUpdateV2::onExitReached( Object* docker )
{
	SupplyCenterDockUpdate::onExitReached( docker );
	m_boxesThisDock = 0;
	clearUnloadBoxFlags();
}

// ------------------------------------------------------------------------------------------------
void SupplyCenterDockUpdateV2::cancelDock( Object* docker )
{
	SupplyCenterDockUpdate::cancelDock( docker );

	// cancelDock is also called for trucks that only reserved an approach slot; only reset when
	// nobody is docked any more (base class clears m_activeDocker for the active one).
	if( m_activeDocker == INVALID_ID )
	{
		m_boxesThisDock = 0;
		clearUnloadBoxFlags();
	}
}

// ------------------------------------------------------------------------------------------------
Bool SupplyCenterDockUpdateV2::action( Object* docker, Object *drone )
{
	if( docker->getAIUpdateInterface() == nullptr )
		return FALSE;

	SupplyTruckAIInterface* supplyTruckAI = docker->getAIUpdateInterface()->getSupplyTruckAIInterface();
	DEBUG_ASSERTCRASH( supplyTruckAI != nullptr, ("Something Docking with a Supply Center must have a Supply-truck like AIUpdate") );
	if( supplyTruckAI == nullptr )
		return FALSE;

	// The docking vehicle decides: only SupplyTruckAIUpdateV2 with UnloadBoxesOneByOne = Yes goes box by box.
	const SupplyTruckAIUpdateV2 *truckV2 = SupplyTruckAIUpdateV2::findOn( docker );
	if( truckV2 && truckV2->isUnloadingBoxesOneByOne() )
		return actionOneBox( docker, supplyTruckAI, truckV2 );

	// Everything at once, exactly like SupplyCenterDockUpdate. Still flag the delivery once so a
	// belt animation (UNLOAD_BOX01) plays for vehicles that unload in one go.
	const Bool hadBoxes = supplyTruckAI->getNumberBoxes() > 0;
	const Bool result = SupplyCenterDockUpdate::action( docker, drone );
	if( hadBoxes && supplyTruckAI->getNumberBoxes() == 0 )
	{
		m_boxesThisDock = 1;
		setUnloadBoxFlag( m_boxesThisDock );
	}
	return result;
}

// ------------------------------------------------------------------------------------------------
Bool SupplyCenterDockUpdateV2::actionOneBox( Object* docker, SupplyTruckAIInterface* supplyTruckAI, const SupplyTruckAIUpdateV2* truckV2 )
{
	const SupplyCenterDockUpdateV2ModuleData *data = getSupplyCenterDockUpdateV2ModuleData();

	// One box per action. Nothing left -> we are done and the docker leaves.
	if( !supplyTruckAI->loseOneBox() )
		return FALSE;

	++m_boxesThisDock;

	Player *ownerPlayer = getObject()->getControllingPlayer();
	UnsignedInt value = ownerPlayer->getSupplyBoxValue();

	// This box's share of the upgraded supply boost. Same total as the vanilla
	// (boost * deliveredBoxes / maxBoxes), split per box without losing rounding remainders.
	const Int maxBoxes = supplyTruckAI->getMaxBoxes();
	const Int boost = supplyTruckAI->getUpgradedSupplyBoost();
	if( maxBoxes > 0 && boost > 0 )
	{
		const Int before = (boost * (m_boxesThisDock - 1)) / maxBoxes;
		const Int after = (boost * m_boxesThisDock) / maxBoxes;
		if( after > before )
			value += (UnsignedInt)(after - before);
	}

	// Play the animation of the box that actually left the truck: the slot SupplyTruckAIUpdateV2
	// just emptied (= the BOXnn mesh W3DCargoDraw just hid). Fall back to delivery order if unknown.
	const Int slot = truckV2 ? truckV2->getLastUnloadedBoxSlot() : 0;
	setUnloadBoxFlag( slot > 0 ? slot : m_boxesThisDock );

	if( value > 0 )
	{
		Money *ownerPlayerMoney = ownerPlayer->getMoney();
		ownerPlayerMoney->deposit( value );
		ownerPlayer->getScoreKeeper()->addMoneyEarned( value );

		if( data->m_grantTemporaryStealthFrames > 0 )
		{
			StealthUpdate *stealth = docker->getStealth();
			// same rules as SupplyCenterDockUpdate::action
			if( getObject()->testStatus( OBJECT_STATUS_STEALTHED ) )
			{
				if( !stealth )
				{
					DEBUG_CRASH( ("SupplyCenterDockUpdateV2::action() -- It shouldn't be possible for a unit to be OBJECT_STATUS_STEALTHED without a StealthUpdate module!") );
				}
				else if( stealth->isTemporaryGrant() || !docker->testStatus( OBJECT_STATUS_CAN_STEALTH ) )
				{
					stealth->receiveGrant( TRUE, data->m_grantTemporaryStealthFrames );
				}
			}
		}
	}

	if( value > 0 && getObject()->isLogicallyVisible() )
	{
		// OY LOOK!  I AM USING LOCAL PLAYER.  Do not put anything other than TheInGameUI->addFloatingText in the block this controls!!!
		Coord3D pos;
		const Coord3D *dockerPos = docker->getPosition();
		UnicodeString moneys;
		moneys.format( TheGameText->fetch( "GUI:AddCash" ), value );
		pos.x = dockerPos->x;
		pos.y = dockerPos->y;
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y );
		Color color = ownerPlayer->getPlayerColor() | GameMakeColor( 0, 0, 0, 230 );

		TheInGameUI->addFloatingText( moneys, &pos, color );
	}

	// keep docking while there are boxes left; the next action comes after SupplyCenterActionDelay
	return supplyTruckAI->getNumberBoxes() > 0;
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void SupplyCenterDockUpdateV2::crc( Xfer *xfer )
{
	// extend base class
	SupplyCenterDockUpdate::crc( xfer );
}

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version */
// ------------------------------------------------------------------------------------------------
void SupplyCenterDockUpdateV2::xfer( Xfer *xfer )
{
	// version
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// extend base class
	SupplyCenterDockUpdate::xfer( xfer );

	xfer->xferInt( &m_boxesThisDock );
}

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void SupplyCenterDockUpdateV2::loadPostProcess()
{
	// extend base class
	SupplyCenterDockUpdate::loadPostProcess();
}
