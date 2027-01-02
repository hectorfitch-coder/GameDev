#include "Core/CrashFeedback.h"

#include <cmath>

namespace VDS
{
	namespace
	{
		// Names carry a prefix because unity builds put this file in one translation unit with the other core files.
		constexpr float FeedbackHalfPi = 1.57079633f;
		constexpr int FeedbackGears = 6;
		constexpr float FeedbackCarTopKmh[FeedbackGears] = { 35.0f, 60.0f, 90.0f, 120.0f, 160.0f, 200.0f };
		constexpr float FeedbackHeavyTopKmh[FeedbackGears] = { 15.0f, 26.0f, 40.0f, 56.0f, 76.0f, 100.0f };

		/** Boxes that overlap by less than this only graze. */
		constexpr float ImpactGrazeM = 0.1f;
		/** How hard cars may yet steer or brake out of an impact, beyond what they do now. Raising it means fewer false hushes and more late ones. */
		constexpr float ImpactSwerveMps2 = 2.0f;
		/** The hardest that tyres can turn a car. */
		constexpr float ImpactGripMps2 = 9.0f;

		float FeedbackClamp(float Value, float Low, float High)
		{
			return Value < Low ? Low : (Value > High ? High : Value);
		}

		/** NaN and negative values count as nothing. */
		float FeedbackPositive(float Value)
		{
			return Value > 0.0f ? Value : 0.0f;
		}

		float FeedbackNoise(int64_t Cell, int Channel)
		{
			uint32_t H = static_cast<uint32_t>(Cell) * 374761393u + static_cast<uint32_t>(Channel) * 668265263u;
			H = (H ^ (H >> 13)) * 1274126177u;
			H ^= H >> 16;
			return static_cast<float>(H & 0xFFFFu) / 32767.5f - 1.0f;
		}
	}

	CrashTier TierOf(float DeltaVMps)
	{
		if (DeltaVMps >= 12.0f)
		{
			return CrashTier::Heavy;
		}
		return DeltaVMps >= 5.0f ? CrashTier::Medium : CrashTier::Light;
	}

	CrashMix PlanCrash(float DeltaVMps)
	{
		const float V = FeedbackClamp(FeedbackPositive(DeltaVMps), 0.0f, 1000.0f);
		CrashMix Mix;
		Mix.Tier = TierOf(V);

		auto Add = [&Mix](CrashLayerKind Kind, float Volume, float DelaySeconds)
		{
			CrashLayer& Added = Mix.Layers[Mix.Count++];
			Added.Kind = Kind;
			Added.Volume = Volume;
			Added.DelaySeconds = DelaySeconds;
		};

		// Continuous across the tiers, so a harder hit is never quieter.
		// The Light recording is 1 dB louder than the Medium one, so its volume stops short of Medium's 0.60
		// by that much.
		float Body = FeedbackClamp(0.25f + 0.07f * V, 0.0f, 0.534f);
		if (V >= 12.0f)
		{
			Body = 0.84f + 0.02f * (V - 12.0f);
		}
		else if (V >= 5.0f)
		{
			Body = 0.60f + 0.24f * (V - 5.0f) / 7.0f;
		}
		Add(CrashLayerKind::Body, FeedbackClamp(Body, 0.0f, 1.15f), 0.0f);

		if (V >= 4.0f)
		{
			Add(CrashLayerKind::Crunch, FeedbackClamp(0.35f + 0.05f * (V - 4.0f), 0.0f, 1.0f), 0.0f);
		}
		if (V >= 8.0f)
		{
			Add(CrashLayerKind::DebrisTail, FeedbackClamp(0.35f + 0.04f * (V - 8.0f), 0.0f, 0.9f),
				FeedbackClamp(0.12f + 0.015f * (V - 8.0f), 0.12f, 0.30f));
		}
		if (V >= 14.0f)
		{
			Add(CrashLayerKind::LowBoom, FeedbackClamp(0.5f + 0.05f * (V - 14.0f), 0.0f, 1.2f), 0.0f);
		}
		return Mix;
	}

	namespace
	{
		/** Chooses up to Voices more of those not yet chosen that May lets through. */
		template <typename FMay>
		void FeedbackChooseVoices(const float* Loudness, const bool* bHasVoice, int Count, int Voices, bool* bOutChosen, FMay May)
		{
			for (int Voice = 0; Voice < Voices; ++Voice)
			{
				int Best = -1;
				float BestScore = 0.0f;
				for (int i = 0; i < Count; ++i)
				{
					if (bOutChosen[i] || !May(i))
					{
						continue;
					}
					const float Score = bHasVoice[i] ? 1.4f * Loudness[i] : Loudness[i];
					// At exactly 1.4 times as loud, the newcomer wins.
					if (Best < 0 || Score > BestScore || (Score == BestScore && bHasVoice[Best] && !bHasVoice[i]))
					{
						Best = i;
						BestScore = Score;
					}
				}
				if (Best < 0)
				{
					return;
				}
				bOutChosen[Best] = true;
			}
		}
	}

