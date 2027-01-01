// What the driving display works out for itself: the counting total, the medal bars, the feed and the banners.
#pragma once

#include "DeformationMath.h"
#include <cstdint>

namespace VDS
{
	/** One step of a total counting up to the true value. It never passes it, and drops to a lower one at once. */
	VDS_CORE_API double CountTowards(double Shown, double True, float DeltaSeconds);

	/** How full the bar of a medal is, 0 to 1. Bar 0 is bronze, which fills from nothing; each other fills from the one before. */
	VDS_CORE_API float MedalBarFill(const double (&Medals)[4], int Bar, double Score);

	enum class FeedKind : uint8_t { Wrecked, BlastBonus, Marked };

	struct FeedLine
	{
		FeedKind Kind = FeedKind::Wrecked;
		int Count = 0;      // vehicles
		double Money = 0.0; // what it added
		float Age = 0.0f;
		uint32_t Serial = 0; // differs from every other line's
	};

	enum class DriveBanner : uint8_t { None, FirstCrash, BlastEarned, Marked, Beaten, TimeUp };

	/** The run as it stands, as the display is told of it each frame. */
	struct DriveSample
	{
		float Elapsed = 0.0f;
		double Score = 0.0;
		double BlastBonus = 0.0;
		double TargetBonus = 0.0;
		double ToBeat = 0.0; // 0: none
		int Wrecks = 0;
		int BlastsHeld = 0;
		bool bTimeUp = false;
		bool bChain = false; // Rush Hour, while the crash scores
	};

	/** Watches a run for what is worth telling the player. */
	class VDS_CORE_API DriveFeed
	{
	public:
		static constexpr int MaxLines = 4;
		static constexpr int MaxWaiting = 3;
		static constexpr float LineSeconds = 3.0f;
		static constexpr float BannerSeconds = 1.5f;

		/** Line serials carry on, as the display remembers which it has shown. */
		void Reset();
		/** A sample from earlier in a run than the last one starts afresh. */
		void Update(const DriveSample& Now, float DeltaSeconds);

		int GetLineCount() const { return LineCount; }
		/** Newest first. */
		const FeedLine& GetLine(int Index) const { return Lines[Index]; }
		DriveBanner GetBanner() const { return Banner; }
		float GetBannerAge() const { return BannerAge; }
		/** Whether the score is over the total to beat now. It can fall back below. */
		bool IsBeaten() const { return Last.ToBeat > 0.0 && Last.Score > Last.ToBeat; }
		/** Vehicles wrecked since the crash last began to score. */
		int GetChainWrecks() const { return Last.bChain ? Last.Wrecks - ChainFrom : 0; }

	private:
		void AddLine(FeedKind Kind, int Count, double Money);
		void AddBanner(DriveBanner Kind);

		DriveSample Last;
		FeedLine Lines[MaxLines];
		DriveBanner Waiting[MaxWaiting] = {};
		DriveBanner Banner = DriveBanner::None;
		double Told = 0.0; // of the score, what the lines have given
		float BannerAge = 0.0f;
		int LineCount = 0;
		int WaitingCount = 0;
		int ChainFrom = 0;
		uint32_t Serial = 0;
		bool bBeatenShown = false; // its banner comes once a run
		bool bFirstCrash = false;
	};
}
