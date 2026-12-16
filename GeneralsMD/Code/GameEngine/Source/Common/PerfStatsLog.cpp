// FILE: PerfStatsLog.cpp /////////////////////////////////////////////////////
// GeneralsMod @feature 13/12/2026
// See PerfStatsLog.h.
///////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/PerfStatsLog.h"

#if GENERALSMOD_PERF_STATS_LOG

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <map>
#include <string>
#include <vector>
#include <algorithm>

#include "Common/GlobalData.h"
#include "Lib/BaseType.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/ThingTemplate.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameClient/GameClient.h"
#include "GameClient/Drawable.h"
#include "GameClient/ParticleSys.h"
#include "WW3D2/sortingrenderer.h"
#include "WW3D2/assetmgr.h"
#include "WW3D2/texture.h"
#include "WW3D2/ww3dformat.h"

namespace
{
	const unsigned DETAIL_EVERY_SECONDS = 5;
	const unsigned TOP_OBJECTS = 12;
	const unsigned TOP_DRAWABLES = 8;
	const unsigned TOP_PARTICLE_SYSTEMS = 12;

	struct Accum
	{
		unsigned frames;
		double frameMsSum;
		double frameMsMax;
		double clientMsSum;
		double clientMsMax;
		unsigned logicFrames;
		double logicMsSum;
		double logicMsMax;
	};

	struct ParticleGroup
	{
		unsigned systems;
		unsigned particles;
	};

	typedef std::pair<std::string, unsigned> NameCount;

	struct TextureEntry
	{
		std::string name;
		unsigned bytes;
		int width;
		int height;
		std::string format;
	};

	const unsigned TOP_TEXTURES = 15;

	// --- logic breakdown (16/12/2026)
	const double SPIKE_LOGIC_MS = 50.0;			///< a logic frame at least this long gets a SPIKE block
	const unsigned MAX_SPIKES_PER_SECOND = 5;	///< more than this in one second are only counted
	const unsigned TOP_MODULES = 10;
	const unsigned SLOWEST_CALLS = 5;

	const char *const s_phaseNames[PerfStatsLog::PHASE_COUNT] =
	{
		"scripts", "terrain", "crc", "commands", "modules", "pathfind", "players", "build", "partition", "destroy", "stores"
	};

	// --- pathfinding / players (16/12/2026)
	const unsigned SLOW_PATHS = 5;
	const unsigned MAX_PLAYERS_LOGGED = 16;

	struct PathCall
	{
		double ms;
		int cells;
		const ThingTemplate *unit;
		float fx, fy, tx, ty;
		const char *kind;
		bool found;
	};

	struct PlayerCall
	{
		double ms;
		int index;
		char side[48];
		bool computer;
	};

	// frame
	unsigned s_framePaths = 0;
	long long s_frameCells = 0;
	PathCall s_frameSlowPaths[SLOW_PATHS];
	unsigned s_frameSlowPathCount = 0;
	PlayerCall s_framePlayers[MAX_PLAYERS_LOGGED];
	unsigned s_framePlayerCount = 0;

	// window
	unsigned s_winPaths = 0;
	long long s_winCells = 0;
	unsigned s_winFailedPaths = 0;
	PathCall s_winSlowPaths[SLOW_PATHS];
	unsigned s_winSlowPathCount = 0;
	double s_winPlayerSum[MAX_PLAYERS_LOGGED];
	double s_winPlayerMax[MAX_PLAYERS_LOGGED];
	char s_winPlayerSide[MAX_PLAYERS_LOGGED][48];
	bool s_winPlayerComputer[MAX_PLAYERS_LOGGED];

	void insertSlowPath(PathCall *list, unsigned &count, const PathCall &c)
	{
		if (count == SLOW_PATHS && c.ms <= list[SLOW_PATHS - 1].ms)
			return;
		unsigned i = (count < SLOW_PATHS) ? count++ : SLOW_PATHS - 1;
		while (i > 0 && list[i - 1].ms < c.ms)
		{
			list[i] = list[i - 1];
			--i;
		}
		list[i] = c;
	}


	struct ModStat
	{
		double ms;
		unsigned calls;
		double maxCall;
		const ThingTemplate *maxTmpl;
	};

	struct SlowCall
	{
		double ms;
		unsigned key;
		const ThingTemplate *tmpl;
	};

	// current logic frame
	double s_phaseStart[PerfStatsLog::PHASE_COUNT];
	double s_framePhaseMs[PerfStatsLog::PHASE_COUNT];
	std::map<unsigned, ModStat> s_frameMods;
	SlowCall s_frameSlowest[SLOWEST_CALLS];
	unsigned s_frameSlowestCount = 0;

