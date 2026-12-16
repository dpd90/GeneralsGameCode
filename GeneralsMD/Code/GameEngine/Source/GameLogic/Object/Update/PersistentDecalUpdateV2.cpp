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

// FILE: PersistentDecalUpdateV2.cpp /////////////////////////////////////////////////////////////
//
//	GeneralsMod @feature Dimitar 14/09/2026
//	See PersistentDecalUpdateV2.h for the full design rationale.
//
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/GameUtility.h"	// GeneralsMod @feature Dimitar 14/09/2026: rts::getObservedOrLocalPlayer(), for OnlyVisibleToOwningPlayer
#include "Common/DrawModule.h"
#include "Common/Xfer.h"
#include "GameClient/Drawable.h"
#include "GameLogic/Module/PersistentDecalUpdateV2.h"
#include "GameLogic/Object.h"

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
PersistentDecalUpdateV2::PersistentDecalUpdateV2( Thing *thing, const ModuleData* moduleData ) : UpdateModule( thing, moduleData )
{
	m_lockedAngle	= 0.0f;
	m_lastScale		= -1.0f;	// "unknown" -- forces the first push
	m_lastOpacity	= -1.0f;
	m_lastAngle		= -99999.0f;
	m_deathFadeActive	= FALSE;
	m_deathFadeElapsed	= 0;
	m_hasDied			= FALSE;

	setWakeFrame( getObject(), UPDATE_SLEEP_FOREVER );
}

//-------------------------------------------------------------------------------------------------
/** Paints the decal. With FollowObjectScale, the decal is created invisible (opacity 0, size from the
	* current instance scale): when an object is freshly spawned, whatever scales it (e.g. the owner's
	* ScaledAttachmentUpdateV2) hasn't applied its scale yet, so painting at SizeX/SizeY would show one
	* frame at full size before update() shrinks it. update() pushes the real size/opacity on its next
	* run, which is before the first frame where the difference could be seen. */
//-------------------------------------------------------------------------------------------------
void PersistentDecalUpdateV2::paintDecal( Drawable *draw )
{
	const PersistentDecalUpdateV2ModuleData *data = getPersistentDecalUpdateV2ModuleData();
	if( !draw )
		return;

	draw->setPersistentDecal( data->m_textureName, data->m_sizeX, data->m_sizeY, data->m_style );

	if( data->m_followObjectScale )
	{
		Real scale = draw->getInstanceScale();
		draw->setTerrainDecalSize( data->m_sizeX * scale, data->m_sizeY * scale );
		for( DrawModule** dm = draw->getDrawModules(); *dm; ++dm )
			(*dm)->setTerrainDecalOpacity( 0.0f );
	}

	// New decal instance: make update() push size/opacity/angle again.
	m_lastScale = -1.0f;
	m_lastOpacity = -1.0f;
	m_lastAngle = -99999.0f;
}

//-------------------------------------------------------------------------------------------------
void PersistentDecalUpdateV2::clearDecal( Drawable *draw )
{
	if( draw )
		draw->setPersistentDecal( AsciiString::TheEmptyString, 0.0f, 0.0f, getPersistentDecalUpdateV2ModuleData()->m_style );
}

//-------------------------------------------------------------------------------------------------
// GeneralsMod @bugfix Dimitar 01/12/2026: keyed on onDie() having actually run, NOT on isEffectivelyDead().
// An object with no Body of its own gets Default/Object.ini's InactiveBody, whose constructor calls
// setEffectivelyDead(true) -- so a bodiless decal carrier (e.g. SupW_DefenderBubble) was "dead" from birth
// and RemoveOnDeath (default Yes) stopped upgradeImplementation() from ever painting its decal.
Bool PersistentDecalUpdateV2::isDeadAndRemoved() const
{
	return getPersistentDecalUpdateV2ModuleData()->m_removeOnDeath && m_hasDied;
}

//-------------------------------------------------------------------------------------------------
Bool PersistentDecalUpdateV2::needsPerFrameUpdate() const
{
	const PersistentDecalUpdateV2ModuleData *data = getPersistentDecalUpdateV2ModuleData();
	return data->m_followObjectScale || !data->m_followOwnerRotation;
}