	void SelectLoopVoices(const float* Loudness, const bool* bHasVoice, int Count, int Voices, bool* bOutChosen)
	{
		for (int i = 0; i < Count; ++i)
		{
			bOutChosen[i] = false;
		}
		FeedbackChooseVoices(Loudness, bHasVoice, Count, Voices, bOutChosen, [](int) { return true; });
	}

	void SelectLoopVoicesByClass(const float* Loudness, const bool* bHasVoice, const LoopClass* Classes,
		int Count, int Voices, bool* bOutChosen)
	{
		for (int i = 0; i < Count; ++i)
		{
			bOutChosen[i] = false;
		}
		FeedbackChooseVoices(Loudness, bHasVoice, Count, Voices, bOutChosen, [Classes](int i) { return Classes[i] != LoopClass::Road; });
		int Left = Voices;
		for (int i = 0; i < Count; ++i)
		{
			if (bOutChosen[i] && Classes[i] == LoopClass::Crash)
			{
				--Left;
			}
			else
			{
				bOutChosen[i] = false;
			}
		}
		FeedbackChooseVoices(Loudness, bHasVoice, Count, Left, bOutChosen, [Classes](int i) { return Classes[i] != LoopClass::Crash; });
	}

	float TrafficRoadVolume(float SpeedKmh)
	{
		if (!(SpeedKmh > 50.0f))
		{
			return 0.0f;
		}
		return 0.25f * FeedbackClamp((SpeedKmh - 50.0f) / 60.0f, 0.0f, 1.0f);
	}

	float DopplerPitch(float ClosingMps)
	{
		constexpr float SpeedOfSound = 343.0f;
		const float Closing = FeedbackClamp(ClosingMps, -300.0f, 300.0f);
		return FeedbackClamp(SpeedOfSound / (SpeedOfSound - Closing), 0.8f, 1.25f);
	}

	float DopplerTrack::Update(float Dt, const ListenPoint& Source, const ListenPoint& Listener)
	{
		if (!(Dt > 0.0f))
		{
			return Smoothed;
		}
		if (bPlaced)
		{
			// A camera cut or a reset is not movement.
			const double Furthest = 120.0 * Dt;
			auto Moved = [Furthest](const ListenPoint& From, const ListenPoint& To)
			{
				ListenPoint Step{ To.X - From.X, To.Y - From.Y, To.Z - From.Z };
				if (Step.X * Step.X + Step.Y * Step.Y + Step.Z * Step.Z > Furthest * Furthest)
				{
					Step = ListenPoint{};
				}
				return Step;
			};
			const ListenPoint SourceStep = Moved(LastSource, Source);
			const ListenPoint ListenerStep = Moved(LastListener, Listener);
			const double X = Source.X - Listener.X;
			const double Y = Source.Y - Listener.Y;
			const double Z = Source.Z - Listener.Z;
			const double WasX = X - SourceStep.X + ListenerStep.X;
			const double WasY = Y - SourceStep.Y + ListenerStep.Y;
			const double WasZ = Z - SourceStep.Z + ListenerStep.Z;
			const double Closing = (std::sqrt(WasX * WasX + WasY * WasY + WasZ * WasZ) - std::sqrt(X * X + Y * Y + Z * Z)) / Dt;
			const float Target = DopplerPitch(static_cast<float>(Closing));
			// The first reading is taken as it is, so that a car already passing does not slide up to its pitch.
			Smoothed = bMeasured ? Smoothed + (Target - Smoothed) * FeedbackClamp(Dt / 0.1f, 0.0f, 1.0f) : Target;
			bMeasured = true;
		}
		LastSource = Source;
		LastListener = Listener;
		bPlaced = true;
		return Smoothed;
	}

	void DopplerTrack::Reset()
	{
		*this = DopplerTrack();
	}

	float SteamHissVolume(float Seconds)
	{
		return 0.45f * FeedbackClamp((20.0f - FeedbackPositive(Seconds)) / 5.0f, 0.0f, 1.0f);
	}

	float HornPitch(float Age, float Seconds, float SagSemitones)
	{
		const float Sag = FeedbackClamp(Age - (Seconds - 1.0f), 0.0f, 1.0f);
		return std::pow(2.0f, -SagSemitones * Sag / 12.0f);
	}

	bool HornRule::Accept(double Now, float DeltaVMps, bool bFront, float ChanceRoll, float LengthRoll, float SagRoll, HornBlast& Out)
	{
		// A time before the last horn means the world's clock started again.
		const bool bTooSoon = bHasSounded && Now >= LastStart && Now - LastStart < 40.0;
		if (!bFront || !(DeltaVMps >= 12.0f) || ChanceRoll >= 0.2f || bTooSoon)
		{
			return false;
		}
		LastStart = Now;
		bHasSounded = true;
		Out.Seconds = 4.0f + 5.0f * FeedbackClamp(LengthRoll, 0.0f, 1.0f);
		Out.SagSemitones = 2.0f + FeedbackClamp(SagRoll, 0.0f, 1.0f);
		return true;
	}