	// detail window (between two detail blocks)
	unsigned s_winFrames = 0;
	double s_winPhaseSum[PerfStatsLog::PHASE_COUNT + 1];	///< last = "other" (not in any phase)
	double s_winPhaseMax[PerfStatsLog::PHASE_COUNT + 1];
	std::map<unsigned, ModStat> s_winMods;

	unsigned s_spikesThisSecond = 0;
	unsigned s_spikesSuppressed = 0;

	LARGE_INTEGER s_freq;
	bool s_timerInit = false;
	double s_clientStart = 0.0;
	double s_logicStart = 0.0;
	double s_lastFrameEnd = 0.0;
	double s_secondStart = 0.0;
	Accum s_acc;
	FILE *s_file = nullptr;
	bool s_fileTried = false;
	bool s_wasInGame = false;
	UnsignedInt s_lastLogicFrame = 0;
	unsigned s_secondsLogged = 0;

	double nowMs()
	{
		if (!s_timerInit)
		{
			QueryPerformanceFrequency(&s_freq);
			s_timerInit = true;
		}
		LARGE_INTEGER c;
		QueryPerformanceCounter(&c);
		return (double)c.QuadPart * 1000.0 / (double)s_freq.QuadPart;
	}

	void resetAccum()
	{
		memset(&s_acc, 0, sizeof(s_acc));
	}

	bool inRealGame()
	{
		return TheGameLogic != nullptr && TheGameClient != nullptr && TheParticleSystemManager != nullptr &&
			TheGameLogic->isInGame() && !TheGameLogic->isInShellGame();
	}

	void openFile()
	{
		if (s_fileTried)
			return;
		s_fileTried = true;

		std::string path;
		if (TheGlobalData != nullptr)
		{
			path = TheGlobalData->getPath_UserData().str();
			if (!path.empty() && path[path.size() - 1] != '\\' && path[path.size() - 1] != '/')
				path += "\\";
		}
		path += "PerfStats.txt";

		s_file = fopen(path.c_str(), "w");
		if (s_file == nullptr)
			s_file = fopen("PerfStats.txt", "w");
		if (s_file == nullptr)
			return;

		fprintf(s_file,
			"GeneralsMod PerfStats - one line per second, details every %u seconds\n"
			"Columns:\n"
			"  frame/time  = logic frame and game time\n"
			"  fps         = rendered frames this second; frame = wall ms per frame (avg/max)\n"
			"  client      = ms in GameClient::update per frame (rendering, particles, UI) avg/max\n"
			"  logic       = logic updates this second, ms per update avg/max (AI, pathfinding, modules)\n"
			"  objs        = all objects; dying = effectively dead but not yet destroyed\n"
			"  draws       = all drawables; noObj = client-only drawables (debris, FX drawables)\n"
			"  ptcl/sys    = live particles / live particle systems\n"
			"  sortV       = transparent vertices per sorting flush (peak/avg), flushes, early = pool-overflow flushes\n"
			"  priv/va     = process private memory and used 32-bit address space (MB)\n"
			"  tex         = loaded textures and their memory (MB, all mip levels)\n\n",
			DETAIL_EVERY_SECONDS);
		fflush(s_file);
	}

	bool byCountDesc(const NameCount &a, const NameCount &b)
	{
		return a.second > b.second;
	}

	void writeTop(const char *label, std::map<std::string, unsigned> &counts, unsigned topN)
	{
		std::vector<NameCount> v(counts.begin(), counts.end());
		std::sort(v.begin(), v.end(), byCountDesc);
		fprintf(s_file, "  %s:", label);
		for (size_t i = 0; i < v.size() && i < topN; ++i)
			fprintf(s_file, "%s %s x%u", i == 0 ? "" : ",", v[i].first.c_str(), v[i].second);
		fprintf(s_file, "\n");
	}

	struct PmcCompat
	{
		DWORD cb;
		DWORD PageFaultCount;
		SIZE_T PeakWorkingSetSize;
		SIZE_T WorkingSetSize;
		SIZE_T QuotaPeakPagedPoolUsage;
		SIZE_T QuotaPagedPoolUsage;
		SIZE_T QuotaPeakNonPagedPoolUsage;
		SIZE_T QuotaNonPagedPoolUsage;
		SIZE_T PagefileUsage;
		SIZE_T PeakPagefileUsage;
	};
	typedef BOOL (WINAPI *GetProcessMemoryInfoFn)(HANDLE, PmcCompat *, DWORD);

