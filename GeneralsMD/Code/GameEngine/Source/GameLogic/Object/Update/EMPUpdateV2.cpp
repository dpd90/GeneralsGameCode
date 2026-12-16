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

// FILE: EMPUpdateV2.cpp /////////////////////////////////////////////////////////////////////////
// Desc:   GeneralsMod @feature Dimitar 16/12/2026: simple instant EMP pulse, see EMPUpdateV2.h
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/INI.h"
#include "Common/KindOf.h"
#include "Common/RandomValue.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameClient/Drawable.h"
#include "GameClient/ParticleSys.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Module/EMPUpdateV2.h"
#include "GameLogic/Object.h"
#include "GameLogic/ObjectIter.h"
#include "GameLogic/PartitionManager.h"

//-------------------------------------------------------------------------------------------------
EMPUpdateV2::EMPUpdateV2( Thing *thing, const ModuleData* moduleData ) : UpdateModule( thing, moduleData )
{
	m_pulsed = FALSE;
	// wake on the next update, once the creator has positioned us
}

//-------------------------------------------------------------------------------------------------
EMPUpdateV2::~EMPUpdateV2()
{
}

//-------------------------------------------------------------------------------------------------
UpdateSleepTime EMPUpdateV2::update()
{
	if( !m_pulsed )
	{
		m_pulsed = TRUE;
		doPulse();
	}
	return UPDATE_SLEEP_FOREVER;
}

//-------------------------------------------------------------------------------------------------
/** Relationship / own-building / KindOf / airborne filters. EMP_HARDENED is always immune. */
//-------------------------------------------------------------------------------------------------
Bool EMPUpdateV2::isValidVictim( Object *victim )
{
	const EMPUpdateV2ModuleData *data = getEMPUpdateV2ModuleData();
	Object *me = getObject();

	if( victim == me || victim->isEffectivelyDead() )
		return FALSE;

	if( victim->isKindOf( KINDOF_EMP_HARDENED ) )
		return FALSE;

	// KindOf filters: at least one required (if any are listed), none of the forbidden ones
	if( data->m_requiredKindOf.any() && !victim->isAnyKindOf( data->m_requiredKindOf ) )
		return FALSE;
	if( data->m_forbiddenKindOf.any() && victim->isAnyKindOf( data->m_forbiddenKindOf ) )
		return FALSE;

	// relationship to the pulse object
	if( data->m_rejectMask != 0 )
	{
		Relationship r = victim->getRelationship( me );
		if( r == ALLIES && (data->m_rejectMask & WEAPON_AFFECTS_ALLIES) )
			return FALSE;
		if( r == ENEMIES && (data->m_rejectMask & WEAPON_AFFECTS_ENEMIES) )
			return FALSE;
		if( r == NEUTRAL && (data->m_rejectMask & WEAPON_AFFECTS_NEUTRALS) )
			return FALSE;
	}

	// our own buildings
	if( data->m_doesNotAffectMyOwnBuildings && victim->isKindOf( KINDOF_STRUCTURE ) &&
			victim->getControllingPlayer() == me->getControllingPlayer() )
		return FALSE;

	// airborne targets only with AffectsAirborne
	if( victim->isAirborneTarget() && !data->m_affectsAirborne )
		return FALSE;

	return TRUE;
}

//-------------------------------------------------------------------------------------------------
void EMPUpdateV2::doPulse()
{
	const EMPUpdateV2ModuleData *data = getEMPUpdateV2ModuleData();
	Object *me = getObject();
	if( data->m_effectRadius <= 0.0f )
		return;

	const UnsignedInt now = TheGameLogic->getFrame();
	const UnsignedInt newEnd = now + data->m_disabledDuration;

	SimpleObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( me->getPosition(), data->m_effectRadius, FROM_BOUNDINGSPHERE_3D );
	MemoryPoolObjectHolder hold( iter );

	for( Object *victim = iter->first(); victim != nullptr; victim = iter->next() )
	{
		if( !isValidVictim( victim ) )
			continue;

		// flying aircraft can't be "disabled" in the air -- they go down (stock EMP behaviour)
		if( victim->isKindOf( KINDOF_AIRCRAFT ) && victim->isAirborneTarget() )
		{
			victim->kill();
			Drawable *draw = victim->getDrawable();
			if( draw )
				draw->setTintStatus( TINT_STATUS_DISABLED );
			continue;
		}

		// only ever extend an EMP disable, never shorten it. Nothing to extend -> no new sparks either.
		UnsignedInt currentEnd = victim->isDisabledByType( DISABLED_EMP ) ? victim->getDisabledUntil( DISABLED_EMP ) : 0;
		if( newEnd <= currentEnd )
			continue;

		victim->setDisabledUntil( DISABLED_EMP, newEnd );
		addDisableSparks( victim );
	}
}

//-------------------------------------------------------------------------------------------------
/** Same spark placement as stock EMPUpdate: a dome over the victim's footprint, at least 15 systems. */
//-------------------------------------------------------------------------------------------------
void EMPUpdateV2::addDisableSparks( Object *victim )
{
	const EMPUpdateV2ModuleData *data = getEMPUpdateV2ModuleData();
	const ParticleSystemTemplate *tmp = data->m_disableFXParticleSystem;
	if( tmp == nullptr || victim->getDrawable() == nullptr )
		return;

	Real victimHeight = victim->getGeometryInfo().getMaxHeightAbovePosition();
	Real victimFootprintArea = victim->getGeometryInfo().getFootprintArea();
	Real victimVolume = victimFootprintArea * MIN( victimHeight, 10.0f );
	UnsignedInt emitterCount = MAX( 15, REAL_TO_INT_CEIL( data->m_sparksPerCubicFoot * victimVolume ) );

	for( UnsignedInt e = 0; e < emitterCount; ++e )
	{
		ParticleSystem *sys = TheParticleSystemManager->createParticleSystem( tmp );
		if( sys == nullptr )
			continue;

		Coord3D offs = { 0, 0, 0 };
		victim->getGeometryInfo().makeRandomOffsetWithinFootprint( offs, ClientRandomValueClass() );
		offs.z = GameClientRandomValue( 3, victimHeight );

		// keep the sparks inside a dome over the footprint
		if( offs.length() > victimHeight )
		{
			Real restoreX = offs.x;
			Real restoreY = offs.y;
			offs.normalize();
			offs.z *= victimHeight;
			offs.x = restoreX;
			offs.y = restoreY;
		}

		sys->attachToObject( victim );
		sys->setPosition( &offs );
		sys->setSystemLifetime( MAX( 0, (Int)data->m_disabledDuration - 30 ) );
		sys->setInitialDelay( GameClientRandomValue( 1, 100 ) );
	}
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void EMPUpdateV2::crc( Xfer *xfer )
{
	UpdateModule::crc( xfer );
}

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version */
// ------------------------------------------------------------------------------------------------
void EMPUpdateV2::xfer( Xfer *xfer )
{
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	UpdateModule::xfer( xfer );

	xfer->xferBool( &m_pulsed );
}

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void EMPUpdateV2::loadPostProcess()
{
	UpdateModule::loadPostProcess();
}
