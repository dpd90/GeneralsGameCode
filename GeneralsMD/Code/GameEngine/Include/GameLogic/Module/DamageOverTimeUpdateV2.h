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

// FILE: DamageOverTimeUpdateV2.h ///////////////////////////////////////////////////////////////////
//
//	GeneralsMod @feature Dimitar 15/09/2026, extended 16/09/2026, reworked 01/12/2026
//	Generic "damage over time" module: reacts to being hit by a qualifying DamageType (TriggerDamageTypes,
//	default NONE +OVERTIME1 -- see the DAMAGE_OVERTIME1..8 channels in GameLogic/Damage.h) by firing Weapon
//	at our own position every Rate frames, for a total of Lifetime frames, optionally also creating OCL /
//	playing FXList at self on every tick. Modeled on the vanilla PoisonedBehavior trigger-in-onDamage /
//	periodic UPDATE_SLEEP idiom.
//
//	01/12/2026 rework -- damage credit via a firing object: every tick, the module spawns FiringObject at our
//	position, owned by the player of the unit that triggered the effect, fires Weapon from it at its own
//	position, and destroys it again right away (same frame; destroyed, not killed, so no "unit lost" / death
//	effects). Because the tick Weapon is fired by an object of the attacker's side standing where we are:
//	  - the shot's origin, FX, AffectsMask ALLIES/ENEMIES/NEUTRALS and kill score / general skill points all
//	    work as if the attacker's side fired it from here (an "ENEMIES" area weapon hurts us and our friends);
//	  - unit XP reaches the triggering unit through the firing object's experience sink (the same mechanism
//	    Overlord/Helix riders and OCL-created objects use), and the firing object copies the triggering unit's
//	    veterancy level, so veterancy weapon bonuses apply.
//	If the triggering unit has died since, ticks still fire for its player (kill score / skill points still
//	count), there's just no unit to receive XP. If that player has been defeated, ticks stop firing damage.
//	Credit follows experience sinks: if the triggering hit came from an object that forwards its XP to
//	someone (another DoT tick's firing object, an OCL-created object, ...), that someone is stored as the
//	triggering unit. So an area tick Weapon that spreads the effect to nearby units (e.g. a toxic spread)
//	keeps crediting the original attacker down the whole chain.
//
//	Two independent kinds of tick damage, both credited the same way (through the firing object):
//	  - Weapon: the tick Weapon, with its own INI damage / radius / DamageType / DeathType. Area weapons hit
//	    everything around us that their AffectsMask allows (and can spread the effect).
//	  - Amount / Amount%: dealt to US ONLY, every tick, once per DamageType in DealDamageTypes (each type gets
//	    the full amount, mitigated by our ArmorSet independently), with DeathType if given, otherwise the
//	    triggering hit's DeathType.
//	    Amount% is a fraction of the triggering hit's actually-dealt damage, captured at trigger/refresh time.
//	    A Weapon can't be told to deal a different amount without engine changes, so this is separate: with
//	    an area Weapon we take Amount/Amount% PLUS the Weapon's own damage. For "Amount% replaces the weapon
//	    damage", use a Weapon with no damage radius (it then hits nothing and only plays its FX), or no Weapon.
//
//	Requirements:
//	  - FiringObject is required when Weapon or Amount/Amount% is set. Keep it a minimal, harmless template: no model, no
//	    vision (VisionRange 0), KindOf IGNORED_IN_GUI, nothing on-create. The module itself spawns it MASKED +
//	    UNSELECTABLE, but anything the template does on creation still happens.
//	  - The tick Weapon must be instant (no ProjectileObject): its damage has to land before the firing object
//	    is destroyed. Because it fires from our own position at our own position, WeaponSpeed and
//	    DamageDealtAtSelfPosition don't matter. A debug build DEBUG_CRASHes (once per module definition) if
//	    either requirement is broken.
//
//	FireInitially (default No): when Yes, every qualifying hit (fresh start AND refresh) also fires one tick
//	immediately, on top of the normal Rate cadence. That tick runs from inside the triggering hit's own
//	attemptDamage() (nested call) -- safe, it just means later sibling modules see our tick's hit before the
//	original one.
//
//	Usage -- give the TARGET object this module, and give the ATTACKER's Weapon a DamageType matching
//	TriggerDamageTypes:
//
//	Behavior = DamageOverTimeUpdateV2 ModuleTag_01
//	  Lifetime    = 8000              ; total duration of the effect once triggered, in msec
//	  Rate        = 1000              ; how often (msec) a tick fires
//	  Amount      = 5.0               ; optional; flat damage dealt to US every tick
//	  Amount%     = 10%               ; optional; PLUS this % of the triggering hit's dealt damage (to US only)
//	  DealDamageTypes = NONE +OVERTIME1   ; DamageType(s) Amount/Amount% is dealt as (default shown); each
//	                                  ; listed type gets the full amount
//	  DeathType   = BURNED            ; optional; death type of Amount/Amount% damage, regardless of what
//	                                  ; triggered us (default: the triggering hit's death type). The Weapon
//	                                  ; always uses its own DeathType.
//	  Weapon      = ...               ; optional; instant weapon fired every tick from FiringObject at our
//	                                  ; position. Also gated by the weapon's own reload/clip state.
//	  FiringObject = ...              ; required with Weapon or Amount/Amount%; template spawned (and
//	                                  ; destroyed) every tick, owned by the triggering unit's player, as the
//	                                  ; source of all tick damage
//	  FireInitially = No              ; optional; also fire one tick immediately on every qualifying hit
//	  OCL         = ...               ; optional; created at self on every tick (owned by us)
//	  FXList      = ...               ; optional; played at self on every tick
//	  TriggerDamageTypes = NONE +OVERTIME1   ; which incoming DamageTypes start/refresh this effect (this IS
//	                                  ; the default). Give up to 8 instances on one object different single
//	                                  ; OVERTIME channels (and ModuleTags) so they don't refresh each other.
//	  RequiredKindOf = INFANTRY       ; optional; TARGET must match at least one listed KindOf
//	  ForbiddenKindOf = INFANTRY      ; optional; TARGET must match none of these
//	End
//
//	If the tick Weapon's own DamageType is also in TriggerDamageTypes, its hit on US would refresh the effect
//	forever -- m_dealingTick ignores every hit that arrives while our own tick is being fired (works because
//	the Weapon is instant). Other units hit by the same tick are NOT guarded -- that's how spreading works. A refresh recaptures the triggering unit and restarts Lifetime but keeps the
//	in-progress Rate cadence (same as PoisonedBehavior). Being healed cancels the effect.
//
//	Usable from DefaultThingTemplate (wrapped in InheritableModule): completely inert (UPDATE_SLEEP_FOREVER)
//	until hit by a qualifying DamageType.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

