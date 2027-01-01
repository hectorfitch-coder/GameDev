// Unit tests for the crash sound and feel core (zero Unreal Engine dependencies).
#include "Core/CrashFeedback.h"

#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <iostream>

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
	std::cout << "\nSummary: " << gPassed << " passed, " << gFailed << " failed.\n";
	return (gFailed == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
