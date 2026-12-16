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

// FILE: SpecialPowerUpdateModule.h /////////////////////////////////////////////////////////////////////////////////
// Author: Kris Morness, July 2003
// Desc: Originally lived in UpdateModule.h
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Common/Module.h"
#include "Common/GameType.h"

//-------------------------------------------------------------------------------------------------
class SpecialPowerUpdateInterface
{
public:
	virtual Bool doesSpecialPowerUpdatePassScienceTest() const = 0;
	virtual ScienceType getExtraRequiredScience() const = 0; //Does this object have more than one special power module with the same spTemplate?

	virtual Bool initiateIntentToDoSpecialPower(const SpecialPowerTemplate *specialPowerTemplate, const Object *targetObj, const Coord3D *targetPos, const Waypoint *way, UnsignedInt commandOptions ) = 0;
	virtual Bool isSpecialAbility() const = 0;
	virtual Bool isSpecialPower() const = 0;
	virtual Bool isActive() const = 0;
	virtual CommandOption getCommandOption() const = 0;
	virtual Bool doesSpecialPowerHaveOverridableDestinationActive() const = 0; //Is it active now?
	virtual Bool doesSpecialPowerHaveOverridableDestination() const = 0;	//Does it have it, even if it's not active?
	virtual void setSpecialPowerOverridableDestination( const Coord3D *loc ) = 0;
	virtual Bool isPowerCurrentlyInUse( const CommandButton *command = nullptr ) const = 0;

	// GeneralsMod @feature Dimitar 11/09/2026: non-pure with a default no-op, so no existing
	// SpecialPowerUpdateInterface implementer needs to change. Called by an automatic (non-button)
	// trigger -- e.g. SwitchStateWhenDamagedBehaviorV2 -- when its trigger condition is met.
	// specialPowerTemplate lets a module confirm the call is actually meant for it (an object can
	// have more than one special power), same convention as initiateIntentToDoSpecialPower() above.
	// Returns true if the call was recognized/handled. Overridden by SwitchStateV2.
	virtual Bool notifyQualifyingDamage( const SpecialPowerTemplate *specialPowerTemplate ) { return false; }

	// GeneralsMod @feature Dimitar 02/10/2026: explicit, idempotent "be in THIS state" hook, same
	// non-pure/default-no-op shape as notifyQualifyingDamage() above. Unlike the button's toggle, the
	// caller says exactly which state it wants, so it can never drift out of sync with the receiver.
	// Called by PointDefenseUpdateV2 (SwitchStateTemplate) on every active <-> cooldown transition.
	// fireEffects = FALSE is used for silent initial/load-time syncs (no In/Out FX/OCL/Weapon).
	// Returns true if the call was recognized/handled. Overridden by SwitchStateV2.
	virtual Bool forceSwitchState( const SpecialPowerTemplate *specialPowerTemplate, Bool goToAltered, Bool fireEffects ) { return false; }

	// GeneralsMod @feature Dimitar 28/11/2026: optional charges, same non-pure/default shape as the
	// hooks above. A module that limits how many times specialPowerTemplate can be used returns the
	// charges it has left (0 = depleted); every other module returns -1 ("not charge-limited").
	// Read through Object::findSpecialPowerChargeUpdate() / isOutOfSpecialPowerCharges(), which
	// SpecialPowerModule (logic) and the control bar (UI) both use. Overridden by OCLSpecialAbilityUpdateV2.
	virtual Int getSpecialPowerChargesRemaining( const SpecialPowerTemplate *specialPowerTemplate ) const { return -1; }

	// GeneralsMod @feature Dimitar 28/11/2026: mapped image name the control bar overlays on this power's
	// command button for the current charge count (empty = no overlay). Overridden by OCLSpecialAbilityUpdateV2.
	virtual AsciiString getSpecialPowerChargeOverlayImage( const SpecialPowerTemplate *specialPowerTemplate ) const { return AsciiString::TheEmptyString; }
};

//-------------------------------------------------------------------------------------------------
class SpecialPowerUpdateModule : public UpdateModule, public SpecialPowerUpdateInterface
{

	MEMORY_POOL_GLUE_ABC( SpecialPowerUpdateModule )
	MAKE_STANDARD_MODULE_MACRO_ABC( SpecialPowerUpdateModule )

public:

	SpecialPowerUpdateModule( Thing *thing, const ModuleData* moduleData );
	// virtual destructor prototype defined by MemoryPoolObject

	//SpecialPowerUpdateInterface virtual implementations
	virtual Bool doesSpecialPowerUpdatePassScienceTest() const override;
	virtual ScienceType getExtraRequiredScience() const override { return SCIENCE_INVALID; } //Does this object have more than one special power module with the same spTemplate?

};
