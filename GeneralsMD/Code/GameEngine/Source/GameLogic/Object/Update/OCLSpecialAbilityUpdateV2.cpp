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

// FILE: OCLSpecialAbilityUpdateV2.cpp //////////////////////////////////////////////////////////////
//	GeneralsMod @feature Dimitar 28/11/2026
//	SpecialAbilityUpdate + OCL at the target on trigger + optional charges. See the header for details.
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/SpecialPower.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"

#include "GameClient/ControlBar.h"
#include "GameClient/Drawable.h"

#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/ObjectCreationList.h"
#include "GameLogic/Module/OCLSpecialAbilityUpdateV2.h"

//-------------------------------------------------------------------------------------------------
OCLSpecialAbilityUpdateV2::OCLSpecialAbilityUpdateV2( Thing *thing, const ModuleData* moduleData ) : SpecialAbilityUpdate( thing, moduleData )
{
	m_chargesUsed = 0;
	m_conditionWhileActiveSet = FALSE;
}

//-------------------------------------------------------------------------------------------------
OCLSpecialAbilityUpdateV2::~OCLSpecialAbilityUpdateV2()
{
	// nothing of our own to clean up; ~SpecialAbilityUpdate() does its own onExit()
}

//-------------------------------------------------------------------------------------------------
Bool OCLSpecialAbilityUpdateV2::isMyTemplate( const SpecialPowerTemplate *specialPowerTemplate ) const
{
	return specialPowerTemplate != nullptr && specialPowerTemplate == getOCLSpecialAbilityUpdateV2ModuleData()->m_specialPowerTemplate;
}

//-------------------------------------------------------------------------------------------------
UnsignedInt OCLSpecialAbilityUpdateV2::getChargesRemaining() const
{
	const UnsignedInt charges = getOCLSpecialAbilityUpdateV2ModuleData()->m_charges;
	return (charges > m_chargesUsed) ? (charges - m_chargesUsed) : 0;
}

//-------------------------------------------------------------------------------------------------
Int OCLSpecialAbilityUpdateV2::getSpecialPowerChargesRemaining( const SpecialPowerTemplate *specialPowerTemplate ) const
{
	if( !usesCharges() || !isMyTemplate( specialPowerTemplate ) )
		return -1; // not charge-limited (or not our power)

	return (Int)getChargesRemaining();
}

//-------------------------------------------------------------------------------------------------
AsciiString OCLSpecialAbilityUpdateV2::getSpecialPowerChargeOverlayImage( const SpecialPowerTemplate *specialPowerTemplate ) const
{
	if( !usesCharges() || !isMyTemplate( specialPowerTemplate ) )
		return AsciiString::TheEmptyString;

	const std::vector<AsciiString> &images = getOCLSpecialAbilityUpdateV2ModuleData()->m_chargeOverlayImages;
	const UnsignedInt remaining = getChargesRemaining();
	if( remaining == 0 || images.empty() )
		return AsciiString::TheEmptyString;

	// images[n-1] is shown while n charges are left; more charges than images -> the last image
	const size_t index = ( remaining < images.size() ? remaining : images.size() ) - 1;
	return images[ index ];
}

//-------------------------------------------------------------------------------------------------
Bool OCLSpecialAbilityUpdateV2::initiateIntentToDoSpecialPower( const SpecialPowerTemplate *specialPowerTemplate,
																																const Object *targetObj,
																																const Coord3D *targetPos,
																																const Waypoint *way,
																																UnsignedInt commandOptions )
{
	// Defense in depth: SpecialPowerModule::canDoSpecialPower() already refuses a power with no
	// charges left before it ever gets here, but never start the ability without a charge.
	if( isMyTemplate( specialPowerTemplate ) && usesCharges() && getChargesRemaining() == 0 )
	{
		DEBUG_LOG(( "OCLSpecialAbilityUpdateV2: %s (id %d) refused '%s' -- no charges left",
			getObject()->getTemplate()->getName().str(), getObject()->getID(), specialPowerTemplate->getName().str() ));
		return FALSE;
	}

	const Bool started = SpecialAbilityUpdate::initiateIntentToDoSpecialPower( specialPowerTemplate, targetObj, targetPos, way, commandOptions );
	if( started )
		setConditionWhileActive( TRUE );

	return started;
}

