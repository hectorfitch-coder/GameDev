// Force-based injury model for adult bodies struck, thrown or crushed in a crash.
// Zero Unreal Engine header dependencies so tests compile standalone. No heap use.
// Numbers marked [E] are design estimates, not published injury criteria.
#pragma once

#include "DeformationMath.h"
#include <cstdint>

namespace VDS
{
	enum class BodyRegion : uint8_t { Head, Neck, Chest, Abdomen, Pelvis, UpperArmL, UpperArmR, ForearmL, ForearmR, ThighL, ThighR, ShinL, ShinR, Count };
	enum class ImpactKind : uint8_t { Hard, Padded, Blast, Crush };
	enum class Consciousness : uint8_t { Unhurt, Hurt, Unconscious, Dead };
	enum class LimbCut : uint8_t { ElbowL, ElbowR, ShoulderL, ShoulderR, KneeL, KneeR, HipL, HipR, Count };

	constexpr int RegionCount = static_cast<int>(BodyRegion::Count);

	struct BodyProfile
	{
		bool bFemale = false;
		float MassKg = 80.0f;
		float Tolerance = 1.0f; // 0.8..1.25, seeded per person
	};

	struct RegionImpact
	{
		BodyRegion Region = BodyRegion::Head;
		ImpactKind Kind = ImpactKind::Hard;
		float DeltaVMps = 0.0f;
		float PulseSeconds = 0.0f; // 0 uses the default for the region and surface
		float ForceN = 0.0f;       // Crush only: the load resting on the part
		bool bEdgeContact = false; // bumper edge, sharp debris: concentrates the load
	};

	struct RegionInjury
	{
		uint8_t Ais = 0; // Abbreviated Injury Scale 0..6
		bool bFractured = false;
		bool bSevered = false;
		float PeakG = 0.0f;
		float PeakForceN = 0.0f;
		float Metric = 0.0f; // HIC15, chest mm, Nij, N or Nm, by region
	};

	struct StrikeInput
	{
		float SpeedMps = 0.0f;
		float BonnetEdgeM = 0.75f; // height of the leading edge of the bonnet
		bool bFlatFront = false;   // van, bus, lorry
		bool bFromLeft = false;    // the vehicle arrives from the person's left
	};

	struct StrikeResult
	{
		RegionImpact Impacts[8];
		int Count = 0;
	};

	/** Head Injury Criterion of a sampled acceleration trace (g), each sample lasting Dt seconds. */
	VDS_CORE_API float HicFromTrace(const float* AccelG, int Count, float Dt, float MaxWindow = 0.015f);
	/** HIC of a half-sine pulse that changes velocity by DeltaVMps over PulseSeconds. */
	VDS_CORE_API float HicHalfSine(float DeltaVMps, float PulseSeconds, float MaxWindow = 0.015f);

	// Published injury risk curves (NHTSA FMVSS 208 / NCAP), returned as a probability.
	VDS_CORE_API float RiskSkullFracture(float Hic);
	VDS_CORE_API float RiskHeadAis3(float Hic);
	VDS_CORE_API float RiskChestAis3(float DeflectionMm, bool bFemale);
	VDS_CORE_API float RiskNeckAis3(float Nij);
	VDS_CORE_API float RiskFemurAis2(float ForceKn, bool bFemale);

	/** Share of body mass (de Leva 1996) in one region. Left and right limbs are separate regions. */
	VDS_CORE_API float SegmentMassFraction(BodyRegion Region, bool bFemale);

	/** The impacts a person standing side-on takes from the front of a vehicle. */
	VDS_CORE_API StrikeResult MakeVehicleStrike(const StrikeInput& Input);

	/** Segment against a box centred on the origin. OutNormal is the face of the box that was entered. */
	VDS_CORE_API bool SweptBoxHit(const Vec3& StartLocal, const Vec3& DeltaLocal, const Vec3& HalfExtents, float& OutT, Vec3& OutNormal);

	class VDS_CORE_API InjuryModel
	{
	public:
		void Reset(const BodyProfile& InProfile);
		/**
		 * Below 1 limbs come off at lower speeds and loads, from 0.4. Injury levels stay as they are, so deaths and
		 * scores don't depend on the gore setting. Kept over Reset.
		 */
		void SetSeverEase(float Ease);
		/** Returns the AIS of the region afterwards. A region never improves. */
		uint8_t ApplyImpact(const RegionImpact& Impact);
		/** A belted occupant: the car's own velocity change, plus how far the cabin was pushed in. */
		void ApplyBeltedCrash(float DeltaVMps, float CabinCrushM);

		const BodyProfile& GetProfile() const { return Profile; }
		const RegionInjury& Get(BodyRegion Region) const { return Regions[static_cast<int>(Region)]; }
		uint8_t MaxAis() const;
		int InjurySeverityScore() const;
		Consciousness Status() const;
		/** Hands out each new amputation once. */
		bool ConsumeSever(LimbCut& Out);

	private:
		void Raise(BodyRegion Region, uint8_t Ais, float Metric, float PeakG, float PeakForceN);
		/** bRaise is false for a limb that only comes off because of the sever ease: the injury level stays. */
		void Sever(BodyRegion Region, bool bRaise);
		void ApplyCrush(const RegionImpact& Impact);

		BodyProfile Profile;
		RegionInjury Regions[RegionCount];
		uint32_t PendingCuts = 0;
		uint32_t DoneCuts = 0;
		float SeverEase = 1.0f;
	};
}
