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

// FILE: SwitchStateV2.h //////////////////////////////////////////////////////////////////////////
// Desc:   Flips a unit between two fully-specified configurations (model condition, weapon set,
//         armor set, status bit, command set override, locomotor set) in place, with no Contain
//         module and no second unit involved. Optionally auto-reverts to DefaultState after
//         Lifetime frames; a Lifetime of 0 means the switch is permanent until manually toggled
//         back.
//
//         GeneralsMod @feature Dimitar 14/09/2026: if ConditionStateType is given in INI, this
//         module switches into a much simpler mode instead -- DefaultState/AlteredState are
//         completely ignored (model condition, weapon set, armor set, status bit, command set
//         override, locomotor set all stay untouched), and toggling just sets/clears that one
//         ModelConditionFlagType flag. Everything else about the module (WeaponIn/Out, OCLIn/Out,
//         FXListIn/Out, Lifetime, the button/damage triggers) works identically either way -- this
//         is purely an alternate, cheaper way to drive the "what changes" half of the module, for
//         cases that only ever needed a single condition flag and don't want to fill out two full
//         SwitchStateInfo blocks to get it.
//
//         This module holds the state and does the actual work. It cannot also be what the
//         CommandButton (Command = SPECIAL_POWER) talks to directly, because Object::doSpecialPower
//         only ever looks for a module satisfying SpecialPowerModuleInterface (getSpecialPower()),
//         and the GameLogic update scheduler only ever schedules real UpdateModule* instances -- a
//         single class cannot be both without multiply inheriting from two incompatible concrete
//         BehaviorModule branches. So the button-facing half lives in the companion module
//         SwitchStateV2Activate (see SwitchStateV2Activate.h); both must be given on the object
//         with the SAME SpecialPowerTemplate so they find each other. This mirrors how the retail
//         game already pairs SpecialAbility (trigger) with SpecialAbilityUpdate (the module that
//         actually does the work).
//
//         GeneralsMod @feature Dimitar 11/09/2026: an object can optionally also (or instead) carry a
//         SwitchStateWhenDamagedBehaviorV2 module sharing the same SpecialPowerTemplate, to trigger the
//         switch automatically off qualifying damage rather than (or in addition to) the button. It
//         calls notifyQualifyingDamage() below instead of initiateIntentToDoSpecialPower() -- see that
//         method's declaration comment for how its semantics differ from the button's toggle.
//
//         GeneralsMod @feature Dimitar 09/12/2026: AlteredWhileDisabled = EMP SUBDUED ... (names with or
//         without DISABLED_; default none). While the unit is disabled by any of these, it is held in
//         AlteredState (WeaponIn/OCLIn/FXListIn play if it wasn't Altered already). When the last of those
//         disables ends, it returns to the state it had before (WeaponOut/OCLOut/FXListOut if that is
//         DefaultState). A Lifetime revert that came due during the disable happens then. Button presses,
//         damage triggers and forceSwitchState() calls during the disable only change the state it returns
//         to. Polls the disable state every 3 frames, only when the field is set. Don't use it on a
//         SwitchStateV2 driven by PointDefenseUpdateV2 -- give that one DisabledTypes instead.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

// USER INCLUDES //////////////////////////////////////////////////////////////////////////////////
#include "GameLogic/Module/SpecialPowerUpdateModule.h"

// FORWARD REFERENCES /////////////////////////////////////////////////////////////////////////////
enum ModelConditionFlagType CPP_11(: Int);
enum WeaponSetType CPP_11(: Int);
enum ArmorSetType CPP_11(: Int);
enum ObjectStatusType CPP_11(: Int);
enum LocomotorSetType CPP_11(: Int);
class WeaponTemplate;
class Weapon;
class FXList;
class ObjectCreationList;

