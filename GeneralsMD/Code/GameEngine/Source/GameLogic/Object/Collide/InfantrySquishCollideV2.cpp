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

// FILE: InfantrySquishCollideV2.cpp //////////////////////////////////////////////////////////////
//
//	GeneralsMod @feature 09/12/2026
//	See InfantrySquishCollideV2.h. onCollide() is SquishCollide::onCollide() verbatim except for the
//	configurable contact radius and the post-kill applyDirectionalCrush() step.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/ThingFactory.h"
#include "Common/Xfer.h"
#include "GameLogic/Damage.h"
#include "GameLogic/Object.h"
#include "GameLogic/Module/InfantrySquishCollideV2.h"
#include "GameLogic/Module/PhysicsUpdate.h"
#include "GameLogic/Module/HijackerUpdate.h"
#include "GameLogic/Module/SpecialAbilityUpdate.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/PartitionManager.h"

//-------------------------------------------------------------------------------------------------
void InfantrySquishCollideV2ModuleData::buildFieldParse(MultiIniFieldParse& p)
{
	CollideModuleData::buildFieldParse(p);

	static const FieldParse dataFieldParse[] =
	{
		{ "SquishRadius",	INI::parseReal,	nullptr, offsetof( InfantrySquishCollideV2ModuleData, m_squishRadius ) },
		{ "ImmobileCorpse",	INI::parseBool,	nullptr, offsetof( InfantrySquishCollideV2ModuleData, m_immobileCorpse ) },
		{ nullptr, nullptr, nullptr, 0 }
	};
	p.add(dataFieldParse);
}

//-------------------------------------------------------------------------------------------------
InfantrySquishCollideV2::InfantrySquishCollideV2( Thing *thing, const ModuleData* moduleData ) : CollideModule( thing, moduleData )
{
}

//-------------------------------------------------------------------------------------------------
InfantrySquishCollideV2::~InfantrySquishCollideV2()
{
}

//-------------------------------------------------------------------------------------------------
void InfantrySquishCollideV2::onCollide( Object *other, const Coord3D *loc, const Coord3D *normal )
{
	// Note that other == null means "collide with ground"
	if (other == nullptr)
		return;

	Object *self = getObject();

	AIUpdateInterface *ai = self->getAI();
	if( ai && ai->getGoalObject() == other )
	{
		// We are targeting the other object to do something to it -- don't get crushed while:
		// hijacking
		static NameKeyType key_HijackerUpdate = NAMEKEY( "HijackerUpdate" );
		HijackerUpdate *hijackUpdate = (HijackerUpdate*)self->findUpdateModule( key_HijackerUpdate );
		if( hijackUpdate )
			return;

		// TNT hunter placing a charge
		SpecialAbilityUpdate *saUpdate = self->findSpecialAbilityUpdate( SPECIAL_TANKHUNTER_TNT_ATTACK );
		if( saUpdate && saUpdate->isActive() )
			return;
	}

	// order matters: we want to know if IT considers ME to be an ally (a reversal of the usual situation)
	if( other->getCrusherLevel() > 0 && other->getRelationship(self) != ALLIES )
	{
		PhysicsBehavior *otherPhysics = other->getPhysics();
		if (otherPhysics == nullptr)
			return;

		// vanilla uses a hardcoded 1.0 contact radius so the vehicle has to actually hit the infantry
		Real squishRadius = getInfantrySquishCollideV2ModuleData()->m_squishRadius;
		if (squishRadius <= 0.0f)
			squishRadius = 1.0f;

		GeometryInfo myGeom = self->getGeometryInfo();
		myGeom.setMajorRadius(squishRadius);
		myGeom.setMinorRadius(squishRadius);
		if (!ThePartitionManager->geomCollidesWithGeom(other->getPosition(), other->getGeometryInfo(), other->getOrientation(),
			self->getPosition(), myGeom, self->getOrientation()))
		{
			return;
		}

		// only squish if the vehicle is moving toward us
		const Coord3D *vel = otherPhysics->getVelocity();
		const Coord3D *pos = other->getPosition();
		const Coord3D *myPos = self->getPosition();
		Coord3D to;
		to.x = myPos->x - pos->x;
		to.y = myPos->y - pos->y;
		to.z = myPos->z - pos->z;
		if (to.x * vel->x + to.y * vel->y > 0.0f)
		{
			// copy the velocity now -- the crusher's physics keeps running while we die
			Coord3D crusherVel = *vel;

			DamageInfo damageInfo;
			damageInfo.in.m_damageType = DAMAGE_CRUSH;
			damageInfo.in.m_deathType = DEATH_CRUSHED;
			damageInfo.in.m_sourceID = other->getID();
			damageInfo.in.m_amount = HUGE_DAMAGE_AMOUNT;			// make sure they die
			self->attemptDamage( &damageInfo );
			self->friend_setUndetectedDefector( FALSE );// My secret is out

			// Only orient / flag the body if the hit actually killed us (death shields,
			// invulnerability, etc. must not leave a living unit turned around and flagged).
			if( self->isEffectivelyDead() )
				applyDirectionalCrush( other, &crusherVel );
		}
	}
}

