#include "Core/DeformationLattice.h"

#include <cstring>

namespace VDS
{
	// Set from US government crash tests (NHTSA): 0.61 m for a Honda CR-V into a wall at 56 km/h, 0.26 to 0.40 m for cars
	// hit from behind at 80 km/h and 0.23 m for a Tesla Model 3 hit in the side at 62 km/h. Nothing came off in those tests.
	// The game's contact pushes are 1.3 times the real ones, which is allowed for here.
	static constexpr float CrushPerSpeed = 0.017f; // metres for each m/s a node takes, at stiffness 1
	static constexpr float SideSoftness = 3.0f;    // doors give way far more easily than the cell takes a push lengthways
	static constexpr float CrashFadeSeconds = 0.5f; // how fast a crash's load fades once the pushing stops
	static constexpr float BumperYieldMps = 1.45f; // US bumper rule (49 CFR 581): no harm at 4 km/h
	static constexpr float PanelYieldMps = 0.45f;

	namespace
	{
		const char* const kCategoryNames[] = { "Car", "SUV", "Van", "Bus", "Lorry" };
		const char* const kPartNames[] = {
			"FrontBumper", "RearBumper", "Bonnet",
			"DoorFrontLeft", "DoorFrontRight", "DoorRearLeft", "DoorRearRight",
			"WheelFrontLeft", "WheelFrontRight", "WheelRearLeft", "WheelRearRight",
			"BootLid", "WingFrontLeft", "WingFrontRight"
		};
		const char* const kGlassNames[] = {
			"Windscreen", "RearWindow", "SideLeft", "SideRight"
		};
	}

	const char* VehicleCategoryName(VehicleCategory Category)
	{
		const size_t Idx = static_cast<size_t>(Category);
		return (Idx < 5) ? kCategoryNames[Idx] : "Car";
	}

	VehicleCategory ParseVehicleCategory(const char* Name, bool* bOk)
	{
		if (bOk) *bOk = true;
		if (!Name)
		{
			if (bOk) *bOk = false;
			return VehicleCategory::Car;
		}
		for (size_t i = 0; i < 5; ++i)
		{
			if (std::strcmp(Name, kCategoryNames[i]) == 0)
			{
				return static_cast<VehicleCategory>(i);
			}
		}
		if (bOk) *bOk = false;
		return VehicleCategory::Car;
	}

	float GetLatchRatio(DetachablePartId Part)
	{
		switch (Part)
		{
		case DetachablePartId::DoorFrontLeft:
		case DetachablePartId::DoorFrontRight:
		case DetachablePartId::DoorRearLeft:
		case DetachablePartId::DoorRearRight:
			return DoorLatchRatio;
		case DetachablePartId::Bonnet:
		case DetachablePartId::BootLid:
		case DetachablePartId::FrontBumper:
		case DetachablePartId::RearBumper:
			return BonnetLatchRatio;
		default:
			return 0.0f;
		}
	}

	const char* DetachablePartName(DetachablePartId Part)
	{
		const size_t Idx = static_cast<size_t>(Part);
		return (Idx < static_cast<size_t>(DetachablePartId::Count)) ? kPartNames[Idx] : "Unknown";
	}

	const char* GlassPaneName(GlassPaneId Pane)
	{
		const size_t Idx = static_cast<size_t>(Pane);
		return (Idx < static_cast<size_t>(GlassPaneId::Count)) ? kGlassNames[Idx] : "Unknown";
	}