// USER INCLUDES //////////////////////////////////////////////////////////////////////////////////
#include "GameLogic/Module/UpdateModule.h"
#include "GameLogic/Module/DamageModule.h"

// FORWARD REFERENCES /////////////////////////////////////////////////////////////////////////////
class WeaponTemplate;
class Weapon;
class FXList;
class ObjectCreationList;

//-------------------------------------------------------------------------------------------------
class DamageOverTimeUpdateV2ModuleData : public UpdateModuleData
{
public:

	UnsignedInt										m_lifetimeFrames;			///< total duration of the effect once triggered/refreshed
	UnsignedInt										m_rateFrames;					///< how often a tick fires
	Bool													m_fireInitially;			///< if TRUE, also fire one tick immediately on every qualifying hit (start or refresh); default FALSE
	Real													m_amount;							///< flat damage dealt to us every tick
	Real													m_amountPercent;			///< PLUS this fraction of the triggering hit's dealt damage, captured at trigger/refresh
	DamageTypeFlags								m_dealDamageTypes;		///< DamageType(s) Amount/Amount% is dealt as, full amount each; default NONE +OVERTIME1
	DeathType											m_deathType;					///< death type of Amount/Amount% damage; DEATH_NUM_TYPES (default) = use the triggering hit's
	const WeaponTemplate*				m_weaponTemplate;			///< fired every tick from m_firingObjectName at our position; nullptr = no tick damage
	AsciiString										m_firingObjectName;		///< template spawned every tick (on the triggering unit's player's team) to fire m_weaponTemplate; required with Weapon
	mutable Bool									m_validated;					///< runtime-only: requirements already checked once for this module definition (see constructor)
	const ObjectCreationList*		m_ocl;								///< optional; created at our own position on every tick
	const FXList*									m_fxList;							///< optional; played at our own position on every tick
	DamageTypeFlags								m_triggerDamageTypes;	///< which incoming DamageTypes start/refresh this effect; default NONE +OVERTIME1
	KindOfMaskType								m_requiredKindOf;			///< if any bits set, the TARGET must match at least one to be affected
	KindOfMaskType								m_forbiddenKindOf;		///< if the TARGET matches any bit set here, this effect never triggers on it

