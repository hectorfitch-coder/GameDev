// Unit tests for the crash sound and feel core (zero Unreal Engine dependencies).
#include "Core/CrashFeedback.h"

#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

namespace
{
	int gPassed = 0;
	int gFailed = 0;

	void Check(bool Condition, const char* Name)
	{
		if (Condition)
		{
			++gPassed;
			std::cout << "[PASS] " << Name << "\n";
		}
		else
		{
			++gFailed;
			std::cerr << "[FAIL] " << Name << "\n";
		}
	}

	void TestImpactGate()
	{
		VDS::ImpactGate Gate;
		int Accepted = 0;
		for (int i = 0; i < 120; ++i)
		{
			Accepted += Gate.Accept(i / 60.0, 4.0f) ? 1 : 0;
		}
		Check(Accepted == 1, "Gate passes a steady 60 Hz contact once");
		Check(Gate.Accept(2.0, 7.0f), "Gate passes a bigger second hit");

		VDS::ImpactGate Fast;
		Check(Fast.Accept(1.0, 3.0f), "Gate passes the first hit");
		Check(!Fast.Accept(1.03, 5.8f), "Gate holds a bigger hit that comes too soon");
		Check(Fast.Accept(1.08, 5.8f), "Gate passes it once enough time has gone by");
		Check(Fast.Accept(1.11, 12.0f), "Gate passes a much harder hit straight away");
		Check(!Fast.Accept(1.12, 40.0f), "Gate never passes two hits within 0.02 s");
		Check(!Fast.Accept(5.0, 0.9f), "Gate ignores touches below 1 m/s");
		Check(Fast.Accept(0.5, 2.0f), "Gate starts again when time goes backwards");

		VDS::ImpactGate Light(0.8f);
		Check(Light.Accept(0.0, 0.9f), "Gate takes its own lower limit");

		int Noisy = 0;
		VDS::ImpactGate Crush;
		for (int i = 0; i < 120; ++i)
		{
			Noisy += Crush.Accept(i / 60.0, (i % 2 == 0) ? 3.0f : 3.3f) ? 1 : 0;
		}
		Check(Noisy <= 2, "Gate passes a slightly uneven crushing contact at most twice");
	}

	/** Repeatable noise within -1..1. */
	float Noise(unsigned& State)
	{
		State = State * 1664525u + 1013904223u;
		return static_cast<float>(State >> 16) / 32767.5f - 1.0f;
	}

	void TestImpactGateAtFrameRates()
	{
		const float Speeds[] = { 1.5f, 3.0f, 8.0f, 20.0f };
		const int Rates[] = { 10, 15, 20, 27, 30, 60, 120 };
		bool bSteady = true;
		bool bSecondBlow = true;
		for (const float Speed : Speeds)
		{
			for (const int Rate : Rates)
			{
				for (unsigned Seed = 1; Seed <= 50; ++Seed)
				{
					VDS::ImpactGate Gate;
					VDS::ImpactGate Struck;
					unsigned State = Seed;
					int Accepted = 0;
					bool bPassed = false;
					bool bDone = false;
					for (int i = 0; i < 3 * Rate; ++i)
					{
						const double Now = static_cast<double>(i) / Rate;
						const float DeltaV = Speed * (1.0f + 0.1f * Noise(State));
						Accepted += Gate.Accept(Now, DeltaV) ? 1 : 0;
						const bool bBlow = !bDone && Now >= 0.3;
						const bool bResult = Struck.Accept(Now, bBlow ? 2.5f * Speed : DeltaV);
						if (bBlow)
						{
							bDone = true;
							bPassed = bResult;
						}
					}
					bSteady = bSteady && Accepted >= 1 && Accepted <= 2;
					bSecondBlow = bSecondBlow && bPassed;
				}
			}
		}
		Check(bSteady, "A noisy constant contact passes at most twice in 3 s at 10 to 120 fps");
		Check(bSecondBlow, "A blow 2.5 times as hard passes during a contact at every frame rate");

		VDS::ImpactGate Scrape;
		Scrape.Accept(0.0, 20.0f);
		for (int i = 1; i < 60; ++i)
		{
			Scrape.Accept(i / 60.0, 2.0f);
		}
		Check(Scrape.Accept(1.0, 8.0f), "A weak scrape after a hard hit does not hide the next blow");
	}

	void TestImpactGateWithHeavyNoise()
	{
		const float Speeds[] = { 1.5f, 3.0f, 8.0f, 20.0f };
		bool bQuiet = true;
		bool bEarlyBlow = true;
		bool bLateBlow = true;
		for (const float Speed : Speeds)
		{
			for (int Rate = 15; Rate <= 120; ++Rate)
			{
				for (unsigned Seed = 1; Seed <= 20; ++Seed)
				{
					VDS::ImpactGate Steady;
					VDS::ImpactGate Early;
					VDS::ImpactGate Late;
					unsigned State = Seed;
					int Accepted = 0;
					bool bEarlyDone = false;
					bool bLateDone = false;
					for (int i = 0; i < 5 * Rate; ++i)
					{
						const double Now = static_cast<double>(i) / Rate;
						const float DeltaV = Speed * (1.0f + 0.3f * Noise(State));
						Accepted += Steady.Accept(Now, DeltaV) ? 1 : 0;

						const bool bHitEarly = !bEarlyDone && Now >= 0.2;
						const bool bEarlyResult = Early.Accept(Now, bHitEarly ? 3.0f * Speed : DeltaV);
						if (bHitEarly)
						{
							bEarlyDone = true;
							bEarlyBlow = bEarlyBlow && bEarlyResult;
						}

						const bool bHitLate = !bLateDone && Now >= 2.5;
						const bool bLateResult = Late.Accept(Now, bHitLate ? 2.0f * Speed : DeltaV);
						if (bHitLate)
						{
							bLateDone = true;
							bLateBlow = bLateBlow && bLateResult;
						}
					}
					bQuiet = bQuiet && Accepted == 1;
				}
			}
		}
		Check(bQuiet, "A contact with 30% noise passes once in 5 s at every rate from 15 to 120 a second");
		Check(bEarlyBlow, "A blow 3 times as hard passes early in a noisy contact");
		Check(bLateBlow, "A blow twice as hard passes in the middle of a noisy contact");
	}

	void TestLoopVoiceChoice()
	{
		bool bChosen[4] = {};
		const float Close[] = { 0.50f, 0.60f };
		const bool First[] = { true, false };
		VDS::SelectLoopVoices(Close, First, 2, 1, bChosen);
		Check(bChosen[0] && !bChosen[1], "A voice keeps its owner against a slightly louder newcomer");

		const float Louder[] = { 0.50f, 0.71f };
		VDS::SelectLoopVoices(Louder, First, 2, 1, bChosen);
		Check(!bChosen[0] && bChosen[1], "A newcomer 1.4 times as loud takes the voice");

		const float Mixed[] = { 0.2f, 0.9f, 0.5f, 0.4f };
		const bool Held[] = { true, false, false, false };
		VDS::SelectLoopVoices(Mixed, Held, 4, 3, bChosen);
		Check(!bChosen[0] && bChosen[1] && bChosen[2] && bChosen[3], "The loudest newcomers take the voices from a much quieter owner");

		VDS::SelectLoopVoices(Mixed, Held, 2, 8, bChosen);
		Check(bChosen[0] && bChosen[1], "With voices to spare everything plays");
	}

	void TestDebrisChoice()
	{
		// Sequence, small, protected.
		const VDS::DebrisCandidate Pieces[] = {
			{ 1, false, false }, { 5, true, false }, { 3, true, false }, { 2, true, true }, { 4, false, false }, { 0, false, true } };
		int Chosen[6] = {};
		Check(VDS::ChooseDebrisToStop(Pieces, 6, 6, Chosen) == 0, "Nothing is stopped within the limit");
		Check(VDS::ChooseDebrisToStop(Pieces, 6, 4, Chosen) == 2 && Chosen[0] == 2 && Chosen[1] == 1, "Shards stop first, oldest first");
		Check(VDS::ChooseDebrisToStop(Pieces, 6, 2, Chosen) == 4 && Chosen[2] == 0 && Chosen[3] == 4,
			"Larger pieces stop next, before anything protected");
		Check(VDS::ChooseDebrisToStop(Pieces, 6, 0, Chosen) == 6 && Chosen[4] == 3 && Chosen[5] == 5,
			"Protected pieces stop only when nothing else is left");
	}

