// Rules of the game modes: what a run scores and when it ends. See docs/game-modes.md.
#pragma once

#include "DeformationLattice.h"
#include "DeformationMath.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <unordered_map>

namespace VDS
{
	enum class ChallengeMode : uint8_t { FreePlay, PileUp, RushHour, Roadblock, SetPiece };

	constexpr int ChallengeModeCount = 5;
	/** Layouts are numbered in the order G steps through them: T-Bone, Slip-Road, then 15, 30, 40, 55 and 100 vehicles. */
	constexpr int ChallengeLayoutCount = 7;

	/** The Roadblock line is this far past the junction. */
	constexpr float RoadblockLinePastJunctionCm = 6000.0f;

	/** The player has driven once this much throttle, brake or reverse is given, or their car has moved this far unstruck. */
	constexpr float DrivenInput = 0.05f;
	constexpr float DrivenMoveCm = 300.0f;

	/** A contact is the player's own hit when their car was closing at least this fast and had been driven this lately. */
	constexpr float OwnHitCmPerSec = 300.0f;
	constexpr float OwnPathCmPerSec = 600.0f; // driving this fast into the way of what hits them is their doing too
	constexpr float OwnHitInputSeconds = 3.0f;
	constexpr float ShoveCmPerSec = 80.0f; // gained in a frame, beyond what the engine gives
	constexpr float EngineCmPerSec2 = 4000.0f; // with nitro
	constexpr float FreshCarSeconds = 10.0f;
	constexpr float FreshCarStandSeconds = 2.0f; // sooner when it has come to a stand, say against a barrier
	constexpr float ShovedSeconds = 1.5f;  // once run into, where the player's car goes is not their doing for this long
	constexpr float PushSeconds = 4.0f;    // and while what hit them stays against them, up to this long
	constexpr float ContactGapSeconds = 0.3f; // apart for this long, and touching again is a new contact

	/** How a contact was judged, for the test log. Speeds are along the line from the player to the vehicle. */
	struct ContactVerdict
	{
		bool bNew = false;     // not the same touch going on
		bool bCounted = false; // the player's own hit, so the crash goes on scoring
		bool bDriving = false; // driven lately, and not just run into
		bool bHitBefore = false;
		float Own = 0.0f;
		float Theirs = 0.0f;
		float Speed = 0.0f;
	};

	struct ChallengeSpec
	{
		ChallengeMode Mode = ChallengeMode::FreePlay;
		int Layout = 0;
		float WreckRatio = 0.05f;
		double WreckBonus = 5000.0;
		float CommitSeconds = 30.0f;
		float SettleSeconds = 4.0f;
		float QuietEndSeconds = 8.0f;  // ends it even with traffic on its way, once the player's car has stood this long too
		float LiveCapSeconds = 60.0f;
		int WrecksPerBlast = 5;
		int MaxBlastsHeld = 1;
		int MaxBlastsPerRun = 0;       // below zero: no limit
		double EscapeBonus = 20000.0;
		int EscapesAllowed = 0;
		float EscapeGraceSeconds = 0.0f; // after the first wreck, before escapes count
		double BlastWreckBonus = 0.0;  // for each vehicle first wrecked just after one of the player's blasts
		float BlastWindowSeconds = 2.0f;
		float DriveSeconds = 0.0f;     // above zero: the run is timed
		float FinalSettleSeconds = 8.0f;
		float ChainSeconds = 0.0f;     // above zero: crashes score only this long after the player's last hit or blast
		int Budget = 0;                // credits for placing objects
		double TargetBonus = 0.0;      // for wrecking the marked vehicle
		double Medals[4] = {};         // bronze, silver, gold, platinum
	};

	VDS_CORE_API bool ModeSupportsLayout(ChallengeMode Mode, int Layout);
	VDS_CORE_API ChallengeSpec GetChallengeSpec(ChallengeMode Mode, int Layout);
	/** 0 none, 1 bronze, 2 silver, 3 gold, 4 platinum. */
	VDS_CORE_API int MedalForScore(const ChallengeSpec& Spec, double Score);
	/** Set Piece price of a staging brush: car, SUV, van, bus, lorry, ramp, blockade, drums. */
	VDS_CORE_API int SetPieceCost(int Brush);

