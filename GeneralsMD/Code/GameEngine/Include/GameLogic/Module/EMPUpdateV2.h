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

// FILE: EMPUpdateV2.h ///////////////////////////////////////////////////////////////////////////
// Desc:   GeneralsMod @feature Dimitar 16/12/2026: EMPUpdateV2 -- a simple, instant EMP pulse.
//         On its first update the object disables everything that passes the filters within
//         EffectRadius, once. No growing/fading/tinting of the object itself, no lifetime: the
//         object dies however it normally would (LifetimeUpdate, death weapons, ...).
//
//   DisabledDuration            = 5000     ; ms of DISABLED_EMP
//   EffectRadius                = 20       ; measured to the victims' 3D bounding sphere
//   DoesNotAffect               = ALLIES   ; ALLIES ENEMIES NEUTRALS (relationship to this object)
//   DoesNotAffectMyOwnBuildings = Yes      ; skip structures of the same player
//   RequiredKindOf              = VEHICLE STRUCTURE   ; victim needs at least ONE of these (empty = any)
//   ForbiddenKindOf             = INFANTRY            ; victim must have NONE of these
//   AffectsAirborne             = No       ; No: airborne targets are skipped. Yes: airborne AIRCRAFT are
//                                          ; killed (stock EMP behaviour), other airborne targets are disabled.
//   DisableFXParticleSystem     = EMPSparks
//   SparksPerCubicFoot          = 0.001    ; spark systems per victim volume (min 15 per victim)
//
// KINDOF_EMP_HARDENED victims are always immune. A disable is only ever extended, never shortened:
// if the victim is already EMP-disabled until at least as long, the pulse does nothing to it
// (no sparks either); otherwise it is extended and new sparks are added on top of the old ones.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "GameLogic/Module/UpdateModule.h"
#include "GameLogic/Weapon.h"

class ParticleSystemTemplate;

//-------------------------------------------------------------------------------------------------
class EMPUpdateV2ModuleData : public UpdateModuleData
{
public:
	UnsignedInt										m_disabledDuration;
	Real													m_effectRadius;
	Int														m_rejectMask;
	Bool													m_doesNotAffectMyOwnBuildings;
	KindOfMaskType								m_requiredKindOf;
	KindOfMaskType								m_forbiddenKindOf;
	Bool													m_affectsAirborne;
	const ParticleSystemTemplate*	m_disableFXParticleSystem;
	Real													m_sparksPerCubicFoot;

	EMPUpdateV2ModuleData()
	{
		m_disabledDuration = 0;
		m_effectRadius = 0.0f;
		m_rejectMask = 0;
		m_doesNotAffectMyOwnBuildings = FALSE;
		m_requiredKindOf.clear();
		m_forbiddenKindOf.clear();
		m_affectsAirborne = FALSE;
		m_disableFXParticleSystem = nullptr;
		m_sparksPerCubicFoot = 0.001f;
	}

	static void buildFieldParse(MultiIniFieldParse& p)
	{
		UpdateModuleData::buildFieldParse(p);
		static const FieldParse dataFieldParse[] =
		{
			{ "DisabledDuration",							INI::parseDurationUnsignedInt,		nullptr, offsetof( EMPUpdateV2ModuleData, m_disabledDuration ) },
			{ "EffectRadius",									INI::parseReal,										nullptr, offsetof( EMPUpdateV2ModuleData, m_effectRadius ) },
			{ "DoesNotAffect",								INI::parseBitString32,						TheWeaponAffectsMaskNames, offsetof( EMPUpdateV2ModuleData, m_rejectMask ) },
			{ "DoesNotAffectMyOwnBuildings",	INI::parseBool,										nullptr, offsetof( EMPUpdateV2ModuleData, m_doesNotAffectMyOwnBuildings ) },
			{ "RequiredKindOf",								KindOfMaskType::parseFromINI,			nullptr, offsetof( EMPUpdateV2ModuleData, m_requiredKindOf ) },
			{ "ForbiddenKindOf",							KindOfMaskType::parseFromINI,			nullptr, offsetof( EMPUpdateV2ModuleData, m_forbiddenKindOf ) },
			{ "AffectsAirborne",							INI::parseBool,										nullptr, offsetof( EMPUpdateV2ModuleData, m_affectsAirborne ) },
			{ "DisableFXParticleSystem",			INI::parseParticleSystemTemplate,	nullptr, offsetof( EMPUpdateV2ModuleData, m_disableFXParticleSystem ) },
			{ "SparksPerCubicFoot",						INI::parseReal,										nullptr, offsetof( EMPUpdateV2ModuleData, m_sparksPerCubicFoot ) },
			{ nullptr, nullptr, nullptr, 0 }
		};
		p.add(dataFieldParse);
	}
};

//-------------------------------------------------------------------------------------------------
class EMPUpdateV2 : public UpdateModule
{

	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( EMPUpdateV2, "EMPUpdateV2" )
	MAKE_STANDARD_MODULE_MACRO_WITH_MODULE_DATA( EMPUpdateV2, EMPUpdateV2ModuleData )

public:

	EMPUpdateV2( Thing *thing, const ModuleData* moduleData );
	// virtual destructor prototype provided by memory pool declaration

	virtual UpdateSleepTime update() override;

protected:

	void doPulse();
	Bool isValidVictim( Object *victim );
	void addDisableSparks( Object *victim );

	Bool m_pulsed;			///< already went off (xfer'd)

};