	void HornRule::Reset()
	{
		*this = HornRule();
	}

	void MetalTicks::Arm()
	{
		bArmed = true;
		bResting = false;
	}

	void MetalTicks::Reset()
	{
		*this = MetalTicks();
	}

	bool MetalTicks::Update(double Now, float SpeedKmh, float Random01, float& OutVolume)
	{
		if (!bArmed)
		{
			return false;
		}
		const double Gap = 0.8 + 3.2 * FeedbackClamp(Random01, 0.0f, 1.0f);
		const bool bSlow = SpeedKmh < 5.0f;
		if (!bResting)
		{
			if (bSlow)
			{
				bResting = true;
				Started = Now;
				Next = Now + Gap;
			}
			return false;
		}
		const float Age = static_cast<float>(Now - Started);
		if (Age > 25.0f)
		{
			bArmed = false;
			return false;
		}
		if (!bSlow || Now < Next)
		{
			return false;
		}
		Next = Now + Gap;
		OutVolume = 0.3f * (1.0f - 0.75f * Age / 25.0f);
		return true;
	}

	bool NearestPair::Claim(double Now, uint32_t Id, float Distance)
	{
		Place* Free = nullptr;
		Place* Farthest = nullptr;
		for (Place& P : Places)
		{
			if (P.bUsed && (Now - P.Seen > 0.5 || Now < P.Seen))
			{
				P.bUsed = false;
			}
			if (P.bUsed && P.Id == Id)
			{
				P.Seen = Now;
				P.Distance = Distance;
				return true;
			}
			if (!P.bUsed)
			{
				Free = &P;
			}
			else if (!Farthest || P.Distance > Farthest->Distance)
			{
				Farthest = &P;
			}
		}
		Place* Taken = Free ? Free : (Farthest && Distance < Farthest->Distance ? Farthest : nullptr);
		if (!Taken)
		{
			return false;
		}
		Taken->Seen = Now;
		Taken->Id = Id;
		Taken->Distance = Distance;
		Taken->bUsed = true;
		return true;
	}

	void NearestPair::Reset()
	{
		*this = NearestPair();
	}

	int ScrapeSparkCount(float SpeedKmh)
	{
		const float Share = FeedbackClamp((FeedbackPositive(SpeedKmh) - 15.0f) / 85.0f, 0.0f, 1.0f);
		return 3 + static_cast<int>(7.0f * Share + 0.5f);
	}

	int ImpactSparkCount(float DeltaVMps, float SlideMps)
	{
		const float Slide = FeedbackClamp((FeedbackPositive(SlideMps) - 4.5f) * 0.6f, 0.0f, 13.0f);
		const float Crush = FeedbackClamp((FeedbackPositive(DeltaVMps) - 6.0f) * 0.3f, 0.0f, 5.0f);
		return static_cast<int>(Slide + Crush + 0.5f);
	}

	WreckSmoke WreckSmokeAt(float Seconds)
	{
		const float Calm = FeedbackClamp((FeedbackPositive(Seconds) - 20.0f) / 40.0f, 0.0f, 1.0f);
		WreckSmoke Smoke;
		Smoke.Rate = 1.0f - 0.5f * Calm;
		Smoke.Size = 1.0f - 0.4f * Calm;
		Smoke.Opacity = 1.0f - 0.4f * Calm;
		return Smoke;
	}

	float SpeedFovDegrees(float SpeedKmh)
	{
		return 6.0f * FeedbackClamp((FeedbackPositive(SpeedKmh) - 60.0f) / 120.0f, 0.0f, 1.0f);
	}

	int ChooseDebrisToStop(const DebrisCandidate* Pieces, int Count, int Limit, int* OutIndices)
	{
		const int Need = Count - (Limit > 0 ? Limit : 0);
		uint64_t Previous = 0;
		int Chosen = 0;
		while (Chosen < Need)
		{
			int Best = -1;
			uint64_t BestKey = 0;
			for (int i = 0; i < Count; ++i)
			{
				const uint64_t Rank = (Pieces[i].bProtected ? 2u : 0u) + (Pieces[i].bSmall ? 0u : 1u);
				const uint64_t Key = (Rank << 32) | Pieces[i].Sequence;
				if ((Chosen == 0 || Key > Previous) && (Best < 0 || Key < BestKey))
				{
					Best = i;
					BestKey = Key;
				}
			}
			if (Best < 0)
			{
				break;
			}
			OutIndices[Chosen++] = Best;
			Previous = BestKey;
		}
		return Chosen;
	}

	bool GroanRule::Accept(double Now, CrashTier Tier, float Random01, float& OutDelaySeconds)
	{
		if (Now < LastGroan)
		{
			Reset(); // the level was restarted
		}
		if (Tier != CrashTier::Heavy || (bHasGroaned && Now - LastGroan < 1.5))
		{
			return false;
		}
		LastGroan = Now;
		bHasGroaned = true;
		OutDelaySeconds = 0.1f + 0.15f * FeedbackClamp(FeedbackPositive(Random01), 0.0f, 1.0f);
		return true;
	}