	DamageOverTimeUpdateV2ModuleData();

	static void buildFieldParse(MultiIniFieldParse& p);

};

//------------------------------------------------------------------------------------------------
//------------------------------------------------------------------------------------------------
class DamageOverTimeUpdateV2 : public UpdateModule,
																public DamageModuleInterface
{

	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( DamageOverTimeUpdateV2, "DamageOverTimeUpdateV2" )
	MAKE_STANDARD_MODULE_MACRO_WITH_MODULE_DATA( DamageOverTimeUpdateV2, DamageOverTimeUpdateV2ModuleData )

public:

	DamageOverTimeUpdateV2( Thing *thing, const ModuleData* moduleData );
	// virtual destructor prototype provided by memory pool declaration

	static Int getInterfaceMask() { return UpdateModule::getInterfaceMask() | (MODULEINTERFACE_DAMAGE); }

	// BehaviorModule
	virtual DamageModuleInterface* getDamage() override { return this; }

	// DamageModuleInterface
	virtual void onDamage( DamageInfo *damageInfo ) override;
	virtual void onHealing( DamageInfo *damageInfo ) override;
	virtual void onBodyDamageStateChange( const DamageInfo* damageInfo, BodyDamageType oldState, BodyDamageType newState ) override { }

	// UpdateModuleInterface
	virtual UpdateSleepTime update() override;
	virtual DisabledMaskType getDisabledTypesToProcess() const override { return DISABLEDMASK_ALL; } ///< keep ticking even if disabled/held -- an overtime strike shouldn't be shrugged off by a stun

protected:

	void startOrRefresh( const DamageInfo *damageInfo );
	void stopEffect();
	UpdateSleepTime calcSleepTime();
	void fireTick();	///< one tick: fireTickDamage() + OCL/FXList at self
	void fireTickDamage();	///< spawns FiringObject for the triggering unit's player; deals Amount/Amount% to us and fires Weapon from it; destroys it

private:

	UnsignedInt		m_tickFrame;		///< absolute frame of the next tick; 0 = not currently active
	UnsignedInt		m_stopFrame;		///< absolute frame the effect ends; 0 = not currently active
	Real					m_tickAmount;		///< Amount + Amount% * triggering hit's dealt damage, captured at trigger/refresh time
	DeathType			m_deathType;		///< death type of the triggering hit, used for Amount/Amount% damage unless the DeathType field is set
	ObjectID			m_sourceID;			///< the unit that triggered (or last refreshed) the effect -- gets the XP; already resolved through experience sinks
	Int						m_sourcePlayerIndex;	///< that unit's player at trigger time (-1 = unknown) -- owns the firing object, even after the unit has died
	Bool					m_dealingTick;	///< TRUE only while fireTick() fires the Weapon -- lets onDamage() ignore our own tick's hit on us
	Weapon*				m_weapon;				///< allocated from m_weaponTemplate in the constructor; nullptr if none given

};
