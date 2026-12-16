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

// FILE: FreeUnitProductionBehaviorV2.h //////////////////////////////////////////////////////////
//
//	GeneralsMod @feature Dimitar 06/12/2026
//	Gives a building free unit(s) once, when it finishes construction, and lets them out exactly
//	like ProductionUpdate lets out a unit it built: through the building's exit (rally point, exit
//	path), opening the production door and waiting until it is FULLY open before the unit appears,
//	then letting the door wait and close with the ProductionUpdate's own timings. Plays the unit's
//	"created" voice/sounds, calls Player::onUnitCreated and the new unit's onBuildComplete create
//	modules, just like a produced unit. No production queue, no cost, no build time.
//
//	Typical use: a supply center's free starting supply truck.
//
//	Fields:
//	  UnitName = <ThingTemplate>   unit to create (required)
//	  Quantity = 1                 how many (each one goes through the door in turn)
//
//	Rules (same guards as SpawnBehavior's one-shot):
//	  - waits until the building is no longer under construction;
//	  - never fires for a building rebuilt from a hole (RECONSTRUCTING), when sold, or while
//	    neutral (civilian) controlled;
//	  - fires once per building; the state is saved with the game.
//	Without a ProductionUpdate (or with NumDoorAnimations = 0) the unit exits immediately through
//	the exit interface. The door used is the one the exit interface reserves (supply centers: 1).

#pragma once

#include "GameLogic/Module/UpdateModule.h"

class ThingTemplate;

//-------------------------------------------------------------------------------------------------
class FreeUnitProductionBehaviorV2ModuleData : public UpdateModuleData
{
public:
	AsciiString m_unitName;	///< template of the free unit
	Int m_quantity;					///< how many to give

	FreeUnitProductionBehaviorV2ModuleData();
	static void buildFieldParse(MultiIniFieldParse& p);
};

//-------------------------------------------------------------------------------------------------
class FreeUnitProductionBehaviorV2 : public UpdateModule
{

	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( FreeUnitProductionBehaviorV2, "FreeUnitProductionBehaviorV2" )
	MAKE_STANDARD_MODULE_MACRO_WITH_MODULE_DATA( FreeUnitProductionBehaviorV2, FreeUnitProductionBehaviorV2ModuleData )

public:

	FreeUnitProductionBehaviorV2( Thing *thing, const ModuleData* moduleData );
	// virtual destructor prototype provided by memory pool declaration

	virtual UpdateSleepTime update() override;

private:

	enum State
	{
		STATE_WAIT_FOR_BUILDING = 0,	///< building not finished yet
		STATE_WAIT_FOR_DOOR,					///< door reserved, waiting for it to be fully open
		STATE_DONE										///< all units given (or never will be)
	};

	Bool createUnit( const ThingTemplate *unitType, ExitDoorType door );	///< mirror of ProductionUpdate's "unit finished" code
	void finish();

	Int m_state;										///< State, saved
	Int m_remaining;								///< units still to give, saved
	Int m_door;											///< ExitDoorType currently reserved (DOOR_NONE_AVAILABLE if none), saved
};
