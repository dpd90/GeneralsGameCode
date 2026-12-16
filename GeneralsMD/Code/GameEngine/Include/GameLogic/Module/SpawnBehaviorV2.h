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

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// FILE: SpawnBehaviorV2.h ////////////////////////////////////////////////////////////////////////
// Desc:   GeneralsMod @feature Dimitar 08/12/2026 -- SpawnBehavior that keeps working while the
//         spawner rides in a container.
//
//         A unit inside a transport/rider vehicle is DISABLED_HELD, and vanilla SpawnBehavior (like
//         every update module) is not updated while disabled. Dead spawns were only replaced once the
//         spawner got out again. (Colonel Burton riding an Assault Drone lost his drones for good.)
//
//         Everything vanilla SpawnBehavior does is unchanged (same fields, same save data). New:
//           SpawnWhileContained = Yes   keep updating while DISABLED_HELD. While the spawner is inside
//                                       a container, new spawns are created at the container instead
//                                       of through the spawner's own exit module (which is frozen too).
//           ContainedSpawnOffset        where, in the container's model space (default X:0 Y:0 Z:10).
//
//         Example:
//           Behavior = SpawnBehaviorV2 ModuleTag_DroneSpawn
//             SpawnNumber          = 2
//             SpawnReplaceDelay    = 20000
//             SpawnTemplateName    = SupW_AmericaVehicleBurtonDrone
//             SpawnedRequireSpawner = Yes
//             SlavesHaveFreeWill   = Yes
//             SpawnWhileContained  = Yes
//             ContainedSpawnOffset = X:0 Y:0 Z:10
//           End
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "GameLogic/Module/SpawnBehavior.h"

//-------------------------------------------------------------------------------------------------
class SpawnBehaviorV2ModuleData : public SpawnBehaviorModuleData
{
public:
	Bool m_spawnWhileContained;		///< keep spawning while held inside a container
	Coord3D m_containedSpawnOffset;	///< spawn point in the container's model space

	SpawnBehaviorV2ModuleData()
	{
		m_spawnWhileContained = FALSE;
		m_containedSpawnOffset.x = 0.0f;
		m_containedSpawnOffset.y = 0.0f;
		m_containedSpawnOffset.z = 10.0f;
	}

	static void buildFieldParse(MultiIniFieldParse& p)
	{
		SpawnBehaviorModuleData::buildFieldParse(p);
		static const FieldParse dataFieldParse[] =
		{
			{ "SpawnWhileContained",	INI::parseBool,			nullptr, offsetof( SpawnBehaviorV2ModuleData, m_spawnWhileContained ) },
			{ "ContainedSpawnOffset",	INI::parseCoord3D,	nullptr, offsetof( SpawnBehaviorV2ModuleData, m_containedSpawnOffset ) },
			{ nullptr, nullptr, nullptr, 0 }
		};
		p.add(dataFieldParse);
	}
};

//-------------------------------------------------------------------------------------------------
class SpawnBehaviorV2 : public SpawnBehavior
{

	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( SpawnBehaviorV2, "SpawnBehaviorV2" )
	MAKE_STANDARD_MODULE_MACRO_WITH_MODULE_DATA( SpawnBehaviorV2, SpawnBehaviorV2ModuleData )

public:

	SpawnBehaviorV2( Thing *thing, const ModuleData* moduleData );
	// virtual destructor prototype provided by memory pool declaration

	/// Updated while DISABLED_HELD (riding in a container) when SpawnWhileContained = Yes.
	virtual DisabledMaskType getDisabledTypesToProcess() const override;

protected:

	virtual Bool createSpawn() override;

private:

	Bool createSpawnFromContainer( Object *container );	///< SpawnWhileContained path
};
