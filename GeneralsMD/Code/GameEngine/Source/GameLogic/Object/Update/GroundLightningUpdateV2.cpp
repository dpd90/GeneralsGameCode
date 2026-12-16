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

// FILE: GroundLightningUpdateV2.cpp /////////////////////////////////////////////////////////////////
//
//	GeneralsMod @feature Dimitar 15/12/2026
//	See GroundLightningUpdateV2.h.
//
//	No isEffectivelyDead() check in update(): bodiless effect objects get InactiveBody, which marks
//	them effectively dead from creation (see BoneLightningUpdateV2.cpp). The update ends when the
//	object is destroyed.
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
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Weapon.h"
#include "GameLogic/Module/GroundLightningUpdateV2.h"
#include "GameLogic/Module/LaserUpdate.h"


//-------------------------------------------------------------------------------------------------
// Reads "Min:a Max:b", "a b" or "a". A lone Min or Max (or a lone number) sets both.
// (Same parser as BoneLightningUpdateV2.)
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
GroundLightningUpdateV2ModuleData::GroundLightningUpdateV2ModuleData()
{
	m_strikeWeapon = nullptr;
	m_startFX = nullptr;
	m_endFX = nullptr;
	m_rateFrames.m_min = m_rateFrames.m_max = ConvertDurationFromMsecsToFrames( 300.0f );
	m_initialDelayFrames = 0;
	m_durationFrames = 0;
	m_strikeCount.m_min = m_strikeCount.m_max = 1.0f;
	m_strikesTotal = 0;
	m_staggerFrames.m_min = m_staggerFrames.m_max = 0.0f;
	m_groundRadius = 200.0f;
	m_groundSectors = 8;
	m_groundRings = 3;
	m_ballRadius = 100.0f;
	m_ballCenterHeight = 0.0f;
	m_maxStartHeight = -0.3f;
}

//-------------------------------------------------------------------------------------------------
/** ms in INI, frames in memory */
//-------------------------------------------------------------------------------------------------
void GroundLightningUpdateV2ModuleData::parseDurationRange( INI *ini, void * /*instance*/, void *store, const void * /*userData*/ )
{
	GroundLightningRealRange *range = (GroundLightningRealRange *)store;
	parseMinMaxTokens( ini, range->m_min, range->m_max );
	if( range->m_min < 0.0f )
		range->m_min = 0.0f;
	if( range->m_max < 0.0f )
		range->m_max = 0.0f;
	range->m_min = ConvertDurationFromMsecsToFrames( range->m_min );
	range->m_max = ConvertDurationFromMsecsToFrames( range->m_max );
}

//-------------------------------------------------------------------------------------------------
void GroundLightningUpdateV2ModuleData::parseCountRange( INI *ini, void * /*instance*/, void *store, const void * /*userData*/ )
{
	GroundLightningRealRange *range = (GroundLightningRealRange *)store;
	parseMinMaxTokens( ini, range->m_min, range->m_max );
	if( range->m_min < 0.0f )
		range->m_min = 0.0f;
	if( range->m_max < 0.0f )
		range->m_max = 0.0f;
}

