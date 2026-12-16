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

// FILE: SupplyCenterDockUpdateV2.h //////////////////////////////////////////////////////////////
//
//	GeneralsMod @feature Dimitar 02/12/2026
//	SupplyCenterDockUpdate that lets the DOCKING VEHICLE choose how its boxes are taken.
//	The building has no extra field; all vanilla SupplyCenterDockUpdate fields still apply.
//
//	Docker with SupplyTruckAIUpdateV2 and UnloadBoxesOneByOne = Yes: each dock action (spaced by
//	  the vehicle's SupplyCenterActionDelay) takes one box, pays SupplyBoxValue (+ this box's share of
//	  the upgraded supply boost), shows its own floating cash text and grants GrantTemporaryStealth.
//	  The vehicle stays docked until empty; interrupting it keeps the remaining boxes on it.
//	Any other docker (SupplyTruckAIUpdate, ChinookAIUpdate, WorkerAIUpdate, or V2 with No): all boxes
//	  in one action, exactly like SupplyCenterDockUpdate, and UNLOAD_BOX01 is set once so a belt
//	  animation still plays for that delivery.
//
//	Per-box animation: while a vehicle unloads, the dock object has exactly one of the model
//	condition flags UNLOAD_BOX01 .. UNLOAD_BOX16 set.
//	  One-by-one (SupplyTruckAIUpdateV2): UNLOAD_BOXNN where NN is the truck's box SLOT that was
//	    just unloaded, i.e. the same BOXNN mesh that W3DCargoDraw just hid on the truck. With the
//	    truck's RandomizeBoxes = Yes the order is random but always matches the truck. Slots above
//	    16 wrap (slot 17 -> UNLOAD_BOX01).
//	  All at once (any other docker): UNLOAD_BOX01 once per delivery.
//	The flag changes on every box (slots within one delivery are all different), so a ONCE
//	animation restarts per box; all UNLOAD_BOX flags clear when the vehicle leaves (exit/cancel).
//	Use one draw module per belt box (UNLOAD_BOX01 module, UNLOAD_BOX02 module, ...) with
//	WaitForStateToFinishIfPossible so consecutive boxes can overlap on screen.
//	Do NOT combine UNLOAD_BOXnn with DOCKING_ACTIVE in the same ConditionState: the best-match rule
//	would keep picking that state for every box (it matches DOCKING_ACTIVE).
//
//	Anything in the engine that looks up a supply center by module name must use
//	SupplyCenterDockUpdate::findSupplyCenterDock(), which accepts both class names.

#pragma once

#include "GameLogic/Module/SupplyCenterDockUpdate.h"

class SupplyTruckAIInterface;
class SupplyTruckAIUpdateV2;

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
class SupplyCenterDockUpdateV2ModuleData : public SupplyCenterDockUpdateModuleData
{
public:
	SupplyCenterDockUpdateV2ModuleData();
	static void buildFieldParse(MultiIniFieldParse& p);	///< no own fields yet; the docker decides (SupplyTruckAIUpdateV2)
};

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
class SupplyCenterDockUpdateV2 : public SupplyCenterDockUpdate
{

	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( SupplyCenterDockUpdateV2, "SupplyCenterDockUpdateV2" )
	MAKE_STANDARD_MODULE_MACRO_WITH_MODULE_DATA( SupplyCenterDockUpdateV2, SupplyCenterDockUpdateV2ModuleData )

public:

	enum { UNLOAD_BOX_FLAG_COUNT = 16 };

	SupplyCenterDockUpdateV2( Thing *thing, const ModuleData* moduleData );

	virtual Bool action( Object* docker, Object *drone = nullptr ) override;

	virtual void onDockReached( Object* docker ) override;
	virtual void onExitReached( Object* docker ) override;
	virtual void cancelDock( Object* docker ) override;

private:

	void clearUnloadBoxFlags();
	void setUnloadBoxFlag( Int boxNumber );
	Bool actionOneBox( Object* docker, SupplyTruckAIInterface* supplyTruckAI, const SupplyTruckAIUpdateV2* truckV2 );

	Int m_boxesThisDock;	///< boxes taken from the current docker (boost share; fallback flag when no slot is known)
};
