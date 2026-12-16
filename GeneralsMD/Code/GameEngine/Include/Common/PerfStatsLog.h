// FILE: PerfStatsLog.h ///////////////////////////////////////////////////////
// GeneralsMod @feature 13/12/2026
// Writes a once-per-second performance log (PerfStats.txt in the user data folder)
// while a real game (not the shell map) is running: FPS, render vs logic time,
// object / drawable / particle counts, sorting-renderer load and process memory.
// Every 5 seconds it also lists objects per player and the biggest object,
// drawable and particle-system groups, so leaks and spikes can be traced.
// GeneralsMod @feature 16/12/2026: logic breakdown -- every logic frame is split into phases
// (scripts, CRC, commands, module updates, AI/pathfinding, partition, ...) and every sleepy
// module update is timed per module type. The 5-second detail block lists phase and top-module
// times; any logic frame over SPIKE_LOGIC_MS gets an immediate "SPIKE" block naming the phases,
// modules and slowest single calls (with the object) of that frame.
// Set GENERALSMOD_PERF_STATS_LOG to 0 to compile it out.
///////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef GENERALSMOD_PERF_STATS_LOG
#define GENERALSMOD_PERF_STATS_LOG 1
#endif

class ThingTemplate;
struct Coord3D;

namespace PerfStatsLog
{
	enum LogicPhase
	{
		PHASE_SCRIPTS,
		PHASE_TERRAIN,
		PHASE_CRC,
		PHASE_COMMANDS,		///< stats collector, recorder, processCommandList
		PHASE_MODULES,		///< all object update modules (sleepy + normal)
		PHASE_PATHFIND,		///< TheAI: pathfind queue
		PHASE_PLAYERS,		///< TheAI: all players' updates (incl. skirmish AI players)
		PHASE_BUILD,			///< TheBuildAssistant
		PHASE_PARTITION,
		PHASE_DESTROY,		///< processDestroyList
		PHASE_STORES,			///< weapon / locomotor store, victory conditions
		PHASE_COUNT
	};

#if GENERALSMOD_PERF_STATS_LOG
	void beginClient();
	void endClient();
	void beginLogic();
	void endLogic();
	void endFrame();

	void beginPhase( LogicPhase phase );
	void endPhase( LogicPhase phase );

	/// time one module update: start = moduleBegin(); u->update(); moduleEnd(start, ...)
	double moduleBegin();
	void moduleEnd( double start, unsigned int moduleNameKey, const ThingTemplate *objectTemplate );

	/// one queued pathfind request (AIUpdateInterface::doPathfind)
	void notePath( double ms, int cells, const ThingTemplate *unit, const Coord3D *from, const Coord3D *to, const char *kind, bool found );
	/// one player's update (PlayerList::update)
	void notePlayer( double ms, int playerIndex, const char *side, bool computer );
#else
	inline void beginClient() {}
	inline void endClient() {}
	inline void beginLogic() {}
	inline void endLogic() {}
	inline void endFrame() {}
	inline void beginPhase( LogicPhase ) {}
	inline void endPhase( LogicPhase ) {}
	inline double moduleBegin() { return 0.0; }
	inline void moduleEnd( double, unsigned int, const ThingTemplate * ) {}
	inline void notePath( double, int, const ThingTemplate *, const Coord3D *, const Coord3D *, const char *, bool ) {}
	inline void notePlayer( double, int, const char *, bool ) {}
#endif
}