	VehicleSpec GetVehicleSpec(VehicleCategory Category)
	{
		VehicleSpec S;
		S.Category = Category;
		switch (Category)
		{
		case VehicleCategory::Car:
			S.DimensionsMeters = { 1.85f, 1.45f, 4.50f };
			S.MassKg = 1450.0f;
			S.BasePropertyValue = 28000.0;
			S.FrontCrumpleStiffness = 0.55f;
			S.RearCrumpleStiffness = 0.62f;
			S.SafetyCellStiffness = 2.00f;
			S.ChassisRailStiffness = 2.50f;
			S.MaxCrushFraction = 0.34f;
			S.DetachImpulseScale = 1.0f;
			break;
		case VehicleCategory::SUV:
			S.DimensionsMeters = { 2.05f, 1.80f, 4.90f };
			S.MassKg = 2250.0f;
			S.BasePropertyValue = 46000.0;
			S.FrontCrumpleStiffness = 0.68f;
			S.RearCrumpleStiffness = 0.72f;
			S.SafetyCellStiffness = 2.25f;
			S.ChassisRailStiffness = 2.85f;
			S.MaxCrushFraction = 0.30f;
			S.DetachImpulseScale = 1.55f;
			break;
		case VehicleCategory::Van:
			S.DimensionsMeters = { 2.10f, 2.35f, 5.60f };
			S.MassKg = 2900.0f;
			S.BasePropertyValue = 42000.0;
			S.FrontCrumpleStiffness = 0.58f;
			S.RearCrumpleStiffness = 0.78f;
			S.SafetyCellStiffness = 2.10f;
			S.ChassisRailStiffness = 2.95f;
			S.MaxCrushFraction = 0.28f;
			S.DetachImpulseScale = 2.00f;
			break;
		case VehicleCategory::Bus:
			S.DimensionsMeters = { 2.55f, 3.20f, 12.00f };
			S.MassKg = 12500.0f;
			S.BasePropertyValue = 185000.0;
			S.FrontCrumpleStiffness = 0.85f;
			S.RearCrumpleStiffness = 0.95f;
			S.SafetyCellStiffness = 2.60f;
			S.ChassisRailStiffness = 3.80f;
			S.MaxCrushFraction = 0.22f;
			S.DetachImpulseScale = 5.50f;
			break;
		case VehicleCategory::Lorry:
			S.DimensionsMeters = { 2.55f, 3.70f, 16.50f };
			S.MassKg = 22000.0f;
			S.BasePropertyValue = 240000.0;
			S.FrontCrumpleStiffness = 0.78f;
			S.RearCrumpleStiffness = 1.65f;
			S.SafetyCellStiffness = 2.85f;
			S.ChassisRailStiffness = 4.60f;
			S.MaxCrushFraction = 0.20f;
			S.DetachImpulseScale = 9.70f;
			break;
		}
		return S;
	}

	DeformationLattice::DeformationLattice(VehicleCategory Category, int InNx, int InNy, int InNz)
		: DeformationLattice(GetVehicleSpec(Category), InNx, InNy, InNz)
	{
	}

	DeformationLattice::DeformationLattice(const VehicleSpec& InSpec, int InNx, int InNy, int InNz)
		: Spec(InSpec)
		, Nx(InNx < 2 ? 2 : InNx)
		, Ny(InNy < 2 ? 2 : InNy)
		, Nz(InNz < 2 ? 2 : InNz)
	{
		BuildLattice();
		BuildPartAndGlassSlots();
	}

	size_t DeformationLattice::NodeIndex(int Ix, int Iy, int Iz) const
	{
		return static_cast<size_t>((Iz * Ny + Iy) * Nx + Ix);
	}

	void DeformationLattice::BuildLattice()
	{
		Nodes.clear();
		Nodes.resize(static_cast<size_t>(Nx * Ny * Nz));

		const Vec3 Half = Spec.DimensionsMeters * 0.5f;
		for (int Iz = 0; Iz < Nz; ++Iz)
		{
			const float Uz = static_cast<float>(Iz) / static_cast<float>(Nz - 1);
			const float Z = Lerp(-Half.z, Half.z, Uz);

			for (int Iy = 0; Iy < Ny; ++Iy)
			{
				const float Uy = static_cast<float>(Iy) / static_cast<float>(Ny - 1);
				const float Y = Lerp(-Half.y, Half.y, Uy);

				for (int Ix = 0; Ix < Nx; ++Ix)
				{
					const float Ux = static_cast<float>(Ix) / static_cast<float>(Nx - 1);
					const float X = Lerp(-Half.x, Half.x, Ux);

					// Longitudinal structural zoning: soft nose/tail crumple zones, stiffer safety cell.
					float Stiffness = Spec.SafetyCellStiffness;
					if (Uz >= 0.78f)
					{
						Stiffness = Spec.FrontCrumpleStiffness;
					}
					else if (Uz <= 0.22f)
					{
						Stiffness = Spec.RearCrumpleStiffness;
					}
					else if (Uz > 0.65f)
					{
						Stiffness = Lerp(Spec.SafetyCellStiffness, Spec.FrontCrumpleStiffness, (Uz - 0.65f) / 0.13f);
					}
					else if (Uz < 0.35f)
					{
						Stiffness = Lerp(Spec.RearCrumpleStiffness, Spec.SafetyCellStiffness, (Uz - 0.22f) / 0.13f);
					}

					// Lower chassis rails resist bending more than upper sheet metal.
					if (Uy <= 0.15f)
					{
						Stiffness = std::max(Stiffness, Spec.ChassisRailStiffness);
					}
					else if (Uy >= 0.85f)
					{
						Stiffness *= 0.90f;
					}

					LatticeNode& Node = Nodes[NodeIndex(Ix, Iy, Iz)];
					Node.RestLocalPos = { X, Y, Z };
					Node.Displacement = { 0.0f, 0.0f, 0.0f };
					Node.Stiffness = Stiffness;
					Node.PlasticStrain = 0.0f;
				}
			}
		}
	}

