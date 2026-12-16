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

// FILE: OCLSpecialAbilityUpdateV2.h ////////////////////////////////////////////////////////////////
//
//	GeneralsMod @feature Dimitar 28/11/2026
//	A SpecialAbilityUpdate that creates an ObjectCreationList at the target location when the
//	ability triggers, and can optionally be limited to a number of uses (charges).
//
//	It is a real subclass of SpecialAbilityUpdate, so it keeps the whole vanilla state machine and
//	every vanilla field (StartAbilityRange, UnpackTime, PreparationTime, PackTime, sounds, XP, ...):
//	  approach -> face -> unpack (UNPACKING) -> prepare -> TRIGGER (OCL here) -> pack (PACKING)
//	Being a subclass also keeps it safe for the engine code that blind-casts any module whose
//	isSpecialAbility() is true to SpecialAbilityUpdate* (Object::findSpecialAbilityUpdate()).
//
//	Charges (0 = unlimited, the default):
//	  - one charge is spent each time the ability actually triggers (not when ordered: cancelling
//	    during approach/unpack/prepare costs no charge, only the SpecialPower reload timer);
//	  - the command button shows one of ChargeOverlayImages for the charges left;
//	  - at 0 charges the command button is hidden (COMMAND_HIDDEN) and SpecialPowerModule refuses
//	    the power for everyone -- player, skirmish AI and scripts -- see
//	    SpecialPowerModule::canDoSpecialPower()/isReady() and Object::isOutOfSpecialPowerCharges().
//	  - charges never come back (no recharge, by design).
//
//	INI usage (Object):
//	  Behavior = SpecialPowerModule ModuleTag_TrapPower
//	    SpecialPowerTemplate    = SpecialAbilityRangerTrap
//	    UpdateModuleStartsAttack = Yes
//	  End
//	  Behavior = OCLSpecialAbilityUpdateV2 ModuleTag_TrapUpdate
//	    SpecialPowerTemplate    = SpecialAbilityRangerTrap
//	    StartAbilityRange       = 50.0
//	    UnpackTime              = 1000
//	    PreparationTime         = 500
//	    PackTime                = 1000
//	    OCL                     = OCL_RangerTrap
//	    Charges                 = 3
//	    ChargeOverlayImages     = SARangerTrapPips1 SARangerTrapPips2 SARangerTrapPips3
//	  End
//	SpecialPower:   Enum = SPECIAL_OCL_ABILITY
//	CommandButton:  Command = SPECIAL_POWER, Options = NEED_TARGET_POS
//
//	New fields:
//	  OCL                 -- ObjectCreationList created at the target position on trigger
//	                         (primary = secondary = target position, angle = our facing).
//	                         For an object target, the target object's position is used.
//	  Charges             -- number of uses, 0 = unlimited (no charge system at all).
//	  ChargeOverlayImages -- mapped images, the Nth one is drawn over the command button while N
//	                         charges are left (1-based). More charges than images uses the last one.
//	                         Leave empty for no overlay.
//	  ConditionWhileActive -- optional model condition flag (e.g. USER_1) set from the moment the
//	                         ability starts until it ends (approach, unpack, prepare, pack). The vanilla
//	                         UNPACKING/PACKING flags are still set too, so the draw module can tell this
//	                         ability apart from another SpecialAbilityUpdate on the same unit:
//	                           ConditionState = UNPACKING USER_1   (this ability's unpack)
//	                           ConditionState = USER_1             (during PreparationTime)
//	                           ConditionState = PACKING USER_1     (this ability's pack)
//	                         Pick a flag nothing else on the unit uses.
//	  TaskCompleteSound    -- voice played when the unit starts packing after the OCL was created.
//	                         Replaces the vanilla fallback to the object's VoiceTaskComplete (on the
//	                         ranger that is the capture-building line). Not set = silent.
//
//	Default changed vs SpecialAbilityUpdate: ApproachRequiresLOS defaults to No. With a location
//	target the vanilla LOS check compares the scanned objects against a null target and never
//	succeeds, so a location ability with ApproachRequiresLOS = Yes would approach forever.
//
//	Limitations:
//	  - Use at most one SPECIAL_OCL_ABILITY module per object (Object::findSpecialAbilityUpdate()
//	    is looked up by SpecialPowerType, so a second one would be shadowed in vanilla UI checks).
//	  - Don't combine Charges with PersistentPrepTime: every persistent re-trigger spends a charge,
//	    and once empty the unit stays deployed (no OCL) until given another order.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "Common/ModelState.h"
#include "GameLogic/Module/SpecialAbilityUpdate.h"