	void getMemoryMB(unsigned &privateMB, unsigned &addressSpaceMB)
	{
		privateMB = 0;
		addressSpaceMB = 0;

		static GetProcessMemoryInfoFn fn = nullptr;
		static bool looked = false;
		if (!looked)
		{
			looked = true;
			HMODULE k32 = GetModuleHandleA("kernel32.dll");
			if (k32)
				fn = (GetProcessMemoryInfoFn)GetProcAddress(k32, "K32GetProcessMemoryInfo");
			if (fn == nullptr)
			{
				HMODULE psapi = LoadLibraryA("psapi.dll");
				if (psapi)
					fn = (GetProcessMemoryInfoFn)GetProcAddress(psapi, "GetProcessMemoryInfo");
			}
		}
		if (fn)
		{
			PmcCompat pmc;
			memset(&pmc, 0, sizeof(pmc));
			pmc.cb = sizeof(pmc);
			if (fn(GetCurrentProcess(), &pmc, sizeof(pmc)))
				privateMB = (unsigned)(pmc.PagefileUsage / (1024 * 1024));
		}

		MEMORYSTATUSEX ms;
		memset(&ms, 0, sizeof(ms));
		ms.dwLength = sizeof(ms);
		if (GlobalMemoryStatusEx(&ms))
			addressSpaceMB = (unsigned)((ms.ullTotalVirtual - ms.ullAvailVirtual) / (1024 * 1024));
	}

	bool byBytesDesc(const TextureEntry &a, const TextureEntry &b)
	{
		return a.bytes > b.bytes;
	}

	// Walks every texture the W3D asset manager knows about. Memory is the real size of all
	// mip levels of the Direct3D texture; textures that are known but not loaded count 0.
	void gatherTextures(unsigned &known, unsigned &loaded, unsigned &bytes, std::vector<TextureEntry> *list)
	{
		known = loaded = bytes = 0;
		WW3DAssetManager *am = WW3DAssetManager::Get_Instance();
		if (am == nullptr)
			return;

		HashTemplateIterator<StringClass, TextureClass*> ite(am->Texture_Hash());
		for (ite.First(); !ite.Is_Done(); ite.Next())
		{
			TextureClass *tex = ite.Peek_Value();
			if (tex == nullptr)
				continue;
			++known;
			const unsigned b = tex->Get_Texture_Memory_Usage();
			if (b == 0)
				continue;
			++loaded;
			bytes += b;
			if (list != nullptr)
			{
				TextureEntry e;
				e.name = (const char *)tex->Get_Texture_Name();
				e.bytes = b;
				e.width = tex->Get_Width();
				e.height = tex->Get_Height();
				StringClass fmt;
				Get_WW3D_Format_Name(tex->Get_Texture_Format(), fmt);
				e.format = (const char *)fmt;
				list->push_back(e);
			}
		}
	}

	void writeTextureDetail(std::vector<TextureEntry> &list)
	{
		// memory per format (shows how much is still uncompressed)
		std::map<std::string, unsigned> kbByFormat;
		std::map<std::string, unsigned> countByFormat;
		unsigned swBytes = 0, swCount = 0;
		for (size_t i = 0; i < list.size(); ++i)
		{
			kbByFormat[list[i].format] += list[i].bytes / 1024;
			countByFormat[list[i].format]++;
			const std::string &n = list[i].name;
			if (n.size() >= 2 && (n[0] == 's' || n[0] == 'S') && (n[1] == 'w' || n[1] == 'W'))
			{
				swBytes += list[i].bytes;
				++swCount;
			}
		}

		std::vector<NameCount> fmts(kbByFormat.begin(), kbByFormat.end());
		std::sort(fmts.begin(), fmts.end(), byCountDesc);
		fprintf(s_file, "  textures by format:");
		for (size_t i = 0; i < fmts.size(); ++i)
			fprintf(s_file, "%s %s x%u = %.1f MB", i == 0 ? "" : ",", fmts[i].first.c_str(), countByFormat[fmts[i].first], fmts[i].second / 1024.0);
		fprintf(s_file, "\n");
		fprintf(s_file, "  textures named SW*: %u = %.1f MB\n", swCount, swBytes / (1024.0 * 1024.0));

		std::sort(list.begin(), list.end(), byBytesDesc);
		fprintf(s_file, "  top textures:");
		for (size_t i = 0; i < list.size() && i < TOP_TEXTURES; ++i)
			fprintf(s_file, "%s %s %dx%d %s %.1f MB", i == 0 ? "" : ",", list[i].name.c_str(), list[i].width, list[i].height,
				list[i].format.c_str(), list[i].bytes / (1024.0 * 1024.0));
		fprintf(s_file, "\n");
	}

