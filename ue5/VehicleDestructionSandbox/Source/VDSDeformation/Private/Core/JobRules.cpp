#include "Core/JobRules.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <sstream>

namespace VDS
{
	namespace
	{
		const JobAim MarkedAim = { AimKind::Marked, 0, "Wreck the marked vehicle" };
		const JobAim CloseAim = { AimKind::CloseRoad, 0, "Close the road: a wreck in every lane" };
		const JobAim BlastAim = { AimKind::OneBlast, 3, "Catch 3 with one blast" };
		const JobAim Wreck25Aim = { AimKind::Wrecks, 25, "Wreck 25 vehicles" };
		const JobAim CarsAim = { AimKind::FewCars, 3, "Use 3 cars or fewer, and win a medal" };
		const JobAim LongAim = { AimKind::LongCrash, 20, "Keep one crash scoring for 20 s" };
		const JobAim ChainAim = { AimKind::Wrecks, 8, "Reach 8 vehicles with the chain" };
		const JobAim CreditsAim = { AimKind::CreditsLeft, 3, "Finish with 3 credits unspent, and win a medal" };
		const JobAim DrumsAim = { AimKind::Drums, 0, "Set off drums" };

		// All numbers are first guesses, to be tuned with the medals.
		const Job JobTable[JobCount] = {
			{ ChallengeMode::PileUp, 0, { MarkedAim, { AimKind::Wrecks, 15, "Wreck 15 vehicles" }, CloseAim } },
			{ ChallengeMode::PileUp, 1, { MarkedAim, { AimKind::Wrecks, 15, "Wreck 15 vehicles" }, CloseAim } },
			{ ChallengeMode::PileUp, 2, { MarkedAim, { AimKind::Wrecks, 10, "Wreck 10 vehicles" }, BlastAim } },
			{ ChallengeMode::PileUp, 3, { MarkedAim, { AimKind::Wrecks, 18, "Wreck 18 vehicles" }, BlastAim } },
			{ ChallengeMode::PileUp, 4, { MarkedAim, { AimKind::Wrecks, 8, "Wreck 8 vehicles" }, BlastAim } },
			{ ChallengeMode::PileUp, 5, { MarkedAim, { AimKind::Wrecks, 20, "Wreck 20 vehicles" }, BlastAim } },
			{ ChallengeMode::PileUp, 6, { MarkedAim, { AimKind::Wrecks, 30, "Wreck 30 vehicles" }, BlastAim } },
			{ ChallengeMode::RushHour, 0, { Wreck25Aim, CarsAim, LongAim } },
			{ ChallengeMode::RushHour, 1, { Wreck25Aim, CarsAim, LongAim } },
			{ ChallengeMode::SetPiece, 2, { ChainAim, CreditsAim, DrumsAim } },
			{ ChallengeMode::SetPiece, 3, { ChainAim, CreditsAim, DrumsAim } },
		};

		const int RankPoints[RankCount] = { 0, 6, 12, 24, 40, 60, MaxPoints };
		const char* const RankNames[RankCount] = { "Learner", "Bumper", "Wrecker", "Smasher", "Demolisher", "Crash Expert", "Pileup Legend" };

		// A code is 40 bits: the job, version and score mixed into 32, then a check of 8 that makes the whole a multiple
		// of CodePrime. One wrong character changes it by under 32 times a power of 32, and two neighbours swapped by 31
		// times that, neither of which the prime divides.
		constexpr uint64_t CodePrime = 251;
		constexpr int CodeLength = 8;
		constexpr uint32_t MaxCodeScore = 0xFFFFFF;
		const char CodeDigits[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ"; // Crockford's base 32

		uint32_t CodeRound(uint32_t Half, int Round)
		{
			static const uint32_t Keys[4] = { 0x5A17u, 0xC3D9u, 0x2B8Fu, 0x964Eu };
			return ((Half + Keys[Round]) * 0x9E3779B1u) >> 16;
		}

		/** Spreads every bit over the 32, so that similar scores give different codes. Each round can be undone. */
		uint32_t MixCode(uint32_t Value, bool bUndo)
		{
			uint32_t High = Value >> 16;
			uint32_t Low = Value & 0xFFFFu;
			for (int i = 0; i < 4; ++i)
			{
				if (bUndo)
				{
					const uint32_t Before = Low ^ CodeRound(High, 3 - i);
					Low = High;
					High = Before;
				}
				else
				{
					const uint32_t Next = High ^ CodeRound(Low, i);
					High = Low;
					Low = Next;
				}
			}
			return (High << 16) | Low;
		}
	}