class ObjectCreationList;

//-------------------------------------------------------------------------------------------------
class OCLSpecialAbilityUpdateV2ModuleData : public SpecialAbilityUpdateModuleData
{
public:
	const ObjectCreationList*	m_ocl;
	UnsignedInt								m_charges;							///< 0 = unlimited
	std::vector<AsciiString>	m_chargeOverlayImages;	///< [n-1] shown while n charges are left
	ModelConditionFlagType		m_conditionWhileActive;	///< MODELCONDITION_INVALID = none
	AudioEventRTS							m_taskCompleteSound;		///< played on pack after a successful trigger; empty = silent

	OCLSpecialAbilityUpdateV2ModuleData()
	{
		m_ocl = nullptr;
		m_charges = 0;
		m_conditionWhileActive = MODELCONDITION_INVALID;
		m_approachRequiresLOS = FALSE; ///< see the header comment: location targets can't pass the vanilla LOS check
	}

	static void buildFieldParse(MultiIniFieldParse& p)
	{
		SpecialAbilityUpdateModuleData::buildFieldParse(p);

		static const FieldParse dataFieldParse[] =
		{
			{ "OCL",								INI::parseObjectCreationList,	nullptr, offsetof( OCLSpecialAbilityUpdateV2ModuleData, m_ocl ) },
			{ "Charges",						INI::parseUnsignedInt,				nullptr, offsetof( OCLSpecialAbilityUpdateV2ModuleData, m_charges ) },
			{ "ChargeOverlayImages",	INI::parseAsciiStringVector,	nullptr, offsetof( OCLSpecialAbilityUpdateV2ModuleData, m_chargeOverlayImages ) },
			{ "TaskCompleteSound",		INI::parseAudioEventRTS,			nullptr, offsetof( OCLSpecialAbilityUpdateV2ModuleData, m_taskCompleteSound ) },
			{ "ConditionWhileActive",	INI::parseIndexList,					ModelConditionFlags::getBitNames(), offsetof( OCLSpecialAbilityUpdateV2ModuleData, m_conditionWhileActive ) },
			{ nullptr, nullptr, nullptr, 0 }
		};
		p.add(dataFieldParse);
	}
};

//-------------------------------------------------------------------------------------------------
class OCLSpecialAbilityUpdateV2 : public SpecialAbilityUpdate
{

	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( OCLSpecialAbilityUpdateV2, "OCLSpecialAbilityUpdateV2" )
	MAKE_STANDARD_MODULE_MACRO_WITH_MODULE_DATA( OCLSpecialAbilityUpdateV2, OCLSpecialAbilityUpdateV2ModuleData )

public:

	OCLSpecialAbilityUpdateV2( Thing *thing, const ModuleData* moduleData );
	// virtual destructor prototype provided by memory pool declaration

	// SpecialPowerUpdateInterface
	virtual Bool initiateIntentToDoSpecialPower( const SpecialPowerTemplate *specialPowerTemplate, const Object *targetObj, const Coord3D *targetPos, const Waypoint *way, UnsignedInt commandOptions ) override;
	virtual Int getSpecialPowerChargesRemaining( const SpecialPowerTemplate *specialPowerTemplate ) const override;
	virtual AsciiString getSpecialPowerChargeOverlayImage( const SpecialPowerTemplate *specialPowerTemplate ) const override;

	Bool usesCharges() const { return getOCLSpecialAbilityUpdateV2ModuleData()->m_charges > 0; }
	UnsignedInt getChargesRemaining() const; ///< only meaningful when usesCharges()

protected:

	// SpecialAbilityUpdate
	virtual void triggerAbilityEffect() override;
	virtual void onExit( Bool cleanup ) override;
	virtual Bool overrideTaskCompleteSound( AudioEventRTS &event ) const override;

private:

	Bool isMyTemplate( const SpecialPowerTemplate *specialPowerTemplate ) const;
	void setConditionWhileActive( Bool on );

	UnsignedInt m_chargesUsed;					///< saved; charges left = Charges - m_chargesUsed
	Bool				m_conditionWhileActiveSet;	///< saved (xfer v2); TRUE while we hold ConditionWhileActive on the object
};