//-------------------------------------------------------------------------------------------------
void OCLSpecialAbilityUpdateV2::setConditionWhileActive( Bool on )
{
	const ModelConditionFlagType flag = getOCLSpecialAbilityUpdateV2ModuleData()->m_conditionWhileActive;
	if( flag == MODELCONDITION_INVALID )
		return;

	if( on )
		getObject()->setModelConditionState( flag );
	else
		getObject()->clearModelConditionState( flag );

	m_conditionWhileActiveSet = on;
}

//-------------------------------------------------------------------------------------------------
Bool OCLSpecialAbilityUpdateV2::overrideTaskCompleteSound( AudioEventRTS &event ) const
{
	// Always ours: TaskCompleteSound if set, otherwise silence. Never the object's VoiceTaskComplete,
	// which on units with another special ability (ranger: capture building) is that ability's line.
	event = getOCLSpecialAbilityUpdateV2ModuleData()->m_taskCompleteSound;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
void OCLSpecialAbilityUpdateV2::onExit( Bool cleanup )
{
	SpecialAbilityUpdate::onExit( cleanup );

	// Every way the ability ends comes through here: finished, cancelled by a new order, target
	// lost, stopped by another special ability starting (e.g. capture building), owner died.
	// Clear in the same frame so the next ability's own UNPACKING/PACKING never shows our variant.
	if( m_conditionWhileActiveSet )
		setConditionWhileActive( FALSE );
}

//-------------------------------------------------------------------------------------------------
void OCLSpecialAbilityUpdateV2::triggerAbilityEffect()
{
	const OCLSpecialAbilityUpdateV2ModuleData *data = getOCLSpecialAbilityUpdateV2ModuleData();
	Object *self = getObject();

	// Only reachable through a persistent re-trigger after the last charge (see the header):
	// nothing left to spend, so no effect at all.
	if( usesCharges() && getChargesRemaining() == 0 )
	{
		DEBUG_LOG(( "OCLSpecialAbilityUpdateV2: %s (id %d) trigger skipped -- no charges left",
			self->getTemplate()->getName().str(), self->getID() ));
		return;
	}

	// Vanilla part: XP / skill points, TriggerSound, LoseStealthOnTrigger. Its per-type switch has
	// no case for SPECIAL_OCL_ABILITY, so it adds nothing else.
	SpecialAbilityUpdate::triggerAbilityEffect();

	// Where: the target object's current position, else the target location, else ourselves
	// (a no-target command). The all-zero test matches how SpecialAbilityUpdate marks "no position".
	Coord3D where = getAbilityTargetPos();
	if( getAbilityTargetID() != INVALID_ID )
	{
		Object *target = TheGameLogic->findObjectByID( getAbilityTargetID() );
		if( target )
			where = *target->getPosition();
	}
	else if( !( where.x || where.y || where.z ) )
	{
		where = *self->getPosition();
	}

	if( data->m_ocl )
		ObjectCreationList::create( data->m_ocl, self, &where, &where, self->getOrientation() );

	if( usesCharges() )
	{
		++m_chargesUsed;

		DEBUG_LOG(( "OCLSpecialAbilityUpdateV2: %s (id %d) triggered at (%.1f, %.1f, %.1f), charges left %u/%u",
			self->getTemplate()->getName().str(), self->getID(), where.x, where.y, where.z,
			getChargesRemaining(), data->m_charges ));

		// Out of charges: the button has to disappear. Rebuild the control bar if this unit is
		// selected, so the multi-select union drops the button too (same as Object::removeUpgrade()).
		if( getChargesRemaining() == 0 && TheControlBar && self->getDrawable() && self->getDrawable()->isSelected() )
			TheControlBar->markUIDirty();
	}
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void OCLSpecialAbilityUpdateV2::crc( Xfer *xfer )
{
	// extend base class
	SpecialAbilityUpdate::crc( xfer );
}

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version
	* 2: m_conditionWhileActiveSet */
// ------------------------------------------------------------------------------------------------
void OCLSpecialAbilityUpdateV2::xfer( Xfer *xfer )
{
	// version
	XferVersion currentVersion = 2;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// extend base class
	SpecialAbilityUpdate::xfer( xfer );

	// charges used
	xfer->xferUnsignedInt( &m_chargesUsed );

	// condition while active
	if( version >= 2 )
		xfer->xferBool( &m_conditionWhileActiveSet );
}

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void OCLSpecialAbilityUpdateV2::loadPostProcess()
{
	// extend base class
	SpecialAbilityUpdate::loadPostProcess();
}