//-------------------------------------------------------------------------------------------------
// GeneralsMod @bugfix Dimitar 14/09/2026: MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE only declares the
// virtual destructor prototype in the header -- it still has to be defined here, or every build
// fails at LINK time (not compile time) with LNK2019 unresolved external symbol on the scalar
// deleting destructor, the moment anything actually instantiates/destroys one of these (i.e. the
// first real INI usage). Matches SpyVisionUpdate::~SpyVisionUpdate()'s own trivial empty body --
// nothing to clean up here, W3DModelDraw's own destructor already releases m_terrainDecal.
//-------------------------------------------------------------------------------------------------
PersistentDecalUpdateV2::~PersistentDecalUpdateV2()
{
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
UpdateSleepTime PersistentDecalUpdateV2::update()
{
	// GeneralsMod @feature Dimitar 02/10/2026: only awake when a follow mode is on and the decal has been
	// painted (upgradeImplementation() wakes us). Everything here is purely visual: it only pushes values
	// to this client's own Drawable/decal, so per-client differences (OnlyVisibleToOwningPlayer, stealth
	// opacity) can't desync anything.
	const PersistentDecalUpdateV2ModuleData *data = getPersistentDecalUpdateV2ModuleData();
	if( !isAlreadyUpgraded() || data->m_textureName.isEmpty() )
		return UPDATE_SLEEP_FOREVER;

	// GeneralsMod @bugfix Dimitar 10/11/2026: once dead (RemoveOnDeath), only a DeathFadeTime fade keeps us awake.
	if( !m_deathFadeActive && ( !needsPerFrameUpdate() || isDeadAndRemoved() ) )
		return UPDATE_SLEEP_FOREVER;

	Object *obj = getObject();
	Drawable *draw = obj->getDrawable();
	if( !draw )
		return UPDATE_SLEEP_NONE;

	// GeneralsMod @bugfix Dimitar 10/11/2026: DeathFadeTime. Pushing only on change is safe even across a
	// ConditionState model swap: W3DModelDraw::reapplyTerrainDecal() restores the last size/opacity/angle.
	Real deathFade = 1.0f;
	if( m_deathFadeActive )
	{
		++m_deathFadeElapsed;
		if( m_deathFadeElapsed >= data->m_deathFadeFrames )
		{
			clearDecal( draw );
			m_deathFadeActive = FALSE;
			return UPDATE_SLEEP_FOREVER;
		}
		deathFade = 1.0f - (Real)m_deathFadeElapsed / (Real)data->m_deathFadeFrames;
	}

	if( data->m_followObjectScale )
	{
		Real scale = draw->getInstanceScale();
		if( scale != m_lastScale )
		{
			draw->setTerrainDecalSize( data->m_sizeX * scale, data->m_sizeY * scale );
			m_lastScale = scale;
		}
	}

	if( data->m_followObjectScale || m_deathFadeActive )
	{
		Real opacity = data->m_followObjectScale ? draw->getEffectiveOpacity() : 1.0f;
		if( opacity < 0.0f )
			opacity = 0.0f;
		if( opacity > 1.0f )
			opacity = 1.0f;
		opacity *= deathFade;
		if( opacity != m_lastOpacity )
		{
			for( DrawModule** dm = draw->getDrawModules(); *dm; ++dm )
				(*dm)->setTerrainDecalOpacity( opacity );
			m_lastOpacity = opacity;
		}
	}

	if( !data->m_followOwnerRotation )
	{
		// The decal is drawn with the object's facing; add the difference back so it stays at the
		// facing it was painted with.
		Real angle = m_lockedAngle - obj->getOrientation();
		if( angle != m_lastAngle )
		{
			for( DrawModule** dm = draw->getDrawModules(); *dm; ++dm )
				(*dm)->setTerrainDecalAngle( angle );
			m_lastAngle = angle;
		}
	}

	return UPDATE_SLEEP_NONE;
}

//-------------------------------------------------------------------------------------------------
/** CreateModuleInterface hook -- fires once per object, right after construction completes. Safe
	* to touch the Drawable here (unlike this module's own constructor): ThingFactory::newObject()
	* calls onCreate() only after Object::init() has already run TheGameLogic->sendObjectCreated(),
	* which is what creates and binds the Drawable -- see that function's own comment for the exact
	* same class of bug ("veterancy create module... chemical suits upgrade... terrain decal") this
	* mirrors and avoids. Calling giveSelfUpgrade() straight from the constructor instead would look
	* like it works (no crash -- getDrawable() is just null-checked away in upgradeImplementation()
	* below) but would silently paint no decal at all, every time, for StartsActive units. */
//-------------------------------------------------------------------------------------------------
void PersistentDecalUpdateV2::onCreate()
{
	if ( getPersistentDecalUpdateV2ModuleData()->m_startsActive )
		giveSelfUpgrade();
}

//-------------------------------------------------------------------------------------------------
/** DieModuleInterface hook -- Object::onDie() calls this at the START of the death sequence (before any
	* SlowDeath/death animation), not when the object is finally removed.
	* GeneralsMod @bugfix Dimitar 10/11/2026: RemoveOnDeath / DeathFadeTime -- see the header for why the
	* vanilla onDie() decal fade never reached this decal. Runs identically on every client (setWakeFrame is
	* sim-side and deterministic); only the decal calls themselves are local rendering. */
//-------------------------------------------------------------------------------------------------
void PersistentDecalUpdateV2::onDie( const DamageInfo * /*damageInfo*/ )
{
	m_hasDied = TRUE;

	const PersistentDecalUpdateV2ModuleData *data = getPersistentDecalUpdateV2ModuleData();
	if( !data->m_removeOnDeath || data->m_textureName.isEmpty() || !isAlreadyUpgraded() )
		return;

	if( data->m_deathFadeFrames == 0 )
	{
		clearDecal( getObject()->getDrawable() );
		return;
	}

	m_deathFadeActive = TRUE;
	m_deathFadeElapsed = 0;
	setWakeFrame( getObject(), UPDATE_SLEEP_NONE );
}

//-------------------------------------------------------------------------------------------------
/** UpgradeMux hook -- fires once, the first time a TriggeredBy upgrade completes (or immediately
	* from onCreate() above, if StartsActive). */
//-------------------------------------------------------------------------------------------------
void PersistentDecalUpdateV2::upgradeImplementation()
{
	const PersistentDecalUpdateV2ModuleData *data = getPersistentDecalUpdateV2ModuleData();

	if ( data->m_textureName.isEmpty() )
		return;

	// GeneralsMod @bugfix Dimitar 10/11/2026: RemoveOnDeath -- a TriggeredBy upgrade completing while the
	// object is already dying must not paint a fresh decal under the wreck.
	if ( isDeadAndRemoved() )
		return;

	// GeneralsMod @feature Dimitar 02/10/2026: follow modes. Done before the per-client visibility check
	// below so this module's own state is identical on every client.
	m_lockedAngle = getObject()->getOrientation();
	if ( needsPerFrameUpdate() )
	{
		m_lastScale = -1.0f;
		m_lastOpacity = -1.0f;
		m_lastAngle = -99999.0f;
		setWakeFrame( getObject(), UPDATE_SLEEP_NONE );
	}

	// GeneralsMod @feature Dimitar 14/09/2026: OnlyVisibleToOwningPlayer -- same one-time,
	// checked-only-here semantics as RadiusDecalTemplate::createRadiusDecal()'s own field of the
	// same name (Core/GameEngine/Source/GameClient/RadiusDecal.cpp): if the observing client isn't
	// this object's own controlling player, this client's local Shadow* is simply never created at
	// all -- every other client still runs upgradeImplementation() identically (this doesn't touch
	// synced sim state, only local rendering), so this is purely per-client. Uses
	// rts::getObservedOrLocalPlayer() (not ThePlayerList->getLocalPlayer()) to behave correctly for
	// a spectator/replay observer following a specific player, matching Drawable::changedTeam()'s
	// own choice of helper for the (differently-scoped) KindOf=FS_FAKE relationship check. Like
	// RadiusDecalTemplate's field, this is NOT re-evaluated later -- a unit captured after this
	// decal is painted keeps whatever visibility was decided here.
	if ( data->m_onlyVisibleToOwningPlayer &&
			 getObject()->getControllingPlayer() != rts::getObservedOrLocalPlayer() )
		return;

	paintDecal( getObject()->getDrawable() );
}

//-------------------------------------------------------------------------------------------------
/** ObjectModule hook -- fires on genuine capture only (Object::setTeam() calls this from its own
	* onCapture(), and only when oldTeam && team && !restoring -- never on initial team assignment).
	* GeneralsMod @feature Dimitar 14/09/2026: OnlyVisibleToOwningPlayer's own creation-time check in
	* upgradeImplementation() above is a one-shot decision and by itself goes stale the moment a unit
	* changes hands -- exactly the KindOf=FS_FAKE problem Drawable::changedTeam() solves for the
	* vanilla shadow-texture decal, except that's Drawable-level code with no idea this module or its
	* OnlyVisibleToOwningPlayer field exist. This re-runs the same per-client visibility decision from
	* the new ownership instead: if this client is now the owner and wasn't painting the decal (or
	* never had a reason to check because OnlyVisibleToOwningPlayer was off from another module's
	* implementation -- moot for us, we own our own decal state), (re)paint it; if this client no
	* longer owns the unit, clear it. Nothing to do when OnlyVisibleToOwningPlayer is off (the decal,
	* if any, was already visible to everyone and capture doesn't change that) or when the decal was
	* never actually granted to this unit at all (isAlreadyUpgraded() false -- StartsActive=No and its
	* TriggeredBy upgrade never completed). */
//-------------------------------------------------------------------------------------------------
void PersistentDecalUpdateV2::onCapture( Player *oldOwner, Player *newOwner )
{
	const PersistentDecalUpdateV2ModuleData *data = getPersistentDecalUpdateV2ModuleData();

	if ( !data->m_onlyVisibleToOwningPlayer || data->m_textureName.isEmpty() || !isAlreadyUpgraded() )
		return;

	if ( isDeadAndRemoved() )	// GeneralsMod @bugfix Dimitar 10/11/2026: never repaint on a dying object
		return;

	Drawable *draw = getObject()->getDrawable();
	if ( !draw )
		return;

	if ( newOwner == rts::getObservedOrLocalPlayer() )
		paintDecal( draw );
	else
		draw->setPersistentDecal( AsciiString::TheEmptyString, 0.0f, 0.0f, data->m_style );	// this client no longer owns it -- clear
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void PersistentDecalUpdateV2::crc( Xfer *xfer )
{

	// extend base class
	UpdateModule::crc( xfer );

}

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version
	* 2: GeneralsMod 02/10/2026 -- m_lockedAngle (FollowOwnerRotation = No)
	* 3: GeneralsMod 01/12/2026 -- m_hasDied (RemoveOnDeath) */
// ------------------------------------------------------------------------------------------------
void PersistentDecalUpdateV2::xfer( Xfer *xfer )
{

	// version
	XferVersion currentVersion = 3;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// extend base class
	UpdateModule::xfer( xfer );

	// FollowOwnerRotation = No: the facing to hold (older saves keep the value captured when the decal
	// was repainted on load -- the object's facing at that moment)
	if( version >= 2 )
		xfer->xferReal( &m_lockedAngle );

	// RemoveOnDeath: whether onDie() has run (older saves: treated as alive)
	if( version >= 3 )
		xfer->xferBool( &m_hasDied );

}

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void PersistentDecalUpdateV2::loadPostProcess()
{

	// extend base class
	UpdateModule::loadPostProcess();

	// The decal was recreated on load: make update() push size/opacity/angle again.
	m_lastScale = -1.0f;
	m_lastOpacity = -1.0f;
	m_lastAngle = -99999.0f;

	// GeneralsMod @bugfix Dimitar 10/11/2026: RemoveOnDeath. Object::initObject() replayed
	// upgradeImplementation() and repainted the decal BEFORE our own xfer restored m_hasDied,
	// so a unit saved mid-death gets its decal back here -- clear it again.
	// (A DeathFadeTime fade in progress isn't saved; it just ends at once.)
	if( isDeadAndRemoved() )
		clearDecal( getObject()->getDrawable() );

}