	void TestGroanAndDip()
	{
		VDS::GroanRule Groan;
		float Delay = -1.0f;
		Check(!Groan.Accept(1.0, VDS::CrashTier::Medium, 0.5f, Delay), "Only a heavy blow makes metal groan");
		Check(Groan.Accept(1.0, VDS::CrashTier::Heavy, 0.0f, Delay) && std::fabs(Delay - 0.1f) < 1.0e-6f, "A heavy blow does, after 0.1 s");
		Check(!Groan.Accept(2.4, VDS::CrashTier::Heavy, 0.5f, Delay), "Not again within 1.5 s");
		Check(Groan.Accept(2.5, VDS::CrashTier::Heavy, 1.0f, Delay) && std::fabs(Delay - 0.25f) < 1.0e-6f, "Again after 1.5 s, up to 0.25 s later");
		Check(Groan.Accept(0.2, VDS::CrashTier::Heavy, 0.5f, Delay), "The rule starts again when time goes backwards");
		Groan.Reset();
		Check(Groan.Accept(0.3, VDS::CrashTier::Heavy, 0.5f, Delay), "Reset allows one at once");

		const float Low = std::pow(10.0f, -0.25f);
		Check(std::fabs(VDS::CrashDipGain(0.0f) - Low) < 1.0e-5f && std::fabs(VDS::CrashDipGain(0.49f) - Low) < 1.0e-5f, "Loops dip by 5 dB for 0.5 s");
		Check(VDS::CrashDipGain(0.9f) > Low && VDS::CrashDipGain(0.9f) < 1.0f && VDS::CrashDipGain(1.31f) == 1.0f, "and are back 0.8 s later");
		bool bRises = true;
		for (int i = 1; i <= 200; ++i)
		{
			bRises = bRises && VDS::CrashDipGain(0.01f * static_cast<float>(i)) >= VDS::CrashDipGain(0.01f * static_cast<float>(i - 1));
		}
		Check(bRises && VDS::CrashDipGain(-1.0f) == 1.0f, "without ever falling again");
	}

	bool HasLayer(const VDS::CrashMix& Mix, VDS::CrashLayerKind Kind)
	{
		for (int i = 0; i < Mix.Count; ++i)
		{
			if (Mix.Layers[i].Kind == Kind)
			{
				return true;
			}
		}
		return false;
	}

	void TestFarEffects()
	{
		Check(VDS::EffectShare(0.0f, 0.0f) == 1.0f && VDS::EffectShare(6000.0f, 6000.0f) == 1.0f, "Everything is made up to 60 m");
		Check(std::fabs(VDS::EffectShare(13000.0f, 13000.0f) - 0.625f) < 1.0e-5f && std::fabs(VDS::EffectShare(20000.0f, 20000.0f) - 0.25f) < 1.0e-5f
			&& std::fabs(VDS::EffectShare(35000.0f, 35000.0f) - 0.25f) < 1.0e-5f, "falling evenly to a quarter at 200 m");
		Check(VDS::EffectShare(35001.0f, 35001.0f) == 0.0f, "and nothing past 350 m");
		Check(VDS::EffectShare(3000.0f, -3000.0f) == 0.5f && VDS::EffectShare(2400.0f, -2400.0f) == 1.0f
			&& VDS::EffectShare(3000.0f, -100.0f) == 1.0f, "Wholly behind and more than 25 m off gets half");
		Check(VDS::TracesLanding(8000.0f) && !VDS::TracesLanding(8001.0f), "No landing traces past 80 m");
		Check(VDS::ThinnedCount(36, 1.0f) == 36 && VDS::ThinnedCount(1, 0.1f) == 1 && VDS::ThinnedCount(20, 0.0f) == 0, "Counts thin, but only to nothing at zero");

		// The particles of an 18 m/s hit: 36 sparks, 30 paint and 24 plastic fragments.
		const float At120 = VDS::EffectShare(12000.0f, 12000.0f);
		const float At250 = VDS::EffectShare(25000.0f, 25000.0f);
		Check(VDS::ThinnedCount(36, At120) == 24 && VDS::ThinnedCount(30, At120) + VDS::ThinnedCount(24, At120) == 36, "At 120 m: 24 sparks and 36 fragments");
		Check(VDS::ThinnedCount(36, At250) == 9 && VDS::ThinnedCount(30, At250) + VDS::ThinnedCount(24, At250) == 14, "At 250 m: 9 sparks and 14 fragments");
	}

	void TestFarCrash()
	{
		const VDS::CrashMix Near = VDS::PlanHeardCrash(18.0f, 3000.0f, true);
		const VDS::CrashMix Far = VDS::PlanHeardCrash(18.0f, 12000.0f, true);
		Check(Near.Count == 4 && !HasLayer(Near, VDS::CrashLayerKind::Rumble), "A near crash is as before");
		Check(Far.Count == 3 && HasLayer(Far, VDS::CrashLayerKind::Body) && HasLayer(Far, VDS::CrashLayerKind::LowBoom)
			&& HasLayer(Far, VDS::CrashLayerKind::Rumble), "A far heavy crash is body, boom and rumble");
		Check(VDS::PlanHeardCrash(9.0f, 12000.0f, true).Count == 2 && VDS::PlanHeardCrash(9.0f, 3000.0f, true).Count == 3, "A far medium crash uses two voices, not three");
		Check(VDS::PlanHeardCrash(4.0f, 25000.0f, true).Count == 2 && !HasLayer(VDS::PlanHeardCrash(4.0f, 25000.0f, true), VDS::CrashLayerKind::Rumble), "A light blow does not rumble");
		Check(VDS::PlanHeardCrash(18.0f, 25000.0f, false).Count == 4, "Without the sound, today's behaviour");
		Check(std::fabs(Far.Layers[2].DelaySeconds - 12000.0f / 34300.0f) < 1.0e-5f
			&& std::fabs(VDS::PlanHeardCrash(18.0f, 25000.0f, true).Layers[2].DelaySeconds - 0.6f) < 1.0e-6f, "The rumble travels at 343 m/s, up to 0.6 s late");
		Check(!VDS::IsFarCrash(8000.0f) && VDS::IsFarCrash(8001.0f), "Far is beyond 80 m");
	}

	/** Feeds frames of one length for so many seconds. */
	void Run(VDS::FxGovernor& Governor, float Frame, float Seconds)
	{
		for (int i = 0; i < static_cast<int>(Seconds / Frame + 0.5f); ++i)
		{
			Governor.Update(Frame);
		}
	}

	/** Feeds a load whose frame time rises with the factor, held to any frame limit. */
	void Load(VDS::FxGovernor& Governor, float Base, float PerFactor, float MaxFps, float Seconds, float& Low, float& High, int& Changes)
	{
		Low = High = Governor.Factor();
		Changes = 0;
		for (float Time = 0.0f; Time < Seconds;)
		{
			float Frame = Base + PerFactor * Governor.Factor();
			if (MaxFps > 0.0f && Frame < 1.0f / MaxFps) Frame = 1.0f / MaxFps;
			const float Before = Governor.Factor();
			const float After = Governor.Update(Frame, MaxFps);
			if (After != Before) ++Changes;
			if (After < Low) Low = After;
			if (After > High) High = After;
			Time += Frame;
		}
	}

	void TestGovernorLimitsAndHitches()
	{
		VDS::FxGovernor Limited;
		for (int i = 0; i < 300; ++i) Limited.Update(1.0f / 30.0f, 30.0f);
		Check(Limited.Factor() == 1.0f, "A 30 fps limit is not slowness");
		for (int i = 0; i < 300; ++i) Limited.Update(0.060f, 30.0f);
		Check(Limited.Factor() == 0.5f, "Slow frames under a limit still count");
		for (int i = 0; i < 300; ++i) Limited.Update(1.0f / 30.0f, 30.0f);
		Check(Limited.Factor() == 1.0f, "and the factor recovers at the limit");

		VDS::FxGovernor Steady;
		Run(Steady, 0.030f, 10.0f);
		Run(Steady, 0.020f, 4.0f);
		Check(Steady.Factor() == 0.5f, "A steady 50 fps climbs slowly");
		Run(Steady, 0.020f, 3.0f);
		Check(Steady.Factor() == 0.6f, "a tenth at a time");
		Run(Steady, 0.020f, 25.0f);
		Check(Steady.Factor() == 1.0f, "back to the whole");

		const float Bases[3] = { 0.016f, 0.021f, 0.0218f };
		for (float Base : Bases)
		{
			VDS::FxGovernor Hitch;
			Run(Hitch, Base, 3.0f);
			Hitch.Update(0.2f);
			Run(Hitch, Base, 3.0f);
			Check(Hitch.Factor() == 1.0f, "One 200 ms frame takes nothing off");
		}
		VDS::FxGovernor First;
		First.Update(0.2f);
		Run(First, 0.016f, 3.0f);
		Check(First.Factor() == 1.0f, "not even as the first frame");

		float Low = 0.0f, High = 0.0f;
		int Changes = 0;
		VDS::FxGovernor Hunting;
		Load(Hunting, 0.012f, 0.012f, 0.0f, 20.0f, Low, High, Changes);
		Load(Hunting, 0.012f, 0.012f, 0.0f, 120.0f, Low, High, Changes);
		std::printf("Hunting load: factor %.1f to %.1f, %d changes in 120 s\n", static_cast<double>(Low), static_cast<double>(High), Changes);
		Check(Low >= 0.8f && High <= 0.9f, "Under a load that follows the factor it stays within a tenth");
		Check(Changes <= 45, "and moves only slowly");

		VDS::FxGovernor Settling;
		Load(Settling, 0.020f, 0.012f, 30.0f, 20.0f, Low, High, Changes);
		Load(Settling, 0.020f, 0.012f, 30.0f, 60.0f, Low, High, Changes);
		Check(Changes == 0 && Low == 1.0f, "A load inside a frame limit leaves it alone");
	}