	struct OrientedBox
	{
		Vec3 Centre;
		Vec3 Axis[3]; // unit length, at right angles
		Vec3 Half;
	};

	/** True when the two boxes overlap after each is grown by half of Gap on every side. */
	VDS_CORE_API bool BoxesWithin(const OrientedBox& A, const OrientedBox& B, float Gap);

	/** The level direction from A to B across the faces that meet, or would first. */
	VDS_CORE_API Vec3 ContactDirection(const OrientedBox& A, const OrientedBox& B);

	struct ChallengeDamage
	{
		uint32_t VehicleId = 0;
		bool bIsPlayer = false;
		bool bTouchedByPlayer = false;
		double BaseValue = 0.0;
		float AddedRatio = 0.0f;
		uint32_t Parts = 0;
		uint32_t Glass = 0;
		float TimeSeconds = 0.0f;
		float WreckRatio = 0.0f; // for this kind of vehicle; zero for the run's own
	};

	/**
	 * The damage at which a vehicle of this kind counts as wrecked. Heavy ones hardly gain any, so it is what a car driven into
	 * one at 60 km/h does to it, and never more than the 5% that wrecks a car. Worked out once from the damage rules themselves.
	 */
	VDS_CORE_API float GetWreckRatio(VehicleCategory Category);

	struct ChallengeFacts
	{
		bool bDamagedMoving = false;
		bool bTrafficInbound = false;
		bool bMovingTrafficLeft = true;
	};

	/** One vehicle of the arena, for working out the facts. Centimetres, with the road surface at Z = 0. */
	struct ChallengeVehicle
	{
		OrientedBox Box;
		Vec3 Velocity; // cm/s
		bool bPlayer = false;
		bool bWreck = false;
	};

	/** True when a vehicle holding this velocity would meet Target within RangeCm. */
	VDS_CORE_API bool IsInPath(const ChallengeVehicle& Mover, const OrientedBox& Target, float RangeCm);
	/** Whether a wreck is still going to hit something, and what undamaged traffic is moving or heading for a wreck. */
	VDS_CORE_API ChallengeFacts GetChallengeFacts(const ChallengeVehicle* Vehicles, size_t Count);

	/**
	 * True when each of the four lanes has a standing wreck across its middle 180 cm, within 60 m of the junction along
	 * the road.
	 */
	VDS_CORE_API bool IsRoadClosed(const ChallengeVehicle* Vehicles, size_t Count, float JunctionX);

	/** A vehicle that might be marked. Centimetres and degrees, as for the layouts. */
	struct TargetCandidate
	{
		uint32_t Id = 0;
		float X = 0.0f;
		float Y = 0.0f;
		float HeadingDeg = 0.0f;
		float SpeedMps = 0.0f; // what it drives at
		bool bDamaged = false;
		bool bParked = false;
		float HalfLengthCm = 0.0f;
		float HalfWidthCm = 0.0f;
	};

	/** About what the player takes to get this far from a standing start: time to react and pull away, then 60 km/h. */
	inline float PlayerSecondsTo(float Cm)
	{
		return 1.5f + Cm / (60.0f / 3.6f * 100.0f);
	}

	/**
	 * Off the junctions: true once a marked vehicle is more than 10 m behind the player, along the way the run started,
	 * so that another is to be marked if the player has not been involved yet.
	 */
	VDS_CORE_API bool IsMarkLeftBehind(float PlayerX, float PlayerY, float PlayerHeadingDeg, float MarkX, float MarkY, int Layout);

	/**
	 * The vehicle to mark, or 0 if there is none ahead of the player's start. Each attempt takes the next of those the
	 * player can reach, so two attempts running differ whenever two or more fit. One behind a parked vehicle is not marked,
	 * and one coming the other way that passes the player's place within 5 s only when no other fits.
	 */
	VDS_CORE_API uint32_t PickTarget(const TargetCandidate* Vehicles, size_t Count, float PlayerX, float PlayerY,
		float PlayerHeadingDeg, int Layout, int Attempt);

	enum class ChallengeState : uint8_t { Idle, Ready, Live, Finished };
	enum class ChallengeEnd : uint8_t { None, NoCrash, Settled, Cap, TimeUp, Escapes, NoTraffic };
	enum class ChallengeMedal : uint8_t { None, Bronze, Silver, Gold, Platinum };

