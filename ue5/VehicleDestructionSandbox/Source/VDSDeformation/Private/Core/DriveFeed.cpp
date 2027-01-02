#include "Core/DriveFeed.h"

#include <algorithm>

namespace VDS
{
	double CountTowards(double Shown, double True, float DeltaSeconds)
	{
		if (True <= Shown) return True;
		// A share of what is left, and no slower than this, so that it arrives.
		const double Gap = True - Shown;
		const double Seconds = std::max(0.0f, DeltaSeconds);
		const double Step = std::max(Gap * std::min(1.0, 8.0 * Seconds), 40000.0 * Seconds);
		return Step >= Gap ? True : Shown + Step;
	}

	float MedalBarFill(const double (&Medals)[4], int Bar, double Score)
	{
		if (Bar < 0 || Bar > 3) return 0.0f;
		const double From = Bar == 0 ? 0.0 : Medals[Bar - 1];
		const double Span = Medals[Bar] - From;
		if (Span <= 0.0) return Score >= Medals[Bar] ? 1.0f : 0.0f;
		return static_cast<float>(std::min(1.0, std::max(0.0, (Score - From) / Span)));
	}

	void DriveFeed::Reset()
	{
		const uint32_t Kept = Serial;
		*this = DriveFeed();
		Serial = Kept;
	}

	void DriveFeed::Update(const DriveSample& Now, float DeltaSeconds)
	{
		if (Now.Elapsed < Last.Elapsed) Reset();

		// The lines age before new ones are added; the oldest are at the end.
		for (int i = 0; i < LineCount; ++i) Lines[i].Age += DeltaSeconds;
		while (LineCount > 0 && Lines[LineCount - 1].Age >= LineSeconds) --LineCount;

		if (Banner != DriveBanner::None)
		{
			BannerAge += DeltaSeconds;
			if (BannerAge >= BannerSeconds)
			{
				Banner = DriveBanner::None;
				BannerAge = 0.0f;
				if (WaitingCount > 0)
				{
					Banner = Waiting[0];
					--WaitingCount;
					for (int i = 0; i < WaitingCount; ++i) Waiting[i] = Waiting[i + 1];
				}
			}
		}

		const int NewWrecks = Now.Wrecks - Last.Wrecks;
		const double Blast = std::max(0.0, Now.BlastBonus - Last.BlastBonus);
		const double Target = std::max(0.0, Now.TargetBonus - Last.TargetBonus);
		// A wreck's line has all that no line has given yet, so the lines add up to the score.
		if (NewWrecks > 0)
		{
			AddLine(FeedKind::Wrecked, NewWrecks, std::max(0.0, Now.Score - Told - Blast - Target));
			Told = Now.Score;
		}
		else
		{
			Told += Blast + Target;
		}
		if (Blast > 0.0) AddLine(FeedKind::BlastBonus, 1, Blast);
		if (Target > 0.0) AddLine(FeedKind::Marked, 1, Target);

		if (NewWrecks > 0 && !bFirstCrash)
		{
			bFirstCrash = true;
			AddBanner(DriveBanner::FirstCrash);
		}
		if (Target > 0.0) AddBanner(DriveBanner::Marked);
		if (Now.BlastsHeld > Last.BlastsHeld && !Now.bTimeUp) AddBanner(DriveBanner::BlastEarned);
		if (!bBeatenShown && Now.ToBeat > 0.0 && Now.Score > Now.ToBeat)
		{
			bBeatenShown = true;
			AddBanner(DriveBanner::Beaten);
		}
		if (Now.bTimeUp && !Last.bTimeUp)
		{
			// Nothing else matters as much now.
			WaitingCount = 0;
			Banner = DriveBanner::TimeUp;
			BannerAge = 0.0f;
		}
		if (Now.bChain && !Last.bChain) ChainFrom = Last.Wrecks;
		Last = Now;
	}

	void DriveFeed::AddLine(FeedKind Kind, int Count, double Money)
	{
		LineCount = std::min(LineCount + 1, MaxLines);
		for (int i = LineCount - 1; i > 0; --i) Lines[i] = Lines[i - 1];
		Lines[0] = { Kind, Count, Money, 0.0f, ++Serial };
	}

	void DriveFeed::AddBanner(DriveBanner Kind)
	{
		if (Banner == DriveBanner::None)
		{
			Banner = Kind;
			BannerAge = 0.0f;
			return;
		}
		if (Banner == Kind) return;
		for (int i = 0; i < WaitingCount; ++i)
		{
			if (Waiting[i] == Kind) return;
		}
		// When full, the one that has waited longest is the stalest.
		if (WaitingCount == MaxWaiting)
		{
			--WaitingCount;
			for (int i = 0; i < WaitingCount; ++i) Waiting[i] = Waiting[i + 1];
		}
		Waiting[WaitingCount++] = Kind;
	}
}
