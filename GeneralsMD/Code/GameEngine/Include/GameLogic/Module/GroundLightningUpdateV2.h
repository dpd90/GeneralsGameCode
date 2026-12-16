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

// FILE: GroundLightningUpdateV2.h ///////////////////////////////////////////////////////////////////
//
//	GeneralsMod @feature Dimitar 15/12/2026
//	Sibling of BoneLightningUpdateV2: the ball strikes the GROUND with lightning instead of its own shell.
//
//	How one strike works:
//	  1. The ground point is picked first, from a disc of GroundRadius centred under the ball.
//	     The disc is cut into GroundSectors x GroundRings cells of equal area. The cells are dealt
//	     from a shuffled bag: every cell is hit once before any cell is hit twice, then the bag is
//	     reshuffled (with a new random rotation, so the cell edges don't show).
//	  2. The start point is the point on the ball's outline that faces that ground point:
//	     centre + BallRadius * direction(centre -> ground point). So a bolt on the left always comes
//	     from the left of the ball. MaxStartHeight keeps the start on the lower part of the ball.
//	  3. BeamObject is spawned between the two points (same as BoneLightningUpdateV2), StrikeWeapon
//	     is fired at the ground point, StartFX / EndFX are played at the two ends.
//
//	Timing:
//	  Nothing happens for InitialDelay ms after creation. Then every Rate ms a wave is scheduled, until
//	  Duration ms after the delay ended (Duration does not include InitialDelay). Each strike of a wave is
//	  delayed by its own random StrikeStagger, so a wave crackles instead of hitting in one frame.
//	  Without StrikesTotal, each wave has StrikeCount strikes.
//	  With StrikesTotal (a budget), exactly that many strikes happen over Duration: each wave aims for
//	  "strikes left / waves left", randomised by the width of StrikeCount and kept inside it, and the
//	  last wave fires whatever is left. With Duration = 0 the budget is simply the end condition.
//
//	BallRadius and BallCenterHeight are in the model's units at its asset scale; they follow the
//	instance scale the same way BoneLightningUpdateV2's bones do (EMPUpdate growth). GroundRadius is
//	plain world units and does not scale.
//
//	StrikeWeapon is fired from the ball's position at the ground point, so it should be an instant
//	weapon (no projectile), with a DamageRadius. Damage is credited to the ball's owner.
//
//	INI:
//	  BeamObject       = SupW_EMPBlastLightningBeam
//	  StrikeWeapon     = SupW_EMPBallStrikeWeapon     ; optional (visual only without it)
//	  StartFX          = FX_...                       ; optional, on the ball
//	  EndFX            = FX_...                       ; optional, on the ground
//	  InitialDelay     = 1500                         ; ms after creation before the strikes start; default 0
//	  Rate             = Min:200 Max:350              ; ms between waves; one number = fixed
//	  Duration         = 4000                         ; ms after InitialDelay; 0 = while the object lives
//	  StrikeCount      = Min:1 Max:3                  ; strikes per wave (with a budget: the allowed range)
//	  StrikesTotal     = 48                           ; 0 = no budget
//	  StrikeStagger    = Min:0 Max:120                ; ms, random delay of each strike inside its wave
//	  GroundRadius     = 250
//	  GroundSectors    = 8
//	  GroundRings      = 3                            ; 8 x 3 = 24 cells; StrikesTotal 48 = every cell twice
//	  BallRadius       = 100                          ; ball radius at asset scale
//	  BallCenterHeight = 0                            ; ball centre above the object's position, asset scale
//	  MaxStartHeight   = -0.3                         ; highest start point on the ball, as a fraction of
//	                                                  ; the radius: -1 = bottom only, 0 = up to the equator
//
//	All random choices use the game-logic random generator, so they match on every machine.
//
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include <vector>
#include "GameLogic/Module/UpdateModule.h"

class FXList;
class WeaponTemplate;

//-------------------------------------------------------------------------------------------------
/** A Min/Max pair parsed from either "Min:a Max:b", "a b" or a single "a" (Min = Max). */
//-------------------------------------------------------------------------------------------------
struct GroundLightningRealRange
{
	Real m_min;
	Real m_max;
};

//-------------------------------------------------------------------------------------------------
class GroundLightningUpdateV2ModuleData : public UpdateModuleData
{
public:
	AsciiString								m_beamObjectName;		///< looked up at strike time, like Weapon::createLaser
	const WeaponTemplate*			m_strikeWeapon;
	const FXList*							m_startFX;
	const FXList*							m_endFX;
	GroundLightningRealRange	m_rateFrames;				///< parsed in ms, stored in frames
	UnsignedInt								m_initialDelayFrames;	///< GeneralsMod @feature Dimitar 15/12/2026
	UnsignedInt								m_durationFrames;		///< 0 = no end, counted from the end of InitialDelay
	GroundLightningRealRange	m_strikeCount;			///< whole numbers
	Int												m_strikesTotal;			///< 0 = no budget
	GroundLightningRealRange	m_staggerFrames;		///< parsed in ms, stored in frames
	Real											m_groundRadius;
	Int												m_groundSectors;
	Int												m_groundRings;
	Real											m_ballRadius;
	Real											m_ballCenterHeight;
	Real											m_maxStartHeight;		///< -1..1, fraction of the radius

	GroundLightningUpdateV2ModuleData();

	static void buildFieldParse( MultiIniFieldParse& p );

	static void parseDurationRange( INI *ini, void *instance, void *store, const void *userData );
	static void parseCountRange( INI *ini, void *instance, void *store, const void *userData );
};

//-------------------------------------------------------------------------------------------------
class GroundLightningUpdateV2 : public UpdateModule
{

	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( GroundLightningUpdateV2, "GroundLightningUpdateV2" )
	MAKE_STANDARD_MODULE_MACRO_WITH_MODULE_DATA( GroundLightningUpdateV2, GroundLightningUpdateV2ModuleData )

public:

	GroundLightningUpdateV2( Thing *thing, const ModuleData* moduleData );
	// virtual destructor prototype provided by memory pool declaration

	virtual UpdateSleepTime update() override;

private:

	void scheduleWave( UnsignedInt now, Bool isLastWave, UnsignedInt nextWaveFrame );
	Int rollWaveCount( Bool isLastWave, UnsignedInt nextWaveFrame );
	void fireStrike();
	void pickGroundPoint( const Coord3D& base, Coord3D& outPos );
	void refillBag();
	Real getScaleRatio();
	UnsignedInt rollRateFrames() const;
	UnsignedInt rollStaggerFrames() const;
	Bool budgetSpent() const;

	// saved
	UnsignedInt								m_endFrame;					///< 0 = no end
	UnsignedInt								m_nextWaveFrame;
	Bool											m_wavesActive;			///< FALSE once the last wave has been scheduled
	Int												m_strikesScheduled;	///< counts against StrikesTotal
	std::vector<UnsignedInt>	m_pendingStrikes;		///< frames of staggered strikes not fired yet
	std::vector<Int>					m_cellBag;					///< shuffled cell indices
	Int												m_cellBagPos;				///< next cell to deal; >= size means "refill"
	Real											m_cellBagRotation;	///< radians, new per bag
};