	class VDS_CORE_API ChallengeRun
	{
	public:
		void Start(const ChallengeSpec& InSpec);
		void Reset();

		void RecordDamage(const ChallengeDamage& Damage);
		/** The player's throttle (below zero is brake and reverse) and nitro. Give them often. */
		void NoteInput(float Throttle, bool bBoost);
		/** Where the player's car is. Give it often, and before looking for contact. */
		void NotePosition(const Vec3& Position);
		bool HasDriven() const { return bDriven; }
		/** How the player's car is moving. Give it every frame, after looking for contact: a jolt forwards is a shove. */
		void NoteVelocity(const Vec3& Velocity, float DeltaSeconds);
		/**
		 * The player has touched traffic or set off drums. It counts only once they have driven, so that a parked car
		 * that is run into involves nobody. Traffic damage before this counts for nothing.
		 */
		void SetInvolved();
		bool IsInvolved() const { return bInvolved; }
		/**
		 * The player's car is against a vehicle. Give it for as long as they touch, with the velocities from just before
		 * and the direction from the player to the vehicle. The first time the player drives into each vehicle or
		 * across its path, rather than being run into at a stand or shoved, the crash goes on scoring for ChainSeconds more.
		 */
		ContactVerdict NoteContact(uint32_t VehicleId, const Vec3& PlayerVelocity, const Vec3& VehicleVelocity, const Vec3& Towards);
		/** Keeps the crash scoring for ChainSeconds more. */
		void KeepChain() { ChainUntil = Elapsed + Spec.ChainSeconds; }
		/** Whether crashes score now. Always, unless the mode has a ChainSeconds. */
		bool IsChainLive() const { return Spec.ChainSeconds <= 0.0f || (bFinalSettle ? bFinalChain : Elapsed <= ChainUntil); }
		float GetChainLeft() const { return std::max(0.0f, ChainUntil - Elapsed); }
		/**
		 * Whether the player may change to a fresh car: nothing scores, and the car they have has met traffic, has
		 * driven off and stood for FreshCarStandSeconds since, or has had FreshCarSeconds.
		 */
		bool CanTakeFreshCar() const
		{
			return Spec.ChainSeconds > 0.0f && IsRunning() && bDriven && !bFinalSettle && !IsChainLive()
				&& ((bInvolved && !Contacts.empty()) || StoodSeconds >= FreshCarStandSeconds || Elapsed - FreshAt >= FreshCarSeconds);
		}
		/** The player has a fresh car, which has touched nothing yet. */
		void NoteFreshCar();
		int GetFreshCars() const { return FreshCars; }
		/**
		 * Where an AI vehicle on the highway is now, along the road from the junction. Give every one often, and all of
		 * them just before the first damage, so that it is known which were still short of the junction at the first wreck.
		 */
		void TrackRoadVehicle(uint32_t VehicleId, float PastJunctionCm, bool bYielded = false);
		/** An AI vehicle that could still be stopped at the first wreck has crossed the Roadblock line. */
		void VehiclePassed(uint32_t VehicleId, bool bYielded = false);
		bool TryBlast();
		/** The most vehicles first wrecked by any one blast. */
		int GetBestBlast() const { return BestBlast; }
		/** The longest that crashes have gone on scoring without a break, in modes with a ChainSeconds. */
		float GetBestChainSeconds() const { return BestChainSeconds; }
		/** The marked vehicle; 0 for none. It cannot be changed once it has been wrecked. */
		void SetTarget(uint32_t VehicleId);
		void Tick(float DeltaSeconds, const ChallengeFacts& Facts);
		/** A new vehicle has come that may have the id of one taken away. What that one scored stays. */
		void ForgetVehicle(uint32_t VehicleId)
		{
			Vehicles.erase(VehicleId);
			Contacts.erase(VehicleId);
		}
		/** True once, when Rush Hour's time is up and the car is to blast by itself. */
		bool ConsumeFinalBlast();