	void TestGovernor()
	{
		VDS::FxGovernor Governor;
		Run(Governor, 0.020f, 5.0f);
		Check(Governor.Factor() == 1.0f, "Between 18 and 22 ms the whole is kept");
		Run(Governor, 0.030f, 0.4f);
		Check(Governor.Factor() == 1.0f, "A short slow spell is let pass");
		Run(Governor, 0.030f, 0.5f);
		Check(Governor.Factor() == 0.9f, "Half a second of slow frames takes off a tenth");
		Run(Governor, 0.030f, 10.0f);
		Check(Governor.Factor() == 0.5f, "never below a half");
		Governor.Update(2.0f);
		Check(Governor.Factor() == 0.5f, "A loading frame is ignored");
		Run(Governor, 0.010f, 2.0f);
		Check(Governor.Factor() == 0.5f, "Quick frames must last two seconds");
		Run(Governor, 0.010f, 0.8f);
		Check(Governor.Factor() == 0.6f, "then a tenth comes back");
		Run(Governor, 0.010f, 2.0f);
		Check(Governor.Factor() == 0.8f, "at a tenth a second");
		Run(Governor, 0.010f, 10.0f);
		Check(Governor.Factor() == 1.0f, "up to the whole");
		Governor.Update(0.3f);
		Governor.Update(0.3f);
		Check(Governor.Factor() == 1.0f, "Loading frames do not count as slow");
		Run(Governor, 0.030f, 2.0f);
		Governor.Reset();
		Check(Governor.Factor() == 1.0f, "Reset restores the whole");
	}

	void TestWind()
	{
		Check(VDS::WindVolume(0.0f, 0.5f) == 0.0f && VDS::WindVolume(60.0f, 0.5f) == 0.0f, "No wind below 60 km/h");
		const float Top = 0.5f * std::pow(10.0f, -0.7f);
		Check(std::fabs(VDS::WindVolume(180.0f, 0.5f) - Top) < 1.0e-6f && VDS::WindVolume(300.0f, 0.5f) == VDS::WindVolume(180.0f, 0.5f)
			&& VDS::WindVolume(120.0f, 0.5f) > 0.0f && VDS::WindVolume(120.0f, 0.5f) < Top, "rising to 14 dB under the engine at 180");
		Check(VDS::WindPitch(60.0f) == 0.9f && std::fabs(VDS::WindPitch(180.0f) - 1.25f) < 1.0e-6f, "with pitch from 0.9 to 1.25");
	}

	float LayerVolume(const VDS::CrashMix& Mix, VDS::CrashLayerKind Kind)
	{
		for (int i = 0; i < Mix.Count; ++i)
		{
			if (Mix.Layers[i].Kind == Kind)
			{
				return Mix.Layers[i].Volume;
			}
		}
		return 0.0f;
	}

	void TestPlan()
	{
		// What is heard is the volume on top of the recording's own level, as recipes.json sets it.
		float Heard = -200.0f;
		bool bNeverQuieter = true;
		for (int i = 0; i <= 600; ++i)
		{
			const VDS::CrashMix Mix = VDS::PlanCrash(static_cast<float>(i) * 0.1f);
			const float File = Mix.Tier == VDS::CrashTier::Medium ? -15.0f : -14.0f;
			const float Level = File + 20.0f * std::log10(LayerVolume(Mix, VDS::CrashLayerKind::Body));
			bNeverQuieter = bNeverQuieter && Level >= Heard - 0.02f;
			Heard = Level;
		}
		Check(bNeverQuieter, "A harder hit is never heard quieter, recordings included");

		Check(VDS::TierOf(4.9f) == VDS::CrashTier::Light && VDS::TierOf(5.0f) == VDS::CrashTier::Medium
			&& VDS::TierOf(11.9f) == VDS::CrashTier::Medium && VDS::TierOf(12.0f) == VDS::CrashTier::Heavy, "Tier limits are 5 and 12 m/s");

		bool bMonotonic = true;
		bool bBounded = true;
		bool bDelays = true;
		float Last[4] = {};
		for (int i = 0; i <= 600; ++i)
		{
			const VDS::CrashMix Mix = VDS::PlanCrash(static_cast<float>(i) * 0.1f);
			for (int k = 0; k < 4; ++k)
			{
				const float Volume = LayerVolume(Mix, static_cast<VDS::CrashLayerKind>(k));
				bMonotonic = bMonotonic && Volume >= Last[k] - 1.0e-5f;
				bBounded = bBounded && Volume >= 0.0f && Volume <= 1.2f;
				Last[k] = Volume;
			}
			for (int k = 0; k < Mix.Count; ++k)
			{
				const VDS::CrashLayer& Layer = Mix.Layers[k];
				bDelays = bDelays && (Layer.Kind == VDS::CrashLayerKind::DebrisTail
					? Layer.DelaySeconds >= 0.12f && Layer.DelaySeconds <= 0.30f
					: Layer.DelaySeconds == 0.0f);
			}
		}
		Check(bMonotonic, "Crash layer volumes never fall as the hit gets harder");
		Check(bBounded, "Crash layer volumes stay within 1.2");
		Check(bDelays, "Only the debris tail is delayed, by 0.12 to 0.30 s");
		Check(VDS::PlanCrash(3.9f).Count == 1 && VDS::PlanCrash(4.0f).Count == 2 && VDS::PlanCrash(8.0f).Count == 3
			&& VDS::PlanCrash(14.0f).Count == 4, "Layers join at 4, 8 and 14 m/s");
		Check(VDS::PlanCrash(std::nanf("")).Count == 1, "A bad speed still plans one layer");
	}

	void TestVoiceBudget()
	{
		VDS::VoiceBudget Budget;
		int Accepted = 0;
		for (int i = 0; i < 20; ++i)
		{
			Accepted += Budget.Accept(1.0 + i * 0.001, 0.5f) ? 1 : 0;
		}
		Check(Accepted == 6, "No more than six equal crash bodies in 0.1 s");
		Check(Budget.Accept(1.03, 0.9f), "A louder hit still gets in when full");
		Check(!Budget.Accept(1.031, 0.9f), "An equal hit does not");
		Check(Budget.Accept(1.2, 0.1f), "The window clears");
		Check(Budget.Accept(0.1, 0.1f), "The budget starts again when time goes backwards");
		Check(std::fabs(VDS::VoiceBudget::LoudnessAt(1.0f, 100.0f) - 1.0f) < 1.0e-6f
			&& std::fabs(VDS::VoiceBudget::LoudnessAt(1.0f, 8000.0f) - 0.1f) < 1.0e-6f, "Loudness falls with distance beyond 8 m");
	}

	bool EngineSane(const VDS::EngineModel& Engine)
	{
		float Sum = 0.0f;
		for (int i = 0; i < 3; ++i)
		{
			const VDS::EngineLayer Layer = Engine.Layer(i);
			if (!std::isfinite(Layer.Gain) || !std::isfinite(Layer.Pitch) || Layer.Pitch < 0.5f || Layer.Pitch > 2.0f)
			{
				return false;
			}
			Sum += Layer.Gain * Layer.Gain;
		}
		return std::isfinite(Engine.Rpm()) && std::fabs(Sum - 1.0f) < 1.0e-4f;
	}

