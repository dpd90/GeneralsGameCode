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

// FILE: W3DCargoDraw.h //////////////////////////////////////////////////////////////////////////
//
//	GeneralsMod @feature Dimitar 02/12/2026
//	Draw module that shows one cargo mesh per supply box carried. Reacts to the same
//	updateDrawModuleSupplyStatus() call that SupplyTruckAIUpdate / WorkerAIUpdate /
//	ChinookAIUpdate already make on every gainOneBox()/loseOneBox().
//
//	The model is searched for meshes named <CargoMeshPrefix>01, <CargoMeshPrefix>02, ... (stops at
//	the first missing number, max 99).
//
//	On a vehicle with SupplyTruckAIUpdateV2 (Zero Hour): game logic decides which box slots are
//	filled (in order or random, see SupplyTruckAIUpdateV2's RandomizeBoxes). This module shows mesh
//	NN for every filled slot NN. Result: identical on every player's screen, saved with the game, and
//	the supply center's UNLOAD_BOXnn animation matches the mesh that disappeared. Slots go
//	1..MaxBoxes, so give the model exactly MaxBoxes meshes; slots above the mesh count show nothing.
//
//	On any other vehicle (SupplyTruckAIUpdate, ChinookAIUpdate, WorkerAIUpdate) one mesh per box,
//	always in order: load 01,02,03..., unload in reverse.
//	  - fewer meshes than MaxBoxes: the cargo looks full early and stays full.
//	  - more meshes than MaxBoxes:  the extra meshes are never shown.
//
//	Intended as an extra Draw module next to the unit's normal draw (W3DTruckDraw etc.) with a
//	cargo-only model sharing the unit's origin. Cargo meshes should not be bone-children of each
//	other: hiding a mesh also hides meshes on bones parented below its bone.
//
//	Visibility goes through W3DModelDraw's persistent sub-object list (showSubObject /
//	updateSubObjects), so it survives model swaps and savegames.

#pragma once

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "W3DDevice/GameClient/Module/W3DModelDraw.h"

//-------------------------------------------------------------------------------------------------
class W3DCargoDrawModuleData : public W3DModelDrawModuleData
{
public:
	AsciiString m_cargoMeshPrefix;	///< meshes are <prefix>01, <prefix>02, ...  default "BOX"
	Bool m_castShadow;							///< default No, so the cargo does not add a second shadow on top of the unit's own

	W3DCargoDrawModuleData();
	virtual ~W3DCargoDrawModuleData() override;
	static void buildFieldParse(MultiIniFieldParse& p);
};

//-------------------------------------------------------------------------------------------------
class W3DCargoDraw : public W3DModelDraw
{

 	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( W3DCargoDraw, "W3DCargoDraw" )
	MAKE_STANDARD_MODULE_MACRO_WITH_MODULE_DATA( W3DCargoDraw, W3DCargoDrawModuleData )

public:

	W3DCargoDraw( Thing *thing, const ModuleData* moduleData );
	// virtual destructor prototype provided by memory pool declaration

	virtual void updateDrawModuleSupplyStatus( Int maxSupply, Int currentSupply ) override;
	virtual void allocateShadows() override;

protected:

	virtual void onRenderObjRecreated() override;

private:

	enum { MAX_CARGO_MESHES = 99 };

	AsciiString makeMeshName( Int index ) const;
	Bool isMeshShown( Int index ) const;
	void countMeshes();							///< count <prefix>NN meshes in the current render object
	void applyAllMeshStates();			///< (re)register every mesh's state on a new render object
	void syncToSupply();						///< show/hide meshes until shown == min(supply, meshes)

	Int m_meshCount;								///< meshes in the current render object, -1 = not counted yet
	Int m_currentSupply;						///< last box count reported by the AI
	std::vector<Int> m_shownOrder;	///< 1-based mesh indices currently shown, in the order they appeared
};