	void GroanRule::Reset()
	{
		LastGroan = 0.0;
		bHasGroaned = false;
	}

	float CrashDipGain(float SecondsSinceBlow)
	{
		constexpr float HoldSeconds = 0.5f;
		constexpr float ReturnSeconds = 0.8f;
		if (!(SecondsSinceBlow >= 0.0f) || SecondsSinceBlow >= HoldSeconds + ReturnSeconds)
		{
			return 1.0f;
		}
		// Evenly in decibels on the way back.
		const float Left = FeedbackClamp((HoldSeconds + ReturnSeconds - SecondsSinceBlow) / ReturnSeconds, 0.0f, 1.0f);
		return std::pow(10.0f, -5.0f * Left / 20.0f);
	}

	bool IsFarCrash(float DistanceCm)
	{
		return DistanceCm > 8000.0f;
	}

	CrashMix PlanHeardCrash(float DeltaVMps, float DistanceCm, bool bHasRumble)
	{
		const CrashMix Near = PlanCrash(DeltaVMps);
		if (!bHasRumble || Near.Tier == CrashTier::Light || !IsFarCrash(DistanceCm))
		{
			return Near;
		}
		CrashMix Far;
		Far.Tier = Near.Tier;
		for (int i = 0; i < Near.Count; ++i)
		{
			if (Near.Layers[i].Kind == CrashLayerKind::Body || Near.Layers[i].Kind == CrashLayerKind::LowBoom)
			{
				Far.Layers[Far.Count++] = Near.Layers[i];
			}
		}
		CrashLayer& Rumble = Far.Layers[Far.Count++];
		Rumble.Kind = CrashLayerKind::Rumble;
		Rumble.Volume = Near.Layers[0].Volume;
		Rumble.DelaySeconds = FeedbackClamp(DistanceCm / 34300.0f, 0.0f, 0.6f);
		return Far;
	}

	float EffectShare(float DistanceCm, float AheadCm)
	{
		if (DistanceCm > 35000.0f)
		{
			return 0.0f;
		}
		float Share = 1.0f - 0.75f * FeedbackClamp((DistanceCm - 6000.0f) / 14000.0f, 0.0f, 1.0f);
		// Wholly behind: 3 m allows for the spread of a burst.
		if (AheadCm < -300.0f && DistanceCm > 2500.0f)
		{
			Share *= 0.5f;
		}
		return Share;
	}

	bool TracesLanding(float DistanceCm)
	{
		return DistanceCm <= 8000.0f;
	}

	int ThinnedCount(int Count, float Factor)
	{
		if (Count <= 0 || !(Factor > 0.0f))
		{
			return 0;
		}
		const int Scaled = static_cast<int>(static_cast<float>(Count) * Factor + 0.5f);
		return Scaled > 1 ? Scaled : 1;
	}

	float FxGovernor::Update(float FrameSeconds, float MaxFps)
	{
		// A very long frame is something loading, not the effects.
		if (!(FrameSeconds > 0.0f) || FrameSeconds > 0.25f)
		{
			return Factor();
		}
		// A frame limit moves both thresholds up, clear of the frames it makes.
		const float Limit = MaxFps > 0.0f ? 1.0f / MaxFps : 0.0f;
		const float SlowAbove = Limit * 1.3f > 0.022f ? Limit * 1.3f : 0.022f;
		const float QuickBelow = Limit * 1.1f > 0.018f ? Limit * 1.1f : 0.018f;
		// One hitch must not read as a slow spell.
		const float Fed = FrameSeconds < 0.05f ? FrameSeconds : 0.05f;
		Smoothed = Smoothed > 0.0f ? Smoothed + (Fed - Smoothed) * (1.0f - std::exp(-Fed / 0.25f)) : Fed;
		if (Smoothed > SlowAbove)
		{
			QuickFor = 0.0f;
			SteadyFor = 0.0f;
			// Only frames that are slow themselves count, not the quick ones while a hitch wears off.
			if (FrameSeconds > SlowAbove)
			{
				SlowFor += FrameSeconds;
			}
			if (SlowFor >= 0.5f)
			{
				SlowFor -= 0.5f;
				Tenths = Tenths > 5 ? Tenths - 1 : 5;
			}
		}
		else if (Smoothed < QuickBelow)
		{
			SlowFor = 0.0f;
			SteadyFor = 0.0f;
			QuickFor += Fed;
			// The first step after two seconds, then one a second.
			if (QuickFor >= 2.0f)
			{
				QuickFor -= 1.0f;
				Tenths = Tenths < 10 ? Tenths + 1 : 10;
			}
		}
		else
		{
			SlowFor = 0.0f;
			QuickFor = 0.0f;
			// Neither slow nor quick: try a little more, slowly.
			SteadyFor += Fed;
			if (SteadyFor >= 5.0f)
			{
				SteadyFor -= 5.0f;
				Tenths = Tenths < 10 ? Tenths + 1 : 10;
			}
		}
		return Factor();
	}

