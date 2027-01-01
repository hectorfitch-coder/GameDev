#include "Core/InjuryModel.h"

#include <cmath>

namespace VDS
{
	namespace
	{
		constexpr float Gravity = 9.81f;
		constexpr float Pi = 3.14159265f;

		float NormalCdf(float X)
		{
			return 0.5f * std::erfc(-X * 0.70710678f);
		}

		float Logistic(float Z)
		{
			return 1.0f / (1.0f + std::exp(Z));
		}

		/** Highest AIS whose step the metric reaches. A step of zero means the ladder stops. */
		uint8_t Ladder(float Metric, const float (&Steps)[6], float Scale)
		{
			uint8_t Ais = 0;
			for (int i = 0; i < 6; ++i)
			{
				if (Steps[i] > 0.0f && Metric >= Steps[i] * Scale)
				{
					Ais = static_cast<uint8_t>(i + 1);
				}
			}
			return Ais;
		}

		bool IsArm(BodyRegion R)
		{
			return R >= BodyRegion::UpperArmL && R <= BodyRegion::ForearmR;
		}

		bool IsLimb(BodyRegion R)
		{
			return R >= BodyRegion::UpperArmL && R <= BodyRegion::ShinR;
		}

		float DefaultPulse(BodyRegion Region, ImpactKind Kind)
		{
			// [E] Contact durations: stiffer surfaces stop the body part sooner.
			if (Kind == ImpactKind::Blast)
			{
				return 0.020f;
			}
			const bool bHard = (Kind != ImpactKind::Padded);
			if (Region == BodyRegion::Head)
			{
				return bHard ? 0.006f : 0.014f;
			}
			if (IsLimb(Region))
			{
				return bHard ? 0.012f : 0.030f;
			}
			return bHard ? 0.020f : 0.040f;
		}

		uint8_t ChestDeflectionAis(float Mm, float Tolerance, bool bFemale)
		{
			// 62.3 mm is the published 50% AIS3+ point; the other steps are [E].
			static const float Steps[6] = { 25.0f, 45.0f, 62.3f, 75.0f, 90.0f, 110.0f };
			return Ladder(bFemale ? Mm / 0.817f : Mm, Steps, Tolerance);
		}

		// 1057 and 1724 are the published 50% points for skull fracture and AIS3+; the other steps are [E].
		constexpr float HeadSteps[6] = { 150.0f, 1057.0f, 1724.0f, 2300.0f, 3000.0f, 4500.0f };
		// 1.64, 2.25 and 3.19 are the 50% points of the Eppinger curves; the other steps are [E].
		constexpr float NeckSteps[6] = { 0.5f, 1.2f, 1.64f, 2.25f, 3.19f, 4.5f };

		float NeckNij(float PeakAccel, float BodyMassKg, bool bFemale)
		{
			// [E] The head lags the torso: tension from head mass, bending about a 5 cm lever.
			const float Force = BodyMassKg * SegmentMassFraction(BodyRegion::Head, bFemale) * PeakAccel;
			const float Moment = Force * 0.05f;
			// Nij intercepts for the 50th percentile male and 5th percentile female.
			const float ForceInt = bFemale ? 4287.0f : 6806.0f;
			const float MomentInt = bFemale ? 155.0f : 310.0f;
			return Force / ForceInt + Moment / MomentInt;
		}
	}

	float HicFromTrace(const float* AccelG, int Count, float Dt, float MaxWindow)
	{
		if (!AccelG || Count <= 0 || Dt <= 0.0f)
		{
			return 0.0f;
		}
		float Best = 0.0f;
		for (int i = 0; i < Count; ++i)
		{
			float Sum = 0.0f;
			for (int j = i; j < Count; ++j)
			{
				const float Window = static_cast<float>(j - i + 1) * Dt;
				if (Window > MaxWindow * 1.0001f)
				{
					break;
				}
				Sum += AccelG[j] * Dt;
				const float Mean = Sum / Window;
				if (Mean > 0.0f)
				{
					Best = std::max(Best, Window * std::pow(Mean, 2.5f));
				}
			}
		}
		return Best;
	}