	void DeformationLattice::BuildPartAndGlassSlots()
	{
		const Vec3 H = Spec.DimensionsMeters * 0.5f;
		const float S = Spec.DetachImpulseScale;

		auto SetPart = [&](DetachablePartId Id, Vec3 Anchor, float Threshold)
		{
			PartSlot& Slot = Parts[static_cast<size_t>(Id)];
			Slot.LocalAnchor = Anchor;
			Slot.AccumulatedStress = 0.0f;
			Slot.BreakThreshold = Threshold * S;
			Slot.bDetached = false;
		};

		SetPart(DetachablePartId::FrontBumper,     { 0.0f,     -H.y * 0.45f,  H.z },         32000.0f);
		SetPart(DetachablePartId::RearBumper,      { 0.0f,     -H.y * 0.45f, -H.z },         21500.0f);
		SetPart(DetachablePartId::Bonnet,          { 0.0f,      H.y * 0.25f,  H.z * 0.72f }, 29000.0f);
		SetPart(DetachablePartId::DoorFrontLeft,   { -H.x,      0.0f,         H.z * 0.22f }, 18500.0f);
		SetPart(DetachablePartId::DoorFrontRight,  {  H.x,      0.0f,         H.z * 0.22f }, 18500.0f);
		SetPart(DetachablePartId::DoorRearLeft,    { -H.x,      0.0f,        -H.z * 0.28f }, 18500.0f);
		SetPart(DetachablePartId::DoorRearRight,   {  H.x,      0.0f,        -H.z * 0.28f }, 18500.0f);
		SetPart(DetachablePartId::WheelFrontLeft,  { -H.x * 0.92f, -H.y * 0.70f,  H.z * 0.62f }, 36000.0f);
		SetPart(DetachablePartId::WheelFrontRight, {  H.x * 0.92f, -H.y * 0.70f,  H.z * 0.62f }, 36000.0f);
		SetPart(DetachablePartId::WheelRearLeft,   { -H.x * 0.92f, -H.y * 0.70f, -H.z * 0.60f }, 36000.0f);
		SetPart(DetachablePartId::WheelRearRight,  {  H.x * 0.92f, -H.y * 0.70f, -H.z * 0.60f }, 36000.0f);
		SetPart(DetachablePartId::BootLid,         { 0.0f,      H.y * 0.25f, -H.z * 0.80f }, 19000.0f);
		SetPart(DetachablePartId::WingFrontLeft,   { -H.x * 0.95f, H.y * 0.05f, H.z * 0.62f }, 30000.0f);
		SetPart(DetachablePartId::WingFrontRight,  {  H.x * 0.95f, H.y * 0.05f, H.z * 0.62f }, 30000.0f);

		auto SetGlass = [&](GlassPaneId Id, Vec3 Centre, float Threshold)
		{
			GlassSlot& Slot = Glass[static_cast<size_t>(Id)];
			Slot.LocalCentre = Centre;
			Slot.AccumulatedStress = 0.0f;
			Slot.ShatterThreshold = Threshold * S;
			Slot.bShattered = false;
		};

		// From NHTSA tests: a 56 km/h wall leaves only small cracks in the windscreen and breaks no other window, being hit from
		// behind at 80 km/h shatters the rear window, and a 62 km/h side hit breaks side windows. None for buses and lorries.
		const bool bHeavy = Spec.Category == VehicleCategory::Bus || Spec.Category == VehicleCategory::Lorry;
		SetGlass(GlassPaneId::Windscreen, { 0.0f,  H.y * 0.55f,  H.z * 0.36f }, bHeavy ? 7500.0f : 21800.0f);
		SetGlass(GlassPaneId::RearWindow, { 0.0f,  H.y * 0.55f, -H.z * 0.44f }, bHeavy ? 8000.0f : 10400.0f);
		SetGlass(GlassPaneId::SideLeft,   { -H.x * 0.95f, H.y * 0.45f, 0.0f },  6500.0f);
		SetGlass(GlassPaneId::SideRight,  {  H.x * 0.95f, H.y * 0.45f, 0.0f },  6500.0f);
	}

	bool DeformationLattice::IsPartDetached(DetachablePartId Part) const
	{
		return Parts[static_cast<size_t>(Part)].bDetached;
	}

	bool DeformationLattice::IsGlassShattered(GlassPaneId Pane) const
	{
		return Glass[static_cast<size_t>(Pane)].bShattered;
	}

	size_t DeformationLattice::GetDetachedPartCount() const
	{
		size_t Count = 0;
		for (const auto& P : Parts) if (P.bDetached) ++Count;
		return Count;
	}