//-------------------------------------------------------------------------------------------------
void GroundLightningUpdateV2ModuleData::buildFieldParse( MultiIniFieldParse& p )
{
	UpdateModuleData::buildFieldParse( p );

	static const FieldParse dataFieldParse[] =
	{
		{ "BeamObject",				INI::parseAsciiString,					nullptr, offsetof( GroundLightningUpdateV2ModuleData, m_beamObjectName ) },
		{ "StrikeWeapon",			INI::parseWeaponTemplate,				nullptr, offsetof( GroundLightningUpdateV2ModuleData, m_strikeWeapon ) },
		{ "StartFX",					INI::parseFXList,								nullptr, offsetof( GroundLightningUpdateV2ModuleData, m_startFX ) },
		{ "EndFX",						INI::parseFXList,								nullptr, offsetof( GroundLightningUpdateV2ModuleData, m_endFX ) },
		{ "InitialDelay",			INI::parseDurationUnsignedInt,	nullptr, offsetof( GroundLightningUpdateV2ModuleData, m_initialDelayFrames ) },
		{ "Rate",							parseDurationRange,							nullptr, offsetof( GroundLightningUpdateV2ModuleData, m_rateFrames ) },
		{ "Duration",					INI::parseDurationUnsignedInt,	nullptr, offsetof( GroundLightningUpdateV2ModuleData, m_durationFrames ) },
		{ "StrikeCount",			parseCountRange,								nullptr, offsetof( GroundLightningUpdateV2ModuleData, m_strikeCount ) },
		{ "StrikesTotal",			INI::parseInt,									nullptr, offsetof( GroundLightningUpdateV2ModuleData, m_strikesTotal ) },
		{ "StrikeStagger",		parseDurationRange,							nullptr, offsetof( GroundLightningUpdateV2ModuleData, m_staggerFrames ) },
		{ "GroundRadius",			INI::parseReal,									nullptr, offsetof( GroundLightningUpdateV2ModuleData, m_groundRadius ) },
		{ "GroundSectors",		INI::parseInt,									nullptr, offsetof( GroundLightningUpdateV2ModuleData, m_groundSectors ) },
		{ "GroundRings",			INI::parseInt,									nullptr, offsetof( GroundLightningUpdateV2ModuleData, m_groundRings ) },
		{ "BallRadius",				INI::parseReal,									nullptr, offsetof( GroundLightningUpdateV2ModuleData, m_ballRadius ) },
		{ "BallCenterHeight",	INI::parseReal,									nullptr, offsetof( GroundLightningUpdateV2ModuleData, m_ballCenterHeight ) },
		{ "MaxStartHeight",		INI::parseReal,									nullptr, offsetof( GroundLightningUpdateV2ModuleData, m_maxStartHeight ) },
		{ nullptr, nullptr, nullptr, 0 }
	};

	p.add( dataFieldParse );
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
GroundLightningUpdateV2::GroundLightningUpdateV2( Thing *thing, const ModuleData* moduleData ) : UpdateModule( thing, moduleData )
{
	const GroundLightningUpdateV2ModuleData *d = getGroundLightningUpdateV2ModuleData();
	UnsignedInt now = TheGameLogic->getFrame();

	// strikes start after InitialDelay; Duration counts from there
	UnsignedInt start = now + d->m_initialDelayFrames;

	m_endFrame = ( d->m_durationFrames > 0 ) ? start + d->m_durationFrames : 0;
	m_wavesActive = TRUE;
	m_strikesScheduled = 0;
	m_cellBagPos = 0;
	m_cellBagRotation = 0.0f;

	DEBUG_ASSERTCRASH( d->m_groundSectors > 0 && d->m_groundRings > 0,
		( "GroundLightningUpdateV2 on %s: GroundSectors and GroundRings must be at least 1", getObject()->getTemplate()->getName().str() ) );

#ifdef DEBUG_CRASHING
	// With a budget: can StrikesTotal fit at all? Waves happen at most Duration / Rate(min) times.
	if( d->m_strikesTotal > 0 && d->m_durationFrames > 0 && d->m_rateFrames.m_min > 0.0f )
	{
		Int maxWaves = REAL_TO_INT_FLOOR( (Real)d->m_durationFrames / d->m_rateFrames.m_min );
		Int maxStrikes = maxWaves * REAL_TO_INT( d->m_strikeCount.m_max );
		DEBUG_ASSERTCRASH( d->m_strikesTotal <= maxStrikes,
			( "GroundLightningUpdateV2 on %s: StrikesTotal %d can't fit in Duration / Rate / StrikeCount Max (at most %d). The last wave will fire the rest at once.",
			getObject()->getTemplate()->getName().str(), d->m_strikesTotal, maxStrikes ) );
	}
#endif

	// first wave one Rate after the start (InitialDelay), not at it
	UnsignedInt firstDelay = d->m_initialDelayFrames + rollRateFrames();
	m_nextWaveFrame = now + firstDelay;
	setWakeFrame( getObject(), UPDATE_SLEEP( firstDelay ) );
}

//-------------------------------------------------------------------------------------------------
EMPTY_DTOR( GroundLightningUpdateV2 )

//-------------------------------------------------------------------------------------------------
/** Random wave interval in frames, at least 1. */
//-------------------------------------------------------------------------------------------------
UnsignedInt GroundLightningUpdateV2::rollRateFrames() const
{
	const GroundLightningUpdateV2ModuleData *d = getGroundLightningUpdateV2ModuleData();
	Real frames = d->m_rateFrames.m_min;
	if( d->m_rateFrames.m_max > d->m_rateFrames.m_min )
		frames = GameLogicRandomValueReal( d->m_rateFrames.m_min, d->m_rateFrames.m_max );

	UnsignedInt result = REAL_TO_UNSIGNEDINT( frames + 0.5f );
	return ( result < 1 ) ? 1 : result;
}

//-------------------------------------------------------------------------------------------------
/** Random delay of one strike inside its wave, in frames (0 allowed). */
//-------------------------------------------------------------------------------------------------
UnsignedInt GroundLightningUpdateV2::rollStaggerFrames() const
{
	const GroundLightningUpdateV2ModuleData *d = getGroundLightningUpdateV2ModuleData();
	Real frames = d->m_staggerFrames.m_min;
	if( d->m_staggerFrames.m_max > d->m_staggerFrames.m_min )
		frames = GameLogicRandomValueReal( d->m_staggerFrames.m_min, d->m_staggerFrames.m_max );

	return REAL_TO_UNSIGNEDINT( frames + 0.5f );
}

//-------------------------------------------------------------------------------------------------
Bool GroundLightningUpdateV2::budgetSpent() const
{
	const GroundLightningUpdateV2ModuleData *d = getGroundLightningUpdateV2ModuleData();
	return d->m_strikesTotal > 0 && m_strikesScheduled >= d->m_strikesTotal;
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
UpdateSleepTime GroundLightningUpdateV2::update()
{
	UnsignedInt now = TheGameLogic->getFrame();

	// 1. waves: schedule the strikes of a due wave
	if( m_wavesActive && m_endFrame != 0 && m_nextWaveFrame > m_endFrame )
		m_wavesActive = FALSE;	// Duration ran out before this wave

	if( m_wavesActive && now >= m_nextWaveFrame )
	{
		UnsignedInt nextWave = now + rollRateFrames();
		Bool isLastWave = ( m_endFrame != 0 && nextWave > m_endFrame );

		scheduleWave( now, isLastWave, nextWave );

		m_nextWaveFrame = nextWave;
		if( isLastWave || budgetSpent() )
			m_wavesActive = FALSE;
	}

	// 2. strikes: fire every staggered strike that is due (incl. those just scheduled with 0 delay)
	for( size_t i = 0; i < m_pendingStrikes.size(); )
	{
		if( m_pendingStrikes[i] <= now )
		{
			m_pendingStrikes[i] = m_pendingStrikes.back();
			m_pendingStrikes.pop_back();
			fireStrike();
		}
		else
		{
			++i;
		}
	}

	// 3. sleep until the next wave or the next pending strike, whichever is first
	UnsignedInt wake = 0;
	if( m_wavesActive )
		wake = m_nextWaveFrame;
	for( std::vector<UnsignedInt>::const_iterator it = m_pendingStrikes.begin(); it != m_pendingStrikes.end(); ++it )
	{
		if( wake == 0 || *it < wake )
			wake = *it;
	}

	if( wake == 0 )
		return UPDATE_SLEEP_FOREVER;	// all waves done and every strike fired

	return UPDATE_SLEEP( ( wake > now ) ? wake - now : 1 );
}

//-------------------------------------------------------------------------------------------------
/** Strikes in this wave. Without a budget: a StrikeCount roll. With a budget: aims for
	* "strikes left / waves left", randomised by the width of StrikeCount, kept inside StrikeCount, and
	* never so low that the remaining waves couldn't finish the budget. The last wave fires the rest. */
//-------------------------------------------------------------------------------------------------
Int GroundLightningUpdateV2::rollWaveCount( Bool isLastWave, UnsignedInt nextWaveFrame )
{
	const GroundLightningUpdateV2ModuleData *d = getGroundLightningUpdateV2ModuleData();

	Int minCount = REAL_TO_INT( d->m_strikeCount.m_min );
	Int maxCount = REAL_TO_INT( d->m_strikeCount.m_max );

	// no budget
	if( d->m_strikesTotal <= 0 )
		return ( maxCount > minCount ) ? GameLogicRandomValue( minCount, maxCount ) : minCount;

	Int remaining = d->m_strikesTotal - m_strikesScheduled;
	if( remaining <= 0 )
		return 0;

	// budget without Duration: the budget is just the end condition
	if( m_endFrame == 0 )
	{
		Int count = ( maxCount > minCount ) ? GameLogicRandomValue( minCount, maxCount ) : minCount;
		return std::min( count, remaining );
	}

	if( isLastWave )
		return remaining;

	// waves still to come after this one (estimated with the average Rate)
	Real avgRate = ( d->m_rateFrames.m_min + d->m_rateFrames.m_max ) * 0.5f;
	if( avgRate < 1.0f )
		avgRate = 1.0f;
	Int wavesAfter = 1 + REAL_TO_INT_FLOOR( (Real)( m_endFrame - nextWaveFrame ) / avgRate );
	Int wavesLeft = 1 + wavesAfter;

	Real ideal = (Real)remaining / (Real)wavesLeft;
	Real spread = (Real)( maxCount - minCount ) * 0.5f;
	Real roll = ideal;
	if( spread > 0.0f )
		roll += GameLogicRandomValueReal( -spread, spread );

	Int count = REAL_TO_INT_FLOOR( roll + 0.5f );

	if( count < minCount )
		count = minCount;
	if( count > maxCount )
		count = maxCount;

	// don't fall so far behind that the waves after this one can't catch up
	Int mustFire = remaining - maxCount * wavesAfter;
	if( count < mustFire )
		count = mustFire;

	if( count > remaining )
		count = remaining;
	if( count < 0 )
		count = 0;

	return count;
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void GroundLightningUpdateV2::scheduleWave( UnsignedInt now, Bool isLastWave, UnsignedInt nextWaveFrame )
{
	Int count = rollWaveCount( isLastWave, nextWaveFrame );

	for( Int i = 0; i < count; ++i )
		m_pendingStrikes.push_back( now + rollStaggerFrames() );

	m_strikesScheduled += count;
}

//-------------------------------------------------------------------------------------------------
/** New shuffled bag of all cells, with a new random rotation. Avoids starting the new bag with the
	* cell the previous bag ended on. */
//-------------------------------------------------------------------------------------------------
void GroundLightningUpdateV2::refillBag()
{
	const GroundLightningUpdateV2ModuleData *d = getGroundLightningUpdateV2ModuleData();
	Int cellCount = std::max( 1, d->m_groundSectors ) * std::max( 1, d->m_groundRings );

	Int lastCell = -1;
	if( m_cellBagPos > 0 && m_cellBagPos <= (Int)m_cellBag.size() )
		lastCell = m_cellBag[ m_cellBagPos - 1 ];

	m_cellBag.resize( cellCount );
	for( Int i = 0; i < cellCount; ++i )
		m_cellBag[i] = i;

	// Fisher-Yates
	for( Int i = cellCount - 1; i > 0; --i )
	{
		Int j = GameLogicRandomValue( 0, i );
		Int tmp = m_cellBag[i];
		m_cellBag[i] = m_cellBag[j];
		m_cellBag[j] = tmp;
	}

	if( cellCount > 1 && m_cellBag[0] == lastCell )
	{
		Int j = GameLogicRandomValue( 1, cellCount - 1 );
		Int tmp = m_cellBag[0];
		m_cellBag[0] = m_cellBag[j];
		m_cellBag[j] = tmp;
	}

	m_cellBagPos = 0;
	m_cellBagRotation = GameLogicRandomValueReal( 0.0f, TWO_PI );
}

//-------------------------------------------------------------------------------------------------
/** Next cell from the bag, then a uniform random point inside it. Rings have equal area:
	* ring i spans radius R*sqrt(i/rings) .. R*sqrt((i+1)/rings). */
//-------------------------------------------------------------------------------------------------
void GroundLightningUpdateV2::pickGroundPoint( const Coord3D& base, Coord3D& outPos )
{
	const GroundLightningUpdateV2ModuleData *d = getGroundLightningUpdateV2ModuleData();
	Int sectors = std::max( 1, d->m_groundSectors );
	Int rings = std::max( 1, d->m_groundRings );

	if( m_cellBagPos >= (Int)m_cellBag.size() )
		refillBag();

	Int cell = m_cellBag[ m_cellBagPos++ ];
	if( cell < 0 || cell >= sectors * rings )
		cell = 0;	// INI changed since a save; harmless

	Int ring = cell / sectors;
	Int sector = cell % sectors;

	Real radiusSqr = d->m_groundRadius * d->m_groundRadius;
	Real innerSqr = radiusSqr * (Real)ring / (Real)rings;
	Real outerSqr = radiusSqr * (Real)( ring + 1 ) / (Real)rings;
	Real dist = Sqrt( GameLogicRandomValueReal( innerSqr, outerSqr ) );

	Real angle = m_cellBagRotation + ( (Real)sector + GameLogicRandomValueReal( 0.0f, 1.0f ) ) * TWO_PI / (Real)sectors;

	outPos.x = base.x + dist * Cos( angle );
	outPos.y = base.y + dist * Sin( angle );
	outPos.z = TheTerrainLogic->getGroundHeight( outPos.x, outPos.y );
}

//-------------------------------------------------------------------------------------------------
/** instanceScale / assetScale: 1 until something (EMPUpdate) rescales the drawable. */
//-------------------------------------------------------------------------------------------------
Real GroundLightningUpdateV2::getScaleRatio()
{
	Object *self = getObject();
	const Drawable *draw = self->getDrawable();
	Real assetScale = self->getTemplate()->getAssetScale();
	if( draw && assetScale > 0.0f )
		return draw->getInstanceScale() / assetScale;
	return 1.0f;
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void GroundLightningUpdateV2::fireStrike()
{
	const GroundLightningUpdateV2ModuleData *d = getGroundLightningUpdateV2ModuleData();
	Object *self = getObject();
	const Coord3D *selfPos = self->getPosition();
	Real scale = getScaleRatio();

	// 1. ground point first, centred under the ball's current position
	Coord3D endPos;
	pickGroundPoint( *selfPos, endPos );

	// 2. start: the point on the ball's outline facing the ground point
	Coord3D center = *selfPos;
	center.z += d->m_ballCenterHeight * scale;

	Real dx = endPos.x - center.x;
	Real dy = endPos.y - center.y;
	Real dz = endPos.z - center.z;
	Real len = Sqrt( dx * dx + dy * dy + dz * dz );
	if( len > 0.01f )
	{
		dx /= len;
		dy /= len;
		dz /= len;
	}
	else
	{
		dx = 0.0f;
		dy = 0.0f;
		dz = -1.0f;
	}

	// keep the start on the lower part of the ball: lift dz down to MaxStartHeight, keeping the side
	Real maxZ = d->m_maxStartHeight;
	if( maxZ < -1.0f )
		maxZ = -1.0f;
	if( maxZ > 1.0f )
		maxZ = 1.0f;
	if( dz > maxZ )
	{
		Real horiz = Sqrt( dx * dx + dy * dy );
		Real newHoriz = Sqrt( std::max( 0.0f, 1.0f - maxZ * maxZ ) );
		if( horiz > 0.0001f )
		{
			dx *= newHoriz / horiz;
			dy *= newHoriz / horiz;
		}
		dz = maxZ;
	}

	Real radius = d->m_ballRadius * scale;
	Coord3D startPos;
	startPos.x = center.x + dx * radius;
	startPos.y = center.y + dy * radius;
	startPos.z = center.z + dz * radius;

	// 3. the beam -- same pattern as Weapon::createLaser / BoneLightningUpdateV2
	if( d->m_beamObjectName.isNotEmpty() )
	{
		const ThingTemplate *beamTmpl = TheThingFactory->findTemplate( d->m_beamObjectName );
		DEBUG_ASSERTCRASH( beamTmpl, ( "GroundLightningUpdateV2 on %s: BeamObject %s not found",
			self->getTemplate()->getName().str(), d->m_beamObjectName.str() ) );

		if( beamTmpl )
		{
			Object *beam = TheThingFactory->newObject( beamTmpl, self->getTeam() );
			if( beam )
			{
				// give it a real position so it draws when on screen
				beam->setPosition( selfPos );

				Drawable *beamDraw = beam->getDrawable();
				if( beamDraw )
				{
					static NameKeyType key_LaserUpdate = NAMEKEY( "LaserUpdate" );
					LaserUpdate *laser = (LaserUpdate *)beamDraw->findClientUpdateModule( key_LaserUpdate );
					DEBUG_ASSERTCRASH( laser, ( "GroundLightningUpdateV2: BeamObject %s has no LaserUpdate", d->m_beamObjectName.str() ) );
					if( laser )
						laser->initLaser( nullptr, nullptr, &startPos, &endPos, AsciiString::TheEmptyString );
				}
			}
		}
	}

	// 4. damage at the ground point
	if( d->m_strikeWeapon )
		TheWeaponStore->createAndFireTempWeapon( d->m_strikeWeapon, self, &endPos );

	FXList::doFXPos( d->m_startFX, &startPos );
	FXList::doFXPos( d->m_endFX, &endPos );
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void GroundLightningUpdateV2::crc( Xfer *xfer )
{
	// extend base class
	UpdateModule::crc( xfer );
}

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version */
// ------------------------------------------------------------------------------------------------
void GroundLightningUpdateV2::xfer( Xfer *xfer )
{
	// version
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// extend base class
	UpdateModule::xfer( xfer );

	xfer->xferUnsignedInt( &m_endFrame );
	xfer->xferUnsignedInt( &m_nextWaveFrame );
	xfer->xferBool( &m_wavesActive );
	xfer->xferInt( &m_strikesScheduled );
	xfer->xferInt( &m_cellBagPos );
	xfer->xferReal( &m_cellBagRotation );

	// pending strikes
	UnsignedShort pendingCount = (UnsignedShort)m_pendingStrikes.size();
	xfer->xferUnsignedShort( &pendingCount );
	if( xfer->getXferMode() == XFER_LOAD )
	{
		m_pendingStrikes.clear();
		for( UnsignedShort i = 0; i < pendingCount; ++i )
		{
			UnsignedInt frame = 0;
			xfer->xferUnsignedInt( &frame );
			m_pendingStrikes.push_back( frame );
		}
	}
	else
	{
		for( std::vector<UnsignedInt>::iterator it = m_pendingStrikes.begin(); it != m_pendingStrikes.end(); ++it )
		{
			UnsignedInt frame = *it;
			xfer->xferUnsignedInt( &frame );
		}
	}

	// cell bag
	UnsignedShort bagCount = (UnsignedShort)m_cellBag.size();
	xfer->xferUnsignedShort( &bagCount );
	if( xfer->getXferMode() == XFER_LOAD )
	{
		m_cellBag.clear();
		for( UnsignedShort i = 0; i < bagCount; ++i )
		{
			Int cell = 0;
			xfer->xferInt( &cell );
			m_cellBag.push_back( cell );
		}
	}
	else
	{
		for( std::vector<Int>::iterator it = m_cellBag.begin(); it != m_cellBag.end(); ++it )
		{
			Int cell = *it;
			xfer->xferInt( &cell );
		}
	}
}

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void GroundLightningUpdateV2::loadPostProcess()
{
	// extend base class
	UpdateModule::loadPostProcess();
}