	const Job& GetJob(int Index)
	{
		return JobTable[std::max(0, std::min(Index, JobCount - 1))];
	}

	int FindJob(ChallengeMode Mode, int Layout)
	{
		for (int i = 0; i < JobCount; ++i)
		{
			if (JobTable[i].Mode == Mode && JobTable[i].Layout == Layout) return i;
		}
		return -1;
	}

	int GetAimsMet(const ChallengeRun& Run, const JobFacts& Facts)
	{
		const int Index = FindJob(Run.GetSpec().Mode, Run.GetSpec().Layout);
		if (Index < 0 || Run.GetState() != ChallengeState::Finished || Run.GetEndReason() == ChallengeEnd::NoCrash) return 0;
		const bool bMedal = Run.GetMedal() != ChallengeMedal::None;
		int Met = 0;
		for (int i = 0; i < JobAimCount; ++i)
		{
			const JobAim& Aim = JobTable[Index].Aims[i];
			bool bMet = false;
			switch (Aim.Kind)
			{
			case AimKind::Marked: bMet = Run.IsTargetWrecked(); break;
			case AimKind::Wrecks: bMet = Run.GetWrecks() >= Aim.Number; break;
			case AimKind::CloseRoad: bMet = Facts.bRoadClosed; break;
			case AimKind::OneBlast: bMet = Run.GetBestBlast() >= Aim.Number; break;
			case AimKind::FewCars: bMet = bMedal && Run.GetFreshCars() + 1 <= Aim.Number; break;
			case AimKind::LongCrash: bMet = Run.GetBestChainSeconds() >= static_cast<float>(Aim.Number); break;
			case AimKind::CreditsLeft: bMet = bMedal && Facts.CreditsLeft >= Aim.Number; break;
			case AimKind::Drums: bMet = Facts.bDrums; break;
			}
			if (bMet) Met |= 1 << i;
		}
		return Met;
	}

	int GetJobPoints(int Medal, int Aims)
	{
		int Points = std::max(0, std::min(Medal, 4));
		for (int i = 0; i < JobAimCount; ++i) Points += (Aims >> i) & 1;
		return Points;
	}

	int GetRank(int Points)
	{
		int Rank = 0;
		while (Rank + 1 < RankCount && Points >= RankPoints[Rank + 1]) ++Rank;
		return Rank;
	}

	const char* GetRankName(int Rank)
	{
		return RankNames[std::max(0, std::min(Rank, RankCount - 1))];
	}

	int GetRankStart(int Rank)
	{
		return RankPoints[std::max(0, std::min(Rank, RankCount - 1))];
	}

	int NextJobToWin(const int* Medals, const int* Aims, int Skip)
	{
		int Best = -1;
		for (int i = 0; i < JobCount; ++i)
		{
			if (i != Skip && Medals[i] < 4 && (Best < 0 || Medals[i] < Medals[Best])) Best = i;
		}
		if (Best >= 0) return Best;
		for (int i = 0; i < JobCount; ++i)
		{
			if (i != Skip && (Aims[i] & ((1 << JobAimCount) - 1)) != (1 << JobAimCount) - 1) return i;
		}
		return 0;
	}

	int PointsToNextRank(int Points)
	{
		const int Next = GetRank(Points) + 1;
		return Next < RankCount ? RankPoints[Next] - Points : 0;
	}