	void TestEngine()
	{
		for (int Heavy = 0; Heavy < 2; ++Heavy)
		{
			const bool bHeavy = Heavy != 0;
			const float IdleRpm = bHeavy ? 550.0f : 800.0f;
			const float MaxRpm = bHeavy ? 2400.0f : 6500.0f;
			VDS::EngineModel Engine = bHeavy ? VDS::EngineModel(600.0f, 1900.0f, 1900.0f) : VDS::EngineModel(900.0f, 2600.0f, 5000.0f);
			bool bSane = true;
			bool bInRange = true;
			bool bUpOnly = true;
			bool bDownOnly = true;
			int Gear = Engine.Gear();
			for (int i = 0; i <= 4000; ++i)
			{
				Engine.Update(1.0f / 60.0f, static_cast<float>(i) * 0.05f, 1.0f, false, bHeavy);
				bUpOnly = bUpOnly && Engine.Gear() >= Gear;
				Gear = Engine.Gear();
				bSane = bSane && EngineSane(Engine);
				bInRange = bInRange && Engine.Rpm() >= IdleRpm - 0.01f && Engine.Rpm() <= MaxRpm + 0.01f;
			}
			const int TopGear = Gear;
			for (int i = 4000; i >= 0; --i)
			{
				Engine.Update(1.0f / 60.0f, static_cast<float>(i) * 0.05f, 0.0f, false, bHeavy);
				bDownOnly = bDownOnly && Engine.Gear() <= Gear;
				Gear = Engine.Gear();
				bSane = bSane && EngineSane(Engine);
			}
			Check(bUpOnly && TopGear == 6, bHeavy ? "Heavy engine climbs to sixth without hunting" : "Car engine climbs to sixth without hunting");
			Check(bDownOnly && Gear == 1, bHeavy ? "Heavy engine drops to first without hunting" : "Car engine drops to first without hunting");
			Check(bSane, bHeavy ? "Heavy gains stay equal-power and pitches in range" : "Car gains stay equal-power and pitches in range");
			Check(bInRange, bHeavy ? "Heavy revs stay between 550 and 2400" : "Car revs stay between 800 and 6500");
		}

		bool bSteady = true;
		for (int Speed = 0; Speed <= 200; ++Speed)
		{
			// Arrive at each speed from below and from above.
			for (int From = 0; From <= 200; From += 200)
			{
				VDS::EngineModel Engine(900.0f, 2600.0f, 5000.0f);
				Engine.Update(1.0f / 60.0f, static_cast<float>(From), 0.5f, false, false);
				Engine.Update(1.0f / 60.0f, static_cast<float>(Speed), 0.5f, false, false);
				const int Gear = Engine.Gear();
				for (int i = 0; i < 120; ++i)
				{
					Engine.Update(1.0f / 60.0f, static_cast<float>(Speed), (i % 2 == 0) ? 1.0f : 0.0f, i % 3 == 0, false);
					bSteady = bSteady && Engine.Gear() == Gear;
				}
			}
		}
		Check(bSteady, "No constant speed from 0 to 200 km/h changes gear");

		VDS::EngineModel Revving(900.0f, 2600.0f, 5000.0f);
		for (int i = 0; i < 300; ++i)
		{
			Revving.Update(1.0f / 60.0f, 0.0f, 1.0f, false, false);
		}
		Check(std::fabs(Revving.Rpm() - (800.0f + 0.6f * 5700.0f)) < 5.0f, "Standing still, full throttle revs to 60%");

		VDS::EngineModel Edge(900.0f, 2600.0f, 5000.0f);
		Edge.Update(0.0f, 100.0f, 1.0f, true, false);
		const bool bZero = EngineSane(Edge) && Edge.Rpm() == 800.0f;
		Edge.Update(0.2f, 100.0f, 1.0f, true, false);
		const bool bLong = EngineSane(Edge);
		Edge.Update(std::nanf(""), std::nanf(""), std::nanf(""), false, false);
		Check(bZero && bLong && EngineSane(Edge), "No NaN at Dt 0, Dt 0.2 or bad input");
	}

	bool SameShake(const VDS::ShakeSample& A, const VDS::ShakeSample& B, float Tolerance)
	{
		return std::fabs(A.X - B.X) <= Tolerance && std::fabs(A.Y - B.Y) <= Tolerance && std::fabs(A.Z - B.Z) <= Tolerance
			&& std::fabs(A.Roll - B.Roll) <= Tolerance && std::fabs(A.Pitch - B.Pitch) <= Tolerance && std::fabs(A.Yaw - B.Yaw) <= Tolerance;
	}

	void TestShake()
	{
		VDS::ShakeState Slow;
		VDS::ShakeState Quick;
		Slow.Add(28.0f);
		Quick.Add(28.0f);
		bool bSame = true;
		for (int i = 1; i <= 24; ++i)
		{
			Slow.Update(1.0f / 30.0f);
			for (int k = 0; k < 4; ++k)
			{
				Quick.Update(1.0f / 120.0f);
			}
			bSame = bSame && SameShake(Slow.Sample(i / 30.0), Quick.Sample(i / 30.0), 1.0e-4f);
		}
		Check(bSame, "Shake is the same at 30 and 120 frames a second");

		VDS::ShakeState Held;
		Held.Add(100.0f);
		Check(Held.GetTrauma() == 1.0f, "Trauma is capped at 1");
		bool bContinuous = true;
		bool bBounded = true;
		bool bMoves = false;
		VDS::ShakeSample Last = Held.Sample(10.0);
		for (int i = 1; i <= 5000; ++i)
		{
			const VDS::ShakeSample Now = Held.Sample(10.0 + i * 0.001);
			bContinuous = bContinuous && SameShake(Now, Last, 0.05f);
			bBounded = bBounded && std::fabs(Now.X) <= 1.0f && std::fabs(Now.Yaw) <= 1.0f;
			bMoves = bMoves || std::fabs(Now.X) > 0.3f;
			Last = Now;
		}
		Check(bContinuous, "Shake is continuous");
		Check(bBounded && bMoves, "Shake moves and stays within -1..1");

		Held.Update(1.0f);
		Check(Held.GetTrauma() == 0.0f && SameShake(Held.Sample(3.3), VDS::ShakeSample{}, 0.0f), "Shake is zero once it has decayed");
	}
}

namespace
{
	/** Runs a track for Seconds at 60 frames, source and listener each moving at a steady speed along X. */
	float RunDoppler(VDS::DopplerTrack& Track, VDS::ListenPoint& Source, VDS::ListenPoint& Listener, double SourceMps,
		double ListenerMps, float Seconds, float Slow = 1.0f)
	{
		const float Dt = Slow / 60.0f;
		float Pitch = 1.0f;
		for (int i = 0; i < static_cast<int>(Seconds * 60.0f); ++i)
		{
			Source.X += SourceMps * Dt;
			Listener.X += ListenerMps * Dt;
			Pitch = Track.Update(Dt, Source, Listener);
		}
		return Pitch;
	}

	void TestDoppler()
	{
		Check(std::fabs(VDS::DopplerPitch(34.3f) - 1.0f / 0.9f) < 1e-4f, "Doppler is c / (c - closing speed)");
		Check(VDS::DopplerPitch(200.0f) == 1.25f && VDS::DopplerPitch(-200.0f) == 0.8f, "Doppler stays within 0.8 to 1.25");

		VDS::DopplerTrack Coming;
		VDS::ListenPoint Car{ -100.0, 0.0, 0.0 };
		VDS::ListenPoint Ear;
		Check(std::fabs(RunDoppler(Coming, Car, Ear, 30.0, 0.0, 1.0f) - VDS::DopplerPitch(30.0f)) < 1e-3f, "An approaching car is higher");
		Car.X = 50.0;
		Coming.Reset();
		Check(std::fabs(RunDoppler(Coming, Car, Ear, 30.0, 0.0, 1.0f) - VDS::DopplerPitch(-30.0f)) < 1e-3f, "A receding car is lower");

		VDS::DopplerTrack Across;
		VDS::ListenPoint Passing{ 0.0, 20.0, 0.0 };
		VDS::ListenPoint Still;
		Check(std::fabs(RunDoppler(Across, Passing, Still, 30.0, 0.0, 1.0f / 60.0f * 2.0f) - 1.0f) < 0.005f, "A car passing at right angles is unchanged");

		VDS::DopplerTrack Together;
		VDS::ListenPoint Ahead{ 10.0, 0.0, 0.0 };
		VDS::ListenPoint Chasing;
		Check(std::fabs(RunDoppler(Together, Ahead, Chasing, 30.0, 30.0, 1.0f) - 1.0f) < 1e-3f, "Camera and car at one speed give no shift");

		VDS::DopplerTrack Cut;
		VDS::ListenPoint Far{ -100.0, 0.0, 0.0 };
		VDS::ListenPoint Camera;
		RunDoppler(Cut, Far, Camera, 0.0, 0.0, 0.5f);
		Camera.X = -90.0;
		Check(Cut.Update(1.0f / 60.0f, Far, Camera) == 1.0f, "A camera cut is not movement");
		Far.X = -20.0;
		Check(Cut.Update(1.0f / 60.0f, Far, Camera) == 1.0f, "A reset source is not movement");

		VDS::DopplerTrack Slowed;
		VDS::ListenPoint Car2{ -100.0, 0.0, 0.0 };
		VDS::ListenPoint Ear2;
		Check(std::fabs(RunDoppler(Slowed, Car2, Ear2, 30.0, 0.0, 1.0f, 0.2f) - VDS::DopplerPitch(30.0f)) < 1e-3f,
			"Slow motion does not change the shift");

		VDS::DopplerTrack Turned;
		VDS::ListenPoint Car3{ -100.0, 0.0, 0.0 };
		VDS::ListenPoint Ear3;
		RunDoppler(Turned, Car3, Ear3, 30.0, 0.0, 0.5f);
		const float Next = RunDoppler(Turned, Car3, Ear3, -30.0, 0.0, 1.0f / 60.0f);
		Check(Next < VDS::DopplerPitch(30.0f) && Next > 1.0f, "A change of pitch is smoothed");
		Check(Turned.Update(0.0f, Car3, Ear3) == Next, "No time, no change");
	}