	float HicHalfSine(float DeltaVMps, float PulseSeconds, float MaxWindow)
	{
		if (DeltaVMps <= 0.0f || PulseSeconds <= 0.0f)
		{
			return 0.0f;
		}
		const float PeakG = Pi * DeltaVMps / (2.0f * PulseSeconds) / Gravity;
		// The best window is centred on the peak; 1.0505 rad is its ideal half-width.
		const float U = std::min(1.0505f, Pi * MaxWindow / (2.0f * PulseSeconds));
		const float Window = 2.0f * PulseSeconds * U / Pi;
		return Window * std::pow(PeakG * std::sin(U) / U, 2.5f);
	}

	float RiskSkullFracture(float Hic)
	{
		return Hic > 0.0f ? NormalCdf((std::log(Hic) - 6.96352f) / 0.84664f) : 0.0f;
	}

	float RiskHeadAis3(float Hic)
	{
		return Hic > 0.0f ? NormalCdf((std::log(Hic) - 7.45231f) / 0.73998f) : 0.0f;
	}

	float RiskChestAis3(float DeflectionMm, bool bFemale)
	{
		const float D = std::max(0.0f, bFemale ? DeflectionMm / 0.817f : DeflectionMm);
		return Logistic(10.5456f - 1.568f * std::pow(D, 0.4612f));
	}

	float RiskNeckAis3(float Nij)
	{
		return Logistic(3.227f - 1.969f * Nij);
	}

	float RiskFemurAis2(float ForceKn, bool bFemale)
	{
		return Logistic(5.7949f - (bFemale ? 0.7619f : 0.5196f) * ForceKn);
	}

	float SegmentMassFraction(BodyRegion Region, bool bFemale)
	{
		// de Leva 1996. Head and neck split 5.74 / 1.20; hand in the forearm, foot in the shin.
		switch (Region)
		{
		case BodyRegion::Head:      return bFemale ? 0.0552f : 0.0574f;
		case BodyRegion::Neck:      return bFemale ? 0.0116f : 0.0120f;
		case BodyRegion::Chest:     return bFemale ? 0.1545f : 0.1596f;
		case BodyRegion::Abdomen:   return bFemale ? 0.1465f : 0.1633f;
		case BodyRegion::Pelvis:    return bFemale ? 0.1247f : 0.1117f;
		case BodyRegion::UpperArmL:
		case BodyRegion::UpperArmR: return bFemale ? 0.0255f : 0.0271f;
		case BodyRegion::ForearmL:
		case BodyRegion::ForearmR:  return bFemale ? 0.0194f : 0.0223f;
		case BodyRegion::ThighL:
		case BodyRegion::ThighR:    return bFemale ? 0.1478f : 0.1416f;
		case BodyRegion::ShinL:
		case BodyRegion::ShinR:     return bFemale ? 0.0610f : 0.0570f;
		default:                    return 0.0f;
		}
	}

	StrikeResult MakeVehicleStrike(const StrikeInput& Input)
	{
		StrikeResult Out;
		const float V = std::max(0.0f, Input.SpeedMps);
		auto Add = [&Out, V](BodyRegion Region, float Share, bool bEdge)
		{
			RegionImpact& I = Out.Impacts[Out.Count++];
			I.Region = Region;
			I.Kind = ImpactKind::Padded;
			I.DeltaVMps = V * Share;
			I.bEdgeContact = bEdge;
		};

		// [E] How much of the vehicle's speed each part takes up.
		const float Upper = Input.bFlatFront ? 1.0f : 0.6f;
		const float Head = Input.bFlatFront ? 1.0f : 0.9f;
		const float Hip = (Input.bFlatFront || Input.BonnetEdgeM >= 0.9f) ? 1.0f : 0.8f;
		const float Near = 1.0f;
		const float Far = 0.7f;
		const float Left = Input.bFromLeft ? Near : Far;
		const float Right = Input.bFromLeft ? Far : Near;

		Add(BodyRegion::ShinL, Left, true);
		Add(BodyRegion::ShinR, Right, true);
		Add(BodyRegion::ThighL, Hip * Left, true);
		Add(BodyRegion::ThighR, Hip * Right, true);
		Add(BodyRegion::Pelvis, Hip, false);
		Add(BodyRegion::Chest, Upper, false);
		Add(BodyRegion::Neck, Upper, false);
		Add(BodyRegion::Head, Head, false);
		return Out;
	}