	void resetLogicWindow()
	{
		s_winPaths = 0;
		s_winCells = 0;
		s_winFailedPaths = 0;
		s_winSlowPathCount = 0;
		memset(s_winPlayerSum, 0, sizeof(s_winPlayerSum));
		memset(s_winPlayerMax, 0, sizeof(s_winPlayerMax));
		memset(s_winPlayerSide, 0, sizeof(s_winPlayerSide));
		memset(s_winPlayerComputer, 0, sizeof(s_winPlayerComputer));
		s_winFrames = 0;
		memset(s_winPhaseSum, 0, sizeof(s_winPhaseSum));
		memset(s_winPhaseMax, 0, sizeof(s_winPhaseMax));
		s_winMods.clear();
	}

	void resetLogicFrame()
	{
		s_framePaths = 0;
		s_frameCells = 0;
		s_frameSlowPathCount = 0;
		s_framePlayerCount = 0;
		memset(s_framePhaseMs, 0, sizeof(s_framePhaseMs));
		s_frameMods.clear();
		s_frameSlowestCount = 0;
	}

	std::string moduleName(unsigned key)
	{
		if (TheNameKeyGenerator == nullptr)
			return "?";
		return TheNameKeyGenerator->keyToName((NameKeyType)key).str();
	}

	std::string templateName(const ThingTemplate *tmpl)
	{
		return tmpl ? tmpl->getName().str() : "<none>";
	}

	void writePaths(const char *label, const PathCall *list, unsigned count)
	{
		fprintf(s_file, "%s:", label);
		for (unsigned i = 0; i < count; ++i)
		{
			const PathCall &c = list[i];
			fprintf(s_file, "%s %s %s (%.0f,%.0f)->(%.0f,%.0f) %d cells %.1f ms%s", i == 0 ? "" : ",",
				templateName(c.unit).c_str(), c.kind, c.fx, c.fy, c.tx, c.ty, c.cells, c.ms, c.found ? "" : " NO PATH");
		}
		fprintf(s_file, "\n");
	}

	typedef std::pair<unsigned, ModStat> ModEntry;
	bool byModMsDesc(const ModEntry &a, const ModEntry &b)
	{
		return a.second.ms > b.second.ms;
	}

	void writeModules(const char *label, const std::map<unsigned, ModStat> &mods, unsigned topN, unsigned frames)
	{
		std::vector<ModEntry> v(mods.begin(), mods.end());
		std::sort(v.begin(), v.end(), byModMsDesc);
		const double f = frames > 0 ? (double)frames : 1.0;
		fprintf(s_file, "  %s:", label);
		for (size_t i = 0; i < v.size() && i < topN; ++i)
		{
			fprintf(s_file, "%s %s %.2f ms/f (%.0f calls/f, max %.2f on %s)", i == 0 ? "" : ",",
				moduleName(v[i].first).c_str(), v[i].second.ms / f, v[i].second.calls / f,
				v[i].second.maxCall, templateName(v[i].second.maxTmpl).c_str());
		}
		fprintf(s_file, "\n");
	}

	/// 5-second detail: where the logic time went
	void writeLogicBreakdown()
	{
		if (s_winFrames == 0)
			return;
		const double f = (double)s_winFrames;
		fprintf(s_file, "  logic phases (avg/max ms per logic frame):");
		for (int p = 0; p <= PerfStatsLog::PHASE_COUNT; ++p)
		{
			const char *name = (p < PerfStatsLog::PHASE_COUNT) ? s_phaseNames[p] : "other";
			fprintf(s_file, "%s %s %.2f/%.1f", p == 0 ? "" : ",", name, s_winPhaseSum[p] / f, s_winPhaseMax[p]);
		}
		fprintf(s_file, "\n");
		writeModules("top modules (avg per logic frame)", s_winMods, TOP_MODULES, s_winFrames);

		fprintf(s_file, "  pathfinding: %.1f paths/f, %.0f cells/f, %u without path\n",
			s_winPaths / f, (double)s_winCells / f, s_winFailedPaths);
		if (s_winSlowPathCount > 0)
			writePaths("  slowest paths", s_winSlowPaths, s_winSlowPathCount);

		fprintf(s_file, "  players (avg/max ms per logic frame):");
		bool first = true;
		for (unsigned i = 0; i < MAX_PLAYERS_LOGGED; ++i)
		{
			if (s_winPlayerMax[i] <= 0.0)
				continue;
			fprintf(s_file, "%s P%u:%s%s %.2f/%.1f", first ? "" : ",", i, s_winPlayerSide[i][0] ? s_winPlayerSide[i] : "-",
				s_winPlayerComputer[i] ? "(AI)" : "", s_winPlayerSum[i] / f, s_winPlayerMax[i]);
			first = false;
		}
		fprintf(s_file, "\n");
	}

