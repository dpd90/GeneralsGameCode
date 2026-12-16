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

// FILE: BoneLightningUpdateV2.cpp ///////////////////////////////////////////////////////////////////
//
//	GeneralsMod @feature Dimitar 13/12/2026
//	See BoneLightningUpdateV2.h.
//
//	Bone positions: read once from the pristine bone cache (logic-safe, model space). That cache is
//	built by W3DModelDraw::setModelState() when the drawable gets its first model state, with the
//	drawable's scale at that moment -- the template's asset scale, since EMPUpdate only starts
//	changing the instance scale in its update(). At strike time the positions are multiplied by
//	instanceScale / assetScale and moved into world space with the object's transform, so they follow
//	the growing ball. Everything here is logic data, so it works off-screen and in every client alike.
//
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine
#include "Common/INI.h"
#include "Common/RandomValue.h"
#include "Common/Thing.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameClient/Drawable.h"
#include "GameClient/FXList.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/Module/BoneLightningUpdateV2.h"
#include "GameLogic/Module/LaserUpdate.h"


//-------------------------------------------------------------------------------------------------
// Reads "Min:a Max:b", "a b" or "a". A lone Min or Max (or a lone number) sets both.
//-------------------------------------------------------------------------------------------------
static void parseMinMaxTokens( INI *ini, Real& outMin, Real& outMax )
{
	Bool haveMin = FALSE;
	Bool haveMax = FALSE;
	Int plainCount = 0;

	for( const char *token = ini->getNextTokenOrNull(); token; token = ini->getNextTokenOrNull() )
	{
		AsciiString tok( token );

		if( tok.startsWithNoCase( "Min:" ) )
		{
			const char *value = token + 4;
			if( *value == 0 )
				value = ini->getNextToken();	// "Min: 180"
			outMin = INI::scanReal( value );
			haveMin = TRUE;
		}
		else if( tok.startsWithNoCase( "Max:" ) )
		{
			const char *value = token + 4;
			if( *value == 0 )
				value = ini->getNextToken();	// "Max: 300"
			outMax = INI::scanReal( value );
			haveMax = TRUE;
		}
		else
		{
			Real value = INI::scanReal( token );
			if( plainCount == 0 )
			{
				outMin = value;
				haveMin = TRUE;
			}
			else
			{
				outMax = value;
				haveMax = TRUE;
			}
			++plainCount;
		}
	}

	if( !haveMin && !haveMax )
		throw INI_INVALID_DATA;

	if( !haveMax )
		outMax = outMin;
	if( !haveMin )
		outMin = outMax;

	if( outMax < outMin )
	{
		Real tmp = outMin;
		outMin = outMax;
		outMax = tmp;
	}
}

//-------------------------------------------------------------------------------------------------
BoneLightningUpdateV2ModuleData::BoneLightningUpdateV2ModuleData()
{
	m_startBonePrefix = "START";
	m_endBonePrefix = "END";
	m_rateFrames.m_min = m_rateFrames.m_max = ConvertDurationFromMsecsToFrames( 300.0f );
	m_durationFrames = 0;
	m_strikeCount.m_min = m_strikeCount.m_max = 1.0f;
	m_startBoneFX = nullptr;
	m_endBoneFX = nullptr;
	m_randomizeBones = TRUE;
}

//-------------------------------------------------------------------------------------------------
/** ms in INI, frames in memory */
//-------------------------------------------------------------------------------------------------
void BoneLightningUpdateV2ModuleData::parseDurationRange( INI *ini, void * /*instance*/, void *store, const void * /*userData*/ )
{
	BoneLightningRealRange *range = (BoneLightningRealRange *)store;
	parseMinMaxTokens( ini, range->m_min, range->m_max );
	range->m_min = ConvertDurationFromMsecsToFrames( range->m_min );
	range->m_max = ConvertDurationFromMsecsToFrames( range->m_max );
}

//-------------------------------------------------------------------------------------------------
void BoneLightningUpdateV2ModuleData::parseCountRange( INI *ini, void * /*instance*/, void *store, const void * /*userData*/ )
{
	BoneLightningRealRange *range = (BoneLightningRealRange *)store;
	parseMinMaxTokens( ini, range->m_min, range->m_max );
	if( range->m_min < 0.0f )
		range->m_min = 0.0f;
	if( range->m_max < 0.0f )
		range->m_max = 0.0f;
}

