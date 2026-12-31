// What a crash sounds and feels like: which hits are worth an effect, the layers of a crash sound,
// the engine note and camera shake. Zero Unreal Engine header dependencies so tests compile standalone. No heap use.
#pragma once

#include "DeformationMath.h"
#include <cstdint>

namespace VDS
{
	enum class CrashTier : uint8_t { Light, Medium, Heavy };
	enum class CrashLayerKind : uint8_t { Body, Crunch, DebrisTail, LowBoom, Rumble };

	struct CrashLayer
	{
		CrashLayerKind Kind = CrashLayerKind::Body;
		float Volume = 0.0f;
		float DelaySeconds = 0.0f;
	};

	struct CrashMix
	{
		CrashLayer Layers[4];
		int Count = 0;
		CrashTier Tier = CrashTier::Light;
	};

	VDS_CORE_API CrashTier TierOf(float DeltaVMps);
	VDS_CORE_API CrashMix PlanCrash(float DeltaVMps);

	/** Beyond 80 m: the fine detail of a crash is lost, and a low rumble stands in for it. */
	VDS_CORE_API bool IsFarCrash(float DistanceCm);

	/**
	 * PlanCrash as heard from this far off. A far blow of Medium or more keeps its body and boom, and the crunch
	 * and debris give way to one rumble that arrives late, as sound does.
	 */
	VDS_CORE_API CrashMix PlanHeardCrash(float DeltaVMps, float DistanceCm, bool bHasRumble);

	/**
	 * The share of puffs, sparks and fragments worth making at this distance from the camera: all to 60 m,
	 * falling to a quarter at 200 m, none past 350 m. AheadCm is how far in front of the camera it is.
	 */
	VDS_CORE_API float EffectShare(float DistanceCm, float AheadCm);

	/** Whether fragments this far off are worth tracing the ground they will land on. */
	VDS_CORE_API bool TracesLanding(float DistanceCm);

	/** A particle count scaled down, never to nothing while the factor is above zero. */
	VDS_CORE_API int ThinnedCount(int Count, float Factor);

	/** Eases the effects off when the game is slow, and brings them back when it is quick again. */
	class VDS_CORE_API FxGovernor
	{
	public:
		/** Takes the real time of one frame and returns the factor, 0.5 to 1. */
		/** MaxFps is the game's frame limit, 0 for none: frames it holds back are not slow ones. */
		float Update(float FrameSeconds, float MaxFps = 0.0f);
		float Factor() const { return static_cast<float>(Tenths) / 10.0f; }
		void Reset();

	private:
		float Smoothed = 0.0f;
		float SlowFor = 0.0f;
		float QuickFor = 0.0f;
		float SteadyFor = 0.0f;
		int Tenths = 10;
	};

	/** Wind past the player's car: silent below 60 km/h, 14 dB under the engine loop's peak at 180. */
	VDS_CORE_API float WindVolume(float SpeedKmh, float EnginePeak);
	VDS_CORE_API float WindPitch(float SpeedKmh);

	/** When crushed metal groans: after a heavy blow, and no more than once in 1.5 s in the whole world. */
	class VDS_CORE_API GroanRule
	{
	public:
		/** Random01 picks the delay, 0.1 to 0.25 s. */
		bool Accept(double Now, CrashTier Tier, float Random01, float& OutDelaySeconds);
		void Reset();

	private:
		double LastGroan = 0.0;
		bool bHasGroaned = false;
	};

	/** How far the player's engine and road noise dip under a heavy blow: 5 dB for 0.5 s, then back over 0.8 s. */
	VDS_CORE_API float CrashDipGain(float SecondsSinceBlow);

	/** One per emitter. A crushing contact reports a hit every physics step; this lets through only new blows. */
	class VDS_CORE_API ImpactGate
	{
	public:
		explicit ImpactGate(float InMinDeltaVMps = 1.0f) : MinDeltaV(InMinDeltaVMps) {}