	/// a single long logic frame
	void writeSpike(double logicMs, double otherMs)
	{
		const UnsignedInt frame = TheGameLogic->getFrame();
		const unsigned gameSec = frame / LOGICFRAMES_PER_SECOND;
		fprintf(s_file, "!!! SPIKE %02u:%02u frame %u: logic %.1f ms\n", gameSec / 60, gameSec % 60, (unsigned)frame, logicMs);

		fprintf(s_file, "    phases:");
		for (int p = 0; p < PerfStatsLog::PHASE_COUNT; ++p)
			fprintf(s_file, "%s %s %.1f", p == 0 ? "" : ",", s_phaseNames[p], s_framePhaseMs[p]);
		fprintf(s_file, ", other %.1f\n", otherMs);

		fprintf(s_file, "    slowest calls:");
		for (unsigned i = 0; i < s_frameSlowestCount; ++i)
			fprintf(s_file, "%s %s on %s %.2f ms", i == 0 ? "" : ",", moduleName(s_frameSlowest[i].key).c_str(),
				templateName(s_frameSlowest[i].tmpl).c_str(), s_frameSlowest[i].ms);
		fprintf(s_file, "\n");

		unsigned calls = 0;
		for (std::map<unsigned, ModStat>::const_iterator it = s_frameMods.begin(); it != s_frameMods.end(); ++it)
			calls += it->second.calls;
		fprintf(s_file, "    pathfinding: %u paths, %lld cells\n", s_framePaths, s_frameCells);
		if (s_frameSlowPathCount > 0)
			writePaths("    slowest paths", s_frameSlowPaths, s_frameSlowPathCount);
		fprintf(s_file, "    players:");
		for (unsigned i = 0; i < s_framePlayerCount; ++i)
		{
			if (s_framePlayers[i].ms < 0.5)
				continue;
			fprintf(s_file, " P%d:%s%s %.1f ms", s_framePlayers[i].index, s_framePlayers[i].side,
				s_framePlayers[i].computer ? "(AI)" : "", s_framePlayers[i].ms);
		}
		fprintf(s_file, "\n");

		char label[64];
		_snprintf(label, sizeof(label), "  top modules this frame (%u calls)", calls);
		label[sizeof(label) - 1] = 0;
		writeModules(label, s_frameMods, 6, 1);
		fflush(s_file);
	}