//-------------------------------------------------------------------------------------------------
void BoneLightningUpdateV2ModuleData::buildFieldParse( MultiIniFieldParse& p )
{
	UpdateModuleData::buildFieldParse( p );

	static const FieldParse dataFieldParse[] =
	{
		{ "StartBonePrefix",	INI::parseAsciiString,					nullptr, offsetof( BoneLightningUpdateV2ModuleData, m_startBonePrefix ) },
		{ "EndBonePrefix",		INI::parseAsciiString,					nullptr, offsetof( BoneLightningUpdateV2ModuleData, m_endBonePrefix ) },
		{ "BeamObject",				INI::parseAsciiString,					nullptr, offsetof( BoneLightningUpdateV2ModuleData, m_beamObjectName ) },
		{ "Rate",							parseDurationRange,							nullptr, offsetof( BoneLightningUpdateV2ModuleData, m_rateFrames ) },
		{ "Duration",					INI::parseDurationUnsignedInt,	nullptr, offsetof( BoneLightningUpdateV2ModuleData, m_durationFrames ) },
		{ "StrikeCount",			parseCountRange,								nullptr, offsetof( BoneLightningUpdateV2ModuleData, m_strikeCount ) },
		{ "StartBoneFX",			INI::parseFXList,								nullptr, offsetof( BoneLightningUpdateV2ModuleData, m_startBoneFX ) },
		{ "EndBoneFX",				INI::parseFXList,								nullptr, offsetof( BoneLightningUpdateV2ModuleData, m_endBoneFX ) },
		{ "RandomizeBones",		INI::parseBool,									nullptr, offsetof( BoneLightningUpdateV2ModuleData, m_randomizeBones ) },
		{ nullptr, nullptr, nullptr, 0 }
	};

	p.add( dataFieldParse );
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
BoneLightningUpdateV2::BoneLightningUpdateV2( Thing *thing, const ModuleData* moduleData ) : UpdateModule( thing, moduleData )
{
	const BoneLightningUpdateV2ModuleData *d = getBoneLightningUpdateV2ModuleData();
	UnsignedInt now = TheGameLogic->getFrame();

	m_endFrame = ( d->m_durationFrames > 0 ) ? now + d->m_durationFrames : 0;
	m_nextSequentialPair = 0;
	m_bonesCached = FALSE;
	m_pairCount = 0;

	// first wave one Rate after creation, not at creation
	UnsignedInt firstDelay = rollRateFrames();
	m_nextWaveFrame = now + firstDelay;
	setWakeFrame( getObject(), UPDATE_SLEEP( firstDelay ) );
}

//-------------------------------------------------------------------------------------------------
EMPTY_DTOR( BoneLightningUpdateV2 )

//-------------------------------------------------------------------------------------------------
/** Random wave interval in frames, at least 1. */
//-------------------------------------------------------------------------------------------------
UnsignedInt BoneLightningUpdateV2::rollRateFrames() const
{
	const BoneLightningUpdateV2ModuleData *d = getBoneLightningUpdateV2ModuleData();
	Real frames = d->m_rateFrames.m_min;
	if( d->m_rateFrames.m_max > d->m_rateFrames.m_min )
		frames = GameLogicRandomValueReal( d->m_rateFrames.m_min, d->m_rateFrames.m_max );

	UnsignedInt result = REAL_TO_UNSIGNEDINT( frames + 0.5f );
	return ( result < 1 ) ? 1 : result;
}

//-------------------------------------------------------------------------------------------------
/** Pairs START01/END01, START02/END02, ... up to the first number that is missing on either side.
	* Needs the logic-time pristine bone cache, so only call from update(). */
//-------------------------------------------------------------------------------------------------
void BoneLightningUpdateV2::cacheBones()
{
	const BoneLightningUpdateV2ModuleData *d = getBoneLightningUpdateV2ModuleData();
	Object *self = getObject();

	m_bonesCached = TRUE;
	m_pairCount = 0;

	Int startCount = self->getMultiLogicalBonePosition( d->m_startBonePrefix.str(), MAX_BONE_PAIRS, m_startBonePos, nullptr, FALSE );
	Int endCount = self->getMultiLogicalBonePosition( d->m_endBonePrefix.str(), MAX_BONE_PAIRS, m_endBonePos, nullptr, FALSE );

	m_pairCount = std::min( startCount, endCount );

	DEBUG_ASSERTCRASH( m_pairCount > 0, ( "BoneLightningUpdateV2: no %s01/%s01 bone pair found on %s. Are they listed in ExtraPublicBone?",
		d->m_startBonePrefix.str(), d->m_endBonePrefix.str(), self->getTemplate()->getName().str() ) );
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
UpdateSleepTime BoneLightningUpdateV2::update()
{
	// GeneralsMod @bugfix Dimitar 14/12/2026: no isEffectivelyDead() check here. Effect objects like the
	// EMP ball usually have no Body, so they inherit InactiveBody from DefaultThingTemplate, and
	// InactiveBody's constructor marks the object effectively dead from creation -- the module would
	// stop before its first wave. The update simply ends when the object is destroyed (same as EMPUpdate).

	if( !m_bonesCached )
		cacheBones();

	UnsignedInt now = TheGameLogic->getFrame();

	if( m_endFrame != 0 && now > m_endFrame )
		return UPDATE_SLEEP_FOREVER;

	if( now >= m_nextWaveFrame )
	{
		fireWave();
		m_nextWaveFrame = now + rollRateFrames();
	}

	if( m_endFrame != 0 && m_nextWaveFrame > m_endFrame )
		return UPDATE_SLEEP_FOREVER;	// the next wave would be past Duration

	return UPDATE_SLEEP( m_nextWaveFrame - now );
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void BoneLightningUpdateV2::fireWave()
{
	if( m_pairCount <= 0 )
		return;

	const BoneLightningUpdateV2ModuleData *d = getBoneLightningUpdateV2ModuleData();

	Int minCount = REAL_TO_INT( d->m_strikeCount.m_min );
	Int maxCount = REAL_TO_INT( d->m_strikeCount.m_max );
	Int count = ( maxCount > minCount ) ? GameLogicRandomValue( minCount, maxCount ) : minCount;

	if( count > m_pairCount )
		count = m_pairCount;	// each pair at most once per wave
	if( count <= 0 )
		return;

	std::vector<Int> pairs;
	pickPairs( count, pairs );

	for( std::vector<Int>::const_iterator it = pairs.begin(); it != pairs.end(); ++it )
		fireStrike( *it );

	m_lastWavePairs = pairs;
}

//-------------------------------------------------------------------------------------------------
/** count <= m_pairCount. Returns distinct pair indices (0-based). */
//-------------------------------------------------------------------------------------------------
void BoneLightningUpdateV2::pickPairs( Int count, std::vector<Int>& outPairs )
{
	const BoneLightningUpdateV2ModuleData *d = getBoneLightningUpdateV2ModuleData();
	outPairs.clear();

	if( !d->m_randomizeBones )
	{
		for( Int i = 0; i < count; ++i )
		{
			outPairs.push_back( m_nextSequentialPair % m_pairCount );
			m_nextSequentialPair = ( m_nextSequentialPair + 1 ) % m_pairCount;
		}
		return;
	}

	// Pairs not used in the previous wave come first. If there aren't enough of them, the previous
	// wave's pairs are added after them, so they're only drawn when needed.
	std::vector<Int> fresh;
	std::vector<Int> used;
	for( Int i = 0; i < m_pairCount; ++i )
	{
		Bool wasUsed = FALSE;
		for( std::vector<Int>::const_iterator it = m_lastWavePairs.begin(); it != m_lastWavePairs.end(); ++it )
		{
			if( *it == i )
			{
				wasUsed = TRUE;
				break;
			}
		}
		if( wasUsed )
			used.push_back( i );
		else
			fresh.push_back( i );
	}

	// partial Fisher-Yates on the fresh pairs, then on the used ones if still short
	for( Int pass = 0; pass < 2 && (Int)outPairs.size() < count; ++pass )
	{
		std::vector<Int>& pool = ( pass == 0 ) ? fresh : used;
		Int poolSize = (Int)pool.size();
		for( Int i = 0; i < poolSize && (Int)outPairs.size() < count; ++i )
		{
			Int j = GameLogicRandomValue( i, poolSize - 1 );
			Int tmp = pool[i];
			pool[i] = pool[j];
			pool[j] = tmp;
			outPairs.push_back( pool[i] );
		}
	}
}

//-------------------------------------------------------------------------------------------------
/** Model-space bone position (at the asset scale) -> world space, at the current instance scale. */
//-------------------------------------------------------------------------------------------------
void BoneLightningUpdateV2::computeBoneWorldPos( const Coord3D& modelPos, Coord3D& worldPos )
{
	Object *self = getObject();

	Real scale = 1.0f;
	const Drawable *draw = self->getDrawable();
	Real assetScale = self->getTemplate()->getAssetScale();
	if( draw && assetScale > 0.0f )
		scale = draw->getInstanceScale() / assetScale;

	Vector3 local( modelPos.x * scale, modelPos.y * scale, modelPos.z * scale );
	Vector3 world;
	Matrix3D::Transform_Vector( *self->getTransformMatrix(), local, &world );

	worldPos.x = world.X;
	worldPos.y = world.Y;
	worldPos.z = world.Z;
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void BoneLightningUpdateV2::fireStrike( Int pairIndex )
{
	if( pairIndex < 0 || pairIndex >= m_pairCount )
		return;

	const BoneLightningUpdateV2ModuleData *d = getBoneLightningUpdateV2ModuleData();
	Object *self = getObject();

	Coord3D startPos, endPos;
	computeBoneWorldPos( m_startBonePos[ pairIndex ], startPos );
	computeBoneWorldPos( m_endBonePos[ pairIndex ], endPos );

	// the beam -- same pattern as Weapon::createLaser, but between two fixed points
	if( d->m_beamObjectName.isNotEmpty() )
	{
		const ThingTemplate *beamTmpl = TheThingFactory->findTemplate( d->m_beamObjectName );
		DEBUG_ASSERTCRASH( beamTmpl, ( "BoneLightningUpdateV2 on %s: BeamObject %s not found",
			self->getTemplate()->getName().str(), d->m_beamObjectName.str() ) );

		if( beamTmpl )
		{
			Object *beam = TheThingFactory->newObject( beamTmpl, self->getTeam() );
			if( beam )
			{
				// give it a real position so it draws when on screen
				beam->setPosition( self->getPosition() );

				Drawable *beamDraw = beam->getDrawable();
				if( beamDraw )
				{
					static NameKeyType key_LaserUpdate = NAMEKEY( "LaserUpdate" );
					LaserUpdate *laser = (LaserUpdate *)beamDraw->findClientUpdateModule( key_LaserUpdate );
					DEBUG_ASSERTCRASH( laser, ( "BoneLightningUpdateV2: BeamObject %s has no LaserUpdate", d->m_beamObjectName.str() ) );
					if( laser )
						laser->initLaser( nullptr, nullptr, &startPos, &endPos, AsciiString::TheEmptyString );
				}
			}
		}
	}

	FXList::doFXPos( d->m_startBoneFX, &startPos );
	FXList::doFXPos( d->m_endBoneFX, &endPos );
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void BoneLightningUpdateV2::crc( Xfer *xfer )
{
	// extend base class
	UpdateModule::crc( xfer );
}

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version */
// ------------------------------------------------------------------------------------------------
void BoneLightningUpdateV2::xfer( Xfer *xfer )
{
	// version
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// extend base class
	UpdateModule::xfer( xfer );

	xfer->xferUnsignedInt( &m_endFrame );
	xfer->xferUnsignedInt( &m_nextWaveFrame );
	xfer->xferInt( &m_nextSequentialPair );

	// previous wave's pairs
	UnsignedShort lastCount = (UnsignedShort)m_lastWavePairs.size();
	xfer->xferUnsignedShort( &lastCount );
	if( xfer->getXferMode() == XFER_LOAD )
	{
		m_lastWavePairs.clear();
		for( UnsignedShort i = 0; i < lastCount; ++i )
		{
			Int pair = 0;
			xfer->xferInt( &pair );
			m_lastWavePairs.push_back( pair );
		}

		// bone positions are rebuilt from the model on the next update
		m_bonesCached = FALSE;
		m_pairCount = 0;
	}
	else
	{
		for( std::vector<Int>::iterator it = m_lastWavePairs.begin(); it != m_lastWavePairs.end(); ++it )
		{
			Int pair = *it;
			xfer->xferInt( &pair );
		}
	}
}

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void BoneLightningUpdateV2::loadPostProcess()
{
	// extend base class
	UpdateModule::loadPostProcess();
}
