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

	/** What a looping noise is, which decides what may take a voice from what. */
	enum class LoopClass : uint8_t { Crash, Engine, Road };

	/**
	 * SelectLoopVoices, except that road noise never takes a voice from a crash noise: those are chosen as if
	 * there were none, and road noise then competes with the engines for the voices left.
	 */
	VDS_CORE_API void SelectLoopVoicesByClass(const float* Loudness, const bool* bHasVoice, const LoopClass* Classes,
		int Count, int Voices, bool* bOutChosen);

	/** Tyre noise of a passing car: none up to 50 km/h, then rising to 0.25 at 110. */
	VDS_CORE_API float TrafficRoadVolume(float SpeedKmh);

	/** c / (c - closing speed), 0.8 to 1.25. Positive ClosingMps is coming closer. */
	VDS_CORE_API float DopplerPitch(float ClosingMps);

	struct ListenPoint
	{
		double X = 0.0;
		double Y = 0.0;
		double Z = 0.0;
	};

	/** The Doppler pitch of one source at one listener, worked out from where they are each frame. Metres. */
	class VDS_CORE_API DopplerTrack
	{
	public:
		/** Takes the game time of one frame, so that slow motion does not exaggerate it. Returns the pitch. */
		float Update(float Dt, const ListenPoint& Source, const ListenPoint& Listener);
		void Reset();

	private:
		ListenPoint LastSource;
		ListenPoint LastListener;
		float Smoothed = 1.0f;
		bool bPlaced = false;
		bool bMeasured = false;
	};

	/** Steam from a holed radiator: 0.45 for 15 s after it starts, then fading out over 5 s. */
	VDS_CORE_API float SteamHissVolume(float Seconds);

	/** The pitch of a stuck horn: it sags by SagSemitones over its last second. */
	VDS_CORE_API float HornPitch(float Age, float Seconds, float SagSemitones);

	struct HornBlast
	{
		float Seconds = 0.0f;
		float SagSemitones = 0.0f;
	};

	/** Whether a blow leaves a horn stuck. One for the whole world: 40 s from the start of one horn to the next. */
	class VDS_CORE_API HornRule
	{
	public:
		/** A front hit of at least 12 m/s, and then 1 chance in 5. The rolls are each 0 to 1. */
		bool Accept(double Now, float DeltaVMps, bool bFront, float ChanceRoll, float LengthRoll, float SagRoll, HornBlast& Out);
		void Reset();

	private:
		double LastStart = 0.0;
		bool bHasSounded = false;
	};

	/** The ticks of hot metal cooling: for 25 s from when a hard-hit car first comes to rest. One per car. */
	class VDS_CORE_API MetalTicks
	{
	public:
		/** A hit of at least 10 m/s. */
		void Arm();
		void Reset();
		bool IsArmed() const { return bArmed; }
		/** True when a tick is due, with its volume, which falls as time goes on. Random01 sets the next gap. */
		bool Update(double Now, float SpeedKmh, float Random01, float& OutVolume);

	private:
		double Started = 0.0;
		double Next = 0.0;
		bool bArmed = false;
		bool bResting = false;
	};

	/** Holds the two nearest of those that keep claiming. A place not claimed for 0.5 s is free again. */
	class VDS_CORE_API NearestPair
	{
	public:
		bool Claim(double Now, uint32_t Id, float Distance);
		void Reset();

	private:
		struct Place
		{
			double Seen = 0.0;
			uint32_t Id = 0;
			float Distance = 0.0f;
			bool bUsed = false;
		};

		Place Places[2];
	};

	/** Sparks from bodywork or a rim dragging, each time they are thrown: 3 at 15 km/h to 10 at 100. */
	VDS_CORE_API int ScrapeSparkCount(float SpeedKmh);

	/**
	 * Sparks from one blow between a car and something hard, 0 to 18. Steel sparks by rubbing at about 10 mph or more,
	 * so most come from how fast the surfaces slide past each other, and a square hit gives a few at most.
	 */
	VDS_CORE_API int ImpactSparkCount(float DeltaVMps, float SlideMps);

	/** What a damaged car's steam or smoke has come to, as shares of what it was at first. */
	struct WreckSmoke
	{
		float Rate = 1.0f;
		float Size = 1.0f;
		float Opacity = 1.0f;
	};

	/** Full for 20 s, then easing until at 60 s the puffs come half as often, at 0.6 of the size and opacity. */
	VDS_CORE_API WreckSmoke WreckSmokeAt(float Seconds);

	/** How much wider the view is at speed, in degrees: none up to 60 km/h, 6 from 180. */
	VDS_CORE_API float SpeedFovDegrees(float SpeedKmh);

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

	/** An impact closing slower than this is not hushed for. */
	constexpr float HushClosingMps = 12.0f;

	/** How far ahead an impact is looked for, in real seconds. */
	constexpr float ImpactAheadSeconds = 0.75f;

	/** Something that may be struck, as an upright box. Metres, metres a second, radians a second. */
	struct ImpactBody
	{
		Vec3 Centre;
		Vec3 Half;
		Vec3 Velocity;
		/** Its heading, a unit vector. */
		float ForwardX = 1.0f;
		float ForwardY = 0.0f;
		/** Positive from X towards Y. */
		float YawRate = 0.0f;
	};

	/**
	 * How much two boxes must overlap to count as going to meet in so many game seconds. Steering and braking can
	 * still move them apart, and the more so the longer there is.
	 */
	VDS_CORE_API float ImpactAllowanceM(float Seconds);

	/** How far round a path bends in so many game seconds, in radians, held to what tyres can do. */
	VDS_CORE_API float PathTurn(float SpeedMps, float YawRate, float Seconds);

	/**
	 * Whether two bodies will strike within Horizon game seconds. They must meet both going straight on and turning
	 * as they are now, and by more than a graze. OutSeconds is game time, and OutClosingMps is along the surface's normal.
	 */
	VDS_CORE_API bool PredictImpact(const ImpactBody& A, const ImpactBody& B, float Horizon, float& OutSeconds, float& OutClosingMps);

	enum class MusicScreen : uint8_t { Menu, Driving, Results };

	struct MusicInput
	{
		/** Not slowed by slow motion. */
		float RealSeconds = 0.0f;
		MusicScreen Screen = MusicScreen::Menu;
		bool bPaused = false;
		/** The road ahead was looked at this frame: the two values below count only then. */
		bool bNewCheck = false;
		/** Negative for none. */
		float SecondsToImpact = -1.0f;
		float ClosingMps = 0.0f;
		bool bHit = false;
		/** 0 to 1. */
		float HitStrength = 0.0f;
	};

	struct MusicOutput
	{
		float MusicGain = 0.0f;
		/** For the player's engine, road and wind. */
		float LoopGain = 1.0f;
		MusicScreen List = MusicScreen::Menu;
		/** List was left so lately that its track goes on from where it was. */
		bool bResume = false;
	};

	/** When the music plays and how loud, and the hush before an impact. */
	class VDS_CORE_API MusicDirector
	{
	public:
		MusicOutput Update(const MusicInput& In);

	private:
		/** A value on a straight line to its target. */
		struct Glide
		{
			float Value = 1.0f;
			float Target = 1.0f;
			float Rate = 0.0f;

			/** Arrives in this many seconds, counted from when the target changed. */
			void Aim(float NewTarget, float Seconds);
			void Step(float Dt);
		};

		void EndHush(float LoopSeconds);

		/** Of the screen and the pause. */
		Glide Level;
		Glide HushMusic;
		Glide HushLoops;
		Glide Crash;
		Glide Switch;
		double Clock = 0.0;
		double LeftAt[3] = {};
		bool bLeft[3] = {};
		float QuietLeft = 0.0f;
		float HushAge = 0.0f;
		float HushBlockLeft = 0.0f;
		/** Holds back the next track after a crash, then lets it in whatever the quiet. */
		float HoldLeft = 0.0f;
		int CloseChecks = 0;
		MusicScreen List = MusicScreen::Menu;
		MusicScreen LastScreen = MusicScreen::Menu;
		bool bHushed = false;
		bool bStarted = false;
	};
}