//-------------------------------------------------------------------------------------------------
/** Pick FRONTCRUSHED / BACKCRUSHED from where the vehicle comes from relative to our facing, then
	* snap our facing so the authored animation lines up exactly with the vehicle's path. */
//-------------------------------------------------------------------------------------------------
void InfantrySquishCollideV2::applyDirectionalCrush( Object *crusher, const Coord3D *crusherVel )
{
	Object *self = getObject();

	// Direction FROM us TOWARD where the vehicle is coming from = opposite of its travel direction.
	// Using its velocity (not its centre) keeps the body aligned with the vehicle's actual path even
	// when we were clipped by a corner of its footprint, and also works when it is reversing.
	Real inX = -crusherVel->x;
	Real inY = -crusherVel->y;
	Real lenSq = inX * inX + inY * inY;
	const Real TINY = 0.0001f;
	if( lenSq < TINY )
	{
		// fallback: vector from us to the crusher's centre
		inX = crusher->getPosition()->x - self->getPosition()->x;
		inY = crusher->getPosition()->y - self->getPosition()->y;
		lenSq = inX * inX + inY * inY;
		if( lenSq < TINY )
			return;
	}

	const Coord3D *facing = self->getUnitDirectionVector2D();
	Bool fromFront = ( facing->x * inX + facing->y * inY ) >= 0.0f;

	Real towardCrusher = WWMath::Atan2( inY, inX );
	if( fromFront )
	{
		// face straight into the vehicle -- he gets knocked over backwards
		self->setOrientation( towardCrusher );
	}
	else
	{
		// face straight away from the vehicle -- he gets knocked over forwards
		self->setOrientation( towardCrusher + PI );
	}

	ModelConditionFlags newCrushed;
	newCrushed.set( MODELCONDITION_FRONTCRUSHED, fromFront );
	newCrushed.set( MODELCONDITION_BACKCRUSHED, !fromFront );
	self->clearAndSetModelConditionFlags(
		MAKE_MODELCONDITION_MASK2( MODELCONDITION_BACKCRUSHED, MODELCONDITION_FRONTCRUSHED ),
		newCrushed );

	if( getInfantrySquishCollideV2ModuleData()->m_immobileCorpse )
	{
		// Flattened body: vanilla AIUpdateInterface::processCollision() lets crushers push dead infantry
		// around ("Dead infantry get pushed around by crushers"). NO_COLLISIONS makes both the partition
		// manager and Object::onCollide() skip this corpse from now on (same trick ActiveBody uses for
		// rubble). Ground collision is unaffected, so sinking still works. Saved with the object's status.
		self->setStatus( MAKE_OBJECT_STATUS_MASK( OBJECT_STATUS_NO_COLLISIONS ) );

		// AIDeadState only scrubs velocity gradually (x0.8 per frame); stop the slide right now.
		PhysicsBehavior *myPhysics = self->getPhysics();
		if( myPhysics )
			myPhysics->scrubVelocity2D( 0.0f );
	}
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void InfantrySquishCollideV2::crc( Xfer *xfer )
{
	CollideModule::crc( xfer );
}

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version
	* No per-instance state: the orientation and model condition flags it sets are saved by the
	* Object / Drawable themselves. */
// ------------------------------------------------------------------------------------------------
void InfantrySquishCollideV2::xfer( Xfer *xfer )
{
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	CollideModule::xfer( xfer );
}

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void InfantrySquishCollideV2::loadPostProcess()
{
	CollideModule::loadPostProcess();
}