	void writeSecond(double elapsedMs)
	{
		openFile();
		if (s_file == nullptr)
			return;

		const bool detail = (s_secondsLogged % DETAIL_EVERY_SECONDS) == 0;
		++s_secondsLogged;

		// --- objects
		unsigned objCount = 0;
		unsigned dyingCount = 0;
		std::map<std::string, unsigned> objByTemplate;
		std::map<std::string, unsigned> objByPlayer;
		std::map<std::string, unsigned> dyingByTemplate;
		for (Object *obj = TheGameLogic->getFirstObject(); obj != nullptr; obj = obj->getNextObject())
		{
			++objCount;
			if (obj->isEffectivelyDead())
			{
				++dyingCount;
				if (detail)
				{
					const ThingTemplate *dt = obj->getTemplate();
					std::string n = dt ? dt->getName().str() : "<null>";
					if (obj->isKindOf(KINDOF_STRUCTURE))
						n += "[structure]";
					dyingByTemplate[n]++;
				}
			}
			if (detail)
			{
				const ThingTemplate *tmpl = obj->getTemplate();
				objByTemplate[tmpl ? tmpl->getName().str() : "<null>"]++;

				char playerName[64];
				Player *p = obj->getControllingPlayer();
				if (p != nullptr)
					_snprintf(playerName, sizeof(playerName), "P%d:%s", (int)p->getPlayerIndex(), p->getSide().str());
				else
					_snprintf(playerName, sizeof(playerName), "none");
				playerName[sizeof(playerName) - 1] = 0;
				objByPlayer[playerName]++;
			}
		}

		// --- drawables
		unsigned drawCount = 0;
		unsigned noObjCount = 0;
		std::map<std::string, unsigned> noObjByTemplate;
		for (Drawable *draw = TheGameClient->firstDrawable(); draw != nullptr; draw = draw->getNextDrawable())
		{
			++drawCount;
			if (draw->getObject() == nullptr)
			{
				++noObjCount;
				if (detail)
				{
					const ThingTemplate *tmpl = draw->getTemplate();
					noObjByTemplate[tmpl ? tmpl->getName().str() : "<null>"]++;
				}
			}
		}

		// --- particles
		const unsigned particles = TheParticleSystemManager->getParticleCount();
		const unsigned systems = TheParticleSystemManager->getParticleSystemCount();

		// --- sorting renderer
		unsigned sortPeak = 0, sortTotal = 0, sortFlushes = 0, sortEarly = 0;
		SortingRendererClass::Get_Stats(sortPeak, sortTotal, sortFlushes, sortEarly);
		SortingRendererClass::Reset_Stats();
		const unsigned sortAvg = sortFlushes ? sortTotal / sortFlushes : 0;

		// --- memory
		unsigned privMB = 0, vaMB = 0;
		getMemoryMB(privMB, vaMB);

		// --- textures (every second for the summary; the list only on detail seconds)
		unsigned texKnown = 0, texLoaded = 0, texBytes = 0;
		std::vector<TextureEntry> texList;
		gatherTextures(texKnown, texLoaded, texBytes, detail ? &texList : nullptr);

		// --- timings
		const double seconds = elapsedMs / 1000.0;
		const double fps = seconds > 0.0 ? s_acc.frames / seconds : 0.0;
		const double frameAvg = s_acc.frames ? s_acc.frameMsSum / s_acc.frames : 0.0;
		const double clientAvg = s_acc.frames ? s_acc.clientMsSum / s_acc.frames : 0.0;
		const double logicAvg = s_acc.logicFrames ? s_acc.logicMsSum / s_acc.logicFrames : 0.0;

		const UnsignedInt frame = TheGameLogic->getFrame();
		const unsigned gameSec = frame / LOGICFRAMES_PER_SECOND;

		fprintf(s_file,
			"%6u %02u:%02u | fps %5.1f frame %6.1f/%6.1f | client %6.2f/%6.2f | logic %2u x %6.2f/%6.2f"
			" | objs %5u dying %4u | draws %5u noObj %4u | ptcl %5u sys %4u"
			" | sortV %6u/%6u fl %3u early %2u | priv %4u va %4u | tex %4u %4u MB\n",
			(unsigned)frame, gameSec / 60, gameSec % 60,
			fps, frameAvg, s_acc.frameMsMax,
			clientAvg, s_acc.clientMsMax,
			s_acc.logicFrames, logicAvg, s_acc.logicMsMax,
			objCount, dyingCount, drawCount, noObjCount, particles, systems,
			sortPeak, sortAvg, sortFlushes, sortEarly,
			privMB, vaMB,
			texLoaded, texBytes / (1024 * 1024));

		if (detail)
		{
			writeTop("objects per player", objByPlayer, 32);
			writeLogicBreakdown();
			resetLogicWindow();
			writeTop("top objects", objByTemplate, TOP_OBJECTS);
			writeTextureDetail(texList);
			writeTop("top dead-not-removed objects", dyingByTemplate, TOP_OBJECTS);
			writeTop("top client-only drawables", noObjByTemplate, TOP_DRAWABLES);

			std::map<std::string, ParticleGroup> byPs;
			ParticleSystemManager::ParticleSystemList &list = TheParticleSystemManager->getAllParticleSystems();
			for (ParticleSystemManager::ParticleSystemListIt it = list.begin(); it != list.end(); ++it)
			{
				ParticleSystem *sys = *it;
				if (sys == nullptr)
					continue;
				const ParticleSystemTemplate *tmpl = sys->getTemplate();
				ParticleGroup &g = byPs[tmpl ? tmpl->getName().str() : "<null>"];
				g.systems++;
				g.particles += sys->getParticleCount();
			}

			std::map<std::string, unsigned> psByParticles;
			std::map<std::string, unsigned> psBySystems;
			for (std::map<std::string, ParticleGroup>::iterator it = byPs.begin(); it != byPs.end(); ++it)
			{
				psByParticles[it->first] = it->second.particles;
				psBySystems[it->first] = it->second.systems;
			}
			writeTop("top particle systems by particles", psByParticles, TOP_PARTICLE_SYSTEMS);
			writeTop("top particle systems by system count", psBySystems, TOP_PARTICLE_SYSTEMS);

			// For the 3 most numerous particle systems: what are they attached to, and are they endless?
			std::vector<NameCount> topSys(psBySystems.begin(), psBySystems.end());
			std::sort(topSys.begin(), topSys.end(), byCountDesc);
			for (size_t t = 0; t < topSys.size() && t < 3; ++t)
			{
				std::map<std::string, unsigned> owners;
				unsigned forever = 0, destroyed = 0;
				int priority = -1;
				for (ParticleSystemManager::ParticleSystemListIt it = list.begin(); it != list.end(); ++it)
				{
					ParticleSystem *sys = *it;
					if (sys == nullptr || sys->getTemplate() == nullptr || topSys[t].first != sys->getTemplate()->getName().str())
						continue;
					if (sys->isSystemForever())
						++forever;
					if (sys->isDestroyed())
						++destroyed;
					priority = (int)sys->getPriority();

					std::string owner = "free (not attached)";
					if (sys->getAttachedObject() != INVALID_ID)
					{
						Object *o = TheGameLogic->findObjectByID(sys->getAttachedObject());
						owner = (o && o->getTemplate()) ? std::string("obj ") + o->getTemplate()->getName().str() : "obj <gone>";
						if (o && o->isEffectivelyDead())
							owner += "(dead)";
					}
					else if (sys->getAttachedDrawable() != INVALID_DRAWABLE_ID)
					{
						Drawable *d = TheGameClient->findDrawableByID(sys->getAttachedDrawable());
						Object *o = d ? d->getObject() : nullptr;
						owner = (d && d->getTemplate()) ? std::string("draw ") + d->getTemplate()->getName().str() : "draw <gone>";
						if (o && o->isEffectivelyDead())
							owner += "(dead)";
					}
					owners[owner]++;
				}
				char label[200];
				_snprintf(label, sizeof(label), "%s: %u systems, forever %u, destroyed %u, priority %d, attached to",
					topSys[t].first.c_str(), topSys[t].second, forever, destroyed, priority);
				label[sizeof(label) - 1] = 0;
				writeTop(label, owners, 8);
			}
		}

		fflush(s_file);
	}
}