	bool SweptBoxHit(const Vec3& StartLocal, const Vec3& DeltaLocal, const Vec3& HalfExtents, float& OutT, Vec3& OutNormal)
	{
		const float S[3] = { StartLocal.x, StartLocal.y, StartLocal.z };
		const float D[3] = { DeltaLocal.x, DeltaLocal.y, DeltaLocal.z };
		const float H[3] = { HalfExtents.x, HalfExtents.y, HalfExtents.z };
		float Enter = 0.0f;
		float Exit = 1.0f;
		int Axis = -1;
		for (int i = 0; i < 3; ++i)
		{
			if (std::fabs(D[i]) < 1e-9f)
			{
				if (std::fabs(S[i]) > H[i])
				{
					return false;
				}
				continue;
			}
			float T0 = (-H[i] - S[i]) / D[i];
			float T1 = (H[i] - S[i]) / D[i];
			if (T0 > T1)
			{
				std::swap(T0, T1);
			}
			if (T0 > Enter)
			{
				Enter = T0;
				Axis = i;
			}
			Exit = std::min(Exit, T1);
			if (Enter > Exit)
			{
				return false;
			}
		}

		float N[3] = { 0.0f, 0.0f, 0.0f };
		if (Axis >= 0)
		{
			N[Axis] = D[Axis] > 0.0f ? -1.0f : 1.0f;
		}
		else
		{
			// Already inside: use the nearest face.
			int Nearest = 0;
			for (int i = 1; i < 3; ++i)
			{
				if (H[i] - std::fabs(S[i]) < H[Nearest] - std::fabs(S[Nearest]))
				{
					Nearest = i;
				}
			}
			N[Nearest] = S[Nearest] >= 0.0f ? 1.0f : -1.0f;
		}
		OutT = Enter;
		OutNormal = { N[0], N[1], N[2] };
		return true;
	}

	void InjuryModel::Reset(const BodyProfile& InProfile)
	{
		Profile = InProfile;
		for (RegionInjury& R : Regions)
		{
			R = RegionInjury{};
		}
		PendingCuts = 0;
		DoneCuts = 0;
	}

	void InjuryModel::SetSeverEase(float Ease)
	{
		SeverEase = std::max(0.4f, std::min(1.0f, Ease));
	}

	void InjuryModel::Raise(BodyRegion Region, uint8_t Ais, float Metric, float PeakG, float PeakForceN)
	{
		RegionInjury& R = Regions[static_cast<int>(Region)];
		R.Ais = std::max(R.Ais, Ais);
		R.Metric = std::max(R.Metric, Metric);
		R.PeakG = std::max(R.PeakG, PeakG);
		R.PeakForceN = std::max(R.PeakForceN, PeakForceN);
	}

	void InjuryModel::Sever(BodyRegion Region, bool bRaise)
	{
		LimbCut Cut;
		uint8_t Ais = 3;
		switch (Region)
		{
		case BodyRegion::ForearmL:  Cut = LimbCut::ElbowL; break;
		case BodyRegion::ForearmR:  Cut = LimbCut::ElbowR; break;
		case BodyRegion::UpperArmL: Cut = LimbCut::ShoulderL; Ais = 4; break;
		case BodyRegion::UpperArmR: Cut = LimbCut::ShoulderR; Ais = 4; break;
		case BodyRegion::ShinL:     Cut = LimbCut::KneeL; break;
		case BodyRegion::ShinR:     Cut = LimbCut::KneeR; break;
		case BodyRegion::ThighL:    Cut = LimbCut::HipL; Ais = 4; break;
		case BodyRegion::ThighR:    Cut = LimbCut::HipR; Ais = 4; break;
		default: return;
		}

		RegionInjury& R = Regions[static_cast<int>(Region)];
		R.bSevered = true;
		R.bFractured = true;
		if (bRaise)
		{
			R.Ais = std::max(R.Ais, Ais);
		}

		// Nothing further down a limb that is already off can come off again.
		LimbCut Parent = LimbCut::Count;
		switch (Cut)
		{
		case LimbCut::ElbowL: Parent = LimbCut::ShoulderL; break;
		case LimbCut::ElbowR: Parent = LimbCut::ShoulderR; break;
		case LimbCut::KneeL:  Parent = LimbCut::HipL; break;
		case LimbCut::KneeR:  Parent = LimbCut::HipR; break;
		default: break;
		}
		const uint32_t Bit = 1u << static_cast<uint32_t>(Cut);
		const bool bParentGone = Parent != LimbCut::Count && (DoneCuts & (1u << static_cast<uint32_t>(Parent))) != 0;
		if ((DoneCuts & Bit) == 0 && !bParentGone)
		{
			DoneCuts |= Bit;
			PendingCuts |= Bit;
		}
	}