	void TestVoiceClasses()
	{
		using VDS::LoopClass;
		const float Loud[4] = { 0.05f, 0.10f, 0.20f, 0.30f };
		const bool Held[4] = { false, false, false, false };
		const LoopClass Kinds[4] = { LoopClass::Crash, LoopClass::Engine, LoopClass::Engine, LoopClass::Road };
		bool Chosen[4];
		VDS::SelectLoopVoicesByClass(Loud, Held, Kinds, 4, 2, Chosen);
		Check(!Chosen[0] && !Chosen[1] && Chosen[2] && Chosen[3], "Road noise beats only quieter engines");

		const float Quiet[3] = { 0.01f, 0.10f, 0.30f };
		const LoopClass Mixed[3] = { LoopClass::Crash, LoopClass::Crash, LoopClass::Road };
		VDS::SelectLoopVoicesByClass(Quiet, Held, Mixed, 3, 2, Chosen);
		Check(Chosen[0] && Chosen[1] && !Chosen[2], "Road noise takes no voice from a crash noise");

		const float Same[2] = { 0.20f, 0.25f };
		const bool Has[2] = { true, false };
		const LoopClass Two[2] = { LoopClass::Engine, LoopClass::Road };
		VDS::SelectLoopVoicesByClass(Same, Has, Two, 2, 1, Chosen);
		Check(Chosen[0] && !Chosen[1], "An engine with a voice keeps it from road noise a little louder");

		Check(VDS::TrafficRoadVolume(50.0f) == 0.0f && VDS::TrafficRoadVolume(80.0f) > 0.1f, "Road noise starts above 50 km/h");
		Check(std::fabs(VDS::TrafficRoadVolume(110.0f) - 0.25f) < 1e-6f && VDS::TrafficRoadVolume(200.0f) == VDS::TrafficRoadVolume(110.0f),
			"Road noise reaches 0.25 at 110 km/h");
	}

	void TestAftermath()
	{
		Check(VDS::SteamHissVolume(0.0f) == 0.45f && VDS::SteamHissVolume(15.0f) == 0.45f, "Steam hisses at 0.45 for 15 s");
		Check(std::fabs(VDS::SteamHissVolume(17.5f) - 0.225f) < 1e-6f && VDS::SteamHissVolume(20.0f) == 0.0f, "Steam fades over 5 s");
		Check(VDS::HornPitch(3.0f, 6.0f, 2.0f) == 1.0f && std::fabs(VDS::HornPitch(6.0f, 6.0f, 2.0f) - std::pow(2.0f, -2.0f / 12.0f)) < 1e-5f,
			"The horn sags in its last second");

		VDS::HornRule Horns;
		VDS::HornBlast Blast;
		Check(!Horns.Accept(1.0, 11.9f, true, 0.0f, 0.5f, 0.5f, Blast), "A soft hit sticks no horn");
		Check(!Horns.Accept(1.0, 20.0f, false, 0.0f, 0.5f, 0.5f, Blast), "A hit from behind sticks no horn");
		Check(!Horns.Accept(1.0, 20.0f, true, 0.2f, 0.5f, 0.5f, Blast), "Four hits in five stick no horn");
		Check(Horns.Accept(1.0, 12.0f, true, 0.19f, 0.0f, 0.0f, Blast) && Blast.Seconds == 4.0f && Blast.SagSemitones == 2.0f,
			"A hard front hit can stick the horn");
		Check(!Horns.Accept(1.5, 30.0f, true, 0.0f, 0.5f, 0.5f, Blast), "Only one horn at a time");
		Check(!Horns.Accept(40.9, 30.0f, true, 0.0f, 0.5f, 0.5f, Blast), "Horns start at least 40 s apart");
		Check(Horns.Accept(41.0, 30.0f, true, 0.0f, 1.0f, 1.0f, Blast) && Blast.Seconds == 9.0f && Blast.SagSemitones == 3.0f,
			"After 40 s the next may stick");
		Horns.Reset();
		Check(Horns.Accept(42.0, 30.0f, true, 0.0f, 0.5f, 0.5f, Blast), "A reset forgets the last horn");

		VDS::MetalTicks Ticks;
		float Volume = 0.0f;
		Check(!Ticks.Update(1.0, 0.0f, 0.5f, Volume), "No hit, no ticks");
		Ticks.Arm();
		int Count = 0;
		double Last = -1.0;
		double Shortest = 100.0;
		double Longest = 0.0;
		double First = -1.0;
		double Final = 0.0;
		float FirstVolume = 0.0f;
		float LastVolume = 1.0f;
		bool bFalling = true;
		for (int i = 0; i < 60 * 40; ++i)
		{
			const double Now = i / 60.0;
			// Rolling for the first 3 s.
			if (Ticks.Update(Now, Now < 3.0 ? 30.0f : 1.0f, static_cast<float>((i % 7) / 6.0), Volume))
			{
				if (Last >= 0.0)
				{
					Shortest = Now - Last < Shortest ? Now - Last : Shortest;
					Longest = Now - Last > Longest ? Now - Last : Longest;
					bFalling = bFalling && Volume < LastVolume;
				}
				else
				{
					First = Now;
					FirstVolume = Volume;
				}
				Last = Now;
				Final = Now;
				LastVolume = Volume;
				++Count;
			}
		}
		Check(First >= 3.8 && Count >= 6, "Ticks begin once the car is at rest");
		Check(Shortest >= 0.79 && Longest <= 4.05, "Ticks are 0.8 to 4 s apart");
		Check(Final <= 28.05 && !Ticks.IsArmed(), "Ticks stop after 25 s");
		Check(bFalling && FirstVolume <= 0.3f && LastVolume > 0.0f, "Each tick is quieter than the one before");

		VDS::NearestPair Near;
		Check(Near.Claim(1.0, 10, 500.0f) && Near.Claim(1.0, 11, 900.0f), "Two cars may tick");
		Check(!Near.Claim(1.0, 12, 1000.0f), "A farther third may not");
		Check(Near.Claim(1.1, 12, 100.0f) && !Near.Claim(1.1, 11, 900.0f) && Near.Claim(1.1, 10, 500.0f), "A nearer one takes the farthest place");
		Check(Near.Claim(2.0, 11, 900.0f), "A place no longer claimed is free");
	}
}

namespace
{
	void TestWreckCurves()
	{
		Check(VDS::ScrapeSparkCount(0.0f) == 3 && VDS::ScrapeSparkCount(15.0f) == 3, "A slow scrape throws 3 sparks");
		Check(VDS::ScrapeSparkCount(100.0f) == 10 && VDS::ScrapeSparkCount(300.0f) == 10, "A fast scrape throws 10 sparks");
		Check(VDS::ScrapeSparkCount(57.5f) > 5 && VDS::ScrapeSparkCount(57.5f) < 8, "Sparks rise with speed");
		Check(VDS::ImpactSparkCount(4.0f, 2.0f) == 0, "A light bump throws no sparks");
		Check(VDS::ImpactSparkCount(19.0f, 2.0f) >= 1 && VDS::ImpactSparkCount(19.0f, 2.0f) <= 5, "A square hit throws a few");
		Check(VDS::ImpactSparkCount(5.0f, 25.0f) > 2 * VDS::ImpactSparkCount(19.0f, 2.0f), "A fast slide throws more than a square hit");
		Check(VDS::ImpactSparkCount(100.0f, 100.0f) == 18 && VDS::ImpactSparkCount(-5.0f, -5.0f) == 0, "Impact sparks keep to their limits");

		const VDS::WreckSmoke Fresh = VDS::WreckSmokeAt(20.0f);
		Check(Fresh.Rate == 1.0f && Fresh.Size == 1.0f && Fresh.Opacity == 1.0f, "A wreck smokes in full for 20 s");
		const VDS::WreckSmoke Half = VDS::WreckSmokeAt(40.0f);
		Check(std::fabs(Half.Rate - 0.75f) < 1e-6f && std::fabs(Half.Size - 0.8f) < 1e-6f && std::fabs(Half.Opacity - 0.8f) < 1e-6f,
			"It eases between 20 and 60 s");
		const VDS::WreckSmoke Old = VDS::WreckSmokeAt(60.0f);
		const VDS::WreckSmoke Older = VDS::WreckSmokeAt(1000.0f);
		Check(std::fabs(Old.Rate - 0.5f) < 1e-6f && std::fabs(Old.Size - 0.6f) < 1e-6f && std::fabs(Old.Opacity - 0.6f) < 1e-6f,
			"At 60 s it is half as often, smaller and thinner");
		Check(Older.Rate == Old.Rate && Older.Size == Old.Size && Older.Opacity == Old.Opacity, "And then stays so");

		Check(VDS::SpeedFovDegrees(0.0f) == 0.0f && VDS::SpeedFovDegrees(60.0f) == 0.0f, "The view is unchanged up to 60 km/h");
		Check(std::fabs(VDS::SpeedFovDegrees(120.0f) - 3.0f) < 1e-6f, "It widens with speed");
		Check(VDS::SpeedFovDegrees(180.0f) == 6.0f && VDS::SpeedFovDegrees(250.0f) == 6.0f, "By 6 degrees from 180 km/h");
	}
}

