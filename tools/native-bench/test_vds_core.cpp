// Automated unit tests for VDS pure C++17 core (zero Unreal Engine dependencies).
#include "Core/ChainReactionScorer.h"
#include "Core/DeformationLattice.h"
#include "Core/ScenarioModel.h"
#include "Core/TrafficLODSimulator.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>

namespace
{
	int gPassed = 0;
	int gFailed = 0;

	void Check(bool Condition, const char* Name, const char* Detail = "")
	{
		if (Condition)
		{
			++gPassed;
			std::cout << "[PASS] " << Name << "\n";
		}
		else
		{
			++gFailed;
			std::cerr << "[FAIL] " << Name << (Detail && Detail[0] ? " — " : "") << Detail << "\n";
		}
	}

	bool IsFiniteVec(const VDS::Vec3& V)
	{
		return std::isfinite(V.x) && std::isfinite(V.y) && std::isfinite(V.z);
	}

	void TestCrumpleZoneAndHardening()
	{
		VDS::DeformationLattice FrontCar(VDS::VehicleCategory::Car);
		VDS::DeformationLattice SideCar(VDS::VehicleCategory::Car);

		const float TestImpulse = 18000.0f;

		VDS::ImpactEvent FrontHit;
		FrontHit.LocalPoint = { 0.0f, 0.0f, FrontCar.GetSpec().DimensionsMeters.z * 0.5f };
		FrontHit.LocalDirection = { 0.0f, 0.0f, -1.0f };
		FrontHit.ImpulseNs = TestImpulse;
		FrontHit.ContactRadius = 1.0f;

		VDS::ImpactEvent CellHit;
		CellHit.LocalPoint = { 0.0f, 0.0f, 0.0f };
		CellHit.LocalDirection = { 0.0f, 0.0f, -1.0f };
		CellHit.ImpulseNs = TestImpulse;
		CellHit.ContactRadius = 1.0f;

		const auto FrontRes1 = FrontCar.ApplyImpact(FrontHit);
		const auto CellRes = SideCar.ApplyImpact(CellHit);

		Check(FrontRes1.AffectedNodes > 0, "Plastic deformation affects lattice nodes");
		Check(FrontRes1.PeakDisplacementMeters > CellRes.PeakDisplacementMeters,
			"Front crumple zone compresses more than stiffer passenger cell");

		// Second identical hit must add less peak increment due to strain hardening.
		const float PeakBefore = FrontCar.GetMaxDisplacementMeters();
		const auto FrontRes2 = FrontCar.ApplyImpact(FrontHit);
		const float Delta1 = PeakBefore;
		const float Delta2 = FrontRes2.PeakDisplacementMeters - PeakBefore;
		Check(Delta2 >= 0.0f && Delta2 < Delta1, "Strain hardening reduces incremental crush on repeat impact");

		// Heavy repeated hits remain bounded by MaxCrushFraction.
		for (int i = 0; i < 20; ++i)
		{
			VDS::ImpactEvent Big = FrontHit;
			Big.ImpulseNs = 65000.0f;
			FrontCar.ApplyImpact(Big);
		}
		const float MaxAllowed = VDS::Length(FrontCar.GetSpec().DimensionsMeters) * FrontCar.GetSpec().MaxCrushFraction;
		Check(FrontCar.GetMaxDisplacementMeters() <= MaxAllowed + 1e-4f, "Deformation remains bounded by max crush limit");
	}

	void TestVertexDisplacementAndReset()
	{
		VDS::DeformationLattice Car(VDS::VehicleCategory::SUV);
		VDS::ImpactEvent Hit;
		Hit.LocalPoint = { 0.25f, 0.0f, Car.GetSpec().DimensionsMeters.z * 0.48f };
		Hit.LocalDirection = { -0.15f, 0.0f, -0.98f };
		Hit.ImpulseNs = 32000.0f;
		Hit.ContactRadius = 1.35f;
		Car.ApplyImpact(Hit);

		const VDS::Vec3 NoseVertex = { 0.0f, 0.0f, Car.GetSpec().DimensionsMeters.z * 0.48f };
		const VDS::Vec3 RearVertex = { 0.0f, 0.0f, -Car.GetSpec().DimensionsMeters.z * 0.48f };
		const VDS::Vec3 NoseDisp = Car.EvaluateVertexDisplacement(NoseVertex);
		const VDS::Vec3 RearDisp = Car.EvaluateVertexDisplacement(RearVertex);

		Check(IsFiniteVec(NoseDisp) && IsFiniteVec(RearDisp), "Trilinear vertex displacements are finite (no NaNs)");
		Check(VDS::Length(NoseDisp) > 0.05f, "Impacted nose vertex shows visible permanent displacement");
		Check(VDS::Length(RearDisp) < 1e-4f, "Unimpacted rear vertex stays intact");

		Car.Reset();
		const VDS::Vec3 ResetDisp = Car.EvaluateVertexDisplacement(NoseVertex);
		Check(VDS::Length(ResetDisp) < 1e-6f && Car.GetTotalDamageRatio() == 0.0f &&
		      Car.GetDetachedPartCount() == 0 && Car.GetShatteredGlassCount() == 0,
		      "Reset restores lattice, damage, parts, and glass to exact factory state");
	}