	size_t DeformationLattice::GetShatteredGlassCount() const
	{
		size_t Count = 0;
		for (const auto& G : Glass) if (G.bShattered) ++Count;
		return Count;
	}

	float DeformationLattice::GetPartStressRatio(DetachablePartId Part) const
	{
		const PartSlot& Slot = Parts[static_cast<size_t>(Part)];
		if (Slot.bDetached)
		{
			return 1.0f;
		}
		return Clamp(Slot.AccumulatedStress / std::max(Slot.BreakThreshold, 1.0f), 0.0f, 1.0f);
	}

	float DeformationLattice::GetFrontDamageRatio() const
	{
		const int StartIz = (Nz >= 2) ? (Nz - 2) : 0;
		float Sum = 0.0f;
		size_t Count = 0;
		for (int Iz = StartIz; Iz < Nz; ++Iz)
		{
			for (int Iy = 0; Iy < Ny; ++Iy)
			{
				for (int Ix = 0; Ix < Nx; ++Ix)
				{
					Sum += Nodes[NodeIndex(Ix, Iy, Iz)].PlasticStrain;
					++Count;
				}
			}
		}
		return (Count > 0) ? (Sum / static_cast<float>(Count)) : 0.0f;
	}

	void DeformationLattice::ComputeDeformedBoundsMeters(Vec3& OutMin, Vec3& OutMax) const
	{
		if (Nodes.empty())
		{
			OutMin = { 0.0f, 0.0f, 0.0f };
			OutMax = { 0.0f, 0.0f, 0.0f };
			return;
		}
		Vec3 MinV = Nodes[0].RestLocalPos + Nodes[0].Displacement;
		Vec3 MaxV = MinV;
		for (const LatticeNode& Node : Nodes)
		{
			const Vec3 P = Node.RestLocalPos + Node.Displacement;
			MinV.x = std::min(MinV.x, P.x);
			MinV.y = std::min(MinV.y, P.y);
			MinV.z = std::min(MinV.z, P.z);
			MaxV.x = std::max(MaxV.x, P.x);
			MaxV.y = std::max(MaxV.y, P.y);
			MaxV.z = std::max(MaxV.z, P.z);
		}
		OutMin = MinV;
		OutMax = MaxV;
	}

	void DeformationLattice::FadeCrash(float Keep)
	{
		for (LatticeNode& Node : Nodes)
		{
			// What fades from this crash joins the earlier ones, so no crush is forgotten.
			Node.PastSpeedSq += Node.CrashSpeed * Node.CrashSpeed * (1.0f - Keep * Keep);
			Node.CrashSpeed *= Keep;
		}
		for (PartSlot& Slot : Parts)
		{
			const float Faded = Slot.CrashLoad * Keep;
			const float Harmless = 0.5f * Slot.BreakThreshold;
			Slot.Weakening += std::max(0.0f, Slot.CrashLoad - Harmless) - std::max(0.0f, Faded - Harmless);
			Slot.CrashLoad = Faded;
		}
		for (GlassSlot& Slot : Glass)
		{
			Slot.AccumulatedStress *= Keep;
		}
		CrashDeltaV *= Keep;
	}

