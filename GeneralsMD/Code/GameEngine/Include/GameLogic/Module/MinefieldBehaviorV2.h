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

// FILE: MinefieldBehaviorV2.h ////////////////////////////////////////////////////////////////////
// Author: Steven Johnson, June 2002
// Desc:   Minefield behavior
//
// GeneralsMod @feature 15/12/2026: MinefieldBehaviorV2 = stock MinefieldBehavior plus per-mine virtual mines.
// With VirtualMine lines, each virtual mine (charge) belongs to one visible mine of the model: using a charge
// detonates THAT mine at its bone position and hides its sub-objects.
//   - a unit triggering the field sets off the unused mine nearest to it (optionally only within
//     VirtualMineTriggerRadius of an unused mine);
//   - damage still uses up charges by health (MaxHealth / NumVirtualMines per charge), each lost charge goes off
//     at the unused mine nearest to the attacker (random unused mine if there is no attacker);
//   - healing back (Regenerates) shows the most recently used mines again.
// Without VirtualMine lines it behaves exactly like stock MinefieldBehavior.
//
//   VirtualMine              = MINE01 L01   ; one line per charge: sub-objects to hide; the FIRST name is also
//   ...                                     ; the bone used as the mine's position (list it as ExtraPublicBone
//   VirtualMine              = MINE08 L08   ; in the W3DModelDraw so the logic can find it)
//   VirtualMineTriggerRadius = 8            ; optional, 0 (default) = the whole geometry footprint triggers
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "GameLogic/Module/BehaviorModule.h"
#include "GameLogic/Module/CollideModule.h"
#include "GameLogic/Module/UpdateModule.h"
#include "GameLogic/Module/DamageModule.h"
#include "GameLogic/Module/DieModule.h"
#include "GameLogic/ObjectCreationList.h"

//-------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
class MinefieldBehaviorV2ModuleData : public UpdateModuleData
{

public:

	MinefieldBehaviorV2ModuleData();

	static void buildFieldParse( MultiIniFieldParse &p );

	const WeaponTemplate*	m_detonationWeapon;								///< what happens when we detonate
	Int										m_detonatedBy;										///< can we be triggered by allies, etc?
	Bool									m_stopsRegenAfterCreatorDies;
	Bool									m_regenerates;										///< if t, can't be killed normally
	Bool									m_workersDetonate;								///< if f, workers don't detonate mines
	UnsignedInt						m_creatorDeathCheckRate;					///< if above is true, how often to check
	UnsignedInt						m_scootFromStartingPointTime;			///< if nonzero, gradually scoot to dest pt
	UnsignedInt						m_numVirtualMines;								///< num of "virtual" mines we have
	Real									m_repeatDetonateMoveThresh;
	Real									m_healthPercentToDrainPerSecond;
	const ObjectCreationList* m_ocl; ///< object creaton list to make

	// GeneralsMod: per-mine virtual mines
	std::vector< std::vector<AsciiString> >	m_virtualMineSubObjects;	///< per charge: sub-objects to hide (first = position bone)
	Real									m_virtualMineTriggerRadius;				///< 0 = whole footprint triggers
	mutable Bool					m_reportedMissingBone;						///< debug: report a missing position bone once

	static void parseVirtualMine( INI* ini, void *instance, void *store, const void* userData );

};

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
class MinefieldBehaviorV2 : public UpdateModule,
													public CollideModuleInterface,
													public DamageModuleInterface,
													public DieModuleInterface,
													public LandMineInterface
{

	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( MinefieldBehaviorV2, "MinefieldBehaviorV2" )
	MAKE_STANDARD_MODULE_MACRO_WITH_MODULE_DATA( MinefieldBehaviorV2, MinefieldBehaviorV2ModuleData )

public:

	MinefieldBehaviorV2( Thing *thing, const ModuleData *moduleData );
	// virtual destructor prototype provided by memory pool declaration

	static Int getInterfaceMask() { return UpdateModule::getInterfaceMask() | (MODULEINTERFACE_COLLIDE) | (MODULEINTERFACE_DAMAGE) | (MODULEINTERFACE_DIE); }

	// BehaviorModule
	virtual CollideModuleInterface* getCollide() override { return this; }
	virtual LandMineInterface* getLandMineInterface() override { return this; }
	virtual DamageModuleInterface* getDamage() override { return this; }
	virtual DieModuleInterface* getDie() override { return this; }

	// DamageModuleInterface
	virtual void onDamage( DamageInfo *damageInfo ) override;
	virtual void onHealing( DamageInfo *damageInfo ) override;
	virtual void onBodyDamageStateChange(const DamageInfo* damageInfo, BodyDamageType oldState, BodyDamageType newState) override { }

	// DieModuleInterface
	virtual void onDie( const DamageInfo *damageInfo ) override;

	// UpdateModuleInterface
	virtual UpdateSleepTime update() override;

	// CollideModuleInterface
	virtual void onCollide( Object *other, const Coord3D *loc, const Coord3D *normal ) override;
	virtual Bool wouldLikeToCollideWith(const Object* other) const override { return false; }
	virtual Bool isHijackedVehicleCrateCollide() const override { return false; }
	virtual Bool isCarBombCrateCollide() const override { return false; }
	virtual Bool isRailroad() const override { return false;}
	virtual Bool isSalvageCrateCollide() const override { return false; }
	virtual Bool isSabotageBuildingCrateCollide() const override { return FALSE; }

	// Minefield specific methods
	virtual void setScootParms(const Coord3D& start, const Coord3D& end) override;
	virtual void disarm() override;

private:

	// mines are small, so we can get by with a small fixed number here
	enum { MAX_IMMUNITY = 3 };
	struct ImmuneInfo
	{
		ObjectID id;
		UnsignedInt collideTime;
	};

	struct DetonatorInfo
	{
		ObjectID id;
		Coord3D where;
	};

	UnsignedInt		m_nextDeathCheckFrame;
	UnsignedInt		m_scootFramesLeft;
	Coord3D				m_scootVel;
	Coord3D				m_scootAccel;
	UnsignedInt		m_virtualMinesRemaining;
	ImmuneInfo		m_immunes[MAX_IMMUNITY];
	std::vector<DetonatorInfo>	m_detonators;
	Bool					m_ignoreDamage;
	Bool					m_regenerates;
	Bool					m_draining;

	void detonateOnce(const Coord3D& position, Int mineIndex = -1);
	UpdateSleepTime calcSleepTime();

	// GeneralsMod: per-mine virtual mines
	std::vector<Int>	m_usedMines;			///< indices of used virtual mines, in the order they were used (xfer'd)

	Bool hasVirtualMineSubObjects() const { return !getMinefieldBehaviorV2ModuleData()->m_virtualMineSubObjects.empty(); }
	Bool isMineUsed( Int index ) const;
	Bool getMinePosition( Int index, Coord3D& pos );
	Int findNearestUnusedMine( const Coord3D& from, Real maxDist );
	Int pickRandomUnusedMine();
	Int pickMineForDamage( const DamageInfo *damageInfo );
	void markMineUsed( Int index );
	void restoreLastUsedMine();
	void showMineSubObjects( Int index, Bool show );
	void applyAllMineSubObjects();

};
