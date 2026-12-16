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

// FILE: W3DCargoDraw.cpp ////////////////////////////////////////////////////////////////////////
//
//	GeneralsMod @feature Dimitar 02/12/2026
//	One cargo mesh per supply box carried. See W3DCargoDraw.h for the full description.

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameClient/Drawable.h"
#include "W3DDevice/GameClient/Module/W3DCargoDraw.h"
#include "WW3D2/rendobj.h"
#if RTS_ZEROHOUR
#include "GameLogic/Object.h"
#include "GameLogic/Module/SupplyTruckAIUpdateV2.h"
#endif

//-------------------------------------------------------------------------------------------------
W3DCargoDrawModuleData::W3DCargoDrawModuleData()
{
	m_cargoMeshPrefix = "BOX";
	m_castShadow = FALSE;
}

//-------------------------------------------------------------------------------------------------
W3DCargoDrawModuleData::~W3DCargoDrawModuleData()
{
}

//-------------------------------------------------------------------------------------------------
void W3DCargoDrawModuleData::buildFieldParse(MultiIniFieldParse& p)
{
	W3DModelDrawModuleData::buildFieldParse(p);

	static const FieldParse dataFieldParse[] =
	{
		{ "CargoMeshPrefix",	INI::parseAsciiString,	nullptr, offsetof(W3DCargoDrawModuleData, m_cargoMeshPrefix) },
		{ "CargoCastsShadow",	INI::parseBool,					nullptr, offsetof(W3DCargoDrawModuleData, m_castShadow) },

		{ nullptr, nullptr, nullptr, 0 }
	};
	p.add(dataFieldParse);
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
W3DCargoDraw::W3DCargoDraw( Thing *thing, const ModuleData* moduleData ) : W3DModelDraw( thing, moduleData )
{
	m_meshCount = -1;
	m_currentSupply = 0;

	// The base constructor already built the first render object, but a virtual call made from
	// inside the base constructor never reaches our onRenderObjRecreated(). Do that work here,
	// so a freshly built (empty) unit starts with every cargo mesh hidden.
	if( getRenderObject() )
	{
		if( !getW3DCargoDrawModuleData()->m_castShadow )
			releaseShadows();
		applyAllMeshStates();
	}
}

//-------------------------------------------------------------------------------------------------
W3DCargoDraw::~W3DCargoDraw()
{
}

//-------------------------------------------------------------------------------------------------
AsciiString W3DCargoDraw::makeMeshName( Int index ) const
{
	AsciiString name;
	name.format( "%s%02d", getW3DCargoDrawModuleData()->m_cargoMeshPrefix.str(), index );
	return name;
}

//-------------------------------------------------------------------------------------------------
Bool W3DCargoDraw::isMeshShown( Int index ) const
{
	for( std::vector<Int>::const_iterator it = m_shownOrder.begin(); it != m_shownOrder.end(); ++it )
	{
		if( *it == index )
			return TRUE;
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
void W3DCargoDraw::countMeshes()
{
	RenderObjClass *robj = getRenderObject();
	if( robj == nullptr )
	{
		m_meshCount = -1;
		return;
	}

	m_meshCount = 0;
	if( getW3DCargoDrawModuleData()->m_cargoMeshPrefix.isEmpty() )
		return;

	for( Int i = 1; i <= MAX_CARGO_MESHES; ++i )
	{
		RenderObjClass *subObj = robj->Get_Sub_Object_By_Name( makeMeshName( i ).str(), nullptr );
		if( subObj == nullptr )
			break;
		subObj->Release_Ref();
		m_meshCount = i;
	}

	DEBUG_ASSERTLOG( m_meshCount > 0, ("W3DCargoDraw: no %s01 mesh found in the model of %s",
		getW3DCargoDrawModuleData()->m_cargoMeshPrefix.str(), getDrawable()->getTemplate()->getName().str()) );
}

//-------------------------------------------------------------------------------------------------
void W3DCargoDraw::applyAllMeshStates()
{
	countMeshes();
	if( m_meshCount < 0 )
		return;

	// The new model may have fewer cargo meshes than the previous one. Drop every name it does not
	// have from the persistent sub-object list, or updateSubObjects() would assert on them.
	for( Int i = m_meshCount + 1; i <= MAX_CARGO_MESHES; ++i )
		forgetSubObject( makeMeshName( i ) );

	for( std::vector<Int>::iterator it = m_shownOrder.begin(); it != m_shownOrder.end(); )
	{
		if( *it > m_meshCount )
			it = m_shownOrder.erase( it );
		else
			++it;
	}

	// Register every mesh explicitly (hidden ones too), so the model's default "everything
	// visible" never leaks through.
	for( Int i = 1; i <= m_meshCount; ++i )
		showSubObject( makeMeshName( i ), isMeshShown( i ) );

	syncToSupply();
}

//-------------------------------------------------------------------------------------------------
void W3DCargoDraw::syncToSupply()
{
	if( m_meshCount < 0 )
		countMeshes();
	if( m_meshCount < 0 )
		return;	// no render object yet; onRenderObjRecreated() will sync once there is one

#if RTS_ZEROHOUR
	// If the vehicle is a SupplyTruckAIUpdateV2, game logic owns the box slots: show exactly mesh
	// NN for every filled slot NN (slots beyond the mesh count have nothing to show), so the
	// supply center's UNLOAD_BOXnn matches what we hide.
	const Object *obj = getDrawable() ? getDrawable()->getObject() : nullptr;
	const SupplyTruckAIUpdateV2 *truckV2 = SupplyTruckAIUpdateV2::findOn( obj );
	if( truckV2 )
	{
		// hide meshes whose slot is no longer filled
		for( std::vector<Int>::iterator it = m_shownOrder.begin(); it != m_shownOrder.end(); )
		{
			if( !truckV2->isBoxSlotFilled( *it ) )
			{
				showSubObject( makeMeshName( *it ), FALSE );
				it = m_shownOrder.erase( it );
			}
			else
				++it;
		}
		// show meshes for newly filled slots, in the truck's fill order
		const std::vector<Int>& filled = truckV2->getFilledBoxSlots();
		for( std::vector<Int>::const_iterator it = filled.begin(); it != filled.end(); ++it )
		{
			const Int slot = *it;
			if( slot >= 1 && slot <= m_meshCount && !isMeshShown( slot ) )
			{
				m_shownOrder.push_back( slot );
				showSubObject( makeMeshName( slot ), TRUE );
			}
		}
		updateSubObjects();
		return;
	}
#endif

	// Any other vehicle: one mesh per box, in order (load 01,02,03..., unload in reverse).
	// One mesh per box. Fewer meshes than boxes: full early. More meshes than boxes: never all shown.
	Int target = m_currentSupply;
	if( target > m_meshCount )
		target = m_meshCount;
	if( target < 0 )
		target = 0;

	// Load: show meshes until we reach the target.
	while( (Int)m_shownOrder.size() < target )
	{
		// lowest hidden mesh
		Int pick = 0;
		for( Int i = 1; i <= m_meshCount && pick == 0; ++i )
		{
			if( !isMeshShown( i ) )
				pick = i;
		}
		if( pick == 0 )
			break;	// can't happen, but never loop forever

		m_shownOrder.push_back( pick );
		showSubObject( makeMeshName( pick ), TRUE );
	}

	// Unload: hide meshes until we are down to the target. Last shown goes first.
	while( (Int)m_shownOrder.size() > target )
	{
		const Int index = m_shownOrder.back();
		m_shownOrder.pop_back();
		showSubObject( makeMeshName( index ), FALSE );
	}

	updateSubObjects();
}

//-------------------------------------------------------------------------------------------------
void W3DCargoDraw::updateDrawModuleSupplyStatus( Int maxSupply, Int currentSupply )
{
	// keeps MODELCONDITION_CARRYING in step, like every other W3DModelDraw
	W3DModelDraw::updateDrawModuleSupplyStatus( maxSupply, currentSupply );

	m_currentSupply = currentSupply;
	syncToSupply();
}

//-------------------------------------------------------------------------------------------------
void W3DCargoDraw::onRenderObjRecreated()
{
	W3DModelDraw::onRenderObjRecreated();

	if( !getW3DCargoDrawModuleData()->m_castShadow )
		releaseShadows();

	applyAllMeshStates();
}

//-------------------------------------------------------------------------------------------------
void W3DCargoDraw::allocateShadows()
{
	// the Options screen re-allocates shadows on every draw module; respect CargoCastsShadow
	if( getW3DCargoDrawModuleData()->m_castShadow )
		W3DModelDraw::allocateShadows();
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void W3DCargoDraw::crc( Xfer *xfer )
{
	// extend base class
	W3DModelDraw::crc( xfer );
}

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version */
// ------------------------------------------------------------------------------------------------
void W3DCargoDraw::xfer( Xfer *xfer )
{
	// version
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// extend base class (saves/restores the persistent sub-object hide/show list)
	W3DModelDraw::xfer( xfer );

	xfer->xferInt( &m_currentSupply );

	UnsignedByte shownCount = (UnsignedByte)m_shownOrder.size();
	xfer->xferUnsignedByte( &shownCount );
	if( xfer->getXferMode() == XFER_SAVE )
	{
		for( std::vector<Int>::iterator it = m_shownOrder.begin(); it != m_shownOrder.end(); ++it )
		{
			Int index = *it;
			xfer->xferInt( &index );
		}
	}
	else
	{
		m_shownOrder.clear();
		for( UnsignedByte i = 0; i < shownCount; ++i )
		{
			Int index = 0;
			xfer->xferInt( &index );
			m_shownOrder.push_back( index );
		}
		m_meshCount = -1;	// recount against whatever render object we have after loading
	}
}

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void W3DCargoDraw::loadPostProcess()
{
	// extend base class
	W3DModelDraw::loadPostProcess();
}