	void TestDetachablePartsGlassAndDebris()
	{
		VDS::DeformationLattice Car(VDS::VehicleCategory::Car);
		VDS::ImpactEvent SevereHit;
		SevereHit.LocalPoint = { 0.0f, 0.0f, Car.GetSpec().DimensionsMeters.z * 0.5f };
		SevereHit.LocalDirection = { 0.0f, 0.0f, -1.0f };
		SevereHit.ImpulseNs = 38000.0f;
		SevereHit.ContactRadius = 1.5f;
		SevereHit.TimeSeconds = 1.2f;

		const auto Res = Car.ApplyImpact(SevereHit);
		Check(Car.IsPartDetached(VDS::DetachablePartId::FrontBumper), "Severe frontal impact detaches front bumper");
		Check(!Res.DetachedParts.empty(), "DetachedPartEvent emitted on break threshold");
		Check(Car.GetShatteredGlassCount() > 0 && !Res.ShatteredGlass.empty(), "Severe impact triggers glass shatter event");
		Check(!Res.DebrisSpawns.empty() && Res.DebrisSpawns[0].PieceCount > 0, "Debris spawn descriptor emitted");
	}

	void TestScenarioJsonRoundTrip()
	{
		VDS::ScenarioData Original;
		Original.Name = "Interchange Test \"Alpha\"";
		Original.Layout = VDS::HighwayLayout::CurvedInterchange;
		Original.Environment.Weather = VDS::WeatherCondition::Rain;
		Original.Environment.TimeOfDayHours = 21.25f;
		Original.Environment.RoadFriction = 0.64f;
		Original.Environment.FogDensity = 0.08f;

		const VDS::VehicleCategory AllCats[5] = {
			VDS::VehicleCategory::Car, VDS::VehicleCategory::SUV, VDS::VehicleCategory::Van,
			VDS::VehicleCategory::Bus, VDS::VehicleCategory::Lorry
		};
		for (int i = 0; i < 5; ++i)
		{
			VDS::PlacedVehicle V;
			V.Id = static_cast<uint32_t>(i + 1);
			V.Category = AllCats[i];
			V.PositionMeters = { static_cast<float>(i) * 3.5f, 0.0f, static_cast<float>(i) * 14.0f };
			V.YawDegrees = static_cast<float>(i) * 5.0f;
			V.InitialSpeedMps = 20.0f;
			V.bPlayerControlled = (i == 0);
			V.bAIControlled = (i != 0);
			Original.Vehicles.push_back(V);
		}
		Original.Props.push_back({ 99, VDS::PropType::WaterBarrel, { -6.0f, 0.0f, 40.0f }, 15.0f, { 1.0f, 1.0f, 1.0f } });

		const std::string Json = VDS::SerializeScenarioToJson(Original);
		VDS::ScenarioData Parsed;
		std::string Err;
		const bool bOk = VDS::DeserializeScenarioFromJson(Json, Parsed, &Err);

		Check(bOk, "Scenario JSON deserialises cleanly", Err.c_str());
		Check(Parsed.Name == Original.Name && Parsed.Layout == Original.Layout &&
		      Parsed.Environment.Weather == Original.Environment.Weather &&
		      Parsed.Vehicles.size() == 5 && Parsed.Props.size() == 1 &&
		      Parsed.Vehicles[4].Category == VDS::VehicleCategory::Lorry &&
		      std::fabs(Parsed.Environment.RoadFriction - 0.64f) < 1e-3f,
		      "Scenario JSON round-trip preserves all 5 vehicle categories, props, and weather");
	}