		const ChallengeSpec& GetSpec() const { return Spec; }
		ChallengeState GetState() const { return State; }
		ChallengeEnd GetEndReason() const { return EndReason; }
		bool IsRunning() const { return State == ChallengeState::Ready || State == ChallengeState::Live; }
		/** A damaged vehicle that has either yielded to physics or met the wreck test; others are still traffic. */
		bool IsWreck(uint32_t VehicleId, bool bYielded) const;
		double GetScore() const;
		int GetWrecks() const { return Wrecks; }
		int GetEscapes() const { return Escapes; }
		int GetBlastsHeld() const { return BlastsHeld; }
		int GetBlastsUsed() const { return BlastsUsed; }
		double GetBlastBonus() const { return static_cast<double>(BlastCaught) * Spec.BlastWreckBonus; }
		uint32_t GetTarget() const { return TargetId; }
		bool IsTargetWrecked() const { return bTargetWrecked; }
		/** What has been added to the score for the marked vehicle. */
		double GetTargetBonus() const { return bTargetWrecked ? Spec.TargetBonus : 0.0; }
		/** Seconds until escapes start to count; zero once they do, and before the first wreck. */
		float GetEscapeCountdown() const;
		/** Seconds from the start of the run. */
		float GetElapsed() const { return Elapsed; }
		/** Seconds since the first wreck. Not kept for a timed run. */
		float GetLiveElapsed() const { return LiveElapsed; }
		/** Seconds until time is up, or until a run with no wreck or a live run is ended. */
		float GetTimeLeft() const;
		bool IsFinalSettle() const { return bFinalSettle; }
		ChallengeMedal GetMedal() const;
		/** Points short of the next medal; zero at platinum. */
		double GetToNextMedal() const;

	private:
		struct Vehicle
		{
			float Ratio = 0.0f;        // all damage
			float InvolvedRatio = 0.0f; // damage since the player was involved
			double Value = 0.0;
			bool bWrecked = false;
			bool bCounted = false;     // in Wrecks
			bool bTouched = false;
		};

		struct RoadVehicle
		{
			bool bCanEscape = false; // short of the junction at the first wreck, or gone round since
			bool bPastJunction = false;
			bool bPassed = false;    // over the line
		};

		void Finish(ChallengeEnd Reason);

		ChallengeSpec Spec;
		ChallengeState State = ChallengeState::Idle;
		ChallengeEnd EndReason = ChallengeEnd::None;
		std::unordered_map<uint32_t, Vehicle> Vehicles; // every vehicle damaged this run
		std::unordered_map<uint32_t, RoadVehicle> RoadVehicles; // Roadblock only
		struct Contact
		{
			float TouchedAt = 0.0f;
			float ShovingUntil = -1.0f; // it ran into the player, and may be pushing them along
			bool bHit = false; // by the player, so it gives no more time
		};
		std::unordered_map<uint32_t, Contact> Contacts;
		float ShovedAt = -1000.0f;
		int FreshCars = 0;
		float FreshAt = 0.0f;
		bool bSetOff = false; // the car they have has been at driving speed
		float StoodSeconds = 0.0f; // and has now stood this long
		bool bFinalChain = false; // crashes were scoring when time ran out, and so go on to
		float LastSpeed = -1.0f; // below zero: not known yet
		float ChainUntil = -1.0f;
		float LastInputAt = -1000.0f;
		bool bInvolved = false;
		bool bDriven = false;
		bool bStruck = false; // touched or damaged before driving, so any movement since is not the player's
		bool bStartKnown = false;
		Vec3 StartPosition;
		double DamageValue = 0.0;
		double EndBonus = 0.0;
		int Wrecks = 0;
		int Escapes = 0;
		int BlastsHeld = 0;
		int BlastsUsed = 0;
		int BlastCaught = 0; // vehicles first wrecked just after a blast
		int LastBlastCaught = 0; // those of the last one
		int BestBlast = 0;
		float ChainSpell = 0.0f; // how long crashes have now been scoring
		float BestChainSeconds = 0.0f;
		uint32_t TargetId = 0;
		bool bTargetWrecked = false;
		float LastBlastAt = -1.0f; // below zero: none yet
		float Elapsed = 0.0f;
		float LiveElapsed = 0.0f;
		float QuietSeconds = 0.0f;
		float FinalElapsed = 0.0f;
		bool bFinalSettle = false;
		bool bFinalBlastPending = false;
	};
}