	void FxGovernor::Reset()
	{
		Smoothed = 0.0f;
		SlowFor = 0.0f;
		QuickFor = 0.0f;
		SteadyFor = 0.0f;
		Tenths = 10;
	}

	float WindVolume(float SpeedKmh, float EnginePeak)
	{
		const float Rise = FeedbackClamp((FeedbackPositive(SpeedKmh) - 60.0f) / 120.0f, 0.0f, 1.0f);
		return Rise * EnginePeak * std::pow(10.0f, -14.0f / 20.0f);
	}

	float WindPitch(float SpeedKmh)
	{
		return 0.9f + 0.35f * FeedbackClamp((FeedbackPositive(SpeedKmh) - 60.0f) / 120.0f, 0.0f, 1.0f);
	}

	bool ImpactGate::Accept(double Now, float DeltaVMps)
	{
		if (Now < LastSeen)
		{
			Reset(); // the level was restarted
		}
		LastSeen = Now;
		if (!(DeltaVMps >= MinDeltaV))
		{
			return false;
		}

		// Reports that follow closely on each other belong to one contact, however few frames there are in a second.
		const bool bContinuing = bHasAccepted && Now - PreviousTime < 0.15;
		float Level = 0.0f;
		if (bHasAccepted)
		{
			// A contact that carries on holds its level. One that has ended or grown much weaker lets go of it.
			// Half is below what noise of 30% either way can span (0.54).
			const bool bHeld = bContinuing && DeltaVMps >= 0.5f * Envelope;
			Level = bHeld ? Envelope : Envelope * static_cast<float>(std::exp(-(Now - EnvelopeTime) / 0.25));
		}

		// Early in a contact its level is poorly known, and noise of 30% either way can reach 1.86 times the first report.
		const float Margin = !bContinuing ? 1.15f : (Reports < 6 ? 1.9f : 1.4f);
		if (!bContinuing || DeltaVMps > 1.15f * PreviousDeltaV)
		{
			const double Since = Now - LastAccept;
			const bool bNewBlow = !bHasAccepted || (Since >= 0.07 && DeltaVMps > Margin * Level);
			const bool bMuchHarder = bHasAccepted && Since >= 0.02 && DeltaVMps > 2.0f * Level;
			if (bNewBlow || bMuchHarder)
			{
				Envelope = DeltaVMps;
				EnvelopeTime = Now;
				LastAccept = Now;
				PreviousTime = Now;
				PreviousDeltaV = DeltaVMps;
				Reports = 1;
				bHasAccepted = true;
				return true;
			}
			if (DeltaVMps > Margin * Level)
			{
				return false; // too soon after the last one: it may pass with its next report
			}
		}
		Reports = !bContinuing ? 1 : (Reports < 1000 ? Reports + 1 : Reports);
		Envelope = DeltaVMps > Level ? DeltaVMps : Level;
		EnvelopeTime = Now;
		PreviousTime = Now;
		PreviousDeltaV = DeltaVMps;
		return false;
	}

	void ImpactGate::Reset()
	{
		Envelope = 0.0f;
		EnvelopeTime = 0.0;
		LastAccept = 0.0;
		LastSeen = 0.0;
		PreviousTime = 0.0;
		PreviousDeltaV = 0.0f;
		Reports = 0;
		bHasAccepted = false;
	}

	bool VoiceBudget::Accept(double Now, float Loudness)
	{
		if (Now < LastSeen)
		{
			Reset();
		}
		LastSeen = Now;

		int Kept = 0;
		float Loudest = 0.0f;
		for (int i = 0; i < Count; ++i)
		{
			if (Now - Times[i] < 0.1)
			{
				Times[Kept] = Times[i];
				Levels[Kept] = Levels[i];
				Loudest = Levels[i] > Loudest ? Levels[i] : Loudest;
				++Kept;
			}
		}
		Count = Kept;

		if (Count >= MaxVoices && !(Loudness > Loudest))
		{
			return false;
		}
		if (Count == MaxEntries)
		{
			// Entries are in order of time, so the first is the oldest.
			for (int i = 1; i < Count; ++i)
			{
				Times[i - 1] = Times[i];
				Levels[i - 1] = Levels[i];
			}
			--Count;
		}
		Times[Count] = Now;
		Levels[Count] = Loudness;
		++Count;
		return true;
	}

	void VoiceBudget::Reset()
	{
		Count = 0;
		LastSeen = 0.0;
	}

	float VoiceBudget::LoudnessAt(float Volume, float DistanceCm)
	{
		constexpr float InnerCm = 800.0f;
		return Volume * InnerCm / (DistanceCm > InnerCm ? DistanceCm : InnerCm);
	}

	EngineModel::EngineModel(float InIdleRefRpm, float InLowRefRpm, float InHighRefRpm)
		: IdleRefRpm(InIdleRefRpm), LowRefRpm(InLowRefRpm), HighRefRpm(InHighRefRpm)
	{
	}