void PerfStatsLog::beginClient()
{
	s_clientStart = nowMs();
}

void PerfStatsLog::endClient()
{
	const double ms = nowMs() - s_clientStart;
	s_acc.clientMsSum += ms;
	if (ms > s_acc.clientMsMax)
		s_acc.clientMsMax = ms;
}

void PerfStatsLog::beginLogic()
{
	resetLogicFrame();
	s_logicStart = nowMs();
}

void PerfStatsLog::endLogic()
{
	const double ms = nowMs() - s_logicStart;
	s_acc.logicFrames++;
	s_acc.logicMsSum += ms;
	if (ms > s_acc.logicMsMax)
		s_acc.logicMsMax = ms;

	// --- logic breakdown
	double inPhases = 0.0;
	for (int p = 0; p < PHASE_COUNT; ++p)
		inPhases += s_framePhaseMs[p];
	const double other = ms > inPhases ? ms - inPhases : 0.0;

	if (ms >= SPIKE_LOGIC_MS && s_wasInGame && inRealGame())
	{
		openFile();
		if (s_file != nullptr)
		{
			if (s_spikesThisSecond < MAX_SPIKES_PER_SECOND)
				writeSpike(ms, other);
			else
				++s_spikesSuppressed;
			++s_spikesThisSecond;
		}
	}

	++s_winFrames;
	for (int p = 0; p <= PHASE_COUNT; ++p)
	{
		const double v = (p < PHASE_COUNT) ? s_framePhaseMs[p] : other;
		s_winPhaseSum[p] += v;
		if (v > s_winPhaseMax[p])
			s_winPhaseMax[p] = v;
	}
	for (std::map<unsigned, ModStat>::const_iterator it = s_frameMods.begin(); it != s_frameMods.end(); ++it)
	{
		ModStat &w = s_winMods[it->first];
		w.ms += it->second.ms;
		w.calls += it->second.calls;
		if (it->second.maxCall > w.maxCall)
		{
			w.maxCall = it->second.maxCall;
			w.maxTmpl = it->second.maxTmpl;
		}
	}
	s_winPaths += s_framePaths;
	s_winCells += s_frameCells;
	for (unsigned i = 0; i < s_frameSlowPathCount; ++i)
		insertSlowPath(s_winSlowPaths, s_winSlowPathCount, s_frameSlowPaths[i]);
	for (unsigned i = 0; i < s_framePlayerCount; ++i)
	{
		const PlayerCall &c = s_framePlayers[i];
		if (c.index < 0 || c.index >= (int)MAX_PLAYERS_LOGGED)
			continue;
		s_winPlayerSum[c.index] += c.ms;
		if (c.ms > s_winPlayerMax[c.index])
			s_winPlayerMax[c.index] = c.ms;
		strncpy(s_winPlayerSide[c.index], c.side, sizeof(s_winPlayerSide[c.index]) - 1);
		s_winPlayerComputer[c.index] = c.computer;
	}
	resetLogicFrame();
}