	ImpactResult DeformationLattice::ApplyImpact(const ImpactEvent& Event)
	{
		ImpactResult Result;
		if (!(Event.ImpulseNs > 1.0f && Event.ImpulseNs < 1e9f) || !std::isfinite(Event.TimeSeconds)) // also turns away NaN
		{
			return Result;
		}

		Vec3 Dir = Normalized(Event.LocalDirection, { 0.0f, 0.0f, -1.0f });
		// A hit can only push metal in. The engine reports some contacts with the push the wrong way round.
		const Vec3 Outward = {
			2.0f * Event.LocalPoint.x / std::max(Spec.DimensionsMeters.x, 0.1f),
			2.0f * Event.LocalPoint.y / std::max(Spec.DimensionsMeters.y, 0.1f),
			2.0f * Event.LocalPoint.z / std::max(Spec.DimensionsMeters.z, 0.1f)
		};
		if (Dot(Dir, Outward) > 0.35f)
		{
			Dir = Dir * -1.0f;
		}
		const float Radius = std::max(Event.ContactRadius, 0.25f);
		const float RadiusSq = Radius * Radius;
		const float EffectiveMass = std::max(Spec.MassKg, 250.0f);
		const float DeltaV = Event.ImpulseNs / EffectiveMass; // m/s equivalent

		// Contacts close together add up as one crash, however many steps it was split into. Ones far apart are separate.
		const float SinceLast = Event.TimeSeconds - LastContactSeconds;
		if (SinceLast != 0.0f)
		{
			FadeCrash(SinceLast > 0.0f ? std::exp(-SinceLast / CrashFadeSeconds) : 0.0f);
			LastContactSeconds = Event.TimeSeconds;
		}

		// Bodywork springs back from the first part of a crash.
		const float Yield = std::fabs(Dir.z) > 0.7f ? BumperYieldMps : PanelYieldMps;
		const float YieldBefore = std::max(0.0f, CrashDeltaV - Yield);
		CrashDeltaV += DeltaV;
		const float YieldDeltaV = std::max(0.0f, CrashDeltaV - Yield) - YieldBefore;
		const Vec3 MaxDispAxis = {
			Spec.DimensionsMeters.x * Spec.MaxCrushFraction,
			Spec.DimensionsMeters.y * Spec.MaxCrushFraction,
			Spec.DimensionsMeters.z * Spec.MaxCrushFraction
		};
		const float MaxTotalDisp = std::max({ MaxDispAxis.x, MaxDispAxis.y, MaxDispAxis.z });

		float SumAddedStrain = 0.0f;

		for (LatticeNode& Node : Nodes)
		{
			if (YieldDeltaV <= 0.0f) break; // no dent, but the fixings and glass below still feel it
			const Vec3 Offset = Node.RestLocalPos - Event.LocalPoint;
			const float DistSq = LengthSq(Offset);
			if (DistSq > RadiusSq)
			{
				continue;
			}

			// Whatever was hit pushes the inner half of the contact patch back evenly, so a wall flattens the nose
			// instead of leaving a cone. Further out, and deeper into the car, the push fades away.
			const float Depth = Dot(Offset, Dir);
			const float Across = std::sqrt(std::max(0.0f, DistSq - Depth * Depth));
			const float Outside = std::max(0.0f, Across - 0.5f * Radius) * 2.0f;
			const float Falloff = std::max(0.0f, 1.0f - std::sqrt(Outside * Outside + Depth * Depth) / Radius);
			const float SmoothFalloff = Falloff * Falloff * (3.0f - 2.0f * Falloff);

			// A car's front resists in step with how far it is crushed, so crush grows with speed within one crash, and a
			// later crash starts from the energy already taken: two equal hits crush 1.41 times as far as one, not twice.
			const float SpeedBefore = std::sqrt(Node.PastSpeedSq + Node.CrashSpeed * Node.CrashSpeed);
			Node.CrashSpeed += YieldDeltaV * SmoothFalloff;
			const float SpeedAdded = std::sqrt(Node.PastSpeedSq + Node.CrashSpeed * Node.CrashSpeed) - SpeedBefore;

			// Normalised node coords for progressive buckling & roof-crush compliance.
			const float Uz = (Node.RestLocalPos.z + Spec.DimensionsMeters.z * 0.5f) / std::max(Spec.DimensionsMeters.z, 1e-4f);
			const float Uy = (Node.RestLocalPos.y + Spec.DimensionsMeters.y * 0.5f) / std::max(Spec.DimensionsMeters.y, 1e-4f);

			// Roof-crush compliance on rollover/top-down hits so inverted cars cave in pillars realistically.
			const float EffectiveStiffness = (Dir.y < -0.45f && Uy >= 0.65f)
				? std::max(0.55f, Node.Stiffness * 0.55f)
				: Lerp(Node.Stiffness, std::max(Node.Stiffness, Spec.SafetyCellStiffness) / SideSoftness, Dir.x * Dir.x);

			const float RawCrush = (SpeedAdded * CrushPerSpeed) / EffectiveStiffness;

			if (RawCrush <= 1e-5f)
			{
				continue;
			}

			// Primary inward crush plus subtle volume-conserving lateral bulge.
			Vec3 Delta = Dir * RawCrush;
			const Vec3 Tangential = Offset - Dir * Dot(Offset, Dir);
			const float TangentialLen = Length(Tangential);
			if (TangentialLen > 1e-4f)
			{
				const Vec3 BulgeDir = Tangential / TangentialLen;
				Delta += BulgeDir * (RawCrush * 0.18f * (1.0f - Falloff));
			}

			// BeamNG/Wreckfest-style sheet-metal V-buckling: longitudinal crush folds hood/boot upward.
			if ((Uz >= 0.65f || Uz <= 0.32f) && Uy >= 0.45f && std::fabs(Dir.z) > 0.45f && Node.PlasticStrain > 0.22f)
			{
				Delta.y += RawCrush * 0.55f * (0.3f + Node.PlasticStrain);
			}

			Vec3 NewDisp = Node.Displacement + Delta;
			NewDisp.x = Clamp(NewDisp.x, -MaxDispAxis.x, MaxDispAxis.x);
			NewDisp.y = Clamp(NewDisp.y, -MaxDispAxis.y, MaxDispAxis.y);
			NewDisp.z = Clamp(NewDisp.z, -MaxDispAxis.z, MaxDispAxis.z);

			const float AppliedMag = Length(NewDisp - Node.Displacement);
			if (AppliedMag > 1e-5f)
			{
				Node.Displacement = NewDisp;
				const float DispMag = Length(Node.Displacement);
				const float NewStrain = Clamp(DispMag / std::max(MaxTotalDisp * 0.22f, 0.25f), 0.0f, 1.0f);
				const float DeltaStrain = std::max(0.0f, NewStrain - Node.PlasticStrain);
				Node.PlasticStrain = NewStrain;

				SumAddedStrain += DeltaStrain;
				MaxDisplacementMeters = std::max(MaxDisplacementMeters, DispMag);
				++Result.AffectedNodes;
				bDirty = true;
			}
		}

		// Accumulate stress on detachable panels & wheels using proximity-weighted impulse.
		const float StressRadius = std::max(Radius * 1.9f, 1.65f);
		for (size_t i = 0; i < Parts.size(); ++i)
		{
			PartSlot& Slot = Parts[i];
			if (Slot.bDetached) continue;

			const float Dist = Length(Slot.LocalAnchor - Event.LocalPoint);
			const float Weight = (Dist < StressRadius) ? (1.0f - 0.65f * (Dist / StressRadius)) : 0.08f;
			// A fixing holds or gives on the hardest single crash. Knocks under half its limit leave nothing behind.
			Slot.CrashLoad += Event.ImpulseNs * Weight;
			Slot.AccumulatedStress = std::max(Slot.AccumulatedStress, Slot.CrashLoad + Slot.Weakening);

			if (Slot.CrashLoad + Slot.Weakening >= Slot.BreakThreshold)
			{
				Slot.bDetached = true;
				DetachedPartEvent Ev;
				Ev.Part = static_cast<DetachablePartId>(i);
				Ev.LocalReleasePos = Slot.LocalAnchor;
				// The hit slows the vehicle; the loose part carries on, so relative to the vehicle it leaves against the hit.
				Ev.ImpulseVelocity = Dir * -Clamp(DeltaV * 0.35f, 0.5f, 5.0f) + Vec3(0.0f, 0.8f, 0.0f);
				Ev.TimeSeconds = Event.TimeSeconds;
				Result.DetachedParts.push_back(Ev);
			}
			else if (!Slot.bLoose)
			{
				const float Latch = GetLatchRatio(static_cast<DetachablePartId>(i));
				if (Latch > 0.0f && Slot.AccumulatedStress >= Latch * Slot.BreakThreshold)
				{
					Slot.bLoose = true;
					Result.LoosenedParts.push_back(static_cast<DetachablePartId>(i));
				}
			}
		}

		// Accumulate stress on glass panes (global shockwave also transfers stress).
		const float GlassRadius = std::max(Radius * 2.5f, 2.6f);
		for (size_t i = 0; i < Glass.size(); ++i)
		{
			GlassSlot& Slot = Glass[i];
			if (Slot.bShattered) continue;

			const float Dist = Length(Slot.LocalCentre - Event.LocalPoint);
			const float Weight = (Dist < GlassRadius) ? (1.0f - 0.55f * (Dist / GlassRadius)) : 0.25f;
			float Facing = 1.0f;
			if (Spec.Category != VehicleCategory::Bus && Spec.Category != VehicleCategory::Lorry)
			{
				// A push along the glass hardly loads it: a wall crash leaves the side windows whole, a side hit spares the windscreen.
				const bool bSide = i == static_cast<size_t>(GlassPaneId::SideLeft) || i == static_cast<size_t>(GlassPaneId::SideRight);
				const float Square = bSide ? Dir.x * Dir.x : std::fabs(Dir.z); // glancing hits hardly load the sides
				Facing = std::max(0.25f, Square);
				if (bSide && Dir.x * Slot.LocalCentre.x > 0.0f)
				{
					Facing *= 1.0f - 0.5f * std::fabs(Dir.x); // the far side feels about half of a side hit
				}
				if (std::fabs(Outward.y) > 0.7f && std::fabs(Dir.y) > 0.6f)
				{
					Facing = std::max(Facing, std::fabs(Dir.y)); // landing on the roof or the underside
				}
				if (Outward.y > 0.7f && Dir.y < -0.5f)
				{
					// A roof pushed down bends the frame round the glass, a windscreen's most of all.
					const float Roof = bSide ? 1.0f : i == static_cast<size_t>(GlassPaneId::Windscreen) ? 2.9f : 1.3f;
					Facing = std::max(Facing, Roof * Clamp((-Dir.y - 0.5f) / 0.2f, 0.0f, 1.0f));
				}
			}
			Slot.AccumulatedStress += Event.ImpulseNs * Weight * Facing; // in this crash: glass holds or breaks, it does not wear

			if (Slot.AccumulatedStress >= Slot.ShatterThreshold)
			{
				Slot.bShattered = true;
				GlassShatterEvent Ev;
				Ev.Pane = static_cast<GlassPaneId>(i);
				Ev.LocalCentre = Slot.LocalCentre;
				Ev.TimeSeconds = Event.TimeSeconds;
				Result.ShatteredGlass.push_back(Ev);
			}
		}

		// Emit debris descriptor for significant impacts.
		const uint32_t DebrisCount = static_cast<uint32_t>(
			Clamp(YieldDeltaV * 1.4f + static_cast<float>(Result.DetachedParts.size() * 6 + Result.ShatteredGlass.size() * 14),
			      0.0f, 48.0f));
		if (DebrisCount > 0)
		{
			DebrisSpawnEvent Debris;
			Debris.LocalOrigin = Event.LocalPoint;
			Debris.LocalVelocity = Dir * Clamp(DeltaV * 0.8f, 1.5f, 22.0f) + Vec3(0.0f, 2.0f, 0.0f);
			Debris.PieceCount = DebrisCount;
			Debris.EnergyJoules = 0.5f * EffectiveMass * DeltaV * DeltaV;
			Result.DebrisSpawns.push_back(Debris);
		}

		const float AddedRatio = Clamp(SumAddedStrain / std::max(static_cast<float>(Nodes.size()) * 0.35f, 1.0f), 0.0f, 1.0f);
		const float PrevDamage = TotalDamageRatio;
		TotalDamageRatio = Clamp(TotalDamageRatio + AddedRatio, 0.0f, 1.0f);
		Result.AddedDamageRatio = TotalDamageRatio - PrevDamage;
		Result.TotalDamageRatio = TotalDamageRatio;
		Result.PeakDisplacementMeters = MaxDisplacementMeters;
		return Result;
	}

