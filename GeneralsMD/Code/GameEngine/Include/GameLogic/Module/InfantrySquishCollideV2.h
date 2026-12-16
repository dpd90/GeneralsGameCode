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

// FILE: InfantrySquishCollideV2.h ////////////////////////////////////////////////////////////////
//
//	GeneralsMod @feature 09/12/2026
//	Directional infantry crush death: SquishCollide + CrushDie in one module.
//
//	Behaves exactly like SquishCollide (same ally / hijacker / TNT-hunter exceptions, same
//	"crusher must be moving toward me" rule, same DAMAGE_CRUSH / DEATH_CRUSHED kill), plus:
//	  - SquishRadius: radius of the contact point used for the crush test (vanilla hardcodes 1.0).
//	    Larger = the unit dies a little before the vehicle's hull reaches his centre. NOTE the
//	    collision itself is only reported once the full geometries overlap, so values larger than
//	    this unit's own GeometryMajorRadius add nothing.
//	  - Only if the hit actually killed the unit (shields / invulnerability respected):
//	      * the vehicle's incoming direction (opposite of its velocity) is compared with the
//	        unit's facing: front half (dot >= 0) => FRONTCRUSHED, back half => BACKCRUSHED.
//	        Exactly one of the two flags is ever set; there is no side case.
//	      * the unit is snapped to face exactly toward the vehicle (FRONTCRUSHED) or exactly
//	        away from it (BACKCRUSHED), so one authored animation per flag always lines up.
//	  - ImmobileCorpse (default Yes): the crushed body gets OBJECT_STATUS_NO_COLLISIONS and its velocity
//	    zeroed, so vanilla's "dead infantry get pushed around by crushers" (AIUpdateInterface::
//	    processCollision) and leftover running speed can't move it. Ground collision is unaffected.
//	    Other death types / units without this module keep vanilla behavior.
//	Animate with:  AnimationState = DYING FRONTCRUSHED  /  AnimationState = DYING BACKCRUSHED
//	Do NOT also give the unit CrushDie (it would overwrite the flags).
//	Object::canCrushOrSquish() treats this module the same as SquishCollide, so pathfinding and
//	"get out of the vehicle's way" AI keep working.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#include "GameLogic/Module/CollideModule.h"

class Thing;

//-------------------------------------------------------------------------------------------------
class InfantrySquishCollideV2ModuleData : public CollideModuleData
{
public:
	Real m_squishRadius;
	Bool m_immobileCorpse;		///< crushed body gets OBJECT_STATUS_NO_COLLISIONS + zero velocity (can't be pushed / slide)

	InfantrySquishCollideV2ModuleData()
	{
		m_squishRadius = 1.0f;
		m_immobileCorpse = TRUE;
	}

	static void buildFieldParse(MultiIniFieldParse& p);
};

//-------------------------------------------------------------------------------------------------
class InfantrySquishCollideV2 : public CollideModule
{

	MAKE_STANDARD_MODULE_MACRO_WITH_MODULE_DATA( InfantrySquishCollideV2, InfantrySquishCollideV2ModuleData );
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( InfantrySquishCollideV2, "InfantrySquishCollideV2" )

public:

	InfantrySquishCollideV2( Thing *thing, const ModuleData* moduleData );
	// virtual destructor prototype provided by memory pool declaration

	virtual void onCollide( Object *other, const Coord3D *loc, const Coord3D *normal ) override;

private:

	void applyDirectionalCrush( Object *crusher, const Coord3D *crusherVel );

};
