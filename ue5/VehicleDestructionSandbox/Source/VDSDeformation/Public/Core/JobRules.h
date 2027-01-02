// The jobs, their aims, points and ranks, and the codes to beat. See docs/menus.md.
#pragma once

#include "ChallengeRules.h"
#include <cstdint>
#include <string>

namespace VDS
{
	constexpr int JobCount = 11;
	constexpr int JobAimCount = 3;
	/** A point for each of the four medals and each aim. */
	constexpr int MaxPoints = JobCount * (4 + JobAimCount);
	constexpr int RankCount = 7;
	/** Goes up whenever scoring, handling or a layout changes enough to make old totals unfair. */
	constexpr int JobRulesVersion = 1;

	enum class AimKind : uint8_t { Marked, Wrecks, CloseRoad, OneBlast, FewCars, LongCrash, CreditsLeft, Drums };

	struct JobAim
	{
		AimKind Kind;
		int Number; // vehicles, cars, seconds or credits; zero where there is none
		const char* Text;
	};

	struct Job
	{
		ChallengeMode Mode;
		int Layout;
		JobAim Aims[JobAimCount];
	};

	/** What the aims need to know that the run does not. */
	struct JobFacts
	{
		int CreditsLeft = 0;
		bool bDrums = false; // drums have been set off
		bool bRoadClosed = false; // as IsRoadClosed gives it at the end of the run
	};

	/** Index is 0 to JobCount - 1; anything else is taken as the nearest. */
	VDS_CORE_API const Job& GetJob(int Index);
	/** -1 if that is not a job. */
	VDS_CORE_API int FindJob(ChallengeMode Mode, int Layout);
	/** The aims a finished run meets: bit 0 for the first. */
	VDS_CORE_API int GetAimsMet(const ChallengeRun& Run, const JobFacts& Facts);

	/** Points of one job: Medal as MedalForScore gives it, Aims as GetAimsMet does. */
	VDS_CORE_API int GetJobPoints(int Medal, int Aims);
	/** 0 to RankCount - 1. */
	VDS_CORE_API int GetRank(int Points);
	VDS_CORE_API const char* GetRankName(int Rank);
	/** The points a rank starts at. */
	VDS_CORE_API int GetRankStart(int Rank);
	/**
	 * The job with the cheapest point to win: the lowest medal, the first of equals, else the first with an aim left.
	 * Medals and Aims hold JobCount of each. Skip is a job to pass over. 0 when there is nothing left.
	 */
	VDS_CORE_API int NextJobToWin(const int* Medals, const int* Aims, int Skip = -1);
	/** Zero at the top rank. */
	VDS_CORE_API int PointsToNextRank(int Points);

	/** What is kept for the player outside the game's folder, so that the next download starts from it. */
	struct Progress
	{
		int Rules = JobRulesVersion;
		int Gore = -1; // -1 until it has been asked
		bool bCalmMenus = false;
		double Best[JobCount] = {};
		int Aims[JobCount] = {};
	};

	VDS_CORE_API std::string WriteProgress(const Progress& Kept);
	/** False, with Out unchanged, if Text is not such a file. Scores from another version of the rules are left out; aims stay. */
	VDS_CORE_API bool ReadProgress(const char* Text, Progress& Out);

	enum class CodeResult : uint8_t { NotACode, OtherVersion, Good };

	struct CodeRead
	{
		CodeResult Result = CodeResult::NotACode;
		int Job = -1;       // -1 too for a job of another version that there is not here
		uint32_t Score = 0; // whole pounds
	};

	/** A code such as 7KQ2-M9XD; empty if there is no such job. */
	VDS_CORE_API std::string MakeCode(int Job, double Score, int Version = JobRulesVersion);
	/** Ignores case, spaces and dashes, and takes I and L as 1 and O as 0. */
	VDS_CORE_API CodeRead ReadCode(const char* Text);
}
