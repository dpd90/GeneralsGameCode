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

// FILE: BoneLightningUpdateV2.h /////////////////////////////////////////////////////////////////////
//
//	GeneralsMod @feature Dimitar 13/12/2026
//	Fires "lightning" beams between pairs of bones on its own model: STARTxx -> ENDxx (paired by
//	number, START01 with END01, ...). Every Rate ms it fires a wave of StrikeCount strikes, until
//	Duration ms after the object was created. Each strike spawns BeamObject (an object with
//	W3DLaserDraw + LaserUpdate, like a weapon's LaserName) between the two bones and plays
//	StartBoneFX / EndBoneFX at the two ends.
//
//	Built for the EMP superweapon ball, which EMPUpdate grows with Drawable::setInstanceScale(). The
//	bone positions follow that scale (see computeBoneWorldPos()), so the bolts land on the shell as it
//	is at the moment of the strike.
//
//	The bones must be public, or the pristine bone cache never contains them. On the W3DModelDraw:
//	  ExtraPublicBone = START END
//
//	INI:
//	  StartBonePrefix = START                 ; START01, START02, ...
//	  EndBonePrefix   = END                   ; END01, END02, ... paired by number
//	  BeamObject      = SupW_EMPBlastLightningBeam
//	  Rate            = Min:180 Max:300       ; ms between waves; one number = fixed
//	  Duration        = 900                   ; ms after creation; 0 = while the object lives
//	  StrikeCount     = Min:1 Max:2           ; strikes per wave; one number = fixed
//	  StartBoneFX     = FX_SupW_EMPBoltStart  ; optional
//	  EndBoneFX       = FX_SupW_EMPBoltEnd    ; optional
//	  RandomizeBones  = Yes                   ; Yes: random distinct pairs per wave, avoiding the
//	                                          ;      previous wave's pairs when possible
//	                                          ; No:  01, 02, 03, ... wrapping around
//
//	The first wave fires one Rate after creation, not at creation (the ball starts at ~0 scale).
//	All timing and pair choices use the game-logic random generator, so they match on every machine.
//
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include <vector>
#include "GameLogic/Module/UpdateModule.h"

class FXList;

//-------------------------------------------------------------------------------------------------
/** A Min/Max pair parsed from either "Min:a Max:b", "a b" or a single "a" (Min = Max). */
//-------------------------------------------------------------------------------------------------
struct BoneLightningRealRange
{
	Real m_min;
	Real m_max;
};

//-------------------------------------------------------------------------------------------------
class BoneLightningUpdateV2ModuleData : public UpdateModuleData
{
public:
	AsciiString							m_startBonePrefix;
	AsciiString							m_endBonePrefix;
	AsciiString							m_beamObjectName;		///< looked up at strike time, like Weapon::createLaser
	BoneLightningRealRange	m_rateFrames;				///< parsed in ms, stored in frames
	UnsignedInt							m_durationFrames;		///< 0 = no end
	BoneLightningRealRange	m_strikeCount;			///< whole numbers
	const FXList*						m_startBoneFX;
	const FXList*						m_endBoneFX;
	Bool										m_randomizeBones;

	BoneLightningUpdateV2ModuleData();

	static void buildFieldParse( MultiIniFieldParse& p );

	static void parseDurationRange( INI *ini, void *instance, void *store, const void *userData );
	static void parseCountRange( INI *ini, void *instance, void *store, const void *userData );
};

//-------------------------------------------------------------------------------------------------
class BoneLightningUpdateV2 : public UpdateModule
{

	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( BoneLightningUpdateV2, "BoneLightningUpdateV2" )
	MAKE_STANDARD_MODULE_MACRO_WITH_MODULE_DATA( BoneLightningUpdateV2, BoneLightningUpdateV2ModuleData )

public:

	BoneLightningUpdateV2( Thing *thing, const ModuleData* moduleData );
	// virtual destructor prototype provided by memory pool declaration

	virtual UpdateSleepTime update() override;

private:

	enum { MAX_BONE_PAIRS = 64 };

	void cacheBones();
	void fireWave();
	void pickPairs( Int count, std::vector<Int>& outPairs );
	void fireStrike( Int pairIndex );
	void computeBoneWorldPos( const Coord3D& modelPos, Coord3D& worldPos );
	UnsignedInt rollRateFrames() const;

	// saved
	UnsignedInt				m_endFrame;					///< 0 = no end
	UnsignedInt				m_nextWaveFrame;
	Int								m_nextSequentialPair;
	std::vector<Int>	m_lastWavePairs;

	// not saved: rebuilt from the model on the first update after creation or load
	Bool							m_bonesCached;
	Int								m_pairCount;
	Coord3D						m_startBonePos[ MAX_BONE_PAIRS ];		///< model space, at the asset scale
	Coord3D						m_endBonePos[ MAX_BONE_PAIRS ];
};