	Vec3 DeformationLattice::EvaluateVertexDisplacement(const Vec3& RestLocalPos) const
	{
		const Vec3 Half = Spec.DimensionsMeters * 0.5f;
		const float Ux = Clamp((RestLocalPos.x + Half.x) / std::max(Spec.DimensionsMeters.x, 1e-4f), 0.0f, 1.0f);
		const float Uy = Clamp((RestLocalPos.y + Half.y) / std::max(Spec.DimensionsMeters.y, 1e-4f), 0.0f, 1.0f);
		const float Uz = Clamp((RestLocalPos.z + Half.z) / std::max(Spec.DimensionsMeters.z, 1e-4f), 0.0f, 1.0f);

		const float Fx = Ux * static_cast<float>(Nx - 1);
		const float Fy = Uy * static_cast<float>(Ny - 1);
		const float Fz = Uz * static_cast<float>(Nz - 1);

		const int Ix0 = std::min(static_cast<int>(Fx), Nx - 2);
		const int Iy0 = std::min(static_cast<int>(Fy), Ny - 2);
		const int Iz0 = std::min(static_cast<int>(Fz), Nz - 2);

		const float Tx = Fx - static_cast<float>(Ix0);
		const float Ty = Fy - static_cast<float>(Iy0);
		const float Tz = Fz - static_cast<float>(Iz0);

		const Vec3& C000 = Nodes[NodeIndex(Ix0,     Iy0,     Iz0)].Displacement;
		const Vec3& C100 = Nodes[NodeIndex(Ix0 + 1, Iy0,     Iz0)].Displacement;
		const Vec3& C010 = Nodes[NodeIndex(Ix0,     Iy0 + 1, Iz0)].Displacement;
		const Vec3& C110 = Nodes[NodeIndex(Ix0 + 1, Iy0 + 1, Iz0)].Displacement;
		const Vec3& C001 = Nodes[NodeIndex(Ix0,     Iy0,     Iz0 + 1)].Displacement;
		const Vec3& C101 = Nodes[NodeIndex(Ix0 + 1, Iy0,     Iz0 + 1)].Displacement;
		const Vec3& C011 = Nodes[NodeIndex(Ix0,     Iy0 + 1, Iz0 + 1)].Displacement;
		const Vec3& C111 = Nodes[NodeIndex(Ix0 + 1, Iy0 + 1, Iz0 + 1)].Displacement;

		const Vec3 X00 = Lerp(C000, C100, Tx);
		const Vec3 X10 = Lerp(C010, C110, Tx);
		const Vec3 X01 = Lerp(C001, C101, Tx);
		const Vec3 X11 = Lerp(C011, C111, Tx);

		const Vec3 Y0 = Lerp(X00, X10, Ty);
		const Vec3 Y1 = Lerp(X01, X11, Ty);

		return Lerp(Y0, Y1, Tz);
	}