	void EngineModel::Update(float Dt, float SpeedKmh, float Throttle01, bool bBoost, bool bHeavy)
	{
		const float Step = FeedbackClamp(FeedbackPositive(Dt), 0.0f, 1.0f);
		const float Speed = FeedbackClamp(FeedbackPositive(SpeedKmh), 0.0f, 1000.0f);
		const float Throttle = FeedbackClamp(FeedbackPositive(Throttle01), 0.0f, 1.0f);
		const float* Top = bHeavy ? FeedbackHeavyTopKmh : FeedbackCarTopKmh;
		const float IdleRpm = bHeavy ? 550.0f : 800.0f;
		const float MaxRpm = bHeavy ? 2400.0f : 6500.0f;

		// Up at 92% of a gear's top speed, down only below 75% of the lower gear's, so a steady speed never hunts.
		while (GearIndex < FeedbackGears - 1 && Speed > 0.92f * Top[GearIndex])
		{
			++GearIndex;
			DipLeft = 0.12f;
		}
		while (GearIndex > 0 && Speed < 0.75f * Top[GearIndex - 1])
		{
			--GearIndex;
		}

		const float Road = IdleRpm + (MaxRpm - IdleRpm) * FeedbackClamp(Speed / Top[GearIndex], 0.0f, 1.0f);
		// Standing still the engine revs freely; this fades out as the car gets going.
		const float Free = IdleRpm + 0.6f * (MaxRpm - IdleRpm) * Throttle * FeedbackClamp(1.0f - Speed / 20.0f, 0.0f, 1.0f);
		float Target = Road > Free ? Road : Free;
		if (bBoost)
		{
			Target *= 1.06f;
		}
		if (DipLeft > 0.0f)
		{
			Target *= 0.82f;
			DipLeft -= Step;
		}
		Target = FeedbackClamp(Target, IdleRpm, MaxRpm);
		CurrentRpm += (Target - CurrentRpm) * (1.0f - std::exp(-Step / 0.12f));
		CurrentRpm = FeedbackClamp(CurrentRpm, IdleRpm, MaxRpm);
	}

	EngineLayer EngineModel::Layer(int Index) const
	{
		float Gains[3] = { 0.0f, 0.0f, 0.0f };
		if (CurrentRpm <= IdleRefRpm)
		{
			Gains[0] = 1.0f;
		}
		else if (CurrentRpm < LowRefRpm)
		{
			const float T = (CurrentRpm - IdleRefRpm) / (LowRefRpm - IdleRefRpm);
			Gains[0] = std::cos(T * FeedbackHalfPi);
			Gains[1] = std::sin(T * FeedbackHalfPi);
		}
		else if (HighRefRpm <= LowRefRpm)
		{
			Gains[1] = 1.0f;
		}
		else if (CurrentRpm < HighRefRpm)
		{
			const float T = (CurrentRpm - LowRefRpm) / (HighRefRpm - LowRefRpm);
			Gains[1] = std::cos(T * FeedbackHalfPi);
			Gains[2] = std::sin(T * FeedbackHalfPi);
		}
		else
		{
			Gains[2] = 1.0f;
		}

		EngineLayer Result;
		if (Index >= 0 && Index < 3)
		{
			const float Refs[3] = { IdleRefRpm, LowRefRpm, HighRefRpm };
			Result.Gain = Gains[Index];
			Result.Pitch = FeedbackClamp(CurrentRpm / (Refs[Index] > 1.0f ? Refs[Index] : 1.0f), 0.5f, 2.0f);
		}
		return Result;
	}

	void ShakeState::Add(float DeltaVMps)
	{
		Trauma = FeedbackClamp(Trauma + FeedbackPositive(DeltaVMps) / 28.0f, 0.0f, 1.0f);
	}

	void ShakeState::Update(float Dt)
	{
		Trauma = FeedbackClamp(Trauma - 1.3f * FeedbackPositive(Dt), 0.0f, 1.0f);
	}

	ShakeSample ShakeState::Sample(double Time) const
	{
		const double Scaled = Time * 14.0;
		const double Floor = std::floor(Scaled);
		const int64_t Cell = static_cast<int64_t>(Floor);
		const float F = static_cast<float>(Scaled - Floor);
		const float Smooth = F * F * (3.0f - 2.0f * F);
		const float Strength = Trauma * Trauma;

		auto Value = [&](int Channel)
		{
			const float A = FeedbackNoise(Cell, Channel);
			const float B = FeedbackNoise(Cell + 1, Channel);
			return (A + (B - A) * Smooth) * Strength;
		};

		ShakeSample Result;
		Result.X = Value(0);
		Result.Y = Value(1);
		Result.Z = Value(2);
		Result.Roll = Value(3);
		Result.Pitch = Value(4);
		Result.Yaw = Value(5);
		return Result;
	}

	float ImpactAllowanceM(float Seconds)
	{
		const float T = FeedbackPositive(Seconds);
		return ImpactGrazeM + 0.5f * ImpactSwerveMps2 * T * T;
	}