//-------------------------------------------------------------------------------------------------
// One full configuration for the unit -- everything SwitchStateV2 is allowed to change about the
// object. DefaultState and AlteredState are each one of these; toggling flips between them. Every
// field must be given in the INI (duplicate the current value in both states for anything that
// should not change).
struct SwitchStateInfo
{
	ModelConditionFlagType	m_modelCondition;
	WeaponSetType						m_weaponSetFlag;
	ArmorSetType						m_armorSetFlag;
	ObjectStatusType				m_objectStatusType;
	AsciiString							m_commandSet;
	LocomotorSetType				m_locomotorSetType;

	SwitchStateInfo();
};

//-------------------------------------------------------------------------------------------------
class SwitchStateV2ModuleData : public UpdateModuleData
{
public:

	const SpecialPowerTemplate*	m_specialPowerTemplate;	///< must match the SpecialPowerTemplate on the companion SwitchStateV2Activate module
	SwitchStateInfo								m_defaultState;
	SwitchStateInfo								m_alteredState;
	ModelConditionFlagType				m_conditionState;					///< optional; if not MODELCONDITION_INVALID, completely REPLACES DefaultState/AlteredState -- toggling just sets/clears this one flag instead. MODELCONDITION_INVALID (default) means "not given in INI", i.e. use DefaultState/AlteredState as normal.
	UnsignedInt										m_lifetimeFrames;					///< 0 = permanent until manually toggled back; otherwise, frames (parsed from milliseconds) AlteredState lasts before auto-reverting
	const WeaponTemplate*				m_weaponInTemplate;			///< optional; fired once (at our own position) every time we switch TO AlteredState. nullptr if not given in INI.
	const WeaponTemplate*				m_weaponOutTemplate;		///< optional; fired once (at our own position) every time we switch back TO DefaultState. nullptr if not given in INI.
	const ObjectCreationList*		m_oclIn;							///< optional; created once (at our own position) every time we switch TO AlteredState. nullptr if not given in INI.
	const ObjectCreationList*		m_oclOut;							///< optional; created once (at our own position) every time we switch back TO DefaultState. nullptr if not given in INI.
	const FXList*								m_fxListIn;						///< optional; played once (at our own position) every time we switch TO AlteredState. nullptr if not given in INI.
	const FXList*								m_fxListOut;					///< optional; played once (at our own position) every time we switch back TO DefaultState. nullptr if not given in INI.
	DisabledMaskType							m_alteredWhileDisabled;	///< GeneralsMod 09/12/2026: AlteredWhileDisabled -- held in AlteredState while disabled by any of these. Empty (default) = off.

	SwitchStateV2ModuleData();

	static void buildFieldParse(MultiIniFieldParse& p);
	static void parseStateInfo( INI* ini, void *instance, void *store, const void* userData );

};

//-------------------------------------------------------------------------------------------------
class SwitchStateV2 : public SpecialPowerUpdateModule
{

	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( SwitchStateV2, "SwitchStateV2" )
	MAKE_STANDARD_MODULE_MACRO_WITH_MODULE_DATA( SwitchStateV2, SwitchStateV2ModuleData )

public:

	SwitchStateV2( Thing *thing, const ModuleData* moduleData );
	// virtual destructor prototype provided by memory pool declaration

	// UpdateModuleInterface
	virtual UpdateSleepTime update() override;
	virtual DisabledMaskType getDisabledTypesToProcess() const override { return DISABLEDMASK_ALL; } ///< a scheduled Lifetime revert must still happen even if we get disabled/held

	// SpecialPowerUpdateInterface (reached via our companion SwitchStateV2Activate's initiateIntentToDoSpecialPower)
	virtual SpecialPowerUpdateInterface* getSpecialPowerUpdateInterface() override { return this; }
	virtual Bool initiateIntentToDoSpecialPower( const SpecialPowerTemplate *specialPowerTemplate, const Object *targetObj, const Coord3D *targetPos, const Waypoint *way, UnsignedInt commandOptions ) override;

