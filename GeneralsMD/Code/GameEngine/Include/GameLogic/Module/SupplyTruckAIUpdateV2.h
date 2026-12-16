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

// FILE: SupplyTruckAIUpdateV2.h /////////////////////////////////////////////////////////////////
//
//	GeneralsMod @feature Dimitar 02/12/2026
//	SupplyTruckAIUpdate that tracks WHICH box slots it carries. Behaves exactly like
//	SupplyTruckAIUpdate otherwise (same states, same fields, same supply-truck interface); the
//	vanilla module is untouched.
//
//	Box slots: the truck has slots 1..MaxBoxes. Every box loaded fills one slot, every box removed
//	empties one, and the slot of the last removed box is remembered. The choice is made in game
//	logic (GameLogicRandomValue), so it is identical for every player and is saved with the game.
//	  RandomizeBoxes = No  : load slots in order 1,2,3..., unload in reverse (last loaded first).
//	  RandomizeBoxes = Yes : load a random empty slot, unload a random filled slot.
//	Consumers:
//	  - W3DCargoDraw on the same object shows mesh <CargoMeshPrefix>NN for every filled slot NN
//	    (and ignores its own RandomizeBoxes), so the truck shows exactly the boxes logic says.
//	  - SupplyCenterDockUpdateV2 sets UNLOAD_BOXNN for the slot that was just unloaded, so the
//	    building's per-box animation matches the box that disappeared from the truck.
//
//	UnloadBoxesOneByOne = Yes : at a SupplyCenterDockUpdateV2 this vehicle hands over one box per
//	  dock action (spaced by SupplyCenterActionDelay) instead of all at once. Default No.
//	  Vanilla SupplyCenterDockUpdate buildings ignore it and always take everything at once.
//
//	Other modules find this one by name ("SupplyTruckAIUpdateV2", see findOn()), so vehicles with
//	SupplyTruckAIUpdate / ChinookAIUpdate / WorkerAIUpdate keep their vanilla behaviour.

#pragma once

#include "GameLogic/Module/SupplyTruckAIUpdate.h"

//-------------------------------------------------------------------------------------------------
class SupplyTruckAIUpdateV2ModuleData : public SupplyTruckAIUpdateModuleData
{
public:
	Bool m_unloadBoxesOneByOne;	///< hand boxes to a SupplyCenterDockUpdateV2 one per dock action
	Bool m_randomizeBoxes;			///< fill/empty random box slots instead of in order

	SupplyTruckAIUpdateV2ModuleData();
	static void buildFieldParse(MultiIniFieldParse& p);
};

//-------------------------------------------------------------------------------------------------
class SupplyTruckAIUpdateV2 : public SupplyTruckAIUpdate
{

	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( SupplyTruckAIUpdateV2, "SupplyTruckAIUpdateV2" )
	MAKE_STANDARD_MODULE_MACRO_WITH_MODULE_DATA( SupplyTruckAIUpdateV2, SupplyTruckAIUpdateV2ModuleData )

public:

	SupplyTruckAIUpdateV2( Thing *thing, const ModuleData* moduleData );
	// virtual destructor prototype provided by memory pool declaration

	virtual Bool gainOneBox( Int remainingStock ) override;	///< also fills a box slot
	virtual Bool loseOneBox() override;											///< also empties a box slot and remembers it

	Bool isUnloadingBoxesOneByOne() const { return getSupplyTruckAIUpdateV2ModuleData()->m_unloadBoxesOneByOne; }

	/// Box slots (1..MaxBoxes) currently filled, in the order they were filled.
	const std::vector<Int>& getFilledBoxSlots() const { return m_filledSlots; }
	Bool isBoxSlotFilled( Int slot ) const;
	/// Slot of the most recently removed box (0 = none yet).
	Int getLastUnloadedBoxSlot() const { return m_lastUnloadedSlot; }

	/// find this module on an object (nullptr if the object has no SupplyTruckAIUpdateV2)
	static SupplyTruckAIUpdateV2* findOn( const Object* obj );

private:

	Int pickSlotToFill() const;
	Int pickSlotToEmpty() const;	///< index into m_filledSlots
	void syncSlotsToBoxCount();		///< safety net: keep m_filledSlots.size() == getNumberBoxes()

	std::vector<Int> m_filledSlots;	///< filled slots, 1-based, in fill order
	Int m_lastUnloadedSlot;					///< slot of the last removed box, 0 = none
};