/** A MusicDirector fed at a steady frame rate. */
struct MusicRig
{
	VDS::MusicDirector Director;
	VDS::MusicInput In;
	VDS::MusicOutput Out;
	float Fps = 60.0f;

	explicit MusicRig(float InFps, VDS::MusicScreen Screen = VDS::MusicScreen::Driving) : Fps(InFps)
	{
		In.RealSeconds = 1.0f / Fps;
		In.Screen = Screen;
		Run(2.0f);
	}
	void Step() { Out = Director.Update(In); In.bHit = false; }
	void Run(float Seconds)
	{
		for (int i = static_cast<int>(Seconds * Fps + 0.5f); i > 0; --i) Step();
	}
	void Hit(float Strength) { In.bHit = true; In.HitStrength = Strength; Step(); }
	/** The road ahead, looked at every frame from now on. */
	void Ahead(float Seconds, float ClosingMps) { In.bNewCheck = true; In.SecondsToImpact = Seconds; In.ClosingMps = ClosingMps; }
	void Clear() { Ahead(-1.0f, 0.0f); }
};

bool Near(float A, float B, float Tolerance = 0.001f) { return std::fabs(A - B) <= Tolerance; }

void TestMusic(float Fps, const char* Rate)
{
	using VDS::MusicScreen;
	const std::string At = std::string(" at ") + Rate;
	auto Is = [&At](bool Condition, const char* Name) { Check(Condition, (std::string(Name) + At).c_str()); };
	// Within one frame's glide.
	const float Slack = 0.03f;

	{
		MusicRig Menu(Fps, MusicScreen::Menu), Drive(Fps), Results(Fps, MusicScreen::Results);
		Is(Near(Menu.Out.MusicGain, 1.0f) && Near(Results.Out.MusicGain, 1.0f), "Music is full in menu and results");
		Is(Near(Drive.Out.MusicGain, 0.55f) && Near(Drive.Out.LoopGain, 1.0f), "Music is 0.55 driving");
		Drive.In.bPaused = true;
		Drive.Run(0.4f);
		Is(Near(Drive.Out.MusicGain, 0.55f * 0.675f, Slack), "Pause glides over 0.8 s");
		Drive.Run(0.4f);
		Drive.Step();
		Is(Near(Drive.Out.MusicGain, 0.55f * 0.35f), "Paused music is 0.35 of itself");
	}
	{
		MusicRig Rig(Fps);
		Rig.Ahead(0.6f, 20.0f);
		Rig.Step();
		Is(Near(Rig.Out.LoopGain, 1.0f), "One check does not hush");
		Rig.Step();
		Rig.Run(0.15f);
		Is(Near(Rig.Out.MusicGain, 0.0f) && Near(Rig.Out.LoopGain, 0.3f), "Hush in 0.15 s");
		Rig.Clear();
		Rig.Run(0.9f);
		Is(Near(Rig.Out.LoopGain, 0.3f), "Hush holds without a hit");
		Rig.Run(0.25f + 0.3f);
		Is(Near(Rig.Out.LoopGain, 1.0f) && Rig.Out.MusicGain < 0.3f, "Loops come back in 0.3 s after 1.2 s without a hit");
		Rig.Run(1.2f);
		Is(Near(Rig.Out.MusicGain, 0.55f), "Music comes back in 1.5 s");
		Rig.Ahead(0.5f, 20.0f);
		Rig.Run(3.0f);
		Is(Near(Rig.Out.LoopGain, 1.0f), "No new hush for 6 s");
		Rig.Run(2.0f);
		Is(Rig.Out.LoopGain < 1.0f, "Hush again after 6 s");
	}
	{
		MusicRig Rig(Fps);
		Rig.Ahead(0.5f, 20.0f);
		Rig.Run(0.4f);
		Rig.Hit(1.0f);
		// Still closing while the cars crush.
		Rig.Ahead(0.0f, 20.0f);
		Rig.Run(0.2f);
		Rig.Clear();
		Rig.Run(0.3f);
		Is(Near(Rig.Out.LoopGain, 1.0f), "The crush after a hit does not hush again");
		Rig.Run(2.0f);
		Rig.Ahead(0.5f, 20.0f);
		Rig.Run(0.4f);
		Is(Near(Rig.Out.LoopGain, 0.3f), "The next impact of a pile-up is hushed too");
	}
	{
		const float Cases[][2] = { { 0.8f, 20.0f }, { 0.5f, 11.0f }, { -1.0f, 20.0f }, { 1e30f, 1e30f }, { NAN, NAN } };
		bool bQuiet = true;
		for (const auto& Case : Cases)
		{
			MusicRig Rig(Fps);
			Rig.Ahead(Case[0], Case[1]);
			Rig.Run(0.5f);
			bQuiet = bQuiet && Near(Rig.Out.LoopGain, 1.0f);
		}
		Is(bQuiet, "Far, slow, absent or nonsense impacts do not hush");
		MusicRig Menu(Fps, MusicScreen::Menu);
		Menu.Ahead(0.5f, 20.0f);
		Menu.Run(0.5f);
		Is(Near(Menu.Out.LoopGain, 1.0f), "No hush off the road");
		MusicRig Edge(Fps);
		Edge.Ahead(0.0f, 12.0f);
		Edge.Run(0.5f);
		Is(Near(Edge.Out.LoopGain, 0.3f), "Hush at the edges of its range");
	}
	{
		MusicRig Rig(Fps);
		Rig.Ahead(0.5f, 20.0f);
		Rig.Run(0.5f);
		Rig.Clear();
		Rig.Hit(0.8f);
		Rig.Run(0.05f);
		Is(Near(Rig.Out.MusicGain, 0.0f) && Near(Rig.Out.LoopGain, 1.0f), "A crash ends the hush at once and keeps the music out");
		MusicRig Cut(Fps);
		Cut.Hit(0.25f);
		Cut.Run(0.05f);
		Is(Near(Cut.Out.MusicGain, 0.0f) && Near(Cut.Out.LoopGain, 1.0f), "A crash cuts the music in 0.05 s and leaves the loops");
		Cut.Run(3.0f);
		Cut.Hit(1.0f);
		Cut.Run(3.9f);
		Is(Near(Cut.Out.MusicGain, 0.0f), "Music stays out until 4 s without a crash");
		Cut.Run(2.1f);
		Is(Near(Cut.Out.MusicGain, 0.275f, Slack), "Music returns over 4 s");
		Cut.Run(2.1f);
		Is(Near(Cut.Out.MusicGain, 0.55f), "Music is back");
		MusicRig Light(Fps);
		Light.Hit(0.2f);
		Light.Run(0.2f);
		Is(Near(Light.Out.MusicGain, 0.55f), "A light hit leaves the music");
		Light.Ahead(0.5f, 20.0f);
		Light.Run(0.3f);
		Light.Clear();
		Light.Hit(0.1f);
		Light.Run(0.3f);
		Is(Near(Light.Out.LoopGain, 1.0f), "Any hit ends the hush");
		Light.Run(3.0f);
		Is(Near(Light.Out.MusicGain, 0.0f), "and counts as the crash, however light");
	}
	{
		MusicRig Rig(Fps, MusicScreen::Menu);
		Rig.In.Screen = MusicScreen::Driving;
		Rig.Run(0.3f);
		Is(Rig.Out.List == MusicScreen::Menu && Rig.Out.MusicGain < 0.6f && Rig.Out.MusicGain > 0.2f, "Old track fades out");
		bool bResumed = true;
		while (Rig.Out.List == MusicScreen::Menu) { Rig.Step(); bResumed = Rig.Out.bResume; }
		Is(!bResumed, "A list not heard before starts afresh");
		Rig.Run(0.3f);
		Is(Near(Rig.Out.MusicGain, 0.275f, Slack), "New track fades in over 0.6 s");
		Rig.Run(5.0f);
		Rig.In.Screen = MusicScreen::Menu;
		while (Rig.Out.List == MusicScreen::Driving) Rig.Step();
		Is(Rig.Out.bResume, "Back within 30 s resumes");
		Rig.Run(31.0f);
		Rig.In.Screen = MusicScreen::Driving;
		while (Rig.Out.List == MusicScreen::Menu) Rig.Step();
		Is(!Rig.Out.bResume, "Back after 30 s starts afresh");
	}
	{
		MusicRig Rig(Fps);
		Rig.Hit(1.0f);
		Rig.Run(0.5f);
		Rig.In.Screen = MusicScreen::Results;
		Rig.Run(0.95f);
		Is(Near(Rig.Out.MusicGain, 0.0f) && Rig.Out.List == MusicScreen::Driving, "Results music waits 1 s after a crash");
		Rig.Run(0.1f);
		Is(Rig.Out.List == MusicScreen::Results, "Results music starts within the crash's quiet");
		Rig.Run(0.8f);
		Is(Near(Rig.Out.MusicGain, 1.0f), "Results music reaches full level");
	}
	{
		MusicRig Rig(Fps);
		Rig.In.RealSeconds = 1e30f;
		Rig.Step();
		Rig.In.RealSeconds = NAN;
		Rig.Step();
		Rig.In.RealSeconds = 0.0f;
		Rig.Step();
		Is(Near(Rig.Out.MusicGain, 0.55f) && Near(Rig.Out.LoopGain, 1.0f), "Huge, zero and nonsense frame times are harmless");
		Rig.In.RealSeconds = 5.0f;
		Rig.In.bPaused = true;
		Rig.Step();
		Is(Near(Rig.Out.MusicGain, 0.55f * (1.0f - 0.65f / 8.0f)), "A long frame counts as 0.1 s");
	}
}