	// GeneralsMod @feature Dimitar 11/09/2026: automatic (non-button) trigger hook, called by a
	// companion SwitchStateWhenDamagedBehaviorV2 module when its damage condition is met. Unlike
	// initiateIntentToDoSpecialPower() above (which always TOGGLES, for the manual button), this
	// always drives us TOWARD AlteredState: if Lifetime is 0 (permanent), it is a one-time switch --
	// once Altered, further calls are a no-op and we never auto-revert. If Lifetime > 0, every call
	// (whether we're currently Default or already Altered) re-applies AlteredState, re-fires
	// WeaponIn/OCLIn/FXListIn (each idempotent/self-rate-limiting), and restarts the revert countdown from now -- so sustained
	// qualifying damage keeps us Altered indefinitely and we only revert once damage stops coming in
	// for a full Lifetime. See SwitchStateV2.h's file comment for why this can't just reuse the
	// button's toggle path.
	virtual Bool notifyQualifyingDamage( const SpecialPowerTemplate *specialPowerTemplate ) override;

	// GeneralsMod @feature Dimitar 02/10/2026: externally-driven explicit state, used by
	// PointDefenseUpdateV2's SwitchStateTemplate link. Goes to exactly the requested state (no toggle),
	// is a no-op if already there (so no duplicate In/Out effects), and always cancels any pending
	// Lifetime revert -- the caller owns the state from then on, so leave Lifetime = 0 on a
	// SwitchStateV2 driven this way. Don't also give it a manual button / damage trigger: those would
	// move it behind the caller's back until the caller's next transition re-asserts its state.
	virtual Bool forceSwitchState( const SpecialPowerTemplate *specialPowerTemplate, Bool goToAltered, Bool fireEffects ) override;
	virtual Bool isSpecialAbility() const override { return false; } ///< IMPORTANT: this is not cosmetic -- returning true here makes the engine blind-cast this SpecialPowerUpdateInterface* to a SpecialAbilityUpdate* in several places (e.g. ControlBarCommand.cpp's per-frame command-button update, via Object::findSpecialAbilityUpdate()). SwitchStateV2 is not a SpecialAbilityUpdate subclass, so that cast is memory corruption.
	virtual Bool isSpecialPower() const override { return false; }
	virtual Bool isActive() const override { return false; }
	virtual CommandOption getCommandOption() const override { return (CommandOption)0; }
	virtual Bool doesSpecialPowerHaveOverridableDestinationActive() const override { return false; }
	virtual Bool doesSpecialPowerHaveOverridableDestination() const override { return false; }
	virtual void setSpecialPowerOverridableDestination( const Coord3D *loc ) override { }
	virtual Bool isPowerCurrentlyInUse( const CommandButton *command = nullptr ) const override { return false; }

protected:

	Bool updateDisabledHold();	///< GeneralsMod 09/12/2026: AlteredWhileDisabled; returns TRUE while held
	void applyState( Bool goToAltered );	///< sets everything for the target state, clearing whatever the other state would have set first
	void fireInEffects();	///< fires WeaponIn/OCLIn/FXListIn once (at our own position) -- called whenever we switch TO AlteredState
	void fireOutEffects();	///< fires WeaponOut/OCLOut/FXListOut once (at our own position) -- called whenever we switch back TO DefaultState

private:

	Bool					m_isAltered;		///< which of the two states we're currently in
	Bool					m_disabledForced;		///< GeneralsMod 09/12/2026: held in AlteredState by AlteredWhileDisabled
	Bool					m_preDisableAltered;	///< GeneralsMod 09/12/2026: the state to return to when that disable ends
	UnsignedInt		m_revertFrame;	///< absolute frame to auto-revert on; 0 = no revert scheduled
	Weapon*				m_weaponIn;		///< allocated from m_weaponInTemplate in the constructor; nullptr if no WeaponIn was given in INI
	Weapon*				m_weaponOut;	///< allocated from m_weaponOutTemplate in the constructor; nullptr if no WeaponOut was given in INI

};