	float PathTurn(float SpeedMps, float YawRate, float Seconds)
	{
		// A car that spins turns faster than its path does.
		const float Most = ImpactGripMps2 / (SpeedMps > 1.0f ? SpeedMps : 1.0f);
		return FeedbackClamp(YawRate, -Most, Most) * Seconds;
	}

	namespace
	{
		Vec3 FeedbackTurned(const Vec3& V, float Angle)
		{
			const float C = std::cos(Angle);
			const float S = std::sin(Angle);
			return { V.x * C - V.y * S, V.x * S + V.y * C, V.z };
		}

		/** Whether the boxes, which overlap when closer than the sum of their sizes less Allowance, meet within Horizon. */
		bool FeedbackMeet(const ImpactBody& A, const ImpactBody& B, float Horizon, float Allowance, bool bTurning,
			float& OutSeconds, float& OutClosingMps)
		{
			const int Steps = bTurning ? 12 : 1;
			const float Dt = Horizon / static_cast<float>(Steps);
			const float TurnA = bTurning ? PathTurn(Length(A.Velocity), A.YawRate, 1.0f) : 0.0f;
			const float TurnB = bTurning ? PathTurn(Length(B.Velocity), B.YawRate, 1.0f) : 0.0f;
			Vec3 Gap = B.Centre - A.Centre;
			for (int Step = 0; Step < Steps; ++Step)
			{
				const float Start = Dt * static_cast<float>(Step);
				const float Middle = bTurning ? Start + 0.5f * Dt : 0.0f;
				const Vec3 Move = FeedbackTurned(B.Velocity, TurnB * Middle) - FeedbackTurned(A.Velocity, TurnA * Middle);
				const Vec3 FwdA = FeedbackTurned({ A.ForwardX, A.ForwardY, 0.0f }, TurnA * Middle);
				const Vec3 FwdB = FeedbackTurned({ B.ForwardX, B.ForwardY, 0.0f }, TurnB * Middle);
				const Vec3 SideA(-FwdA.y, FwdA.x, 0.0f);
				const Vec3 SideB(-FwdB.y, FwdB.x, 0.0f);
				const Vec3 Axes[5] = { FwdA, SideA, FwdB, SideB, Vec3(0.0f, 0.0f, 1.0f) };

				// They touch while no axis keeps them apart. The last axis to let go is the way they meet.
				float Enter = 0.0f;
				float Exit = Dt;
				float Closing = 0.0f;
				float Shallowest = 1.0e30f;
				bool bEntered = false;
				bool bApart = false;
				for (int i = 0; i < 5; ++i)
				{
					const Vec3& Axis = Axes[i];
					const float Reach = (i == 4 ? A.Half.z + B.Half.z
						: A.Half.x * std::fabs(Dot(FwdA, Axis)) + A.Half.y * std::fabs(Dot(SideA, Axis))
							+ B.Half.x * std::fabs(Dot(FwdB, Axis)) + B.Half.y * std::fabs(Dot(SideB, Axis))) - Allowance;
					float Apart = Dot(Gap, Axis);
					float Rate = Dot(Move, Axis);
					if (Apart < 0.0f)
					{
						Apart = -Apart;
						Rate = -Rate;
					}
					// From here on Apart is positive and a negative Rate is closing.
					if (!(Reach > 0.0f) || (Apart > Reach && !(Rate < 0.0f)))
					{
						bApart = true;
						break;
					}
					if (Apart > Reach)
					{
						const float In = (Apart - Reach) / -Rate;
						if (!bEntered || In > Enter)
						{
							bEntered = true;
							Enter = In;
							Closing = -Rate;
						}
					}
					else if (!bEntered && Reach - Apart < Shallowest)
					{
						Shallowest = Reach - Apart;
						Closing = -Rate;
					}
					if (Rate != 0.0f)
					{
						const float Out = Rate > 0.0f ? (Reach - Apart) / Rate : (Apart + Reach) / -Rate;
						Exit = Out < Exit ? Out : Exit;
					}
				}
				if (!bApart && Enter <= Exit)
				{
					OutSeconds = Start + Enter;
					OutClosingMps = Closing;
					return true;
				}
				Gap += Move * Dt;
			}
			return false;
		}
	}

	bool PredictImpact(const ImpactBody& A, const ImpactBody& B, float Horizon, float& OutSeconds, float& OutClosingMps)
	{
		if (!(Horizon > 0.0f) || !FeedbackMeet(A, B, Horizon, ImpactGrazeM, false, OutSeconds, OutClosingMps))
		{
			return false;
		}
		// Shrunk boxes meet a little later, so they get a little longer.
		const float Allowance = ImpactAllowanceM(OutSeconds);
		const float Longer = OutSeconds + 0.3f;
		float Seconds = 0.0f;
		float Closing = 0.0f;
		return FeedbackMeet(A, B, Longer, Allowance, false, Seconds, Closing)
			&& FeedbackMeet(A, B, Longer, Allowance, true, Seconds, Closing);
	}

