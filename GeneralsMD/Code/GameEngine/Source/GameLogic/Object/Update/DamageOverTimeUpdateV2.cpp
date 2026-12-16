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

// FILE: DamageOverTimeUpdateV2.cpp /////////////////////////////////////////////////////////////////
// Desc:   See DamageOverTimeUpdateV2.h.
///////////////////////////////////////////////////////////////////////////////////////////////////

// USER INCLUDES //////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#define DEFINE_DEATH_NAMES	// TheDeathNames, for the DeathType field

#include "Common/INI.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/ThingFactory.h"
#include "Common/Xfer.h"

#include "GameClient/FXList.h"

#include "GameLogic/Damage.h"
#include "GameLogic/ExperienceTracker.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/ObjectCreationList.h"
#include "GameLogic/Weapon.h"
#include "GameLogic/WeaponStatus.h"

#include "Common/ThingTemplate.h"
#include "GameLogic/Module/DamageOverTimeUpdateV2.h"

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
DamageOverTimeUpdateV2ModuleData::DamageOverTimeUpdateV2ModuleData()
{
	m_lifetimeFrames = 0;
	m_rateFrames = 0;
	m_fireInitially = FALSE;
	m_amount = 0.0f;
	m_amountPercent = 0.0f;
	m_weaponTemplate = nullptr;
	m_validated = FALSE;
	m_ocl = nullptr;
	m_fxList = nullptr;
	// default trigger is channel 1 of 8 (OVERTIME1..OVERTIME8) -- see GameLogic/Damage.h
	m_triggerDamageTypes = setDamageTypeFlag( DAMAGE_TYPE_FLAGS_NONE, DAMAGE_OVERTIME1 );
	m_dealDamageTypes = setDamageTypeFlag( DAMAGE_TYPE_FLAGS_NONE, DAMAGE_OVERTIME1 );
	m_deathType = DEATH_NUM_TYPES;	// not set -> use the triggering hit's death type
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
/*static*/ void DamageOverTimeUpdateV2ModuleData::buildFieldParse(MultiIniFieldParse& p)
{
	UpdateModuleData::buildFieldParse(p);

	static const FieldParse dataFieldParse[] =
	{
		{ "Lifetime",						INI::parseDurationUnsignedInt,	nullptr, offsetof( DamageOverTimeUpdateV2ModuleData, m_lifetimeFrames ) },
		{ "Rate",								INI::parseDurationUnsignedInt,	nullptr, offsetof( DamageOverTimeUpdateV2ModuleData, m_rateFrames ) },
		{ "Amount",							INI::parseReal,									nullptr, offsetof( DamageOverTimeUpdateV2ModuleData, m_amount ) },
		{ "Amount%",						INI::parsePercentToReal,				nullptr, offsetof( DamageOverTimeUpdateV2ModuleData, m_amountPercent ) },
		{ "DealDamageTypes",		INI::parseDamageTypeFlags,			nullptr, offsetof( DamageOverTimeUpdateV2ModuleData, m_dealDamageTypes ) },
		{ "DeathType",					INI::parseIndexList,						TheDeathNames,	offsetof( DamageOverTimeUpdateV2ModuleData, m_deathType ) },
		{ "FireInitially",			INI::parseBool,									nullptr, offsetof( DamageOverTimeUpdateV2ModuleData, m_fireInitially ) },
		{ "Weapon",							INI::parseWeaponTemplate,			nullptr, offsetof( DamageOverTimeUpdateV2ModuleData, m_weaponTemplate ) },
		{ "FiringObject",				INI::parseAsciiString,					nullptr, offsetof( DamageOverTimeUpdateV2ModuleData, m_firingObjectName ) },
		{ "OCL",								INI::parseObjectCreationList,	nullptr, offsetof( DamageOverTimeUpdateV2ModuleData, m_ocl ) },
		{ "FXList",							INI::parseFXList,								nullptr, offsetof( DamageOverTimeUpdateV2ModuleData, m_fxList ) },
		{ "TriggerDamageTypes",	INI::parseDamageTypeFlags,			nullptr, offsetof( DamageOverTimeUpdateV2ModuleData, m_triggerDamageTypes ) },
		{ "RequiredKindOf",			KindOfMaskType::parseFromINI,	nullptr, offsetof( DamageOverTimeUpdateV2ModuleData, m_requiredKindOf ) },
		{ "ForbiddenKindOf",		KindOfMaskType::parseFromINI,	nullptr, offsetof( DamageOverTimeUpdateV2ModuleData, m_forbiddenKindOf ) },
		{ nullptr, nullptr, nullptr, 0 }
	};
	p.add(dataFieldParse);
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
DamageOverTimeUpdateV2::DamageOverTimeUpdateV2( Thing *thing, const ModuleData *moduleData ) : UpdateModule( thing, moduleData )
{
	m_tickFrame = 0;
	m_stopFrame = 0;
	m_tickAmount = 0.0f;
	m_deathType = DEATH_NORMAL;
	m_sourceID = INVALID_ID;
	m_sourcePlayerIndex = -1;
	m_dealingTick = FALSE;

	const DamageOverTimeUpdateV2ModuleData *data = getDamageOverTimeUpdateV2ModuleData();

	// Requirement checks, once per module definition. Done here rather than at INI parse time because a
	// Weapon's ProjectileObject is only resolved in WeaponStore::postProcessLoad(), after all INI is read.
	if( !data->m_validated )
	{
		data->m_validated = TRUE;
		// GeneralsMod 14/12/2026: the check runs once per module definition, on the first object built with it.
		// For modules inherited from DefaultThingTemplate that object is just whoever came first (e.g. a unit
		// on the shell map), so name the ModuleTag too -- that is what identifies the INI block to fix.
		const char *moduleTag = TheNameKeyGenerator->keyToName( data->getModuleTagNameKey() ).str();
		(void)moduleTag; // only used by the asserts below, which release builds compile out
		if( data->m_weaponTemplate )
		{
			DEBUG_ASSERTCRASH( data->m_weaponTemplate->getProjectileTemplate() == nullptr,
				("DamageOverTimeUpdateV2 %s (first used by %s): tick Weapon %s is not instant (has ProjectileObject %s). Its damage would land after the FiringObject is destroyed -- no credit, and no ALLIES/ENEMIES filtering. Use an instant weapon.",
				moduleTag, getObject()->getTemplate()->getName().str(), data->m_weaponTemplate->getName().str(), data->m_weaponTemplate->getProjectileTemplate()->getName().str()) );
		}
		if( data->m_weaponTemplate || data->m_amount != 0.0f || data->m_amountPercent != 0.0f )
		{
			DEBUG_ASSERTCRASH( data->m_firingObjectName.isNotEmpty() && TheThingFactory->findTemplate( data->m_firingObjectName, FALSE ) != nullptr,
				("DamageOverTimeUpdateV2 %s (first used by %s): Weapon or Amount/Amount%% is set but FiringObject '%s' is missing or not a valid object template -- ticks will deal no damage.",
				moduleTag, getObject()->getTemplate()->getName().str(), data->m_firingObjectName.str()) );
		}
	}

	// Skip the Weapon allocation entirely if this instance can never trigger on THIS object (our KindOf is
	// already resolved by Thing(tt) before any module is constructed) -- matters for the 3 KindOf x 8
	// OVERTIME-channel DefaultThingTemplate setup, where most instances are permanently dead on any one object.
	m_weapon = nullptr;
	if( data->m_weaponTemplate && getObject()->isKindOfMulti( data->m_requiredKindOf, data->m_forbiddenKindOf ) )
	{
		m_weapon = TheWeaponStore->allocateNewWeapon( data->m_weaponTemplate, PRIMARY_WEAPON );
		m_weapon->loadAmmoNow( getObject() );
	}

	// inert until triggered (cheap enough for DefaultThingTemplate)
	setWakeFrame( getObject(), UPDATE_SLEEP_FOREVER );
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
DamageOverTimeUpdateV2::~DamageOverTimeUpdateV2()
{
	deleteInstance( m_weapon );
}

// ------------------------------------------------------------------------------------------------
/** Damage has been dealt -- if it's a DamageType we react to, start (or refresh) the effect. */
// ------------------------------------------------------------------------------------------------
void DamageOverTimeUpdateV2::onDamage( DamageInfo *damageInfo )
{
	if( !damageInfo || m_dealingTick )
		return;	// m_dealingTick: our own tick Weapon's hit on us -- ignore, or a tick Weapon whose DamageType is in
						// TriggerDamageTypes would refresh us forever

	const DamageOverTimeUpdateV2ModuleData *d = getDamageOverTimeUpdateV2ModuleData();

	if( !getObject()->isKindOfMulti( d->m_requiredKindOf, d->m_forbiddenKindOf ) )
		return;

	if( getDamageTypeFlag( d->m_triggerDamageTypes, damageInfo->in.m_damageType ) )
		startOrRefresh( damageInfo );
}

// ------------------------------------------------------------------------------------------------
/** Being healed cancels the effect outright (same as PoisonedBehavior::onHealing()). */
// ------------------------------------------------------------------------------------------------
void DamageOverTimeUpdateV2::onHealing( DamageInfo *damageInfo )
{
	stopEffect();
	setWakeFrame( getObject(), UPDATE_SLEEP_FOREVER );
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
UpdateSleepTime DamageOverTimeUpdateV2::update()
{
	if( m_stopFrame == 0 )
		return UPDATE_SLEEP_FOREVER;	// not active -- shouldn't normally be woken in this state

	const DamageOverTimeUpdateV2ModuleData *d = getDamageOverTimeUpdateV2ModuleData();
	UnsignedInt now = TheGameLogic->getFrame();

	if( m_tickFrame != 0 && now >= m_tickFrame )
	{
		fireTick();
		m_tickFrame = now + d->m_rateFrames;
	}

	if( m_stopFrame != 0 && now >= m_stopFrame )
	{
		stopEffect();
		return UPDATE_SLEEP_FOREVER;
	}

	return calcSleepTime();
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
UpdateSleepTime DamageOverTimeUpdateV2::calcSleepTime()
{
	UnsignedInt now = TheGameLogic->getFrame();
	if( m_stopFrame == 0 || m_stopFrame == now )
		return UPDATE_SLEEP_FOREVER;
	return frameToSleepTime( m_tickFrame, m_stopFrame );
}

// ------------------------------------------------------------------------------------------------
/** Starts the effect, or refreshes it from a new qualifying hit: the new hit's source becomes the one
	* firing (and credited for) the ticks, and Lifetime restarts from now. An already-scheduled tick is not
	* pushed out (same as PoisonedBehavior::startPoisonedEffects()). FireInitially fires one tick right now,
	* nested inside the triggering hit's own attemptDamage() -- see the header comment. */
// ------------------------------------------------------------------------------------------------
void DamageOverTimeUpdateV2::startOrRefresh( const DamageInfo *damageInfo )
{
	const DamageOverTimeUpdateV2ModuleData *d = getDamageOverTimeUpdateV2ModuleData();
	UnsignedInt now = TheGameLogic->getFrame();

	// Who gets the credit: the hit's source -- or, if that object forwards its XP to someone (a firing object of
	// another DoT tick, an OCL-created object, ...), that someone. This is what keeps a spreading area tick
	// crediting the original attacker. The player is taken from the hitting object itself (a firing object is
	// always owned by the attacker's player), so it's known even if the XP receiver is already dead.
	m_tickAmount = d->m_amount + d->m_amountPercent * damageInfo->out.m_actualDamageDealt;
	m_deathType = damageInfo->in.m_deathType;

	m_sourceID = damageInfo->in.m_sourceID;
	m_sourcePlayerIndex = -1;
	const Object *source = TheGameLogic->findObjectByID( m_sourceID );
	if( source )
	{
		const ExperienceTracker *xp = source->getExperienceTracker();
		if( xp && xp->getExperienceSink() != INVALID_ID )
			m_sourceID = xp->getExperienceSink();
		if( source->getControllingPlayer() )
			m_sourcePlayerIndex = source->getControllingPlayer()->getPlayerIndex();
	}
	m_stopFrame = now + d->m_lifetimeFrames;

	if( m_tickFrame != 0 )
		m_tickFrame = std::min( m_tickFrame, now + d->m_rateFrames );
	else
		m_tickFrame = now + d->m_rateFrames;

	if( d->m_fireInitially )
		fireTick();

	setWakeFrame( getObject(), calcSleepTime() );
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void DamageOverTimeUpdateV2::stopEffect()
{
	m_tickFrame = 0;
	m_stopFrame = 0;
	m_tickAmount = 0.0f;
	m_sourceID = INVALID_ID;
	m_sourcePlayerIndex = -1;
}

// ------------------------------------------------------------------------------------------------
/** One tick: the damage (see fireTickDamage()), then OCL/FXList at our own position. */
// ------------------------------------------------------------------------------------------------
void DamageOverTimeUpdateV2::fireTick()
{
	const DamageOverTimeUpdateV2ModuleData *d = getDamageOverTimeUpdateV2ModuleData();
	Object *obj = getObject();

	fireTickDamage();

	if( d->m_ocl )
		ObjectCreationList::create( d->m_ocl, obj, nullptr );

	if( d->m_fxList )
		FXList::doFXObj( d->m_fxList, obj );
}

// ------------------------------------------------------------------------------------------------
/** Spawns FiringObject at our position on the triggering unit's player's default team, links its XP to the
	* triggering unit (if alive) and copies that unit's veterancy, then uses it as the source of all of this
	* tick's damage, and destroys it:
	*   - Amount/Amount% (m_tickAmount): dealt straight to US, once per DealDamageTypes flag, with the triggering
	*     hit's DeathType;
	*   - Weapon: fired from it at its own position (instant, zero distance -> damage dealt synchronously).
	* Everything happens while the firing object exists, which is what lets the engine credit the kill (score /
	* skill points to its player, XP through its sink) and filter the Weapon's ALLIES/ENEMIES from its side.
	* destroyObject() is deferred to the end of the frame and doesn't kill, so no death effects / unit-lost.
	* m_dealingTick makes onDamage() ignore this tick's hits on US; other units hit are not guarded (spreading). */
// ------------------------------------------------------------------------------------------------
void DamageOverTimeUpdateV2::fireTickDamage()
{
	const DamageOverTimeUpdateV2ModuleData *d = getDamageOverTimeUpdateV2ModuleData();
	Object *obj = getObject();

	Bool dealAmount = ( m_tickAmount > 0.0f );
	Bool fireWeapon = ( m_weapon && m_weapon->getStatus() == READY_TO_FIRE );
	if( !dealAmount && !fireWeapon )
		return;
	if( d->m_firingObjectName.isEmpty() )
		return;	// reported by the constructor's requirement check

	// whose side deals it -- no player, or a defeated one, means no more tick damage
	Player *player = ( m_sourcePlayerIndex >= 0 ) ? ThePlayerList->getNthPlayer( m_sourcePlayerIndex ) : nullptr;
	if( !player || !player->isPlayerActive() || !player->getDefaultTeam() )
		return;

	const ThingTemplate *firingTemplate = TheThingFactory->findTemplate( d->m_firingObjectName, FALSE );
	if( !firingTemplate )
		return;	// reported by the constructor's requirement check

	Object *firer = TheThingFactory->newObject( firingTemplate, player->getDefaultTeam(), MAKE_OBJECT_STATUS_MASK( OBJECT_STATUS_MASKED ) );
	if( !firer )
		return;
	firer->setStatus( MAKE_OBJECT_STATUS_MASK( OBJECT_STATUS_UNSELECTABLE ) );
	firer->setPosition( obj->getPosition() );
	firer->setOrientation( obj->getOrientation() );

	// XP link + veterancy: only while the triggering unit is alive. Without it, kill score and skill points
	// still go to the player (the firer's owner); just no unit gets XP.
	Object *attacker = TheGameLogic->findObjectByID( m_sourceID );
	ExperienceTracker *xp = firer->getExperienceTracker();
	if( attacker && !attacker->isEffectivelyDead() && xp )
	{
		xp->setExperienceSink( attacker->getID() );
		xp->setVeterancyLevel( attacker->getVeterancyLevel(), FALSE );
	}

	m_dealingTick = TRUE;

	if( dealAmount )
	{
		for( Int i = 0; i < DAMAGE_NUM_TYPES && !obj->isEffectivelyDead(); ++i )
		{
			DamageType dt = (DamageType)i;
			if( !getDamageTypeFlag( d->m_dealDamageTypes, dt ) )
				continue;

			DamageInfo damage;
			damage.in.m_amount = m_tickAmount;
			damage.in.m_sourceID = firer->getID();
			damage.in.m_sourcePlayerMask = player->getPlayerMask();
			damage.in.m_damageType = dt;
			damage.in.m_deathType = ( d->m_deathType != DEATH_NUM_TYPES ) ? d->m_deathType : m_deathType;
			obj->attemptDamage( &damage );
		}
	}

	if( fireWeapon )
		m_weapon->forceFireWeapon( firer, firer->getPosition() );

	m_dealingTick = FALSE;

	TheGameLogic->destroyObject( firer );
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void DamageOverTimeUpdateV2::crc( Xfer *xfer )
{
	// extend base class
	UpdateModule::crc( xfer );
}

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version
	* 2: removed m_tickAmount / m_deathType (Amount / Amount% / DealDamageTypes replaced by Weapon, GeneralsMod 01/12/2026)
	* 3: m_sourcePlayerIndex (owner of the per-tick FiringObject, GeneralsMod 01/12/2026)
	* 4: m_tickAmount / m_deathType back (Amount / Amount% / DealDamageTypes restored, holder-only, GeneralsMod 01/12/2026)
	*/
// ------------------------------------------------------------------------------------------------
void DamageOverTimeUpdateV2::xfer( Xfer *xfer )
{
	// version
	XferVersion currentVersion = 4;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// extend base class
	UpdateModule::xfer( xfer );

	xfer->xferUnsignedInt( &m_tickFrame );
	xfer->xferUnsignedInt( &m_stopFrame );
	// m_tickAmount / m_deathType: present in version 1, absent in 2..3, back from 4
	Bool hasAmountFields = ( version < 2 || version >= 4 );
	if( hasAmountFields )
		xfer->xferReal( &m_tickAmount );
	xfer->xferObjectID( &m_sourceID );
	if( hasAmountFields )
		xfer->xferUser( &m_deathType, sizeof(m_deathType) );
	if( version >= 3 )
		xfer->xferInt( &m_sourcePlayerIndex );

	// m_dealingTick is transient (only TRUE inside fireTickDamage()) -- never persisted

	xfer->xferSnapshot( m_weapon );
}

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void DamageOverTimeUpdateV2::loadPostProcess()
{
	// extend base class
	UpdateModule::loadPostProcess();
}