	void TestChainReactionScoringAndSimulator()
	{
		VDS::ChainReactionScorer Scorer(2.5f);
		Scorer.RecordEvent({ 1, 28000.0, 0.25f, 1, 1, 12, 1.0f });
		Scorer.RecordEvent({ 2, 46000.0, 0.30f, 2, 1, 18, 1.8f });
		Scorer.RecordEvent({ 3, 185000.0, 0.15f, 0, 1, 14, 2.4f });

		const auto& S = Scorer.GetSummary();
		Check(S.VehiclesDamaged == 3 && S.PeakCombo == 3 && S.ChainBonusScore > 0.0 && S.TotalPropertyDamage > 0.0,
			"Chain reaction scorer accumulates fictional property damage and cascade bonus");

		VDS::TrafficLODSimulator Sim(1000);
		Sim.LoadScenario(VDS::CreateDefaultHighwayScenario(25));
		for (int Frame = 0; Frame < 180; ++Frame)
		{
			Sim.Step(1.0f / 60.0f);
		}
		Check(Sim.GetDamageSummary().VehiclesDamaged >= 2, "25-vehicle highway scenario produces multi-vehicle chain reaction");
		Check(Sim.GetPooledDebrisCount() > 0, "Highway pile-up emits pooled debris descriptors");

		Sim.Reset();
		Check(Sim.GetDamageSummary().VehiclesDamaged == 0 && Sim.GetPooledDebrisCount() == 0,
			"Simulator reset clears damage summary and pooled debris");
	}

	void TestStrainStressAndDeformedBounds()
	{
		VDS::DeformationLattice Car(VDS::VehicleCategory::Car, 7, 4, 11);
		VDS::Vec3 RestMin, RestMax;
		Car.ComputeDeformedBoundsMeters(RestMin, RestMax);
		const float RestLen = RestMax.z - RestMin.z;

		VDS::ImpactEvent Hit;
		Hit.LocalPoint = { 0.0f, 0.15f, Car.GetSpec().DimensionsMeters.z * 0.48f };
		Hit.LocalDirection = { 0.0f, 0.0f, -1.0f };
		Hit.ImpulseNs = 9000.0f;
		Hit.ContactRadius = 1.15f;
		Car.ApplyImpact(Hit);
		const float Stress1 = Car.GetPartStressRatio(VDS::DetachablePartId::Bonnet);

		Hit.ImpulseNs = 16000.0f;
		Hit.ContactRadius = 1.65f; // Full-width barrier/vehicle frontal crush
		Car.ApplyImpact(Hit);
		const float Stress2 = Car.GetPartStressRatio(VDS::DetachablePartId::Bonnet);

		const VDS::Vec3 NoseVertex = { 0.0f, 0.15f, Car.GetSpec().DimensionsMeters.z * 0.48f };
		const VDS::Vec3 RearVertex = { 0.0f, 0.15f, -Car.GetSpec().DimensionsMeters.z * 0.48f };
		Check(Car.EvaluateVertexStrain(NoseVertex) > 0.05f && Car.EvaluateVertexStrain(RearVertex) < 1e-4f,
			"EvaluateVertexStrain is positive at impacted nose and zero at unimpacted rear");
		Check(Stress1 > 0.0f && Stress2 >= Stress1 && Car.GetFrontDamageRatio() > 0.0f,
			"Part stress ratio increases monotonically and front damage ratio is positive");

		VDS::Vec3 DefMin, DefMax;
		Car.ComputeDeformedBoundsMeters(DefMin, DefMax);
		const float DefLen = DefMax.z - DefMin.z;
		Check(DefLen < RestLen - 0.02f, "ComputeDeformedBoundsMeters shrinks longitudinal extent after frontal crush");
	}
}

int main()
{
	std::cout << "=== Vehicle Destruction Sandbox — Native C++17 Core Tests ===\n";
	TestCrumpleZoneAndHardening();
	TestVertexDisplacementAndReset();
	TestDetachablePartsGlassAndDebris();
	TestScenarioJsonRoundTrip();
	TestChainReactionScoringAndSimulator();
	TestStrainStressAndDeformedBounds();
	std::cout << "\nSummary: " << gPassed << " passed, " << gFailed << " failed.\n";
	return (gFailed == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
