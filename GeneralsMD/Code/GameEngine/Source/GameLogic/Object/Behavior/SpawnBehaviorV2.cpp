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

// FILE: SpawnBehaviorV2.cpp //////////////////////////////////////////////////////////////////////
// Desc:   GeneralsMod @feature Dimitar 08/12/2026 -- SpawnBehavior that keeps working while the
//         spawner rides in a container. See SpawnBehaviorV2.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/Player.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"
#include "GameLogic/Object.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/PhysicsUpdate.h"
#include "GameLogic/Module/SpawnBehaviorV2.h"

#define NONE_SPAWNED_YET (0xffffffff)	// same value as SpawnBehavior.cpp

//-------------------------------------------------------------------------------------------------
SpawnBehaviorV2::SpawnBehaviorV2( Thing *thing, const ModuleData* moduleData ) : SpawnBehavior( thing, moduleData )
{
}

//-------------------------------------------------------------------------------------------------
SpawnBehaviorV2::~SpawnBehaviorV2()
{
}

//-------------------------------------------------------------------------------------------------
DisabledMaskType SpawnBehaviorV2::getDisabledTypesToProcess() const
{
	if( getSpawnBehaviorV2ModuleData()->m_spawnWhileContained )
		return MAKE_DISABLED_MASK( DISABLED_HELD );
	return DISABLEDMASK_NONE;
}

//-------------------------------------------------------------------------------------------------
Bool SpawnBehaviorV2::createSpawn()
{
	Object *container = getObject()->getContainedBy();
	if( container && getSpawnBehaviorV2ModuleData()->m_spawnWhileContained )
		return createSpawnFromContainer( container );

	return SpawnBehavior::createSpawn();
}

//-------------------------------------------------------------------------------------------------
// Same bookkeeping as SpawnBehavior::createSpawn, but the new spawn is placed at the container: the
// spawner's own exit module (QueueProductionExitUpdate etc.) is frozen by DISABLED_HELD as well.
// Budding and the barracks initial burst don't apply here.
//-------------------------------------------------------------------------------------------------
Bool SpawnBehaviorV2::createSpawnFromContainer( Object *container )
{
	Object *parent = getObject();
	const SpawnBehaviorV2ModuleData *md = getSpawnBehaviorV2ModuleData();

	Object *newSpawn = nullptr;
	Bool reclaimedOrphan = FALSE;
	if( md->m_canReclaimOrphans && md->m_isOneShotData == FALSE )
	{
		newSpawn = reclaimOrphanSpawn();
		if( newSpawn )
			reclaimedOrphan = TRUE;
	}

	if( newSpawn == nullptr )
	{
		m_spawnTemplate = TheThingFactory->findTemplate( *m_templateNameIterator );
		if( m_spawnTemplate == nullptr )
			return FALSE;

		newSpawn = TheThingFactory->newObject( m_spawnTemplate, parent->getTeam() );
		newSpawn->getControllingPlayer()->onUnitCreated( parent, newSpawn );

		++m_templateNameIterator;
		if( m_templateNameIterator == md->m_spawnTemplateNameData.end() )
			m_templateNameIterator = md->m_spawnTemplateNameData.begin();
	}

	newSpawn->setProducer( parent );

	// Tell a slaved update who its master is.
	for( BehaviorModule** update = newSpawn->getBehaviorModules(); *update; ++update )
	{
		SlavedUpdateInterface* sdu = (*update)->getSlavedUpdateInterface();
		if( sdu != nullptr )
		{
			sdu->onEnslave( parent );
			break;
		}
	}

	m_spawnIDs.push_back( newSpawn->getID() );

	if( reclaimedOrphan == FALSE )
	{
		// ContainedSpawnOffset is in the container's model space.
		const Matrix3D *transform = container->getTransformMatrix();
		Vector3 loc( md->m_containedSpawnOffset.x, md->m_containedSpawnOffset.y, md->m_containedSpawnOffset.z );
		transform->Transform_Vector( *transform, loc, &loc );

		Coord3D createPoint;
		createPoint.x = loc.X;
		createPoint.y = loc.Y;
		createPoint.z = loc.Z;
		newSpawn->setPosition( &createPoint );
		newSpawn->setOrientation( container->getOrientation() );

		// A spawn created in the air from a moving container starts with the container's speed
		// (same kick QueueProductionExitUpdate gives).
		PhysicsBehavior *newPhysics = newSpawn->getPhysics();
		PhysicsBehavior *containerPhysics = container->getPhysics();
		Bool inAir = TheTerrainLogic && createPoint.z > TheTerrainLogic->getGroundHeight( createPoint.x, createPoint.y ) + 1.0f;
		if( newPhysics && containerPhysics && inAir )
		{
			Coord3D force = *containerPhysics->getVelocity();
			force.x *= newPhysics->getMass();
			force.y *= newPhysics->getMass();
			force.z *= newPhysics->getMass();
			newPhysics->applyMotiveForce( &force );
		}

		TheAI->pathfinder()->addObjectToPathfindMap( newSpawn );
	}

	if( md->m_isOneShotData )
		m_oneShotCountdown--;

	if( m_spawnCount == NONE_SPAWNED_YET )
		m_spawnCount = 1;
	else
		++m_spawnCount;

	return TRUE;
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void SpawnBehaviorV2::crc( Xfer *xfer )
{
	SpawnBehavior::crc( xfer );
}

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version (no own data; everything is saved by SpawnBehavior) */
// ------------------------------------------------------------------------------------------------
void SpawnBehaviorV2::xfer( Xfer *xfer )
{
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	SpawnBehavior::xfer( xfer );
}

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void SpawnBehaviorV2::loadPostProcess()
{
	SpawnBehavior::loadPostProcess();
}
