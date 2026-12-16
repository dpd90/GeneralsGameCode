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

// FILE: FreeUnitProductionBehaviorV2.cpp ////////////////////////////////////////////////////////
//
//	GeneralsMod @feature Dimitar 06/12/2026
//	Free unit(s) leaving a finished building like a produced unit. See FreeUnitProductionBehaviorV2.h.

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/GameAudio.h"
#include "Common/Player.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameLogic/Object.h"
#include "GameLogic/Module/CreateModule.h"
#include "GameLogic/Module/FreeUnitProductionBehaviorV2.h"
#include "GameLogic/Module/ProductionUpdate.h"

//-------------------------------------------------------------------------------------------------
FreeUnitProductionBehaviorV2ModuleData::FreeUnitProductionBehaviorV2ModuleData()
{
	m_quantity = 1;
}

//-------------------------------------------------------------------------------------------------
/*static*/ void FreeUnitProductionBehaviorV2ModuleData::buildFieldParse(MultiIniFieldParse& p)
{
	UpdateModuleData::buildFieldParse(p);

	static const FieldParse dataFieldParse[] =
	{
		{ "UnitName",	INI::parseAsciiString,	nullptr, offsetof( FreeUnitProductionBehaviorV2ModuleData, m_unitName ) },
		{ "Quantity",	INI::parseInt,					nullptr, offsetof( FreeUnitProductionBehaviorV2ModuleData, m_quantity ) },
		{ nullptr, nullptr, nullptr, 0 }
	};
	p.add(dataFieldParse);
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
FreeUnitProductionBehaviorV2::FreeUnitProductionBehaviorV2( Thing *thing, const ModuleData* moduleData ) : UpdateModule( thing, moduleData )
{
	m_state = STATE_WAIT_FOR_BUILDING;
	m_remaining = getFreeUnitProductionBehaviorV2ModuleData()->m_quantity;
	m_door = DOOR_NONE_AVAILABLE;
	setWakeFrame( getObject(), UPDATE_SLEEP_NONE );
}

//-------------------------------------------------------------------------------------------------
FreeUnitProductionBehaviorV2::~FreeUnitProductionBehaviorV2()
{
}

//-------------------------------------------------------------------------------------------------
void FreeUnitProductionBehaviorV2::finish()
{
	m_state = STATE_DONE;
	m_remaining = 0;
	m_door = DOOR_NONE_AVAILABLE;
}

//-------------------------------------------------------------------------------------------------
UpdateSleepTime FreeUnitProductionBehaviorV2::update()
{
	if( m_state == STATE_DONE )
		return UPDATE_SLEEP_FOREVER;

	Object *obj = getObject();
	const FreeUnitProductionBehaviorV2ModuleData *data = getFreeUnitProductionBehaviorV2ModuleData();

	// --- same guards as SpawnBehavior's one-shot spawn ---
	if( obj->getStatusBits().test( OBJECT_STATUS_RECONSTRUCTING ) )
	{
		finish();	// rebuilt from a hole: never give the free unit again
		return UPDATE_SLEEP_FOREVER;
	}
	if( obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) || obj->testStatus( OBJECT_STATUS_SOLD ) || obj->isNeutralControlled() )
		return UPDATE_SLEEP_NONE;	// try again later

	const ThingTemplate *unitType = TheThingFactory->findTemplate( data->m_unitName );
	ExitInterface *exitInterface = obj->getObjectExitInterface();
	if( unitType == nullptr || exitInterface == nullptr || m_remaining <= 0 )
	{
		DEBUG_ASSERTCRASH( unitType != nullptr, ("FreeUnitProductionBehaviorV2: unknown UnitName '%s' on %s", data->m_unitName.str(), obj->getTemplate()->getName().str()) );
		DEBUG_ASSERTCRASH( exitInterface != nullptr, ("FreeUnitProductionBehaviorV2: %s has no exit module", obj->getTemplate()->getName().str()) );
		finish();
		return UPDATE_SLEEP_FOREVER;
	}

	ProductionUpdateInterface *production = obj->getProductionUpdateInterface();

	// --- reserve a door for the next unit ---
	if( m_state == STATE_WAIT_FOR_BUILDING )
	{
		const ExitDoorType door = exitInterface->reserveDoorForExit( unitType, nullptr );
		if( door == DOOR_NONE_AVAILABLE )
			return UPDATE_SLEEP_NONE;	// exit busy, try next frame
		m_door = door;
		m_state = STATE_WAIT_FOR_DOOR;
	}

	// --- hold the door open until it is fully open, exactly like production waits ---
	const ExitDoorType door = (ExitDoorType)m_door;
	if( production )
	{
		// Holding opens a fully closed door and stops it closing; calling it every frame also
		// catches a door that was mid-closing (it reopens once it has closed).
		production->setHoldDoorOpen( door, TRUE );
		if( !production->isDoorFullyOpen( door ) )
			return UPDATE_SLEEP_NONE;
	}

	// --- door open (or no door): let the unit out ---
	if( !createUnit( unitType, door ) )
	{
		exitInterface->unreserveDoorForExit( door );
		if( production )
			production->setHoldDoorOpen( door, FALSE );
		finish();
		return UPDATE_SLEEP_FOREVER;
	}

	--m_remaining;
	m_door = DOOR_NONE_AVAILABLE;

	if( m_remaining > 0 )
	{
		// Keep holding: the next unit reserves a door next frame and leaves through the still-open door.
		m_state = STATE_WAIT_FOR_BUILDING;
		return UPDATE_SLEEP_NONE;
	}

	// All given: release the door so ProductionUpdate waits DoorWaitOpenTime and closes it.
	if( production )
		production->setHoldDoorOpen( door, FALSE );
	finish();
	return UPDATE_SLEEP_FOREVER;
}