	float DeformationLattice::EvaluateVertexStrain(const Vec3& RestLocalPos) const
	{
		const Vec3 Half = Spec.DimensionsMeters * 0.5f;
		const float Ux = Clamp((RestLocalPos.x + Half.x) / std::max(Spec.DimensionsMeters.x, 1e-4f), 0.0f, 1.0f);
		const float Uy = Clamp((RestLocalPos.y + Half.y) / std::max(Spec.DimensionsMeters.y, 1e-4f), 0.0f, 1.0f);
		const float Uz = Clamp((RestLocalPos.z + Half.z) / std::max(Spec.DimensionsMeters.z, 1e-4f), 0.0f, 1.0f);

		const float Fx = Ux * static_cast<float>(Nx - 1);
		const float Fy = Uy * static_cast<float>(Ny - 1);
		const float Fz = Uz * static_cast<float>(Nz - 1);

		const int Ix0 = std::min(static_cast<int>(Fx), Nx - 2);
		const int Iy0 = std::min(static_cast<int>(Fy), Ny - 2);
		const int Iz0 = std::min(static_cast<int>(Fz), Nz - 2);

		const float Tx = Fx - static_cast<float>(Ix0);
		const float Ty = Fy - static_cast<float>(Iy0);
		const float Tz = Fz - static_cast<float>(Iz0);

		const float S000 = Nodes[NodeIndex(Ix0,     Iy0,     Iz0)].PlasticStrain;
		const float S100 = Nodes[NodeIndex(Ix0 + 1, Iy0,     Iz0)].PlasticStrain;
		const float S010 = Nodes[NodeIndex(Ix0,     Iy0 + 1, Iz0)].PlasticStrain;
		const float S110 = Nodes[NodeIndex(Ix0 + 1, Iy0 + 1, Iz0)].PlasticStrain;
		const float S001 = Nodes[NodeIndex(Ix0,     Iy0,     Iz0 + 1)].PlasticStrain;
		const float S101 = Nodes[NodeIndex(Ix0 + 1, Iy0,     Iz0 + 1)].PlasticStrain;
		const float S011 = Nodes[NodeIndex(Ix0,     Iy0 + 1, Iz0 + 1)].PlasticStrain;
		const float S111 = Nodes[NodeIndex(Ix0 + 1, Iy0 + 1, Iz0 + 1)].PlasticStrain;

		const float X00 = S000 + (S100 - S000) * Tx;
		const float X10 = S010 + (S110 - S010) * Tx;
		const float X01 = S001 + (S101 - S001) * Tx;
		const float X11 = S011 + (S111 - S011) * Tx;

		const float Y0 = X00 + (X10 - X00) * Ty;
		const float Y1 = X01 + (X11 - X01) * Ty;

		return Clamp(Y0 + (Y1 - Y0) * Tz, 0.0f, 1.0f);
	}