	void MusicDirector::Glide::Aim(float NewTarget, float Seconds)
	{
		if (NewTarget != Target)
		{
			Target = NewTarget;
			Rate = std::fabs(NewTarget - Value) / Seconds;
		}
	}

	void MusicDirector::Glide::Step(float Dt)
	{
		const float Move = Rate * Dt;
		if (std::fabs(Target - Value) <= Move + 0.00001f)
		{
			Value = Target;
		}
		else
		{
			Value += Value < Target ? Move : -Move;
		}
	}

	void MusicDirector::EndHush(float LoopSeconds)
	{
		bHushed = false;
		CloseChecks = 0;
		HushLoops.Aim(1.0f, LoopSeconds);
		HushMusic.Aim(1.0f, 1.5f);
	}

	MusicOutput MusicDirector::Update(const MusicInput& In)
	{
		const float Dt = FeedbackClamp(FeedbackPositive(In.RealSeconds), 0.0f, 0.1f);
		// A pause holds the crash and the hush where they are.
		const float Passed = In.bPaused ? 0.0f : Dt;
		const bool bDriving = In.Screen == MusicScreen::Driving;
		const float Wanted = (bDriving ? 0.55f : 1.0f) * (In.bPaused ? 0.35f : 1.0f);
		Clock += Dt;
		if (!bStarted)
		{
			bStarted = true;
			List = LastScreen = In.Screen;
			Level.Value = Level.Target = Wanted;
			Switch.Value = Switch.Target = 0.0f;
		}

		if (In.Screen != LastScreen)
		{
			if (bDriving)
			{
				HoldLeft = 0.0f;
			}
			else if (LastScreen == MusicScreen::Driving && (QuietLeft > 0.0f || Crash.Value < 1.0f))
			{
				HoldLeft = 1.0f;
			}
			LastScreen = In.Screen;
		}

		if (In.bHit)
		{
			CloseChecks = 0;
			// The first touch of the crash that was hushed for may be a light one.
			const bool bCrash = bHushed || In.HitStrength >= 0.25f;
			if (bHushed)
			{
				EndHush(0.05f);
			}
			if (bCrash)
			{
				QuietLeft = 4.0f;
				Crash.Aim(0.0f, 0.05f);
				// The cars go on closing while they crush, which is no new impact.
				HushBlockLeft = HushBlockLeft > 0.5f ? HushBlockLeft : 0.5f;
			}
		}
		else
		{
			QuietLeft = FeedbackPositive(QuietLeft - Passed);
			if (QuietLeft <= 0.0f)
			{
				Crash.Aim(1.0f, 4.0f);
			}
		}

		HushBlockLeft = FeedbackPositive(HushBlockLeft - Passed);
		if (bHushed)
		{
			HushAge += Passed;
			if (!bDriving)
			{
				EndHush(0.3f);
			}
			else if (HushAge >= 1.2f)
			{
				EndHush(0.3f);
				HushBlockLeft = 6.0f;
			}
		}
		else if (!bDriving || In.bHit)
		{
			CloseChecks = 0;
		}
		else if (In.bNewCheck)
		{
			const bool bClose = In.SecondsToImpact >= 0.0f && In.SecondsToImpact <= 0.7f && In.ClosingMps >= HushClosingMps;
			CloseChecks = bClose ? (CloseChecks < 2 ? CloseChecks + 1 : 2) : 0;
			if (CloseChecks >= 2 && HushBlockLeft <= 0.0f)
			{
				bHushed = true;
				HushAge = 0.0f;
				HushMusic.Aim(0.0f, 0.15f);
				HushLoops.Aim(0.3f, 0.15f);
			}
		}

		if (HoldLeft > 0.0f)
		{
			HoldLeft = FeedbackPositive(HoldLeft - Dt);
			if (HoldLeft <= 0.0f)
			{
				// The old track has faded out by now, so neither step is heard.
				QuietLeft = 0.0f;
				Crash = Glide();
				HushMusic = Glide();
			}
		}

		Level.Aim(Wanted, 0.8f);
		Switch.Aim(List == In.Screen ? 1.0f : 0.0f, 0.6f);
		Level.Step(Dt);
		HushMusic.Step(Dt);
		HushLoops.Step(Dt);
		Crash.Step(Dt);
		Switch.Step(Dt);

		MusicOutput Out;
		if (List != In.Screen && Switch.Value <= 0.0f && HoldLeft <= 0.0f)
		{
			LeftAt[static_cast<int>(List)] = Clock;
			bLeft[static_cast<int>(List)] = true;
			List = In.Screen;
			const int Next = static_cast<int>(List);
			Out.bResume = bLeft[Next] && Clock - LeftAt[Next] < 30.0;
		}
		Out.MusicGain = Level.Value * HushMusic.Value * Crash.Value * Switch.Value;
		Out.LoopGain = HushLoops.Value;
		Out.List = List;
		return Out;
	}
}