//-------------------------------------------------------------------------------------------------
// Mirror of the "unit finished" part of ProductionUpdate::update(), minus the queue bookkeeping.
//-------------------------------------------------------------------------------------------------
Bool FreeUnitProductionBehaviorV2::createUnit( const ThingTemplate *unitType, ExitDoorType door )
{
	Object *building = getObject();
	ExitInterface *exitInterface = building->getObjectExitInterface();
	Player *player = building->getControllingPlayer();
	if( exitInterface == nullptr || player == nullptr )
		return FALSE;

	Object *newObj = TheThingFactory->newObject( unitType, player->getDefaultTeam() );
	if( newObj == nullptr )
		return FALSE;

	newObj->setProducer( building );

	// rally point and exit path, same as a produced unit
	exitInterface->exitObjectViaDoor( newObj, door );

	// the unit's "created" voice
	AudioEventRTS voiceCreate = *newObj->getTemplate()->getVoiceCreated();
	voiceCreate.setObjectID( newObj->getID() );
	TheAudio->addAudioEvent( &voiceCreate );

	// player bookkeeping (score, AI, ...)
	player->onUnitCreated( building, newObj );

	// game side of the new unit's CreateModules, as ProductionUpdate does
	for( BehaviorModule** m = newObj->getBehaviorModules(); *m; ++m )
	{
		CreateModuleInterface* create = (*m)->getCreate();
		if( create )
			create->onBuildComplete();
	}

	// per-unit "VoiceCreate" sound (ProductionUpdate plays it for the first unit of an order)
	if( m_remaining == getFreeUnitProductionBehaviorV2ModuleData()->m_quantity )
	{
		AudioEventRTS sound = *newObj->getTemplate()->getPerUnitSound( "VoiceCreate" );
		sound.setObjectID( newObj->getID() );
		TheAudio->addAudioEvent( &sound );
	}

	return TRUE;
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void FreeUnitProductionBehaviorV2::crc( Xfer *xfer )
{
	// extend base class
	UpdateModule::crc( xfer );
}

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version */
// ------------------------------------------------------------------------------------------------
void FreeUnitProductionBehaviorV2::xfer( Xfer *xfer )
{
	// version
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// extend base class
	UpdateModule::xfer( xfer );

	xfer->xferInt( &m_state );
	xfer->xferInt( &m_remaining );
	xfer->xferInt( &m_door );
}

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void FreeUnitProductionBehaviorV2::loadPostProcess()
{
	// extend base class
	UpdateModule::loadPostProcess();
}