/** A car on a flat road. Its path follows its heading a little late, as tyres slip. Metres, seconds, radians. */
struct SimCar
{
	float X = 0.0f, Y = 0.0f, Heading = 0.0f, Course = 0.0f, Speed = 0.0f;
	float HalfLength = 2.3f, HalfWidth = 0.95f;
	/** Small corrections: the heading swings by this much either way. */
	float Wander = 0.0f, WanderPeriod = 2.0f, WanderPhase = 0.0f;
	/** A lane change: this far to the left, from this time and for this long. */
	float Shift = 0.0f, ShiftAt = 0.0f, ShiftFor = 1.0f;
	/** Braking, from this time on. */
	float Brake = 0.0f, BrakeAt = 0.0f;
	float YawRate = 0.0f;

	void Step(float Time, float Dt)
	{
		constexpr float TwoPi = 6.2831853f;
		YawRate = Wander * TwoPi / WanderPeriod * std::cos(TwoPi * Time / WanderPeriod + WanderPhase);
		const float Into = (Time - ShiftAt) / ShiftFor;
		if (Into > 0.0f && Into < 1.0f && Speed > 1.0f)
		{
			YawRate += TwoPi * Shift / (ShiftFor * ShiftFor) * std::sin(TwoPi * Into) / Speed;
		}
		if (Time >= BrakeAt)
		{
			Speed = std::fmax(Speed - Brake * Dt, 0.0f);
		}
		Heading += YawRate * Dt;
		Course += (Heading - Course) * std::fmin(Dt / 0.15f, 1.0f);
		X += Speed * std::cos(Course) * Dt;
		Y += Speed * std::sin(Course) * Dt;
	}

	VDS::ImpactBody Body() const
	{
		VDS::ImpactBody Out;
		Out.Centre = VDS::Vec3(X, Y, 0.0f);
		Out.Half = VDS::Vec3(HalfLength, HalfWidth, 0.7f);
		Out.ForwardX = std::cos(Heading);
		Out.ForwardY = std::sin(Heading);
		Out.Velocity = VDS::Vec3(Speed * std::cos(Course), Speed * std::sin(Course), 0.0f);
		Out.YawRate = YawRate;
		return Out;
	}
};

/** The widest gap between two cars along any of their sides, negative once they touch, and how fast it closes. */
float GapBetween(const SimCar& A, const SimCar& B, float& OutClosingMps)
{
	float Widest = -1.0e9f;
	for (int i = 0; i < 4; ++i)
	{
		const float Angle = (i < 2 ? A.Heading : B.Heading) + (i % 2 == 0 ? 0.0f : 1.5707963f);
		auto Reach = [Angle](const SimCar& Car)
		{
			return Car.HalfLength * std::fabs(std::cos(Angle - Car.Heading)) + Car.HalfWidth * std::fabs(std::sin(Angle - Car.Heading));
		};
		const float Along = (B.X - A.X) * std::cos(Angle) + (B.Y - A.Y) * std::sin(Angle);
		const float Gap = std::fabs(Along) - Reach(A) - Reach(B);
		if (Gap > Widest)
		{
			Widest = Gap;
			const float Rate = B.Speed * std::cos(B.Course - Angle) - A.Speed * std::cos(A.Course - Angle);
			OutClosingMps = Along > 0.0f ? -Rate : Rate;
		}
	}
	return Widest;
}

/** What came of the runs of one kind of meeting. */
struct MeetingTally
{
	/** Hits closing at 12 m/s or more, and those with the hush fully down in time. */
	int Hits = 0, Ready = 0;
	/** Misses by 1.5 to 4 m and by 0.3 to 1.5 m, and the false hushes of each. */
	int Wide = 0, WideHushed = 0, Close = 0, CloseHushed = 0;

	void Add(const MeetingTally& O)
	{
		Hits += O.Hits; Ready += O.Ready; Wide += O.Wide; WideHushed += O.WideHushed; Close += O.Close; CloseHushed += O.CloseHushed;
	}
	static float Share(int Part, int Whole) { return Whole > 0 ? 100.0f * static_cast<float>(Part) / static_cast<float>(Whole) : 0.0f; }
	void Print(const char* Name) const
	{
		std::printf("  %-34s hits %5d, hush down %5.1f%% | misses 1.5-4 m %5d, false %5.1f%% | 0.3-1.5 m %5d, false %5.1f%%\n", Name, Hits,
			static_cast<double>(Share(Ready, Hits)), Wide, static_cast<double>(Share(WideHushed, Wide)), Close,
			static_cast<double>(Share(CloseHushed, Close)));
	}
};

void Meet(SimCar Player, SimCar Other, float Fps, float FirstCheck, MeetingTally& Tally)
{
	MusicRig Rig(Fps);
	float CheckLeft = FirstCheck;
	float Nearest = 1.0e9f;
	float Lowest = 1.0f;
	constexpr int Fine = 4;
	for (int Frame = 0; Frame < static_cast<int>(8.0f * Fps); ++Frame)
	{
		CheckLeft -= 1.0f / Fps;
		Rig.Clear();
		Rig.In.bNewCheck = CheckLeft <= 0.0f;
		if (Rig.In.bNewCheck)
		{
			CheckLeft = std::fmax(CheckLeft + 0.05f, 0.0f);
			float Seconds = 0.0f;
			float Closing = 0.0f;
			if (Player.Speed > 12.0f && VDS::PredictImpact(Player.Body(), Other.Body(), VDS::ImpactAheadSeconds, Seconds, Closing))
			{
				Rig.In.SecondsToImpact = Seconds;
				Rig.In.ClosingMps = Closing;
			}
		}
		Rig.Step();
		Lowest = std::fmin(Lowest, Rig.Out.LoopGain);
		for (int i = 0; i < Fine; ++i)
		{
			const float Dt = 1.0f / (Fps * Fine);
			const float Time = (static_cast<float>(Frame) + static_cast<float>(i) / Fine) / Fps;
			Player.Step(Time, Dt);
			Other.Step(Time, Dt);
			float Closing = 0.0f;
			const float Gap = GapBetween(Player, Other, Closing);
			Nearest = std::fmin(Nearest, Gap);
			if (Gap <= 0.0f)
			{
				if (Closing >= VDS::HushClosingMps && Player.Speed > 12.0f)
				{
					++Tally.Hits;
					Tally.Ready += Near(Rig.Out.LoopGain, 0.3f) ? 1 : 0;
				}
				return;
			}
		}
	}
	const bool bHushed = Lowest < 1.0f;
	if (Nearest >= 1.5f && Nearest < 4.0f)
	{
		++Tally.Wide;
		Tally.WideHushed += bHushed ? 1 : 0;
	}
	else if (Nearest >= 0.3f && Nearest < 1.5f)
	{
		++Tally.Close;
		Tally.CloseHushed += bHushed ? 1 : 0;
	}
}