	void DeformationLattice::EvaluateMeshDisplacements(const std::vector<Vec3>& RestPositions,
	                                                   std::vector<Vec3>& OutDisplacements) const
	{
		OutDisplacements.resize(RestPositions.size());
		for (size_t i = 0; i < RestPositions.size(); ++i)
		{
			OutDisplacements[i] = EvaluateVertexDisplacement(RestPositions[i]);
		}
	}

	void DeformationLattice::Reset()
	{
		for (LatticeNode& Node : Nodes)
		{
			Node.Displacement = { 0.0f, 0.0f, 0.0f };
			Node.PlasticStrain = 0.0f;
			Node.CrashSpeed = 0.0f;
			Node.PastSpeedSq = 0.0f;
		}
		for (PartSlot& Slot : Parts)
		{
			Slot.AccumulatedStress = 0.0f;
			Slot.CrashLoad = 0.0f;
			Slot.Weakening = 0.0f;
			Slot.bLoose = false;
			Slot.bDetached = false;
		}
		for (GlassSlot& Slot : Glass)
		{
			Slot.AccumulatedStress = 0.0f;
			Slot.bShattered = false;
		}
		TotalDamageRatio = 0.0f;
		MaxDisplacementMeters = 0.0f;
		CrashDeltaV = 0.0f;
		bDirty = false;
	}

	size_t DeformationLattice::EstimateMemoryBytes() const
	{
		return sizeof(*this) + Nodes.capacity() * sizeof(LatticeNode);
	}
}