	bool InjuryModel::ConsumeSever(LimbCut& Out)
	{
		for (uint32_t i = 0; i < static_cast<uint32_t>(LimbCut::Count); ++i)
		{
			if (PendingCuts & (1u << i))
			{
				PendingCuts &= ~(1u << i);
				Out = static_cast<LimbCut>(i);
				return true;
			}
		}
		return false;
	}

	void InjuryModel::ApplyCrush(const RegionImpact& Impact)
	{
		// [E] Loads that break or destroy a part pinned under a wheel. No published thresholds.
		const BodyRegion Region = Impact.Region;
		const float Load = Impact.ForceN;
		const float Tol = Profile.Tolerance;
		uint8_t Ais = 0;
		if (IsLimb(Region))
		{
			const bool bArm = IsArm(Region);
			const bool bThigh = Region == BodyRegion::ThighL || Region == BodyRegion::ThighR;
			const float Break = bArm ? 2000.0f : (bThigh ? 4500.0f : 3000.0f);
			if (Load >= Break * Tol)
			{
				Ais = bThigh ? 3 : 2;
				Regions[static_cast<int>(Region)].bFractured = true;
			}
			else if (Load >= Break * Tol * 0.5f)
			{
				Ais = 1;
			}
			Raise(Region, Ais, Load, 0.0f, Load);
			if (Load >= 25000.0f * Tol * SeverEase)
			{
				Sever(Region, Load >= 25000.0f * Tol);
			}
			return;
		}

		static const float ChestSteps[6] = { 1000.0f, 2000.0f, 3500.0f, 0.0f, 8000.0f, 20000.0f };
		static const float HeadCrushSteps[6] = { 1000.0f, 2500.0f, 5000.0f, 0.0f, 0.0f, 15000.0f };
		static const float PelvisSteps[6] = { 3000.0f, 6000.0f, 9000.0f, 14000.0f, 20000.0f, 30000.0f };
		static const float AbdomenSteps[6] = { 1500.0f, 2500.0f, 4000.0f, 6000.0f, 9000.0f, 14000.0f };
		switch (Region)
		{
		case BodyRegion::Head:
		case BodyRegion::Neck:    Ais = Ladder(Load, HeadCrushSteps, Tol); break;
		case BodyRegion::Chest:   Ais = Ladder(Load, ChestSteps, Tol); break;
		case BodyRegion::Pelvis:  Ais = Ladder(Load, PelvisSteps, Tol); break;
		case BodyRegion::Abdomen: Ais = Ladder(Load, AbdomenSteps, Tol); break;
		default: break;
		}
		if (Ais >= 2 && (Region == BodyRegion::Head || Region == BodyRegion::Pelvis))
		{
			Regions[static_cast<int>(Region)].bFractured = true;
		}
		Raise(Region, Ais, Load, 0.0f, Load);
	}