/** The player's car against others, met in every way the road offers, some thousands of times. */
void TestMeetings()
{
	unsigned State = 7;
	auto Roll = [&State](float Low, float High)
	{
		State = State * 1664525u + 1013904223u;
		return Low + (High - Low) * static_cast<float>(State >> 16) / 65535.0f;
	};
	constexpr float Pi = 3.1415927f;
	constexpr float Lane = 3.6f;
	// Any car holding its lane is never quite straight.
	auto Hold = [&Roll](SimCar& Car, float Degrees)
	{
		Car.Wander = Roll(0.0f, Degrees) * Pi / 180.0f;
		Car.WanderPeriod = Roll(1.0f, 3.0f);
		Car.WanderPhase = Roll(0.0f, 2.0f * Pi);
	};
	const float Rates[3] = { 20.0f, 60.0f, 144.0f };
	const char* const Names[] = { "Crossing", "Crossing, the other brakes", "Oncoming, next lane", "Oncoming, one changes lane", "Oncoming, head on",
		"Slower car ahead", "Braking car ahead", "Overtaking", "Wall at an angle (as a body, not by the game's own sweep)" };
	constexpr int Kinds = 9;
	MeetingTally All;
	MeetingTally Each[Kinds];
	for (int Kind = 0; Kind < Kinds; ++Kind)
	{
		for (int Run = 0; Run < 3000; ++Run)
		{
			SimCar Player;
			SimCar Other;
			Player.Speed = Roll(14.0f, 45.0f);
			Other.Speed = Roll(8.0f, 35.0f);
			if (Roll(0.0f, 1.0f) < 0.25f)
			{
				Other.HalfLength = 6.0f;
				Other.HalfWidth = 1.25f;
			}
			Hold(Player, 1.0f);
			Hold(Other, 1.0f);
			const float MeetAt = Roll(2.0f, 3.0f);
			if (Kind <= 1)
			{
				// Each as far from the junction as it goes by then, and the other sooner or later by up to its length and 5 m.
				const float Angle = (Roll(0.0f, 1.0f) < 0.5f ? 1.0f : -1.0f) * Roll(60.0f, 120.0f) * Pi / 180.0f;
				const float Early = Roll(-1.0f, 1.0f) * (Other.HalfLength + 2.0f * Player.HalfLength + 5.0f);
				Player.X = -Player.Speed * MeetAt;
				Other.Heading = Angle;
				Other.X = -(Other.Speed * MeetAt + Early) * std::cos(Angle);
				Other.Y = -(Other.Speed * MeetAt + Early) * std::sin(Angle);
				if (Kind == 1)
				{
					Other.Brake = Roll(2.0f, 8.0f);
					Other.BrakeAt = MeetAt - Roll(0.0f, 1.5f);
				}
			}
			else if (Kind <= 4)
			{
				Other.Heading = Pi;
				Other.X = (Player.Speed + Other.Speed) * MeetAt;
				Other.Y = Kind == 4 ? Roll(-1.8f, 1.8f) : Lane;
				if (Kind == 2)
				{
					Hold(Player, 2.5f);
					Hold(Other, 2.5f);
				}
				else if (Kind == 3)
				{
					// Out of the way, into the next lane over, or across.
					SimCar& Mover = Roll(0.0f, 1.0f) < 0.5f ? Player : Other;
					const float From = Lane * std::floor(Roll(0.0f, 3.0f));
					Other.Y = From;
					const float To = Roll(0.0f, 1.0f) < 0.5f ? 1.0f : -1.0f;
					Mover.Shift = Lane * To;
					Mover.ShiftFor = Roll(1.5f, 3.5f);
					Mover.ShiftAt = MeetAt - Roll(0.0f, 3.5f);
				}
			}
			else if (Kind <= 7)
			{
				Other.Speed = Player.Speed - Roll(13.0f, 30.0f);
				Other.Speed = std::fmax(Other.Speed, 0.0f);
				Other.Y = Roll(-1.5f, 1.5f);
				Other.X = (Player.Speed - Other.Speed) * MeetAt + Player.HalfLength + Other.HalfLength;
				if (Kind == 6)
				{
					Other.Speed = Player.Speed;
					Other.X = Roll(18.0f, 45.0f);
					Other.Brake = Roll(5.0f, 9.0f);
				}
				else if (Kind == 7)
				{
					Other.Y = Roll(-0.5f, 0.5f);
					Player.Shift = Lane * (Roll(0.0f, 1.0f) < 0.5f ? 1.0f : -1.0f);
					Player.ShiftFor = Roll(1.5f, 3.0f);
					Player.ShiftAt = MeetAt - Player.ShiftFor * Roll(0.5f, 1.2f);
				}
			}
			else
			{
				// From square on down to 30 degrees, and some end short of the car's path.
				Other.Speed = 0.0f;
				Other.Wander = 0.0f;
				Other.HalfLength = 5.0f;
				Other.HalfWidth = 0.2f;
				Other.Heading = Roll(30.0f, 150.0f) * Pi / 180.0f;
				Other.X = Player.Speed * MeetAt;
				Other.Y = Roll(-9.0f, 9.0f);
			}
			// Off to one side by as much as it will swing to the other, so that it keeps to its lane.
			for (SimCar* Car : { &Player, &Other })
			{
				Car->Course = Car->Heading;
				Car->Heading += Car->Wander * std::sin(Car->WanderPhase);
			}
			Meet(Player, Other, Rates[Run % 3], Roll(0.0f, 0.05f), Each[Kind]);
		}
	}
	std::printf("Meetings:\n");
	for (int Kind = 0; Kind < Kinds; ++Kind)
	{
		Each[Kind].Print(Names[Kind]);
		All.Add(Each[Kind]);
	}
	All.Print("All");

	bool bReady = true;
	bool bQuiet = true;
	for (const MeetingTally& Tally : Each)
	{
		// Clipping the car being overtaken is settled too late for more.
		bReady = bReady && (Tally.Hits == 0 || MeetingTally::Share(Tally.Ready, Tally.Hits) >= (&Tally == &Each[7] ? 80.0f : 90.0f));
		bQuiet = bQuiet && MeetingTally::Share(Tally.WideHushed, Tally.Wide) < 2.0f && MeetingTally::Share(Tally.CloseHushed, Tally.Close) < 5.0f;
	}
	Check(All.Hits > 10000 && All.Wide > 4000 && All.Close > 3000, "The meetings are of every outcome");
	Check(MeetingTally::Share(All.Ready, All.Hits) >= 95.0f, "The hush is fully down in 95% of hits");
	Check(bReady, "and in 90% of every kind but overtaking, which has 80%");
	Check(bQuiet, "Under 2% of misses by 1.5 m and under 5% of closer ones hush, of every kind");
}

/** One prediction of two cars, each given as it is now. */
bool Predict(const SimCar& A, const SimCar& B, float& OutSeconds, float& OutClosingMps, float Height = 0.0f)
{
	VDS::ImpactBody Other = B.Body();
	Other.Centre.z = Height;
	return VDS::PredictImpact(A.Body(), Other, VDS::ImpactAheadSeconds, OutSeconds, OutClosingMps);
}

void TestPrediction()
{
	float Seconds = 0.0f;
	float Closing = 0.0f;
	SimCar Car;
	Car.Speed = 20.0f;
	SimCar Crossing;
	Crossing.Heading = Crossing.Course = 1.5707963f;
	Crossing.Speed = 15.0f;
	Crossing.X = 2.3f + 10.0f + 0.95f;
	Crossing.Y = -7.5f;
	Check(Predict(Car, Crossing, Seconds, Closing) && Near(Seconds, 0.505f, 0.002f) && Near(Closing, 20.0f, 0.01f),
		"A car that will be in the way by then is met, side on");
	Crossing.Y = 0.0f;
	Check(!Predict(Car, Crossing, Seconds, Closing), "One in the way now, and gone by then, is not");
	Crossing.X = 1.0f;
	Crossing.Y = -2.3f - 0.95f - 6.0f;
	Check(!Predict(Car, Crossing, Seconds, Closing), "One that the car is past by then is not");
	Car.Speed = 13.0f;
	Crossing.X = 6.5f;
	Crossing.Speed = 15.0f;
	Check(Predict(Car, Crossing, Seconds, Closing) && Near(Closing, 15.0f, 0.01f), "One that strikes the car's side closes at its own speed");

	SimCar Ahead;
	Ahead.X = 12.0f;
	Ahead.Speed = 0.0f;
	Car.Speed = 20.0f;
	Check(Predict(Car, Ahead, Seconds, Closing) && !Predict(Car, Ahead, Seconds, Closing, 3.0f), "One overhead is not met");
	Ahead.X = 20.0f;
	Check(!Predict(Car, Ahead, Seconds, Closing), "One more than 0.75 s off is not");
	Ahead.X = 16.0f;
	Ahead.Y = 1.7f;
	Check(!Predict(Car, Ahead, Seconds, Closing), "A graze far off is not counted yet");
	Ahead.X = 6.0f;
	Check(Predict(Car, Ahead, Seconds, Closing), "but it is from near by");
	Ahead.X = 16.0f;
	Ahead.Y = 0.9f;
	const bool bStraight = Predict(Car, Ahead, Seconds, Closing);
	Car.YawRate = -0.45f;
	Check(bStraight && !Predict(Car, Ahead, Seconds, Closing), "A car turning away from it does not meet it");
	Car.YawRate = NAN;
	Predict(Car, Ahead, Seconds, Closing);
	Car.Speed = NAN;
	Check(!Predict(Car, Ahead, Seconds, Closing), "Nonsense is met by nothing");
}

int main()
{
	std::cout << "=== Crash feedback core tests ===\n";
	TestImpactGate();
	TestImpactGateAtFrameRates();
	TestImpactGateWithHeavyNoise();
	TestLoopVoiceChoice();
	TestDebrisChoice();
	TestGroanAndDip();
	TestFarEffects();
	TestFarCrash();
	TestGovernor();
	TestGovernorLimitsAndHitches();
	TestWind();
	TestPlan();
	TestVoiceBudget();
	TestEngine();
	TestShake();
	TestDoppler();
	TestVoiceClasses();
	TestAftermath();
	TestWreckCurves();
	TestMusic(20.0f, "20 fps");
	TestMusic(60.0f, "60 fps");
	TestMusic(144.0f, "144 fps");
	TestPrediction();
	TestMeetings();
	std::cout << "\nSummary: " << gPassed << " passed, " << gFailed << " failed.\n";
	return (gFailed == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