	std::string MakeCode(int Job, double Score, int Version)
	{
		if (Job < 0 || Job >= JobCount) return std::string();
		const uint32_t Pounds = !(Score > 0.0) ? 0u
			: Score >= MaxCodeScore ? MaxCodeScore
			: static_cast<uint32_t>(std::llround(Score));
		const uint32_t Held = (static_cast<uint32_t>(Job) << 28) | ((static_cast<uint32_t>(Version) & 0xFu) << 24) | Pounds;
		const uint64_t Body = static_cast<uint64_t>(MixCode(Held, false)) << 8;
		const uint64_t Bits = Body + (CodePrime - Body % CodePrime) % CodePrime;
		std::string Out;
		for (int i = 0; i < CodeLength; ++i)
		{
			if (i == CodeLength / 2) Out += '-';
			Out += CodeDigits[(Bits >> (5 * (CodeLength - 1 - i))) & 31u];
		}
		return Out;
	}

	CodeRead ReadCode(const char* Text)
	{
		CodeRead Out;
		if (!Text) return Out;
		uint64_t Bits = 0;
		int Length = 0;
		for (; *Text; ++Text)
		{
			char C = *Text;
			if (C == ' ' || C == '-') continue;
			if (C >= 'a' && C <= 'z') C = static_cast<char>(C - 'a' + 'A');
			if (C == 'I' || C == 'L') C = '1';
			if (C == 'O') C = '0';
			const char* Found = std::strchr(CodeDigits, C);
			if (!Found || ++Length > CodeLength) return Out;
			Bits = (Bits << 5) | static_cast<uint64_t>(Found - CodeDigits);
		}
		if (Length != CodeLength || Bits % CodePrime != 0 || (Bits & 0xFFu) >= CodePrime) return Out;

		const uint32_t Held = MixCode(static_cast<uint32_t>(Bits >> 8), true);
		const int Job = static_cast<int>(Held >> 28);
		const bool bOurs = ((Held >> 24) & 0xFu) == (static_cast<uint32_t>(JobRulesVersion) & 0xFu);
		if (bOurs && Job >= JobCount) return Out;
		Out.Result = bOurs ? CodeResult::Good : CodeResult::OtherVersion;
		Out.Job = Job < JobCount ? Job : -1;
		Out.Score = Held & MaxCodeScore;
		return Out;
	}

	std::string WriteProgress(const Progress& Kept)
	{
		std::string Out = "pileup-lab-progress 1\nrules " + std::to_string(JobRulesVersion) + "\ngore " + std::to_string(Kept.Gore)
			+ "\ncalm " + (Kept.bCalmMenus ? "1" : "0") + "\n";
		for (int i = 0; i < JobCount; ++i)
		{
			const long long Best = std::isfinite(Kept.Best[i]) ? static_cast<long long>(std::clamp(Kept.Best[i], 0.0, 1.0e12)) : 0;
			Out += "job " + std::to_string(i) + " " + std::to_string(Best) + " " + std::to_string(Kept.Aims[i]) + "\n";
		}
		return Out;
	}

	bool ReadProgress(const char* Text, Progress& Out)
	{
		std::istringstream In(Text ? Text : "");
		std::string Word;
		int Format = 0;
		if (!(In >> Word >> Format) || Word != "pileup-lab-progress" || Format != 1) return false;
		Progress Read;
		Read.Rules = 0;
		for (std::string Line; std::getline(In, Line);)
		{
			std::istringstream Values(Line);
			int Number = 0;
			if (!(Values >> Word >> Number)) continue;
			if (Word == "rules") Read.Rules = Number;
			else if (Word == "gore") Read.Gore = std::clamp(Number, -1, 2);
			else if (Word == "calm") Read.bCalmMenus = Number != 0;
			else if (Word == "job" && Number >= 0 && Number < JobCount)
			{
				double Best = 0.0;
				int Aims = 0;
				if (!(Values >> Best >> Aims)) continue;
				Read.Best[Number] = Read.Rules == JobRulesVersion ? std::clamp(Best, 0.0, 1.0e12) : 0.0;
				Read.Aims[Number] = Aims & 7;
			}
		}
		Out = Read;
		return true;
	}
}