	uint8_t InjuryModel::ApplyImpact(const RegionImpact& Impact)
	{
		const BodyRegion Region = Impact.Region;
		if (Region >= BodyRegion::Count)
		{
			return 0;
		}
		if (Impact.Kind == ImpactKind::Crush)
		{
			ApplyCrush(Impact);
			return Get(Region).Ais;
		}

		const float DeltaV = std::max(0.0f, Impact.DeltaVMps);
		const float Pulse = Impact.PulseSeconds > 0.0f ? Impact.PulseSeconds : DefaultPulse(Region, Impact.Kind);
		const float Tol = Profile.Tolerance;
		const float Accel = Pi * DeltaV / (2.0f * Pulse); // peak of a half-sine pulse
		const float PeakG = Accel / Gravity;
		RegionInjury& Injury = Regions[static_cast<int>(Region)];

		switch (Region)
		{
		case BodyRegion::Head:
		{
			const float Hic = HicHalfSine(DeltaV, Pulse);
			const uint8_t Ais = Ladder(Hic, HeadSteps, Tol);
			Injury.bFractured = Injury.bFractured || Ais >= 2;
			Raise(Region, Ais, Hic, PeakG, 0.0f);
			break;
		}
		case BodyRegion::Neck:
		{
			const float Nij = NeckNij(Accel, Profile.MassKg, Profile.bFemale);
			Raise(Region, Ladder(Nij, NeckSteps, Tol), Nij, PeakG, 0.0f);
			break;
		}
		case BodyRegion::Chest:
		{
			// [E] 18 kg of chest against its stiffness: an edge sinks in further than a broad surface.
			const float Stiffness = Impact.bEdgeContact ? 75000.0f : 200000.0f;
			const float Mm = 1000.0f * DeltaV * std::sqrt(18.0f / Stiffness);
			const uint8_t Ais = ChestDeflectionAis(Mm, Tol, Profile.bFemale);
			Injury.bFractured = Injury.bFractured || Ais >= 3;
			Raise(Region, Ais, Mm, PeakG, 0.0f);
			break;
		}
		case BodyRegion::Abdomen:
		case BodyRegion::Pelvis:
		{
			// Step 2 is the FMVSS 214 limit; the rest and the effective masses are [E].
			static const float PelvisSteps[6] = { 3000.0f, 6000.0f, 9000.0f, 14000.0f, 20000.0f, 30000.0f };
			static const float AbdomenSteps[6] = { 1500.0f, 2500.0f, 4000.0f, 6000.0f, 9000.0f, 14000.0f };
			const bool bPelvis = Region == BodyRegion::Pelvis;
			const float Force = (bPelvis ? 15.0f : 10.0f) * Accel;
			const float Scale = Tol * ((bPelvis && Profile.bFemale) ? 0.92f : 1.0f);
			const uint8_t Ais = Ladder(Force, bPelvis ? PelvisSteps : AbdomenSteps, Scale);
			Injury.bFractured = Injury.bFractured || (bPelvis && Ais >= 2);
			Raise(Region, Ais, Force, PeakG, Force);
			break;
		}
		default:
		{
			// Three-point bending of a limb bone: M = F L / 4.
			const bool bThigh = Region == BodyRegion::ThighL || Region == BodyRegion::ThighR;
			const bool bShin = Region == BodyRegion::ShinL || Region == BodyRegion::ShinR;
			const bool bUpperArm = Region == BodyRegion::UpperArmL || Region == BodyRegion::UpperArmR;
			const float EffectiveMass = bThigh ? 10.0f : (bShin ? 8.0f : (bUpperArm ? 3.0f : 2.0f));
			const float Length = bThigh ? 0.42f : (bShin ? 0.35f : (bUpperArm ? 0.28f : 0.25f));
			// Critical bending moments, Nm. The female thigh and arm ratios are [E].
			float Critical;
			if (bShin)
			{
				Critical = Profile.bFemale ? 280.0f : 320.0f;
			}
			else if (bThigh)
			{
				Critical = 458.0f * (Profile.bFemale ? 0.875f : 1.0f);
			}
			else
			{
				Critical = (bUpperArm ? 230.0f : 95.0f) * (Profile.bFemale ? 0.6f : 1.0f);
			}
			const float Force = EffectiveMass * Accel;
			const float Moment = Force * Length / 4.0f;
			const float Ratio = Moment / (Critical * Tol);
			uint8_t Ais = 0;
			if (bThigh)
			{
				Ais = Ratio >= 1.0f ? 3 : (Ratio >= 0.5f ? 1 : 0);
			}
			else
			{
				Ais = Ratio >= 1.5f ? 3 : (Ratio >= 1.0f ? 2 : (Ratio >= 0.5f ? 1 : 0));
			}
			Injury.bFractured = Injury.bFractured || Ratio >= 1.0f;
			Raise(Region, Ais, Moment, PeakG, Force);

			// Traumatic amputation: only an edge at extreme speed. No published force threshold exists,
			// so these are closing speeds. Knee: Teresinski's mean for complete amputation. The rest are [E].
			const float CutSpeed = bShin ? 25.6f : (bThigh ? 34.7f : (bUpperArm ? 36.0f : 28.0f));
			if (Impact.bEdgeContact && DeltaV >= CutSpeed * Tol * SeverEase)
			{
				Sever(Region, DeltaV >= CutSpeed * Tol);
			}
			break;
		}
		}
		return Injury.Ais;
	}