		bool Accept(double Now, float DeltaVMps);
		void Reset();

	private:
		float MinDeltaV = 1.0f;
		float Envelope = 0.0f;
		double EnvelopeTime = 0.0;
		double LastAccept = 0.0;
		double LastSeen = 0.0;
		/** The report before this one, unless that one was a blow still waiting its turn. */
		double PreviousTime = 0.0;
		float PreviousDeltaV = 0.0f;
		/** Reports of this contact since the last blow that passed: how well its level is known. */
		int Reports = 0;
		bool bHasAccepted = false;
	};

	/**
	 * Which of the looping noises get the voices: the loudest, but one that already has a voice keeps it
	 * until a newcomer is at least 1.4 times as loud. Noises that stopped reporting are simply not passed in.
	 */
	VDS_CORE_API void SelectLoopVoices(const float* Loudness, const bool* bHasVoice, int Count, int Voices, bool* bOutChosen);

	/** A loose piece that is being simulated. Sequence is unique and rises with each piece made. */
	struct DebrisCandidate
	{
		uint32_t Sequence = 0;
		bool bSmall = false;
		/** A vehicle is touching it, or it has lately been moving. */
		bool bProtected = false;
	};

	/**
	 * Which pieces to stop simulating to get down to Limit: unprotected before protected, then small
	 * before large, then oldest first. OutIndices must hold Count entries. Returns how many were chosen.
	 */
	VDS_CORE_API int ChooseDebrisToStop(const DebrisCandidate* Pieces, int Count, int Limit, int* OutIndices);

	/** Keeps a pileup from playing dozens of crash bodies at once, while a louder hit still gets through. */
	class VDS_CORE_API VoiceBudget
	{
	public:
		bool Accept(double Now, float Loudness);
		void Reset();

		/** How loud a sound of this volume is to a listener this far away. */
		static float LoudnessAt(float Volume, float DistanceCm);

	private:
		static constexpr int MaxVoices = 6;
		static constexpr int MaxEntries = 16;

		double Times[MaxEntries] = {};
		float Levels[MaxEntries] = {};
		int Count = 0;
		double LastSeen = 0.0;
	};

	struct EngineLayer
	{
		float Gain = 0.0f;
		float Pitch = 1.0f;
	};

	/** Revs and gears from road speed, and the mix of idle, low and high loops that plays them. */
	class VDS_CORE_API EngineModel
	{
	public:
		/** The revs at which each loop was recorded. With InHighRefRpm equal to InLowRefRpm there are only two loops. */
		EngineModel(float InIdleRefRpm, float InLowRefRpm, float InHighRefRpm);

		void Update(float Dt, float SpeedKmh, float Throttle01, bool bBoost, bool bHeavy);

		float Rpm() const { return CurrentRpm; }
		/** 1 to 6. */
		int Gear() const { return GearIndex + 1; }
		/** 0 idle, 1 low, 2 high. */
		EngineLayer Layer(int Index) const;

	private:
		float IdleRefRpm = 900.0f;
		float LowRefRpm = 2600.0f;
		float HighRefRpm = 5000.0f;
		float CurrentRpm = 800.0f;
		float DipLeft = 0.0f;
		int GearIndex = 0;
	};

	struct ShakeSample
	{
		float X = 0.0f;
		float Y = 0.0f;
		float Z = 0.0f;
		float Roll = 0.0f;
		float Pitch = 0.0f;
		float Yaw = 0.0f;
	};

	/** Camera shake that depends on time, not on how many frames were drawn. */
	class VDS_CORE_API ShakeState
	{
	public:
		void Add(float DeltaVMps);
		void Update(float Dt);
		void Reset() { Trauma = 0.0f; }
		float GetTrauma() const { return Trauma; }
		/** Each value is within -1..1 times trauma squared. */
		ShakeSample Sample(double Time) const;

	private:
		float Trauma = 0.0f;
	};
}