void PerfStatsLog::notePath( double ms, int cells, const ThingTemplate *unit, const Coord3D *from, const Coord3D *to, const char *kind, bool found )
{
	++s_framePaths;
	s_frameCells += cells;
	if (!found)
		++s_winFailedPaths;
	PathCall c;
	c.ms = ms;
	c.cells = cells;
	c.unit = unit;
	c.fx = from ? from->x : 0.0f;
	c.fy = from ? from->y : 0.0f;
	c.tx = to ? to->x : 0.0f;
	c.ty = to ? to->y : 0.0f;
	c.kind = kind ? kind : "?";
	c.found = found;
	insertSlowPath(s_frameSlowPaths, s_frameSlowPathCount, c);
}

void PerfStatsLog::notePlayer( double ms, int playerIndex, const char *side, bool computer )
{
	if (s_framePlayerCount >= MAX_PLAYERS_LOGGED)
		return;
	PlayerCall &c = s_framePlayers[s_framePlayerCount++];
	c.ms = ms;
	c.index = playerIndex;
	memset(c.side, 0, sizeof(c.side));
	if (side)
		strncpy(c.side, side, sizeof(c.side) - 1);
	c.computer = computer;
}

void PerfStatsLog::beginPhase( LogicPhase phase )
{
	s_phaseStart[phase] = nowMs();
}

void PerfStatsLog::endPhase( LogicPhase phase )
{
	s_framePhaseMs[phase] += nowMs() - s_phaseStart[phase];
}

double PerfStatsLog::moduleBegin()
{
	return nowMs();
}

void PerfStatsLog::moduleEnd( double start, unsigned int moduleNameKey, const ThingTemplate *objectTemplate )
{
	const double ms = nowMs() - start;

	ModStat &m = s_frameMods[moduleNameKey];	// value-initialised (zeros) on first use
	m.ms += ms;
	m.calls++;
	if (ms > m.maxCall)
	{
		m.maxCall = ms;
		m.maxTmpl = objectTemplate;
	}

	// keep the SLOWEST_CALLS slowest single calls of this frame, slowest first
	if (s_frameSlowestCount < SLOWEST_CALLS || ms > s_frameSlowest[s_frameSlowestCount - 1].ms)
	{
		unsigned i = (s_frameSlowestCount < SLOWEST_CALLS) ? s_frameSlowestCount++ : SLOWEST_CALLS - 1;
		while (i > 0 && s_frameSlowest[i - 1].ms < ms)
		{
			s_frameSlowest[i] = s_frameSlowest[i - 1];
			--i;
		}
		s_frameSlowest[i].ms = ms;
		s_frameSlowest[i].key = moduleNameKey;
		s_frameSlowest[i].tmpl = objectTemplate;
	}
}

void PerfStatsLog::endFrame()
{
	const double t = nowMs();
	if (s_lastFrameEnd > 0.0)
	{
		const double dt = t - s_lastFrameEnd;
		s_acc.frameMsSum += dt;
		if (dt > s_acc.frameMsMax)
			s_acc.frameMsMax = dt;
	}
	s_lastFrameEnd = t;
	s_acc.frames++;

	if (!inRealGame())
	{
		s_wasInGame = false;
		resetAccum();
		s_secondStart = t;
		return;
	}

	const UnsignedInt frame = TheGameLogic->getFrame();
	if (!s_wasInGame || frame < s_lastLogicFrame)
	{
		// A new game (or a new replay) started.
		openFile();
		if (s_file != nullptr)
		{
			fprintf(s_file, "\n===== new game ===== MaxParticleCount=%d\n", TheGlobalData ? (int)TheGlobalData->m_maxParticleCount : -1);
			fflush(s_file);
		}
		s_wasInGame = true;
		s_secondsLogged = 0;
		resetAccum();
		resetLogicWindow();
		SortingRendererClass::Reset_Stats();
		s_secondStart = t;
	}
	s_lastLogicFrame = frame;

	if (t - s_secondStart >= 1000.0)
	{
		if (s_spikesSuppressed > 0 && s_file != nullptr)
			fprintf(s_file, "!!! (%u more logic spikes this second not listed)\n", s_spikesSuppressed);
		s_spikesThisSecond = 0;
		s_spikesSuppressed = 0;
		writeSecond(t - s_secondStart);
		resetAccum();
		s_secondStart = t;
	}
}

#endif // GENERALSMOD_PERF_STATS_LOG