	void InjuryModel::ApplyBeltedCrash(float DeltaVMps, float CabinCrushM)
	{
		// Constants here are calibrated to real-world (NASS) injury rates by crash delta-v.
		const float DeltaV = std::max(0.0f, DeltaVMps);
		const float Crush = std::max(0.0f, CabinCrushM);
		const float Tol = Profile.Tolerance;

		const float Mm = 3.2f * DeltaV;
		const uint8_t ChestAis = ChestDeflectionAis(Mm, Tol, Profile.bFemale);
		Regions[static_cast<int>(BodyRegion::Chest)].bFractured |= ChestAis >= 3;
		Raise(BodyRegion::Chest, ChestAis, Mm, 0.0f, 0.0f);

		const float Hic = 1057.0f * std::pow(DeltaV / 17.8f, 2.5f);
		const uint8_t HeadAis = Ladder(Hic, HeadSteps, Tol);
		Regions[static_cast<int>(BodyRegion::Head)].bFractured |= HeadAis >= 2;
		Raise(BodyRegion::Head, HeadAis, Hic, 0.0f, 0.0f);

		// The belted torso stops over about 100 ms [E].
		const float Nij = NeckNij(Pi * DeltaV / 0.2f, Profile.MassKg, Profile.bFemale);
		Raise(BodyRegion::Neck, Ladder(Nij, NeckSteps, Tol), Nij, 0.0f, 0.0f);

		const float FemurKn = 0.5f * DeltaV + 20.0f * Crush;
		// 10 kN is the FMVSS 208 femur limit; the lower steps are [E].
		static const float FemurSteps[6] = { 5.0f, 7.5f, 10.0f, 0.0f, 0.0f, 0.0f };
		const float FemurScale = Tol * (Profile.bFemale ? 0.68f : 1.0f);
		const uint8_t FemurAis = Ladder(FemurKn, FemurSteps, FemurScale);
		for (const BodyRegion Thigh : { BodyRegion::ThighL, BodyRegion::ThighR })
		{
			Regions[static_cast<int>(Thigh)].bFractured |= FemurAis >= 3;
			Raise(Thigh, FemurAis, FemurKn * 1000.0f, 0.0f, FemurKn * 1000.0f);
		}
		// [E] A footwell pushed in by 30 cm breaks the shins.
		if (Crush >= 0.3f * Tol)
		{
			for (const BodyRegion Shin : { BodyRegion::ShinL, BodyRegion::ShinR })
			{
				Regions[static_cast<int>(Shin)].bFractured = true;
				Raise(Shin, Crush >= 0.5f * Tol ? 3 : 2, 0.0f, 0.0f, 0.0f);
			}
		}
	}

	uint8_t InjuryModel::MaxAis() const
	{
		uint8_t Max = 0;
		for (const RegionInjury& R : Regions)
		{
			Max = std::max(Max, R.Ais);
		}
		return Max;
	}

	int InjuryModel::InjurySeverityScore() const
	{
		// Sum of squares of the three worst body areas.
		int Area[4] = {};
		for (int r = 0; r < RegionCount; ++r)
		{
			const BodyRegion Region = static_cast<BodyRegion>(r);
			const int A = IsLimb(Region) ? 3
				: (Region == BodyRegion::Chest ? 1
				: ((Region == BodyRegion::Abdomen || Region == BodyRegion::Pelvis) ? 2 : 0));
			Area[A] = std::max(Area[A], static_cast<int>(Regions[r].Ais));
		}
		std::sort(Area, Area + 4);
		return Area[1] * Area[1] + Area[2] * Area[2] + Area[3] * Area[3];
	}

	Consciousness InjuryModel::Status() const
	{
		const uint8_t Max = MaxAis();
		// ISS 41 is calibrated to published pedestrian death risk by impact speed.
		if (Max >= 6 || InjurySeverityScore() >= 41)
		{
			return Consciousness::Dead;
		}
		if (Get(BodyRegion::Head).Ais >= 2)
		{
			return Consciousness::Unconscious;
		}
		return Max >= 1 ? Consciousness::Hurt : Consciousness::Unhurt;
	}
}
