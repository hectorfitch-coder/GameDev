// Automated unit tests for VDS pure C++17 core (zero Unreal Engine dependencies).
#include "Core/BotAim.h"
#include "Core/CarHandling.h"
#include "Core/ChainReactionScorer.h"
#include "Core/ChallengeRules.h"
#include "Core/CityDetail.h"
#include "Core/DeformationLattice.h"
#include "Core/DriveFeed.h"
#include "Core/FarTraffic.h"
#include "Core/TrafficFeed.h"
#include "Core/TrafficFlow.h"
#include "Core/InjuryModel.h"
#include "Core/JobRules.h"
#include "Core/MenuFlow.h"
#include "Core/ScenarioModel.h"
#include "Core/TrafficLODSimulator.h"
#include "Core/TrafficLayout.h"
#include "Core/Scenery.h"
#include "Core/UKMotorway.h"
#include "Core/VehicleParts.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <random>
#include <set>
#include <string>
#include <vector>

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
		FrontHit.TimeSeconds = 5.0f; // a separate crash: contacts at the same moment are one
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
		bool bGentleRelease = true;
		for (const auto& Part : Res.DetachedParts)
		{
			bGentleRelease &= Part.ImpulseVelocity.z > 0.0f && Part.ImpulseVelocity.z <= 5.0f && Part.ImpulseVelocity.y <= 1.0f;
		}
		Check(bGentleRelease, "Loose parts carry on forwards after a frontal hit and are not thrown upwards");
		Check(Car.GetShatteredGlassCount() > 0 && !Res.ShatteredGlass.empty(), "Severe impact triggers glass shatter event");
		Check(!Res.DebrisSpawns.empty() && Res.DebrisSpawns[0].PieceCount > 0, "Debris spawn descriptor emitted");
	}

	void TestVehicleParts()
	{
		std::vector<VDS::Vec3> Verts;
		std::vector<uint32_t> Tris;
		// A sheet of quads from Origin, spanning A and B.
		auto AddSheet = [&](const VDS::Vec3& Origin, const VDS::Vec3& A, const VDS::Vec3& B, int Na, int Nb)
		{
			const size_t First = Tris.size() / 3;
			const uint32_t Base = static_cast<uint32_t>(Verts.size());
			for (int b = 0; b <= Nb; ++b)
			{
				for (int a = 0; a <= Na; ++a)
				{
					Verts.push_back(Origin + A * (static_cast<float>(a) / Na) + B * (static_cast<float>(b) / Nb));
				}
			}
			for (int b = 0; b < Nb; ++b)
			{
				for (int a = 0; a < Na; ++a)
				{
					const uint32_t I = Base + static_cast<uint32_t>(b * (Na + 1) + a);
					const uint32_t J = I + static_cast<uint32_t>(Na + 1);
					for (uint32_t K : { I, I + 1, J + 1, I, J + 1, J }) Tris.push_back(K);
				}
			}
			return First;
		};
		// Welded car-sized shell: left side, nose and tail share corners. Then a separate bonnet and a seat.
		const size_t Side = AddSheet({ -0.9f, 0.0f, -2.25f }, { 0.0f, 0.0f, 4.5f }, { 0.0f, 1.4f, 0.0f }, 45, 14);
		const size_t Nose = AddSheet({ -0.9f, 0.0f, 2.25f }, { 1.8f, 0.0f, 0.0f }, { 0.0f, 1.4f, 0.0f }, 18, 14);
		const size_t Bonnet = AddSheet({ -0.7f, 0.9f, 1.0f }, { 1.4f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.1f }, 6, 6);
		const size_t Seat = AddSheet({ -0.7f, 0.3f, 0.1f }, { 0.5f, 0.0f, 0.0f }, { 0.0f, 0.6f, 0.0f }, 4, 4);

		const std::vector<uint8_t> Parts = VDS::ClassifyVehicleParts(VDS::VehicleCategory::Car, Verts, Tris, 0.9f);
		auto CountIn = [&](size_t From, size_t To, VDS::DetachablePartId Part)
		{
			return std::count(Parts.begin() + static_cast<std::ptrdiff_t>(From), Parts.begin() + static_cast<std::ptrdiff_t>(To), static_cast<uint8_t>(Part));
		};
		Check(Parts.size() == Tris.size() / 3 && CountIn(Bonnet, Seat, VDS::DetachablePartId::Bonnet) == 72,
			"A separately modelled bonnet comes off whole");
		Check(CountIn(Side, Nose, VDS::DetachablePartId::DoorFrontLeft) > 20 && CountIn(0, Parts.size(), VDS::DetachablePartId::DoorFrontRight) == 0,
			"A door is cut from a welded shell, and only where there is metal");
		Check(CountIn(Nose, Bonnet, VDS::DetachablePartId::FrontBumper) > 20, "A bumper is cut from a welded shell");
		Check(std::count(Parts.begin() + static_cast<std::ptrdiff_t>(Seat), Parts.end(), VDS::NoPart) == 32, "Seats are never cut");
	}

	VDS::ScenarioData SceneScenario()
	{
		VDS::ScenarioData Data;
		Data.bHasScene = true;
		Data.Scene.Mode = static_cast<int>(VDS::ChallengeMode::SetPiece);
		Data.Scene.Layout = VDS::Layouts::Pileup;
		Data.Scene.SpeedKmh = 95.0f;
		Data.Scene.Vehicles = 40;
		Data.Scene.Hero = 3;
		Data.Scene.TimeOfDay = 2;
		Data.Scene.Weather = 1;
		Data.Scene.Objects = { { 2, 12000.0f, -180.0f, 90.0f, 3 }, { 7, 12600.0f, 180.0f, 0.0f }, { 5, 3000.0f, -540.0f, -180.0f } };
		return Data;
	}

	void TestSavedScene()
	{
		const VDS::ScenarioData Original = SceneScenario();
		const std::string Json = VDS::SerializeScenarioToJson(Original);
		VDS::ScenarioData Read;
		const bool bRead = VDS::DeserializeScenarioFromJson(Json, Read);
		bool bSame = bRead && Read.bHasScene && Read.Scene.Objects.size() == 3 && Read.Scene.Mode == Original.Scene.Mode
			&& Read.Scene.Layout == 2 && Read.Scene.SpeedKmh == 95.0f && Read.Scene.Vehicles == 40 && Read.Scene.Hero == 3
			&& Read.Scene.TimeOfDay == 2 && Read.Scene.Weather == 1;
		for (size_t i = 0; bSame && i < 3; ++i)
		{
			const VDS::SceneObject& A = Original.Scene.Objects[i];
			const VDS::SceneObject& B = Read.Scene.Objects[i];
			bSame = A.Brush == B.Brush && A.X == B.X && A.Y == B.Y && A.YawDeg == B.YawDeg && A.Variant == B.Variant;
		}
		Check(bSame && VDS::CheckScene(Read.Scene).empty(), "A saved scene reads back as it was");

		VDS::ScenarioData Old;
		Check(VDS::DeserializeScenarioFromJson(VDS::SerializeScenarioToJson(VDS::CreateDefaultHighwayScenario(10)), Old) && !Old.bHasScene,
			"A file from before scenes still loads");

		bool bAllRefused = true;
		for (size_t Length = 0; Length < Json.rfind('}'); ++Length)
		{
			VDS::ScenarioData Untouched;
			Untouched.Name = "untouched";
			bAllRefused &= !VDS::DeserializeScenarioFromJson(Json.substr(0, Length), Untouched) && Untouched.Name == "untouched";
		}
		Check(bAllRefused, "A file cut short anywhere is refused and changes nothing");

		auto Refused = [&Json](const std::string& From, const std::string& To)
		{
			std::string Damaged = Json;
			const size_t At = Damaged.find(From);
			if (At == std::string::npos) return false;
			Damaged.replace(At, From.size(), To);
			VDS::ScenarioData Out;
			return !VDS::DeserializeScenarioFromJson(Damaged, Out);
		};
		Check(Refused("\"Van\"", "\"Tank\"") && Refused("\"SetPiece\"", "\"Chess\"") && Refused("\"x\": 12000.000", "\"x\": nan")
			&& Refused("\"x\": 12000.000", "\"x\": inf") && Refused("\"vehicles\": 40", "\"vehicles\": 40.5")
			&& Refused("\"hero\": 3,", "") && Refused(", \"yawDeg\": 90.000", "") && Refused("\"layout\": 2", "\"layout\": \"2\""),
			"Damaged and missing values are refused");
		VDS::ScenarioData Out;
		Check(!VDS::DeserializeScenarioFromJson(Json + "x", Out) && !VDS::DeserializeScenarioFromJson("not a scene", Out)
			&& !VDS::DeserializeScenarioFromJson("{\"a\": " + std::string(100000, '['), Out)
			&& !VDS::DeserializeScenarioFromJson(std::string(2000000, ' ') + Json, Out), "Junk, deep nesting and huge files are refused");

		Check(Refused("\"variant\": 3", "\"variant\": -1") && Refused("\"variant\": 3", "\"variant\": 1.5")
			&& Refused("\"schemaVersion\": 2", "\"schemaVersion\": 3"), "A model or version that is not one is refused");
		auto Loads = [](const std::string& Text)
		{
			VDS::ScenarioData Data;
			return VDS::DeserializeScenarioFromJson(Text, Data);
		};
		Check(!Loads("{}") && !Loads("{\"foo\":1}") && !Loads("{\"schemaVersion\":2}")
			&& !Loads("{\"schemaVersion\":2,\"environment\":{\"weather\":\"Rain\"}}") && !Loads("{\"environment\":{\"weather\":\"Snow\"}}")
			&& Loads("{\"environment\":{\"weather\":\"Rain\"}}"), "Only a file with a known weather or a scene is one of ours");

		auto Bad = [](auto Change)
		{
			VDS::SavedScene Scene = SceneScenario().Scene;
			Change(Scene);
			return !VDS::CheckScene(Scene).empty();
		};
		using Scene = VDS::SavedScene;
		Check(Bad([](Scene& S) { S.Mode = 5; }) && Bad([](Scene& S) { S.Layout = -1; }) && Bad([](Scene& S) { S.Layout = 7; })
			&& Bad([](Scene& S) { S.SpeedKmh = 19.0f; }) && Bad([](Scene& S) { S.SpeedKmh = 161.0f; })
			&& Bad([](Scene& S) { S.Vehicles = 4; }) && Bad([](Scene& S) { S.Vehicles = 151; })
			&& Bad([](Scene& S) { S.Hero = 6; }) && Bad([](Scene& S) { S.TimeOfDay = 4; }) && Bad([](Scene& S) { S.Weather = -1; }),
			"Settings outside their limits are refused");
		Check(Bad([](Scene& S) { S.Objects[0].Brush = 8; }) && Bad([](Scene& S) { S.Objects[0].Variant = 64; }) && Bad([](Scene& S) { S.Objects[0].X = 500000.0f; })
			&& Bad([](Scene& S) { S.Objects[0].Y = -5000.0f; }) && Bad([](Scene& S) { S.Objects[0].Y = 4000.0f; })
			&& Bad([](Scene& S) { S.Objects[0].YawDeg = 720.0f; }) && Bad([](Scene& S) { S.Objects[0].X = std::nanf(""); })
			&& Bad([](Scene& S) { S.Objects.assign(301, S.Objects[0]); S.Mode = 0; }), "Objects outside their limits are refused");
		Check(Bad([](Scene& S) { S.Objects.assign(40, { 4, 12000.0f, 0.0f, 0.0f }); })
			&& !Bad([](Scene& S) { S.Objects.assign(40, { 4, 12000.0f, 0.0f, 0.0f }); S.Mode = 0; }),
			"The Set Piece budget holds for a loaded scene, and only in Set Piece");
	}

	// Whatever placing can produce must be saved and loaded again.
	void TestPlacedSceneLoads()
	{
		using namespace VDS;
		const Size2 Halves[8] = { { 225.0f, 95.0f }, { 240.0f, 105.0f }, { 270.0f, 110.0f }, { 600.0f, 130.0f }, { 850.0f, 135.0f },
			{ 370.0f, 220.0f }, { 60.0f, 210.0f }, { 95.0f, 95.0f } };
		std::mt19937 Random(99);
		auto Between = [&Random](float Min, float Max) { return std::uniform_real_distribution<float>(Min, Max)(Random); };
		int Refused = 0;
		for (int Layout = 0; Layout < Layouts::Count; ++Layout)
		{
			for (int i = 0; i < 40000; ++i)
			{
				const int Brush = static_cast<int>(Between(0.0f, 7.99f));
				LayoutBox Box;
				Box.Half = Halves[Brush];
				// Half the aims are about the joining roads.
				Box.X = i % 2 == 0 ? Between(-200000.0f, 420000.0f) : Between(-10000.0f, 12000.0f);
				Box.Y = Between(-8000.0f, 5000.0f);
				FitPlacement(Layout, Between(-180.0f, 180.0f), Box);
				SavedScene Scene;
				Scene.Layout = Layout;
				Scene.Objects = { { Brush, Box.X, Box.Y, Box.YawDeg } };
				ScenarioData Data;
				Data.bHasScene = true;
				Data.Scene = Scene;
				ScenarioData Read;
				if (!CheckScene(Scene).empty() || (i % 100 == 0
					&& (!DeserializeScenarioFromJson(SerializeScenarioToJson(Data), Read) || !CheckScene(Read.Scene).empty()))) ++Refused;
			}
		}
		Check(Refused == 0, "Every place that placing allows can be saved and loaded", std::to_string(Refused).c_str());
	}

	void TestOpenings()
	{
		using namespace VDS;
		auto Shoulder = [](int Layout, int i)
		{
			const float X = Road::ShoulderPeopleX[i];
			return IsClearOfOpenings(Layout, X, X, (i % 2 == 0 ? -1.0f : 1.0f) * Road::ShoulderPeopleY);
		};
		Check(!Shoulder(Layouts::TBone, 2) && !Shoulder(Layouts::SlipRoad, 2), "Nobody stands on the shoulder in a side or slip road's mouth");
		Check(Shoulder(Layouts::TBone, 0) && Shoulder(Layouts::TBone, 1) && Shoulder(Layouts::TBone, 3) && Shoulder(Layouts::Pileup, 2),
			"Everyone else on the shoulders stays");
		const float Left = Road::SideRoadCentreX - Road::SideRoadGapHalfW;
		Check(!IsClearOfOpenings(Layouts::TBone, Left - 299.0f, Left - 299.0f, -740.0f)
			&& IsClearOfOpenings(Layouts::TBone, Left - 301.0f, Left - 301.0f, -740.0f)
			&& !IsClearOfOpenings(Layouts::TBone, Left - 1000.0f, Left + 100.0f, -1300.0f), "People keep 3 m from an opening, walkers too");
		// 3 m at right angles to the slip road, which is more along the road.
		const float Angle = Road::SlipYawDeg * 3.14159265f / 180.0f;
		const float Edge = Road::MergeX + Road::SlipHalfW / std::sin(Angle);
		const float Spare = Road::PersonOpeningSpareCm / std::sin(Angle);
		Check(!IsClearOfOpenings(Layouts::SlipRoad, Edge + Spare - 2.0f, Edge + Spare - 2.0f, -Road::HalfW)
			&& IsClearOfOpenings(Layouts::SlipRoad, Edge + Spare + 2.0f, Edge + Spare + 2.0f, -Road::HalfW), "3 m from the slip road itself");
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
	// The game's own way of hitting a car: 1.3 times the real push, arriving in several contacts within a tenth of a second.
	void Crash(VDS::DeformationLattice& Car, VDS::Vec3 Point, VDS::Vec3 Dir, float Kmh, int Contacts, float Start)
	{
		for (int i = 0; i < Contacts; ++i)
		{
			VDS::ImpactEvent Hit;
			Hit.LocalPoint = Point;
			Hit.LocalDirection = Dir;
			Hit.ImpulseNs = 1.3f * Car.GetSpec().MassKg * Kmh / 3.6f / static_cast<float>(Contacts);
			Hit.ContactRadius = 1.15f;
			Hit.TimeSeconds = Start + 0.1f * static_cast<float>(i) / static_cast<float>(Contacts);
			Car.ApplyImpact(Hit);
		}
	}

	int PartsOff(const VDS::DeformationLattice& Car)
	{
		int Off = 0;
		for (int i = 0; i < static_cast<int>(VDS::DetachablePartId::Count); ++i)
		{
			Off += Car.IsPartDetached(static_cast<VDS::DetachablePartId>(i)) ? 1 : 0;
		}
		return Off;
	}

	bool LatchesHold(const VDS::DeformationLattice& Car)
	{
		return Car.GetPartStressRatio(VDS::DetachablePartId::DoorFrontLeft) < VDS::DoorLatchRatio
			&& Car.GetPartStressRatio(VDS::DetachablePartId::DoorFrontRight) < VDS::DoorLatchRatio
			&& Car.GetPartStressRatio(VDS::DetachablePartId::Bonnet) < VDS::BonnetLatchRatio;
	}

	// US government crash tests (NHTSA): see the figures beside CrushPerSpeed. No door, wheel, bonnet or bumper came off in them.
	// Windows, from NHTSA tests 14439 (wall, 56 km/h), 14383 (side, 62 km/h), and FMVSS 301 rear tests of 2013 and 2019 (80 km/h).
	void TestRealCrashWindows()
	{
		using Pane = VDS::GlassPaneId;
		for (const VDS::VehicleCategory Category : { VDS::VehicleCategory::Car, VDS::VehicleCategory::SUV, VDS::VehicleCategory::Van })
		{
			const VDS::Vec3 Size = VDS::GetVehicleSpec(Category).DimensionsMeters;
			const VDS::Vec3 Nose = { 0.0f, -Size.y * 0.1f, Size.z * 0.5f };
			const VDS::Vec3 Tail = { 0.0f, -Size.y * 0.1f, -Size.z * 0.5f };
			for (const int Contacts : { 1, 3, 10 })
			{
				VDS::DeformationLattice Wall(Category, 7, 4, 11), Faster(Category, 7, 4, 11), Rear(Category, 7, 4, 11), Parking(Category, 7, 4, 11);
				Crash(Wall, Nose, { 0.0f, 0.0f, -1.0f }, 56.0f, Contacts, 1.0f);
				Check(Wall.GetShatteredGlassCount() == 0, "A 56 km/h wall crash shatters no window");
				Crash(Faster, Nose, { 0.0f, 0.0f, -1.0f }, 80.0f, Contacts, 1.0f);
				Check(Faster.IsGlassShattered(Pane::Windscreen) && !Faster.IsGlassShattered(Pane::SideLeft), "An 80 km/h wall crash breaks the windscreen but not the side windows");
				Crash(Rear, Tail, { 0.0f, 0.0f, 1.0f }, 36.0f, Contacts, 1.0f);
				Check(Rear.IsGlassShattered(Pane::RearWindow) && Rear.GetShatteredGlassCount() == 1, "Being hit from behind at 80 km/h shatters the rear window and no other");
				Crash(Parking, Tail, { 0.0f, 0.0f, 1.0f }, 10.0f, Contacts, 1.0f);
				Check(Parking.GetShatteredGlassCount() == 0, "A 10 km/h bump shatters nothing");
				for (const float Along : { -0.7f, 0.0f, 0.7f })
				{
					VDS::DeformationLattice Door(Category, 7, 4, 11);
					Crash(Door, { Size.x * 0.5f, -Size.y * 0.1f, Along * Size.z * 0.5f }, { -1.0f, 0.0f, 0.0f }, 28.0f, Contacts, 1.0f);
					Check(Door.IsGlassShattered(Pane::SideRight) && Door.GetShatteredGlassCount() == 1, "A 62 km/h side test breaks the struck side's windows and no other");
				}
			}
			// Hits rarely land square: sweep where they land and how far the push leans.
			int WallBroke = 0, RearWrong = 0, SideWrong = 0;
			for (const float Height : { -0.6f, -0.1f, 0.4f, 0.84f })
			for (const float Across : { -0.7f, 0.0f, 0.7f })
			for (const float Tilt : { -30.0f, -15.0f, 0.0f, 15.0f, 30.0f })
			for (const float Turn : { -30.0f, -15.0f, 0.0f, 15.0f, 30.0f })
			{
				const float A = Turn * 0.0174533f, B = Tilt * 0.0174533f;
				const float Along = std::cos(A) * std::cos(B), Sideways = std::sin(A) * std::cos(B), Up = std::sin(B);
				VDS::DeformationLattice Wall(Category, 7, 4, 11), Rear(Category, 7, 4, 11), Door(Category, 7, 4, 11);
				Crash(Wall, { Across * Size.x * 0.5f, Height * Size.y * 0.5f, Size.z * 0.5f }, { Sideways, Up, -Along }, 56.0f, 5, 1.0f);
				WallBroke += Wall.GetShatteredGlassCount() > 0 ? 1 : 0;
				Crash(Rear, { Across * Size.x * 0.5f, Height * Size.y * 0.5f, -Size.z * 0.5f }, { Sideways, Up, Along }, 36.0f, 5, 1.0f);
				RearWrong += Rear.GetShatteredGlassCount() > (Rear.IsGlassShattered(Pane::RearWindow) ? 1u : 0u) ? 1 : 0;
				Crash(Door, { Size.x * 0.5f, Height * Size.y * 0.5f, Across * Size.z * 0.5f }, { -Along, Up, Sideways }, 28.0f, 5, 1.0f);
				// A push from behind on the rear corner may take the rear window too.
				const bool bRearCorner = Across < 0.0f && Sideways > 0.3f;
				SideWrong += Door.IsGlassShattered(Pane::SideLeft) || Door.IsGlassShattered(Pane::Windscreen) || (!bRearCorner && Door.IsGlassShattered(Pane::RearWindow)) ? 1 : 0;
			}
			if (WallBroke + RearWrong + SideWrong > 0) std::cout << "  (" << WallBroke << " wall, " << RearWrong << " rear, " << SideWrong << " side of 300 each)\n";
			Check(WallBroke == 0, "No 56 km/h wall crash shatters a window, wherever it lands and however it leans up to 30 degrees");
			Check(RearWrong == 0, "No hit from behind breaks any window but the rear one");
			Check(SideWrong == 0, "No side hit breaks any window but the struck side's, or the rear one from the rear corner");
			for (const VDS::Vec3& Lean : { VDS::Vec3{ 0.05f, -1.0f, 0.0f }, VDS::Vec3{ -0.05f, -1.0f, 0.0f }, VDS::Vec3{ -0.7f, -0.7f, 0.0f }, VDS::Vec3{ 0.7f, -0.7f, 0.0f }, VDS::Vec3{ 0.0f, -0.7f, -0.7f } })
			{
				VDS::DeformationLattice Roof(Category, 7, 4, 11);
				Crash(Roof, { Lean.x * -0.6f * Size.x, Size.y * 0.5f, 0.0f }, Lean, 28.0f, 5, 1.0f);
				Check(Roof.GetShatteredGlassCount() == static_cast<size_t>(Pane::Count), "Landing on the roof breaks every window, whichever way the car leans");
			}
		}
		for (const VDS::VehicleCategory Category : { VDS::VehicleCategory::Bus, VDS::VehicleCategory::Lorry })
		{
			const VDS::Vec3 Size = VDS::GetVehicleSpec(Category).DimensionsMeters;
			VDS::DeformationLattice Heavy(Category, 7, 4, 11), Gentle(Category, 7, 4, 11);
			Crash(Heavy, { 0.0f, -Size.y * 0.1f, Size.z * 0.5f }, { 0.0f, 0.0f, -1.0f }, 44.0f, 1, 1.0f);
			Crash(Gentle, { 0.0f, -Size.y * 0.1f, Size.z * 0.5f }, { 0.0f, 0.0f, -1.0f }, 20.0f, 1, 1.0f);
			Check(Heavy.GetShatteredGlassCount() == 4 && Gentle.GetShatteredGlassCount() == 0, "Buses and lorries keep their earlier window strengths");
		}
	}

	void TestRealCrashFigures()
	{
		for (const VDS::VehicleCategory Category : { VDS::VehicleCategory::Car, VDS::VehicleCategory::SUV, VDS::VehicleCategory::Van })
		{
			const VDS::Vec3 Size = VDS::GetVehicleSpec(Category).DimensionsMeters;
			const VDS::Vec3 Nose = { 0.0f, -Size.y * 0.1f, Size.z * 0.5f };
			const VDS::Vec3 Tail = { 0.0f, -Size.y * 0.1f, -Size.z * 0.5f };
			const VDS::Vec3 Side = { Size.x * 0.5f, -Size.y * 0.1f, 0.0f };
			const VDS::Vec3 Back = { 0.0f, 0.0f, -1.0f };
			const VDS::Vec3 Forward = { 0.0f, 0.0f, 1.0f };
			const VDS::Vec3 Across = { -1.0f, 0.0f, 0.0f };

			float Shallow = 1e9f, Deep = 0.0f;
			for (const int Contacts : { 1, 3, 10 })
			{
				VDS::DeformationLattice Wall(Category, 7, 4, 11);
				Crash(Wall, Nose, Back, 56.0f, Contacts, 1.0f);
				Shallow = std::min(Shallow, Wall.GetMaxDisplacementMeters());
				Deep = std::max(Deep, Wall.GetMaxDisplacementMeters());
				Check(PartsOff(Wall) == 0 && LatchesHold(Wall), "A 56 km/h wall crash leaves every part on, as in the real tests");
			}
			Check(Shallow > 0.43f && Deep < 0.79f, "A 56 km/h wall crushes the nose about 0.61 m, within 30%");
			Check(Deep < Shallow * 1.15f, "Crush hardly depends on how many contacts the crash arrives in");

			VDS::DeformationLattice Rear(Category, 7, 4, 11), Fast(Category, 7, 4, 11), Bumped(Category, 7, 4, 11), Once(Category, 7, 4, 11), Twice(Category, 7, 4, 11);
			Crash(Rear, Tail, Forward, 36.0f, 5, 1.0f);
			Check(PartsOff(Rear) == 0 && LatchesHold(Rear) && Rear.GetMaxDisplacementMeters() > 0.20f && Rear.GetMaxDisplacementMeters() < 0.45f,
				"Being hit from behind at 80 km/h crushes the tail 0.26 to 0.40 m and leaves every part on");
			for (const float Along : { -0.7f, -0.4f, 0.0f, 0.4f, 0.7f })
			{
				VDS::DeformationLattice Door(Category, 7, 4, 11);
				Crash(Door, { Side.x, Side.y, Along * Size.z * 0.5f }, Across, 28.0f, 5, 1.0f);
				Check(PartsOff(Door) == 0 && LatchesHold(Door) && Door.GetMaxDisplacementMeters() > 0.15f && Door.GetMaxDisplacementMeters() < 0.35f,
					"A 62 km/h side test crushes the side about 0.23 m wherever it lands and leaves every part on");
			}
			for (const float Degrees : { 15.0f, 30.0f, 45.0f, 60.0f })
			{
				const float Angle = Degrees * 0.0174533f;
				VDS::DeformationLattice Angled(Category, 7, 4, 11);
				Crash(Angled, Nose, { -std::sin(Angle), 0.0f, -std::cos(Angle) }, 56.0f, 5, 1.0f);
				Check(PartsOff(Angled) == 0 && LatchesHold(Angled) && Angled.GetMaxDisplacementMeters() < Deep * 1.1f, "An angled hit on the nose goes no deeper than a square one");
			}
			{
				// A light scrape just before the wall must not hide part of the crash.
				VDS::DeformationLattice Clean(Category, 7, 4, 11);
				Crash(Clean, Nose, Back, 80.0f, 10, 2.0f);
				for (const float Lead : { 0.3f, 0.55f, 0.6f })
				{
					VDS::DeformationLattice Scraped(Category, 7, 4, 11);
					for (float T = 2.0f - Lead; T < 1.99f; T += 0.05f)
					{
						Crash(Scraped, Nose, Back, 1.8f, 1, T);
					}
					Crash(Scraped, Nose, Back, 80.0f, 10, 2.0f);
					Check(Scraped.GetMaxDisplacementMeters() >= Clean.GetMaxDisplacementMeters() - 0.001f && PartsOff(Scraped) >= PartsOff(Clean),
						"Scraping along first never makes the crash after it milder");
				}
				VDS::DeformationLattice WrongWay(Category, 7, 4, 11), RightWay(Category, 7, 4, 11);
				Crash(WrongWay, Tail, Back, 36.0f, 5, 1.0f);
				Crash(RightWay, Tail, Forward, 36.0f, 5, 1.0f);
				Check(WrongWay.GetMaxDisplacementMeters() == RightWay.GetMaxDisplacementMeters(), "A push reported the wrong way round still dents inwards");
				VDS::ImpactEvent Mad;
				Mad.LocalPoint = Nose;
				Mad.ImpulseNs = 1.0e38f;
				RightWay.ApplyImpact(Mad);
				Crash(RightWay, Nose, Back, 40.0f, 3, 5.0f);
				Check(std::isfinite(RightWay.GetMaxDisplacementMeters()) && RightWay.GetFrontDamageRatio() > 0.0f, "An absurd push is ignored and the car still crumples later");
			}
			Crash(Fast, Nose, Back, 110.0f, 5, 1.0f);
			Check(Fast.IsPartDetached(VDS::DetachablePartId::FrontBumper) && Fast.IsPartDetached(VDS::DetachablePartId::Bonnet),
				"Far beyond the tested speeds the front bumper and bonnet do come off");

			for (int i = 0; i < 20; ++i)
			{
				Crash(Bumped, Nose, Back, 5.0f, 1, 1.0f + 2.0f * static_cast<float>(i));
			}
			Check(PartsOff(Bumped) == 0 && Bumped.GetMaxDisplacementMeters() < 0.10f,
				"Twenty car park bumps neither strip the car nor cave it in");

			Crash(Once, Nose, Back, 40.0f, 3, 1.0f);
			Crash(Twice, Nose, Back, 40.0f, 3, 1.0f);
			Crash(Twice, Nose, Back, 40.0f, 3, 5.0f);
			const float Ratio = Twice.GetMaxDisplacementMeters() / Once.GetMaxDisplacementMeters();
			Check(Ratio > 1.25f && Ratio < 1.6f, "A second equal crash adds about 41%, not as much again");
			Check(Twice.GetPartStressRatio(VDS::DetachablePartId::FrontBumper) > Once.GetPartStressRatio(VDS::DetachablePartId::FrontBumper),
				"A hard first crash weakens the bumper for the second");

				Twice.Reset();
			Crash(Twice, Nose, Back, 40.0f, 3, 1.0f);
			Check(std::fabs(Twice.GetMaxDisplacementMeters() - Once.GetMaxDisplacementMeters()) < 1e-5f,
				"A reset car crashes exactly like a new one");
		}
	}

	void TestLatchesGiveBeforeHinges()
	{
		using EPart = VDS::DetachablePartId;
		for (const VDS::VehicleCategory Category : { VDS::VehicleCategory::Car, VDS::VehicleCategory::SUV, VDS::VehicleCategory::Van })
		{
			const VDS::Vec3 Size = VDS::GetVehicleSpec(Category).DimensionsMeters;
			VDS::DeformationLattice Car(Category, 7, 4, 11);
			for (int Round = 0; Round < 2; ++Round)
			{
				int LooseAt[static_cast<int>(EPart::Count)] = {};
				bool bOrder = true, bOnce = true, bNoneTwice = true;
				for (int i = 0; i < 60; ++i)
				{
					VDS::ImpactEvent Hit;
					Hit.LocalPoint = { 0.0f, -Size.y * 0.1f, Size.z * 0.5f };
					Hit.LocalDirection = { 0.0f, 0.0f, -1.0f };
					Hit.ImpulseNs = 1.3f * Car.GetSpec().MassKg * 0.5f;
					Hit.ContactRadius = 1.15f;
					Hit.TimeSeconds = 1.0f + 0.002f * static_cast<float>(i);
					const VDS::ImpactResult Res = Car.ApplyImpact(Hit);
					for (const EPart Part : Res.LoosenedParts)
					{
						bOnce = bOnce && LooseAt[static_cast<int>(Part)] == 0;
						bOrder = bOrder && !Car.IsPartDetached(Part) && VDS::GetLatchRatio(Part) > 0.0f;
						LooseAt[static_cast<int>(Part)] = i + 1;
					}
					for (const VDS::DetachedPartEvent& Off : Res.DetachedParts)
					{
						const int Loose = LooseAt[static_cast<int>(Off.Part)];
						bNoneTwice = bNoneTwice && (VDS::GetLatchRatio(Off.Part) == 0.0f || (Loose > 0 && Loose <= i));
					}
				}
				Check(LooseAt[static_cast<int>(EPart::Bonnet)] > 0 && LooseAt[static_cast<int>(EPart::FrontBumper)] > 0, "A hard crash springs the bonnet and loosens the bumper");
				Check(bOrder && bOnce && bNoneTwice, "Each latch gives once, and before its part comes off");
				Car.Reset();
			}
		}
	}

	// No published tests here, so only the minimum: knocks at walking pace and gentle crashes leave them whole.
	void TestHeavyVehicleParts()
	{
		for (const VDS::VehicleCategory Category : { VDS::VehicleCategory::Bus, VDS::VehicleCategory::Lorry })
		{
			const VDS::Vec3 Size = VDS::GetVehicleSpec(Category).DimensionsMeters;
			const VDS::Vec3 Points[] = { { 0.0f, -Size.y * 0.1f, Size.z * 0.5f }, { 0.0f, -Size.y * 0.1f, -Size.z * 0.5f }, { Size.x * 0.5f, 0.0f, Size.z * 0.11f } };
			const VDS::Vec3 Pushes[] = { { 0.0f, 0.0f, -1.0f }, { 0.0f, 0.0f, 1.0f }, { -1.0f, 0.0f, 0.0f } };
			for (int Face = 0; Face < 3; ++Face)
			{
				VDS::DeformationLattice Bumped(Category, 7, 4, 11), Fast(Category, 7, 4, 11);
				for (int i = 0; i < 50; ++i)
				{
					Crash(Bumped, Points[Face], Pushes[Face], 8.0f, 1, 1.0f + 2.0f * static_cast<float>(i));
				}
				Check(PartsOff(Bumped) == 0, "Fifty slow bumps to the nose, tail or door take nothing off a bus or lorry");
				for (const int Contacts : { 1, 3, 10, 24 })
				{
					VDS::DeformationLattice Slow(Category, 7, 4, 11);
					Crash(Slow, Points[Face], Pushes[Face], 20.0f, Contacts, 1.0f);
					Check(PartsOff(Slow) == 0, "A bus or lorry keeps its parts in a 20 km/h crash, however many contacts it arrives in");
				}
				Crash(Fast, Points[Face], Pushes[Face], 60.0f, 5, 1.0f);
				Check(PartsOff(Fast) > 0, "A bus or lorry loses parts in a 60 km/h crash");
			}
		}
	}

	bool Near(float Value, float Expected, float Tolerance)
	{
		return std::fabs(Value - Expected) <= Tolerance;
	}

	bool NearPct(float Value, float Expected)
	{
		return Near(Value, Expected, Expected * 0.01f);
	}

	VDS::InjuryModel StruckByCar(float Kmh)
	{
		VDS::InjuryModel Model;
		Model.Reset(VDS::BodyProfile{});
		VDS::StrikeInput In;
		In.SpeedMps = Kmh / 3.6f;
		In.bFromLeft = true;
		const VDS::StrikeResult Res = VDS::MakeVehicleStrike(In);
		for (int i = 0; i < Res.Count; ++i)
		{
			Model.ApplyImpact(Res.Impacts[i]);
		}
		return Model;
	}

	VDS::InjuryModel Belted(float Kmh)
	{
		VDS::InjuryModel Model;
		Model.Reset(VDS::BodyProfile{});
		Model.ApplyBeltedCrash(Kmh / 3.6f, 0.0f);
		return Model;
	}

	bool AnySevered(const VDS::InjuryModel& Model)
	{
		for (int r = 0; r < VDS::RegionCount; ++r)
		{
			if (Model.Get(static_cast<VDS::BodyRegion>(r)).bSevered)
			{
				return true;
			}
		}
		return false;
	}

	void TestInjuryModel()
	{
		using namespace VDS;

		float Trace[100];
		for (float& G : Trace)
		{
			G = 100.0f;
		}
		Check(NearPct(HicFromTrace(Trace, 100, 0.0001f), 1000.0f), "HIC of 100 g for 10 ms is 1000");
		Check(NearPct(HicHalfSine(5.0f, 0.010f), 237.8f), "HIC half-sine 5 m/s 10 ms");
		Check(NearPct(HicHalfSine(10.0f, 0.010f), 1345.0f) && NearPct(HicHalfSine(10.0f, 0.015f), 732.0f) && NearPct(HicHalfSine(10.0f, 0.030f), 240.0f),
			"HIC half-sine 10 m/s at 10, 15 and 30 ms");

		Check(Near(RiskSkullFracture(700.0f), 0.313f, 0.002f), "Skull fracture risk at HIC 700");
		Check(Near(RiskHeadAis3(700.0f), 0.112f, 0.002f) && Near(RiskHeadAis3(1000.0f), 0.231f, 0.002f), "Head AIS3+ risk at HIC 700 and 1000");
		Check(Near(RiskChestAis3(63.0f, false), 0.513f, 0.002f) && Near(RiskChestAis3(52.0f, true), 0.526f, 0.002f), "Chest AIS3+ risk male and female");
		Check(Near(RiskNeckAis3(1.0f), 0.221f, 0.002f), "Neck AIS3+ risk at Nij 1");
		Check(Near(RiskFemurAis2(10.0f, false), 0.355f, 0.002f) && Near(RiskFemurAis2(10.0f, true), 0.861f, 0.002f), "Femur AIS2+ risk male and female");

		for (const bool bFemale : { false, true })
		{
			float Total = 0.0f;
			for (int r = 0; r < RegionCount; ++r)
			{
				Total += SegmentMassFraction(static_cast<BodyRegion>(r), bFemale);
			}
			Check(Near(Total, 1.0f, 0.002f), "Segment mass fractions add up to the whole body");
		}

		Check(StruckByCar(15.0f).MaxAis() == 0, "Car strike 15 km/h does no injury");
		Check(StruckByCar(30.0f).MaxAis() == 2 && StruckByCar(30.0f).Status() != Consciousness::Dead, "Car strike 30 km/h is moderate");
		{
			const InjuryModel M = StruckByCar(37.0f);
			Check(M.MaxAis() == 2 && M.Status() != Consciousness::Dead && M.Get(BodyRegion::ShinL).bFractured, "Car strike 37 km/h breaks the near shin");
		}
		{
			const InjuryModel M = StruckByCar(50.0f);
			Check(Near(M.Get(BodyRegion::Head).Metric, 1419.0f, 15.0f) && M.MaxAis() == 4 && M.Status() == Consciousness::Unconscious,
				"Car strike 50 km/h: HIC about 1419, MAIS 4, unconscious and alive");
		}
		Check(StruckByCar(64.0f).Status() == Consciousness::Dead, "Car strike 64 km/h is fatal");
		Check(StruckByCar(80.0f).Status() == Consciousness::Dead && !AnySevered(StruckByCar(80.0f)), "Car strike 80 km/h severs nothing");
		{
			InjuryModel M = StruckByCar(100.0f);
			LimbCut Cut = LimbCut::Count;
			const bool bFirst = M.ConsumeSever(Cut);
			const LimbCut First = Cut;
			const bool bSecond = M.ConsumeSever(Cut);
			Check(bFirst && First == LimbCut::KneeL && !bSecond && M.Get(BodyRegion::ShinL).bSevered && !M.Get(BodyRegion::ShinR).bSevered,
				"Car strike 100 km/h severs the near knee, reported once");
		}

		for (const float Load : { 3600.0f, 54000.0f })
		{
			InjuryModel M;
			M.Reset(BodyProfile{});
			RegionImpact Wheel;
			Wheel.Region = BodyRegion::ShinR;
			Wheel.Kind = ImpactKind::Crush;
			Wheel.ForceN = Load;
			M.ApplyImpact(Wheel);
			const RegionInjury& Shin = M.Get(BodyRegion::ShinR);
			LimbCut Cut = LimbCut::Count;
			Check(Shin.bFractured && Shin.bSevered == (Load > 25000.0f) && M.ConsumeSever(Cut) == Shin.bSevered,
				"Wheel on shin: a car breaks it, a lorry severs it");
		}

		Check(Belted(30.0f).MaxAis() <= 1, "Belted 30 km/h is minor");
		{
			const InjuryModel M = Belted(70.0f);
			Check(M.MaxAis() >= 2 && M.MaxAis() <= 3 && M.Status() == Consciousness::Unconscious, "Belted 70 km/h is serious and knocks out");
		}
		Check(Belted(100.0f).Status() == Consciousness::Dead, "Belted 100 km/h is fatal");

		float T = -1.0f;
		Vec3 N;
		const Vec3 Half(2.5f, 1.2f, 1.6f);
		Check(SweptBoxHit({ 2.8f, 0.0f, 0.0f }, { -5.5f, 0.0f, 0.0f }, Half, T, N) && T > 0.0f && T < 1.0f && N.x > 0.5f,
			"Swept box catches a person a fast car passes within one step");
		Check(!SweptBoxHit({ 2.8f, 1.7f, 0.0f }, { -5.5f, 0.0f, 0.0f }, Half, T, N), "Swept box misses a person beside the car");
		Check(SweptBoxHit({ 2.4f, 0.0f, 0.0f }, { -0.1f, 0.0f, 0.0f }, Half, T, N) && T == 0.0f && N.x > 0.5f,
			"Swept box reports a start inside as an immediate hit on the nearest face");

		bool bMonotonic = true;
		int PrevAis[RegionCount] = {};
		for (int Kmh = 0; Kmh <= 150; ++Kmh)
		{
			const InjuryModel M = StruckByCar(static_cast<float>(Kmh));
			for (int r = 0; r < RegionCount; ++r)
			{
				const int Ais = M.Get(static_cast<BodyRegion>(r)).Ais;
				bMonotonic = bMonotonic && Ais >= PrevAis[r];
				PrevAis[r] = Ais;
			}
		}
		Check(bMonotonic, "Injury never falls as impact speed rises");

		InjuryModel M = StruckByCar(150.0f);
		M.Reset(BodyProfile{});
		LimbCut Cut = LimbCut::Count;
		Check(M.MaxAis() == 0 && M.InjurySeverityScore() == 0 && M.Status() == Consciousness::Unhurt && !M.ConsumeSever(Cut), "Reset clears every injury");
	}
	void TestSeverEase()
	{
		using namespace VDS;

		// The same blows with and without the ease: only which limbs are off may differ, and only by more.
		bool bSame = true;
		bool bOnlyMore = true;
		int Extra = 0;
		for (const bool bFemale : { false, true })
		{
			for (const float Tolerance : { 0.8f, 1.0f, 1.25f })
			{
				for (int Step = 0; Step <= 120; ++Step)
				{
					BodyProfile Profile;
					Profile.bFemale = bFemale;
					Profile.Tolerance = Tolerance;
					InjuryModel Plain, Eased;
					Plain.Reset(Profile);
					Eased.SetSeverEase(0.65f);
					Eased.Reset(Profile);
					StrikeInput In;
					In.SpeedMps = Step * 0.5f;
					In.bFlatFront = (Step & 1) != 0;
					const StrikeResult Res = MakeVehicleStrike(In);
					for (int i = 0; i < Res.Count; ++i)
					{
						Plain.ApplyImpact(Res.Impacts[i]);
						Eased.ApplyImpact(Res.Impacts[i]);
					}
					for (int r = 0; r < RegionCount; ++r)
					{
						RegionImpact Edge;
						Edge.Region = static_cast<BodyRegion>(r);
						Edge.DeltaVMps = Step * 0.4f;
						Edge.bEdgeContact = true;
						RegionImpact Wheel;
						Wheel.Region = Edge.Region;
						Wheel.Kind = ImpactKind::Crush;
						Wheel.ForceN = Step * 300.0f;
						for (const RegionImpact& Impact : { Edge, Wheel })
						{
							bSame = bSame && Plain.ApplyImpact(Impact) == Eased.ApplyImpact(Impact);
						}
					}
					for (int r = 0; r < RegionCount; ++r)
					{
						const RegionInjury& A = Plain.Get(static_cast<BodyRegion>(r));
						const RegionInjury& B = Eased.Get(static_cast<BodyRegion>(r));
						bSame = bSame && A.Ais == B.Ais && A.bFractured == B.bFractured && A.PeakG == B.PeakG
							&& A.PeakForceN == B.PeakForceN && A.Metric == B.Metric;
						bOnlyMore = bOnlyMore && (B.bSevered || !A.bSevered);
						Extra += B.bSevered && !A.bSevered ? 1 : 0;
					}
					bSame = bSame && Plain.Status() == Eased.Status() && Plain.InjurySeverityScore() == Eased.InjurySeverityScore();
				}
			}
		}
		Check(bSame, "The same blows give the same injuries, deaths and score with the ease");
		Check(bOnlyMore && Extra > 0, "Sever ease only takes more limbs off");

		auto ShinOff = [](float Ease, float Kmh)
		{
			InjuryModel M;
			M.SetSeverEase(Ease);
			M.Reset(BodyProfile{});
			RegionImpact I;
			I.Region = BodyRegion::ShinL;
			I.Kind = ImpactKind::Padded;
			I.DeltaVMps = Kmh / 3.6f;
			I.bEdgeContact = true;
			M.ApplyImpact(I);
			return M.Get(BodyRegion::ShinL).bSevered;
		};
		Check(!ShinOff(0.65f, 59.0f) && ShinOff(0.65f, 61.0f) && !ShinOff(1.0f, 91.0f) && ShinOff(1.0f, 93.0f),
			"A shin goes at about 60 km/h with the ease, 92 without");
		Check(ShinOff(0.0f, 38.0f) && !ShinOff(0.0f, 36.0f) && !ShinOff(3.0f, 91.0f), "Sever ease is held between 0.4 and 1");
	}

	/** A run in which the player has driven but touched nothing. */
	VDS::ChallengeRun DrivenRun(VDS::ChallengeMode Mode, int Layout)
	{
		VDS::ChallengeRun Run;
		Run.Start(VDS::GetChallengeSpec(Mode, Layout));
		Run.NoteInput(1.0f, false);
		return Run;
	}

	VDS::ChallengeRun StartRun(VDS::ChallengeMode Mode, int Layout)
	{
		VDS::ChallengeRun Run = DrivenRun(Mode, Layout);
		Run.SetInvolved();
		return Run;
	}

	void Damage(VDS::ChallengeRun& Run, uint32_t Id, float Ratio = 0.1f, bool bPlayer = false, bool bTouched = false)
	{
		Run.RecordDamage({ Id, bPlayer, bTouched, 10000.0, Ratio, 0, 0, 0.0f });
	}

	/** Ticks a tenth of a second at a time. */
	void Advance(VDS::ChallengeRun& Run, float Seconds, const VDS::ChallengeFacts& Facts = {})
	{
		for (int i = 0; i < static_cast<int>(Seconds * 10.0f + 0.5f); ++i) Run.Tick(0.1f, Facts);
	}

	/** A car-sized vehicle on the road, heading the way it moves or along X when still. */
	VDS::ChallengeVehicle Car(float X, float Y, float SpeedX, bool bWreck = false, float YawDeg = 0.0f, float HalfLength = 225.0f)
	{
		const float Rad = YawDeg * 3.14159265f / 180.0f;
		VDS::ChallengeVehicle V;
		V.Box.Centre = { X, Y, 70.0f };
		V.Box.Axis[0] = { std::cos(Rad), std::sin(Rad), 0.0f };
		V.Box.Axis[1] = { -std::sin(Rad), std::cos(Rad), 0.0f };
		V.Box.Axis[2] = { 0.0f, 0.0f, 1.0f };
		V.Box.Half = { HalfLength, 92.0f, 70.0f };
		V.Velocity = { SpeedX, 0.0f, 0.0f };
		V.bWreck = bWreck;
		return V;
	}

	VDS::ChallengeFacts FactsOf(const std::vector<VDS::ChallengeVehicle>& Vehicles)
	{
		return VDS::GetChallengeFacts(Vehicles.data(), Vehicles.size());
	}

	void TestBlastBonus()
	{
		using Mode = VDS::ChallengeMode;
		// Twenty wrecks either way, each damaged alike: flat out, or with two blasts that each catch four.
		VDS::ChallengeRun Flat = StartRun(Mode::PileUp, 0);
		for (uint32_t Id = 1; Id <= 20; ++Id)
		{
			Damage(Flat, Id);
			Advance(Flat, 0.5f);
		}
		VDS::ChallengeRun Blaster = StartRun(Mode::PileUp, 0);
		uint32_t Id = 1;
		for (int Round = 0; Round < 2; ++Round)
		{
			for (int i = 0; i < 6; ++i)
			{
				Damage(Blaster, Id++);
				Advance(Blaster, 0.5f);
			}
			Advance(Blaster, 1.0f);
			Blaster.TryBlast();
			Advance(Blaster, 0.3f);
			for (int i = 0; i < 4; ++i) Damage(Blaster, Id++);
			Advance(Blaster, 3.0f);
		}
		Check(Flat.GetWrecks() == 20 && Blaster.GetWrecks() == 20 && Blaster.GetBlastsUsed() == 2, "Both runs wreck twenty");
		Check(Flat.GetBlastBonus() == 0.0 && std::fabs(Blaster.GetBlastBonus() - 200000.0) < 0.01
			&& Flat.GetScore() < 0.7 * Blaster.GetScore(), "A flat run scores clearly less than one with well-timed blasts");

		VDS::ChallengeRun Late = StartRun(Mode::PileUp, 0);
		for (uint32_t Wreck = 1; Wreck <= 5; ++Wreck) Damage(Late, Wreck);
		Late.TryBlast();
		Damage(Late, 1); // already wrecked
		Advance(Late, 2.5f);
		Damage(Late, 6);
		Check(Late.GetBlastBonus() == 0.0, "No bonus for one already wrecked, or wrecked long after the blast");
		Check(VDS::GetChallengeSpec(Mode::RushHour, 0).BlastWreckBonus == 0.0 && VDS::GetChallengeSpec(Mode::Roadblock, 0).BlastWreckBonus == 0.0,
			"Only Pile-Up pays for blasts");
	}

	/**
	 * Drives one lane at a road end, braking as the vehicles do, with the planner looking four times a second.
	 * False if two ever touch, one runs off or one is still moving at the end of it.
	 */
	// With MoveEvery set, the first is moved to the other end that often, once it is in the end zone.
	bool RunEndQueue(std::vector<VDS::EndQueueVehicle> Lane, float& OutNearestEndCm, int MoveEvery = 0)
	{
		constexpr float Step = 0.05f;
		for (int Tick = 0; Tick < 20000; ++Tick)
		{
			if (MoveEvery > 0 && Tick > 0 && Tick % MoveEvery == 0 && Lane.size() > 1 && Lane[0].ToEndCm <= VDS::EndZoneCm)
			{
				Lane.erase(Lane.begin());
			}
			if (Tick % 5 == 0)
			{
				const std::vector<bool> Hold = VDS::PlanEndQueue(Lane);
				for (size_t i = 0; i < Lane.size(); ++i) Lane[i].bHeld = Hold[i];
			}
			for (VDS::EndQueueVehicle& V : Lane)
			{
				const float Speed = V.bHeld ? V.SpeedMps * std::exp(-3.5f * Step) : std::min(V.CruiseMps, V.SpeedMps + 3.0f * Step);
				V.ToEndCm -= (V.bHeld ? (V.SpeedMps - Speed) / 3.5f : Speed * Step) * 100.0f;
				V.SpeedMps = Speed;
			}
			// Built in order, the first nearest the end.
			for (size_t i = 0; i < Lane.size(); ++i)
			{
				if (Lane[i].ToEndCm - Lane[i].HalfLengthCm < 0.0f) return false;
				if (i > 0 && Lane[i].ToEndCm - Lane[i - 1].ToEndCm < Lane[i].HalfLengthCm + Lane[i - 1].HalfLengthCm) return false;
			}
		}
		OutNearestEndCm = Lane[0].ToEndCm - Lane[0].HalfLengthCm;
		for (const VDS::EndQueueVehicle& V : Lane) if (V.SpeedMps > 0.01f) return false;
		return true;
	}

	void TestEndQueue()
	{
		std::mt19937 Random(1234);
		auto Between = [&Random](float Min, float Max) { return std::uniform_real_distribution<float>(Min, Max)(Random); };
		bool bClear = true;
		bool bNearEnd = true;
		for (int Case = 0; Case < 500; ++Case)
		{
			const float Speed = Between(5.0f, 44.0f);
			std::vector<VDS::EndQueueVehicle> Lane;
			float ToEnd = VDS::EndZoneCm + Between(0.0f, 5000.0f);
			const int Count = 1 + static_cast<int>(Between(0.0f, 7.99f));
			for (int i = 0; i < Count; ++i)
			{
				const float Half = Between(200.0f, 900.0f);
				if (i > 0) ToEnd += Lane.back().HalfLengthCm + Half + Between(200.0f, 4000.0f);
				Lane.push_back({ ToEnd, Half, Speed, Speed, false });
			}
			float Nose = 0.0f;
			bClear &= RunEndQueue(Lane, Nose);
			bNearEnd &= Nose < 500.0f + Speed * 25.0f + 50.0f;
		}
		Check(bClear, "Traffic queueing at a road end never touches the one in front or runs off");
		Check(bNearEnd, "The first of a queue stops within a quarter of a second's driving of its place");

		// The first is moved away and the next pulls off from rest, with others still coming on.
		bool bReleaseClear = true;
		for (int Case = 0; Case < 5000; ++Case)
		{
			const float Speed = Between(5.0f, 44.0f);
			std::vector<VDS::EndQueueVehicle> Lane;
			float ToEnd = VDS::EndZoneCm + Between(0.0f, 5000.0f);
			const int Count = 2 + static_cast<int>(Between(0.0f, 6.99f));
			for (int i = 0; i < Count; ++i)
			{
				const float Half = Between(200.0f, 900.0f);
				const float Gap = Between(0.0f, 1.0f) < 0.2f ? Between(4000.0f, 30000.0f) : Between(200.0f, 4000.0f);
				if (i > 0) ToEnd += Lane.back().HalfLengthCm + Half + Gap;
				Lane.push_back({ ToEnd, Half, Speed, Speed, false });
			}
			float Nose = 0.0f;
			bReleaseClear &= RunEndQueue(Lane, Nose, 20 + static_cast<int>(Between(0.0f, 600.0f)));
		}
		Check(bReleaseClear, "Traffic never touches one that pulls off again when the first is moved away");

		// Away from the end, one stopped or slow with followers close behind is left to be run into.
		bool bLeftAlone = true;
		for (int Case = 0; Case < 500; ++Case)
		{
			const float Speed = Between(5.0f, 44.0f);
			const float Zone = VDS::EndZoneCm + Speed * Speed / 6.0f * 100.0f;
			float ToEnd = Zone + 4.0f * 650.0f + Between(1.0f, 100000.0f); // and the queue the four could make
			std::vector<VDS::EndQueueVehicle> Lane = { { ToEnd, 225.0f, Speed * Between(0.0f, 0.7f), Speed, false } };
			for (int i = 0; i < 3; ++i)
			{
				ToEnd += 450.0f + Between(100.0f, 1000.0f);
				Lane.push_back({ ToEnd, 225.0f, Speed, Speed, false });
			}
			// Far enough out that the end itself asks nothing of them.
			for (const bool bHold : VDS::PlanEndQueue(Lane)) bLeftAlone &= !bHold;
		}
		Check(bLeftAlone, "No traffic is held for one that has stopped away from the end");

		// The first has stopped; one far behind comes on faster.
		float Nose = 0.0f;
		Check(RunEndQueue({ { 1000.0f, 450.0f, 0.0f, 20.0f, true }, { 30000.0f, 225.0f, 40.0f, 40.0f, false } }, Nose),
			"A faster one stops behind a stopped one");
		const std::vector<bool> Held = VDS::PlanEndQueue({ { 2000.0f, 225.0f, 0.0f, 20.0f, true } });
		const std::vector<bool> Room = VDS::PlanEndQueue({ { 4000.0f, 225.0f, 0.0f, 20.0f, true } });
		Check(Held[0] && !Room[0], "One held goes on again only with room to get up to speed and stop");
		const std::vector<bool> Cruising = VDS::PlanEndQueue({ { 30000.0f, 225.0f, 20.0f, 20.0f, false }, { 31000.0f, 225.0f, 20.0f, 20.0f, false } });
		Check(!Cruising[0] && !Cruising[1], "Traffic far from the end is left alone");
	}

	void TestChallengeFacts()
	{
		const VDS::ChallengeVehicle Wreck = Car(5000.0f, 65.0f, 0.0f, true);
		const VDS::ChallengeFacts Clear = FactsOf({ Wreck, Car(1000.0f, 360.0f, 2000.0f) });
		Check(!Clear.bTrafficInbound && Clear.bMovingTrafficLeft && !Clear.bDamagedMoving, "Traffic in the next lane with clear space is not inbound");
		{
			VDS::ChallengeRun Run = StartRun(VDS::ChallengeMode::PileUp, 0);
			Damage(Run, 1);
			Advance(Run, 4.2f, Clear);
			Check(Run.GetEndReason() == VDS::ChallengeEnd::Settled, "A car looping past a wreck with clear space lets the run settle");
		}
		Check(FactsOf({ Wreck, Car(1000.0f, 0.0f, 2000.0f) }).bTrafficInbound, "Traffic in the wreck's lane is inbound");
		Check(FactsOf({ Car(5000.0f, 0.0f, 0.0f, true, 90.0f, 600.0f), Car(1000.0f, 540.0f, 2000.0f) }).bTrafficInbound,
			"A lorry lying across the road is inbound for the lanes it covers");
		Check(FactsOf({ Wreck, Car(9000.0f, 0.0f, -2000.0f) }).bTrafficInbound, "Oncoming traffic is inbound");
		Check(!FactsOf({ Wreck, Car(6000.0f, 0.0f, 2000.0f) }).bTrafficInbound && !FactsOf({ Wreck, Car(4000.0f, 0.0f, -2000.0f) }).bTrafficInbound,
			"A vehicle already past is not inbound");
		Check(!FactsOf({ Car(30000.0f, 0.0f, 0.0f, true), Car(1000.0f, 0.0f, 2000.0f) }).bTrafficInbound, "Nothing beyond 150 m is inbound");

		const VDS::ChallengeVehicle Rolling = Car(1000.0f, 0.0f, 500.0f, true);
		Check(!FactsOf({ Rolling }).bDamagedMoving && !FactsOf({ Rolling, Car(8000.0f, 0.0f, 0.0f) }).bDamagedMoving
			&& !FactsOf({ Rolling, Car(3000.0f, 400.0f, 0.0f) }).bDamagedMoving, "A wreck rolling on alone does not hold the run open");
		Check(FactsOf({ Rolling, Car(6000.0f, 0.0f, 0.0f) }).bDamagedMoving, "A wreck with something to hit within 60 m does");
		VDS::ChallengeVehicle Fallen = Car(1000.0f, 0.0f, 500.0f, true);
		Fallen.Box.Centre.z = -400.0f;
		const VDS::ChallengeFacts Below = FactsOf({ Fallen, Car(2000.0f, 0.0f, 0.0f, true) });
		Check(!Below.bDamagedMoving && !Below.bTrafficInbound, "Vehicles that have fallen below the road are ignored");
	}

	void TestChallengeInvolvement()
	{
		using Mode = VDS::ChallengeMode;
		using State = VDS::ChallengeState;
		{
			VDS::ChallengeRun Run = DrivenRun(Mode::PileUp, 0);
			Damage(Run, 1, 0.5f);
			Damage(Run, 2, 0.5f);
			Check(Run.GetState() == State::Ready && Run.GetScore() == 0.0 && !Run.IsInvolved(), "Traffic crashing by itself scores nothing");
			Damage(Run, 9, 0.1f, true);
			Check(!Run.IsInvolved() && Run.GetState() == State::Ready, "The player's own damage alone involves nobody");
			Run.SetInvolved();
			Check(Run.GetScore() == 0.0 && Run.GetWrecks() == 0, "Earlier damage does not count once the player is involved");
			Damage(Run, 1, 0.1f);
			Check(Run.GetWrecks() == 1 && std::fabs(Run.GetScore() - 6000.0) < 0.01, "Only damage after involvement scores");
		}
		{
			VDS::ChallengeRun Run = DrivenRun(Mode::PileUp, 0);
			Damage(Run, 1, 0.1f, false, true);
			Check(Run.IsInvolved() && Run.GetWrecks() == 1, "Touching a vehicle involves the player");
			VDS::ChallengeRun Alone = DrivenRun(Mode::PileUp, 0);
			Damage(Alone, 9, 0.8f, true);
			Advance(Alone, 31.0f);
			Check(Alone.GetState() == State::Finished && Alone.GetEndReason() == VDS::ChallengeEnd::NoCrash && Alone.GetScore() == 0.0,
				"Wrecking alone against a barrier ends by itself as no crash");
			Advance(Run, 1.0f);
			VDS::ChallengeRun Drums = DrivenRun(Mode::PileUp, 0);
			Drums.SetInvolved();
			Damage(Drums, 1);
			Check(Drums.GetWrecks() == 1, "Setting off drums involves the player");
		}
		for (const Mode Each : { Mode::PileUp, Mode::RushHour, Mode::Roadblock, Mode::SetPiece })
		{
			const int Layout = Each == Mode::SetPiece ? 2 : 0;
			auto Parked = [Each, Layout]()
			{
				VDS::ChallengeRun Run;
				Run.Start(VDS::GetChallengeSpec(Each, Layout));
				Run.NotePosition(VDS::Vec3(100.0f, 200.0f, 50.0f));
				return Run;
			};
			VDS::ChallengeRun Idle = Parked();
			Damage(Idle, 1, 0.5f, false, true);
			Idle.SetInvolved();
			// Shoved well away by what ran into it.
			Idle.NotePosition(VDS::Vec3(1500.0f, 200.0f, 50.0f));
			Damage(Idle, 2, 0.5f, false, true);
			Idle.SetInvolved();
			Advance(Idle, 100.0f);
			Check(!Idle.IsInvolved() && !Idle.HasDriven() && Idle.GetScore() == 0.0 && Idle.GetMedal() == VDS::ChallengeMedal::None,
				"A parked car that is run into scores nothing and wins nothing");
			for (const float Input : { 1.0f, -1.0f, 0.0f })
			{
				VDS::ChallengeRun Run = Parked();
				Run.NoteInput(Input, Input == 0.0f); // throttle, brake or reverse, and nitro
				Damage(Run, 1, 0.5f, false, true);
				// In Set Piece what the player touches does not score.
				Check(Run.IsInvolved() && (Each == Mode::SetPiece || Run.GetScore() > 0.0), "Contact counts once the player has driven");
			}
			VDS::ChallengeRun Rolled = Parked();
			Rolled.NotePosition(VDS::Vec3(100.0f, 450.0f, 50.0f));
			Check(!Rolled.HasDriven(), "Moving under 3 m is not driving");
			Rolled.NotePosition(VDS::Vec3(100.0f, 550.0f, 50.0f));
			Rolled.SetInvolved();
			Check(Rolled.IsInvolved(), "A car that has moved over 3 m before the contact counts");
			VDS::ChallengeRun Late = Parked();
			Late.SetInvolved();
			Late.NoteInput(1.0f, false);
			Late.SetInvolved();
			Check(Late.IsInvolved(), "Driving after being run into still counts");
		}
		{
			VDS::ChallengeRun Run = StartRun(Mode::Roadblock, 0);
			Damage(Run, 1);
			Damage(Run, 2, 0.02f);
			Check(Run.IsWreck(1, false) && !Run.IsWreck(2, false) && Run.IsWreck(2, true) && !Run.IsWreck(3, true),
				"A lightly damaged vehicle is a wreck only once it has yielded");
			Advance(Run, 6.1f);
			Run.VehiclePassed(2, false);
			Run.VehiclePassed(2, true);
			Check(Run.GetEscapes() == 1, "A lightly damaged vehicle that drives on is an escape");
		}
		{
			VDS::ChallengeRun Run = StartRun(Mode::SetPiece, 2);
			Damage(Run, 1, 0.02f, false, true);
			const bool bReady = Run.GetState() == State::Ready;
			Damage(Run, 1, 0.1f, false, true);
			Check(bReady && Run.GetState() == State::Live && Run.GetWrecks() == 0 && Run.GetScore() == 0.0,
				"Set Piece: a wrecked touched vehicle makes the run live without counting");
			Advance(Run, 40.0f);
			Check(Run.GetEndReason() == VDS::ChallengeEnd::Settled, "Set Piece: that run does not end as no crash");
			VDS::ChallengeRun Part = StartRun(Mode::SetPiece, 2);
			Part.RecordDamage({ 1, false, true, 10000.0, 0.0f, 1, 0, 0.0f });
			Check(Part.GetState() == State::Live && Part.GetWrecks() == 0, "Set Piece: a touched vehicle losing a part makes the run live");
		}
	}

	void TestChallengeRules()
	{
		using Mode = VDS::ChallengeMode;
		using State = VDS::ChallengeState;
		using End = VDS::ChallengeEnd;

		Check(VDS::ModeSupportsLayout(Mode::PileUp, 6) && VDS::ModeSupportsLayout(Mode::RushHour, 1) && !VDS::ModeSupportsLayout(Mode::Roadblock, 2)
			&& VDS::ModeSupportsLayout(Mode::SetPiece, 3) && !VDS::ModeSupportsLayout(Mode::SetPiece, 0) && !VDS::ModeSupportsLayout(Mode::PileUp, 7),
			"Modes support only their own layouts");
		Check(VDS::SetPieceCost(0) == 1 && VDS::SetPieceCost(4) == 5 && VDS::SetPieceCost(7) == 3 && VDS::SetPieceCost(8) == 0
			&& VDS::GetChallengeSpec(Mode::SetPiece, 2).Budget == 10, "Set Piece prices and budget");
		bool bRising = true;
		for (int m = 1; m < VDS::ChallengeModeCount; ++m)
		{
			for (int l = 0; l < VDS::ChallengeLayoutCount; ++l)
			{
				const Mode M = static_cast<Mode>(m);
				if (!VDS::ModeSupportsLayout(M, l)) continue;
				const VDS::ChallengeSpec S = VDS::GetChallengeSpec(M, l);
				bRising = bRising && S.Medals[0] > 0.0 && S.Medals[0] < S.Medals[1] && S.Medals[1] < S.Medals[2] && S.Medals[2] < S.Medals[3];
			}
		}
		Check(bRising, "Every mode and layout has four rising medal thresholds");

		{
			VDS::ChallengeRun Run = StartRun(Mode::PileUp, 0);
			Damage(Run, 1, 0.02f);
			Check(Run.GetState() == State::Ready && Run.GetWrecks() == 0 && std::fabs(Run.GetScore() - 200.0) < 0.01, "Light damage scores but does not wreck");
			Damage(Run, 1, 0.04f);
			Damage(Run, 1, 0.9f);
			Damage(Run, 1, 0.9f);
			Check(Run.GetState() == State::Live && Run.GetWrecks() == 1 && std::fabs(Run.GetScore() - 15000.0) < 0.01,
				"A vehicle damaged many times counts once and never scores past its value");
			Run.RecordDamage({ 2, false, false, 10000.0, 0.0f, 1, 1, 0.0f });
			Check(Run.GetWrecks() == 2 && std::fabs(Run.GetScore() - 15000.0 - 5000.0 - 850.0 - 320.0) < 0.01, "A lost part wrecks; parts and glass score");
			Damage(Run, 9, 0.5f, true);
			Check(Run.GetWrecks() == 2 && std::fabs(Run.GetScore() - 21170.0) < 0.01 && Run.IsWreck(9, true), "The player's own damage never scores");
		}
		{
			VDS::ChallengeRun Run = StartRun(Mode::SetPiece, 2);
			Damage(Run, 1);
			Damage(Run, 2);
			Damage(Run, 2, 0.1f, false, true);
			Damage(Run, 2);
			Damage(Run, 3, 0.1f, false, true);
			Check(Run.GetWrecks() == 1 && std::fabs(Run.GetScore() - 6000.0) < 0.01, "Set Piece: vehicles the player touches do not score");
			Check(Run.GetBlastsHeld() == 0 && !Run.TryBlast(), "Set Piece has no blast");
			VDS::ChallengeRun Other = StartRun(Mode::PileUp, 0);
			Damage(Other, 1, 0.1f, false, true);
			Check(Other.GetWrecks() == 1, "Other modes score vehicles the player touches");
		}
		{
			VDS::ChallengeRun Run = StartRun(Mode::PileUp, 0);
			Damage(Run, 1);
			VDS::ChallengeFacts Inbound;
			Inbound.bTrafficInbound = true;
			Advance(Run, 20.0f, Inbound);
			Check(Run.GetState() == State::Live, "A run does not end while traffic is inbound");
			VDS::ChallengeFacts Moving;
			Moving.bDamagedMoving = true;
			Advance(Run, 20.0f, Moving);
			Check(Run.GetState() == State::Live, "A run does not end while a damaged vehicle moves");
			Advance(Run, 0.2f);
			Check(Run.GetState() == State::Finished && Run.GetEndReason() == End::Settled, "A quiet run ends as settled");
		}
		{
			VDS::ChallengeRun Run = StartRun(Mode::PileUp, 0);
			Damage(Run, 1);
			Advance(Run, 3.0f);
			Damage(Run, 1);
			Advance(Run, 3.0f);
			Check(Run.GetState() == State::Live, "New damage restarts the settle time");
			VDS::ChallengeFacts Inbound;
			Inbound.bTrafficInbound = true;
			Advance(Run, 60.0f, Inbound);
			Check(Run.GetState() == State::Finished && Run.GetEndReason() == End::Cap && std::fabs(Run.GetElapsed() - 60.0f) < 0.3f, "The cap ends a run that never settles");
		}
		{
			VDS::ChallengeRun Run = StartRun(Mode::PileUp, 0);
			Damage(Run, 1, 0.02f);
			Advance(Run, 29.5f);
			const bool bOpen = Run.GetState() == State::Ready;
			Advance(Run, 1.0f);
			Check(bOpen && Run.GetEndReason() == End::NoCrash && Run.GetScore() == 0.0 && Run.GetMedal() == VDS::ChallengeMedal::None,
				"No wreck within the commit time ends as no crash with no score");
			Damage(Run, 2, 1.0f);
			Run.VehiclePassed(3);
			Advance(Run, 5.0f);
			Check(!Run.TryBlast() && Run.GetScore() == 0.0 && Run.GetWrecks() == 0 && Run.GetEndReason() == End::NoCrash && !Run.IsWreck(2, true),
				"Events after the run has finished change nothing");
		}
		{
			VDS::ChallengeRun Idle;
			Damage(Idle, 1);
			Advance(Idle, 100.0f);
			Check(Idle.GetState() == State::Idle && Idle.GetScore() == 0.0, "A run that was never started ignores everything");
		}
		{
			VDS::ChallengeRun Run = StartRun(Mode::Roadblock, 0);
			for (uint32_t Id = 100; Id < 110; ++Id) Run.VehiclePassed(Id);
			Check(Run.GetEscapes() == 0, "Passes before the first wreck do not count");
			Damage(Run, 1);
			for (uint32_t Id = 200; Id < 210; ++Id) Run.VehiclePassed(Id);
			const bool bCounting = Run.GetEscapeCountdown() > 5.9f;
			Advance(Run, 5.8f);
			Run.VehiclePassed(210);
			Check(bCounting && Run.GetEscapes() == 0, "Nothing escapes in the six seconds after the first wreck");
			Advance(Run, 0.4f);
			Check(Run.GetEscapeCountdown() == 0.0f, "The countdown ends at zero");
			Run.VehiclePassed(1);
			for (uint32_t Id = 100; Id < 107; ++Id) Run.VehiclePassed(Id);
			const bool bOpen = Run.GetState() == State::Live && Run.GetEscapes() == 7;
			Run.VehiclePassed(107);
			Check(bOpen && Run.GetState() == State::Finished && Run.GetEndReason() == End::Escapes && std::fabs(Run.GetScore() - 6000.0) < 0.01,
				"The eighth escape ends Roadblock; a damaged vehicle is not an escape");
		}
		{
			const float Line = VDS::RoadblockLinePastJunctionCm + 100.0f;
			VDS::ChallengeRun Run = StartRun(Mode::Roadblock, 1);
			// At the first wreck 100 is past the junction, 101 short of it and 102 past the line.
			Run.TrackRoadVehicle(100, -3000.0f);
			Run.TrackRoadVehicle(101, -3000.0f);
			Run.TrackRoadVehicle(100, 500.0f);
			Run.TrackRoadVehicle(101, -500.0f);
			Run.TrackRoadVehicle(102, Line);
			Damage(Run, 1);
			Advance(Run, 6.1f);
			Run.TrackRoadVehicle(100, Line);
			Run.TrackRoadVehicle(102, Line + 100.0f);
			Check(Run.GetEscapes() == 0, "A vehicle already past the junction at the first wreck is no escape");
			Run.TrackRoadVehicle(101, 500.0f);
			Run.TrackRoadVehicle(101, Line);
			Run.TrackRoadVehicle(101, Line + 100.0f);
			Check(Run.GetEscapes() == 1, "A vehicle short of the junction at the first wreck escapes once");
			Run.TrackRoadVehicle(100, -12000.0f);
			Run.TrackRoadVehicle(101, -12000.0f);
			Run.TrackRoadVehicle(100, Line);
			Run.TrackRoadVehicle(101, Line);
			Check(Run.GetEscapes() == 3, "A vehicle gone round the loop counts again as a new one");
			Run.TrackRoadVehicle(103, 1000.0f);
			Run.TrackRoadVehicle(103, Line);
			Run.TrackRoadVehicle(104, -1000.0f);
			Run.TrackRoadVehicle(104, -1100.0f);
			Run.TrackRoadVehicle(104, Line);
			Check(Run.GetEscapes() == 4, "A vehicle first seen after the wreck escapes only from short of the junction");
			Damage(Run, 105);
			Run.TrackRoadVehicle(105, -1000.0f);
			Run.TrackRoadVehicle(105, Line);
			Check(Run.GetEscapes() == 4, "A wreck that reaches the line is no escape");

			VDS::ChallengeRun Again = StartRun(Mode::Roadblock, 1);
			Again.TrackRoadVehicle(100, 500.0f);
			Again.Start(VDS::GetChallengeSpec(Mode::Roadblock, 1));
			Again.NoteInput(1.0f, false);
			Again.SetInvolved();
			Damage(Again, 1);
			Advance(Again, 6.1f);
			Again.TrackRoadVehicle(100, -100.0f);
			Again.TrackRoadVehicle(100, Line);
			Check(Again.GetEscapes() == 1, "A new run forgets where vehicles were");
		}
		{
			VDS::ChallengeRun Run = StartRun(Mode::Roadblock, 0);
			Damage(Run, 1);
			Advance(Run, 6.1f);
			Run.VehiclePassed(100);
			Advance(Run, 4.0f);
			const bool bOpen = Run.GetState() == State::Live;
			VDS::ChallengeFacts NoneLeft;
			NoneLeft.bMovingTrafficLeft = false;
			Advance(Run, 0.1f, NoneLeft);
			Check(bOpen && Run.GetEndReason() == End::NoTraffic && std::fabs(Run.GetScore() - 146000.0) < 0.01, "Stopping the traffic pays for unused escapes");
		}
		for (const Mode Which : { Mode::PileUp, Mode::Roadblock })
		{
			// Traffic that always looks inbound: once the player's car has stood for 8 s and nothing happens, the run ends.
			VDS::ChallengeFacts Queue;
			Queue.bTrafficInbound = true;
			const auto Pass = [&Queue](VDS::ChallengeRun& Run, float Seconds, float Speed)
			{
				for (int i = 0; i < static_cast<int>(Seconds * 10.0f + 0.5f); ++i)
				{
					Run.NoteVelocity({ Speed, 0.0f, 0.0f }, 0.1f);
					Run.Tick(0.1f, Queue);
				}
			};
			VDS::ChallengeRun Run = StartRun(Which, 1);
			Pass(Run, 1.0f, 2000.0f);
			Damage(Run, 1);
			Pass(Run, 20.0f, 2000.0f);
			const bool bDriving = Run.GetState() == State::Live;
			Pass(Run, 7.0f, 0.0f);
			if (Which == Mode::Roadblock) Run.VehiclePassed(100);
			else Damage(Run, 2);
			Pass(Run, 7.5f, 0.0f);
			const bool bOpen = Run.GetState() == State::Live;
			Queue.bDamagedMoving = true;
			Pass(Run, 2.0f, 0.0f);
			const bool bRolling = Run.GetState() == State::Live;
			Queue.bDamagedMoving = false;
			Pass(Run, 0.2f, 0.0f);
			Check(bDriving && bOpen && bRolling && Run.GetEndReason() == (Which == Mode::Roadblock ? End::NoTraffic : End::Settled),
				"A quiet crash ends once the player's car has stood for 8 s, though traffic keeps coming");
		}
		{
			VDS::ChallengeRun Run = StartRun(Mode::PileUp, 0);
			for (uint32_t Id = 1; Id <= 4; ++Id) Damage(Run, Id);
			const bool bNone = Run.GetBlastsHeld() == 0 && !Run.TryBlast();
			for (uint32_t Id = 5; Id <= 15; ++Id) Damage(Run, Id);
			Check(bNone && Run.GetBlastsHeld() == 1, "Five wrecks earn a blast; no more than one is held");
			const bool bFirst = Run.TryBlast();
			for (uint32_t Id = 16; Id <= 20; ++Id) Damage(Run, Id);
			const bool bSecond = Run.TryBlast();
			for (uint32_t Id = 21; Id <= 40; ++Id) Damage(Run, Id);
			Check(bFirst && bSecond && Run.GetBlastsHeld() == 0 && Run.GetBlastsUsed() == 2, "Pile-Up allows two blasts in a run");
		}
		{
			VDS::ChallengeRun Run = StartRun(Mode::RushHour, 0);
			uint32_t Id = 0;
			int Blasts = 0;
			for (int Round = 0; Round < 5; ++Round)
			{
				for (int i = 0; i < 4; ++i) Damage(Run, ++Id);
				if (Run.TryBlast()) ++Blasts;
			}
			Check(Blasts == 5, "Rush Hour earns a blast every four wrecks without limit");
			Advance(Run, 89.5f);
			const bool bEarly = !Run.ConsumeFinalBlast() && Run.GetState() == State::Live;
			Advance(Run, 0.7f);
			const bool bFired = Run.ConsumeFinalBlast();
			VDS::ChallengeFacts Moving;
			Moving.bDamagedMoving = true;
			int Extra = 0;
			for (int i = 0; i < 100; ++i)
			{
				Run.Tick(0.1f, Moving);
				if (Run.ConsumeFinalBlast()) ++Extra;
			}
			Check(bEarly && bFired && Extra == 0, "The final blast fires exactly once, at time up");
			Check(Run.GetState() == State::Finished && Run.GetEndReason() == End::TimeUp && std::fabs(Run.GetElapsed() - 98.0f) < 0.3f,
				"Rush Hour settles for eight seconds at most");
		}
		{
			VDS::ChallengeRun Run = StartRun(Mode::RushHour, 0);
			Advance(Run, 80.0f);
			const bool bOpen = Run.GetState() == State::Ready;
			Advance(Run, 11.0f);
			Check(bOpen && Run.GetEndReason() == End::NoCrash && !Run.ConsumeFinalBlast(), "Rush Hour with no wreck ends only when time is up");
		}
		{
			// Parked after the first crash: what runs into the wreck by itself scores for a while, then not at all.
			VDS::ChallengeRun Run = StartRun(Mode::RushHour, 0);
			const float Chain = Run.GetSpec().ChainSeconds;
			const VDS::Vec3 Ahead(1.0f, 0.0f, 0.0f);
			const VDS::Vec3 Still, Driving(800.0f, 0.0f, 0.0f);
			Damage(Run, 1);
			Advance(Run, Chain - 0.5f);
			Damage(Run, 2);
			const bool bCounts = Run.GetWrecks() == 2 && Run.IsChainLive();
			Advance(Run, 1.0f);
			const double Before = Run.GetScore();
			for (uint32_t Id = 3; Id <= 12; ++Id)
			{
				Damage(Run, Id, 0.4f);
				Run.NoteContact(Id, {}, { -1900.0f, 0.0f, 0.0f }, Ahead);
			}
			Check(bCounts && !Run.IsChainLive() && Run.GetScore() == Before && Run.GetWrecks() == 2 && Run.GetBlastsHeld() == 0,
				"In Rush Hour crashes stop scoring, and earning blasts, soon after the player's last hit");

			// Creeping with the throttle held: run into from behind and the side, and shoved into the next one.
			Run.NoteInput(1.0f, false);
			Run.NoteContact(20, { 310.0f, 0.0f, 0.0f }, { 1900.0f, 0.0f, 0.0f }, { -1.0f, 0.0f, 0.0f });
			Run.NoteContact(21, { 310.0f, 0.0f, 0.0f }, { 0.0f, 1900.0f, 0.0f }, { 0.0f, -1.0f, 0.0f });
			Run.NoteContact(22, { 1100.0f, 0.0f, 0.0f }, Still, Ahead);
			const bool bShoved = !Run.IsChainLive();
			Advance(Run, 2.0f);
			Run.NoteContact(23, { 200.0f, 0.0f, 0.0f }, Still, Ahead);
			Run.NoteContact(24, { 0.0f, 1500.0f, 0.0f }, Still, Ahead);
			const bool bPassing = !Run.IsChainLive();
			// Crossing in front of traffic is their doing, though it is the traffic that hits; the next one within moments is not.
			VDS::ChallengeRun Cross = Run;
			Cross.NoteContact(41, { 900.0f, 0.0f, 0.0f }, { 0.0f, 1900.0f, 0.0f }, { 0.0f, -1.0f, 0.0f });
			const bool bCross = Cross.IsChainLive();
			Advance(Cross, 1.0f);
			const float Left = Cross.GetChainLeft();
			Cross.NoteContact(42, { 900.0f, 900.0f, 0.0f }, { 0.0f, 1900.0f, 0.0f }, { 0.0f, -1.0f, 0.0f });
			Check(bCross && Cross.GetChainLeft() == Left, "Driving across the path of traffic is the player's hit, being pushed along by it is not");
			// At a stand, hit by a lorry that pushes them along for two seconds and into the path of another.
			VDS::ChallengeRun Pushed = Run;
			for (int i = 0; i < 20; ++i)
			{
				Pushed.NoteInput(1.0f, false);
				Pushed.NoteContact(43, i == 0 ? Still : VDS::Vec3(0.0f, 900.0f, 0.0f), { 0.0f, i == 0 ? 1900.0f : 900.0f, 0.0f }, { 0.0f, -1.0f, 0.0f });
				Advance(Pushed, 0.1f);
			}
			Pushed.NoteContact(44, { 0.0f, 900.0f, 0.0f }, { -1900.0f, 0.0f, 0.0f }, Ahead);
			const bool bPushed = !Pushed.IsChainLive();
			Advance(Pushed, 5.0f); // dragging the lorry does not count as a push for ever
			Pushed.NoteInput(1.0f, false);
			Pushed.NoteContact(45, Driving, Still, Ahead);
			Check(bPushed && Pushed.IsChainLive(), "What a car that is being pushed meets is not its driver's hit");
			// Number 3 once ran into the player; driving into it later is a hit, once.
			Run.NoteContact(3, Driving, Still, Ahead);
			const bool bHit = Run.IsChainLive();
			for (uint32_t Id = 3; Id <= 12; ++Id) Run.RecordDamage({ Id, false, false, 10000.0, 0.1f, 3, 0, 0.0f });
			const bool bNoCashIn = Run.GetWrecks() == 2 && Run.GetBlastsHeld() == 0 && Run.GetScore() > Before;
			Advance(Run, Chain + 0.5f);
			Run.NoteInput(1.0f, false);
			Run.NoteContact(3, Driving, Still, Ahead);
			const bool bOnce = !Run.IsChainLive();
			Run.NoteContact(22, Driving, { -700.0f, 0.0f, 0.0f }, Ahead);
			Damage(Run, 22);
			const bool bHeadOn = Run.IsChainLive();
			Advance(Run, Chain + 0.5f);
			// At rest against a wreck that is rammed, and so jolted into the next; then nudging traffic at its own speed.
			Run.NoteInput(1.0f, false);
			Run.NoteVelocity(Still, 0.033f);
			Run.NoteVelocity({ 30.0f, 0.0f, 0.0f }, 0.033f);
			Run.NoteVelocity(Driving, 0.033f);
			Run.NoteContact(25, Driving, Still, Ahead);
			const bool bJolted = !Run.IsChainLive();
			Advance(Run, 2.0f);
			Run.NoteInput(1.0f, false);
			Run.NoteContact(26, { 1950.0f, 0.0f, 0.0f }, { 1900.0f, 0.0f, 0.0f }, Ahead);
			const bool bNudge = !Run.IsChainLive();
			// Pulling away hard is no shove, and nor is the kick of a blast.
			for (float Speed = 800.0f; Speed < 1500.0f; Speed += 40.0f) Run.NoteVelocity({ Speed, 0.0f, 0.0f }, 0.033f);
			for (const float Frame : { 0.016f, 0.045f, 0.1f }) // with nitro, at any frame rate
			{
				for (float Speed = 0.0f; Speed < 3000.0f; Speed += 3600.0f * Frame) Run.NoteVelocity({ Speed, 0.0f, 0.0f }, Frame);
			}
			Run.NoteContact(27, Driving, Still, Ahead);
			Check(bHeadOn && bJolted && bNudge && Run.IsChainLive(), "A jolt into another vehicle is not the player's hit, nor is a nudge at its own speed");
			Check(bShoved && bPassing && bHit && bOnce && Run.IsChainLive() && Run.GetWrecks() == 3,
				"Only driving into another vehicle starts them scoring again, not being run into, shoved or passing by");
			Check(bNoCashIn, "What was wrecked while nothing scored earns no wreck bonus or blast later");
			Run.ForgetVehicle(22);
			Advance(Run, Chain + 0.5f);
			Run.NoteInput(1.0f, false);
			Run.NoteContact(22, Driving, Still, Ahead);
			Check(Run.IsChainLive(), "A vehicle with the id of one taken away can be hit afresh");
			for (uint32_t Id = 30; Id <= 34; ++Id) Damage(Run, Id);
			Advance(Run, Chain + 0.5f);
			const bool bDead = !Run.IsChainLive() && Run.GetBlastsHeld() == 1;
			const bool bBlast = Run.TryBlast();
			Check(bDead && bBlast && Run.IsChainLive() && std::fabs(Run.GetChainLeft() - Chain) < 0.01f, "So does a blast");
			Advance(Run, 90.0f - Run.GetElapsed() + 0.2f);
			const int Wrecks = Run.GetWrecks();
			Damage(Run, 40);
			Check(Run.IsFinalSettle() && !Run.IsChainLive() && Run.GetWrecks() == Wrecks, "With nothing scoring when time runs out, the last blast scores nothing");
		}
		{
			VDS::ChallengeRun Run = StartRun(Mode::RushHour, 0);
			const float Chain = Run.GetSpec().ChainSeconds;
			const VDS::Vec3 Ahead(1.0f, 0.0f, 0.0f), Driving(800.0f, 0.0f, 0.0f);
			Run.NoteContact(1, Driving, {}, Ahead);
			for (uint32_t Id = 1; Id <= 4; ++Id) Damage(Run, Id);
			const bool bLive = !Run.CanTakeFreshCar();
			Advance(Run, Chain + 0.5f);
			Run.TryBlast();
			Advance(Run, Chain + 0.5f);
			const bool bCan = Run.CanTakeFreshCar();
			Run.NoteFreshCar();
			const bool bOnce = !Run.CanTakeFreshCar();
			Advance(Run, 10.5f);
			const bool bMissed = Run.CanTakeFreshCar();
			Run.NoteFreshCar();
			Run.NoteInput(1.0f, false);
			Run.NoteContact(1, Driving, {}, Ahead);
			Check(bLive && bCan && bOnce && bMissed && Run.IsChainLive() && Run.GetFreshCars() == 2,
				"A fresh car can be had once nothing scores, and any vehicle it hits counts afresh");
			VDS::ChallengeRun Wall = DrivenRun(Mode::RushHour, 0);
			Advance(Wall, 9.0f);
			const bool bEarly = Wall.CanTakeFreshCar();
			Advance(Wall, 2.0f);
			Check(!bEarly && Wall.CanTakeFreshCar() && !StartRun(Mode::PileUp, 0).CanTakeFreshCar(), "So can one in place of a car stuck before it met any traffic");
			VDS::ChallengeRun Barrier = DrivenRun(Mode::RushHour, 0);
			Barrier.NoteFreshCar();
			for (int i = 0; i < 30; ++i) Barrier.NoteVelocity(VDS::Vec3(0.0f, 0.0f, 0.0f), 0.1f);
			const bool bWaiting = Barrier.CanTakeFreshCar();
			for (int i = 0; i < 30; ++i) Barrier.NoteVelocity(VDS::Vec3(0.0f, 2000.0f, 0.0f), 0.1f);
			const bool bDrivingOn = Barrier.CanTakeFreshCar();
			for (int i = 0; i < 19; ++i) Barrier.NoteVelocity(VDS::Vec3(50.0f, 0.0f, 0.0f), 0.1f);
			const bool bTooSoon = Barrier.CanTakeFreshCar();
			for (int i = 0; i < 3; ++i) Barrier.NoteVelocity(VDS::Vec3(50.0f, 0.0f, 0.0f), 0.1f);
			const bool bOffered = Barrier.CanTakeFreshCar();
			Barrier.NoteFreshCar();
			Check(!bWaiting && !bDrivingOn && !bTooSoon && bOffered && !Barrier.CanTakeFreshCar(), "And sooner in place of one that drove off and has stood for 2 s");
			Advance(Run, 90.0f - Run.GetElapsed() - 1.0f);
			Run.NoteInput(1.0f, false);
			Run.NoteContact(2, Driving, {}, Ahead);
			Advance(Run, 3.0f);
			const int Wrecks = Run.GetWrecks();
			Damage(Run, 40);
			Check(Run.IsFinalSettle() && Run.GetWrecks() == Wrecks + 1 && !Run.CanTakeFreshCar(), "Crashes that score when time runs out go on scoring to the end");
		}
		{
			// A touch too light to wreck anything, and only later a crash.
			VDS::ChallengeRun Run = StartRun(Mode::RushHour, 0);
			Advance(Run, 10.0f);
			Damage(Run, 1);
			const bool bLive = Run.GetState() == State::Live && Run.GetWrecks() == 0;
			Advance(Run, 90.0f);
			Check(bLive && Run.GetEndReason() == End::TimeUp, "A crash that does not score still makes it a run");
		}
		{
			const auto BoxAt = [](float X, float Y, float HalfLength, bool bAcross)
			{
				VDS::OrientedBox Box{ { X, Y, 0.0f }, { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } }, { HalfLength, 100.0f, 80.0f } };
				if (bAcross)
				{
					Box.Axis[0] = { 0.0f, 1.0f, 0.0f };
					Box.Axis[1] = { -1.0f, 0.0f, 0.0f };
				}
				return Box;
			};
			// Into the side of a lorry near its nose, then the nose of a car straight ahead and behind.
			const VDS::Vec3 Side = VDS::ContactDirection(BoxAt(700.0f, -320.0f, 225.0f, true), BoxAt(0.0f, 0.0f, 825.0f, false));
			const VDS::Vec3 Front = VDS::ContactDirection(BoxAt(0.0f, 0.0f, 225.0f, false), BoxAt(455.0f, 60.0f, 225.0f, false));
			const VDS::Vec3 Back = VDS::ContactDirection(BoxAt(0.0f, 0.0f, 225.0f, false), BoxAt(-455.0f, 60.0f, 225.0f, false));
			Check(Side.y > 0.99f && Front.x > 0.99f && Back.x < -0.99f, "The direction of a contact is across the faces that meet");
		}
		for (const Mode Each : { Mode::PileUp, Mode::Roadblock })
		{
			VDS::ChallengeRun Run = StartRun(Each, 0);
			Damage(Run, 1);
			VDS::ChallengeFacts Busy;
			Busy.bDamagedMoving = Busy.bTrafficInbound = true;
			Advance(Run, 30.0f, Busy);
			Damage(Run, 2);
			Check(Run.GetWrecks() == 2, "Crashes go on scoring in the other modes");
		}
		{
			VDS::ChallengeRun Run = StartRun(Mode::PileUp, 0);
			const VDS::ChallengeSpec& S = Run.GetSpec();
			Run.RecordDamage({ 1, false, false, S.Medals[0], 1.0f, 0, 0, 0.0f });
			Check(Run.GetMedal() == VDS::ChallengeMedal::Bronze && std::fabs(Run.GetToNextMedal() - (S.Medals[1] - Run.GetScore())) < 0.01,
				"Medal and the amount to the next one");
			Run.RecordDamage({ 2, false, false, S.Medals[3], 1.0f, 0, 0, 0.0f });
			Check(Run.GetMedal() == VDS::ChallengeMedal::Platinum && Run.GetToNextMedal() == 0.0, "Platinum is the last medal");
			Check(VDS::MedalForScore(S, 0.0) == 0 && VDS::MedalForScore(S, S.Medals[0]) == 1 && VDS::MedalForScore(S, S.Medals[2] - 1.0) == 2
				&& VDS::MedalForScore(S, S.Medals[3] * 2.0) == 4, "A saved score gives the same medal as a run");
		}
		{
			VDS::OrientedBox A{ { 0.0f, 0.0f, 0.0f }, { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } }, { 200.0f, 90.0f, 70.0f } };
			VDS::OrientedBox B = A;
			B.Centre = { 0.0f, 215.0f, 0.0f };
			const bool bNear = VDS::BoxesWithin(A, B, 40.0f);
			B.Centre = { 0.0f, 225.0f, 0.0f };
			const bool bFar = VDS::BoxesWithin(A, B, 40.0f);
			B.Axis[0] = { 0.0f, 1.0f, 0.0f };
			B.Axis[1] = { -1.0f, 0.0f, 0.0f };
			Check(bNear && !bFar && VDS::BoxesWithin(A, B, 40.0f), "Box test allows the gap and follows each box's heading");
		}
	}

	// Body half sizes by category at their largest: the sizes used when no vehicle meshes are installed.
	std::vector<VDS::Size2> LargestSizes(const VDS::TrafficPlan& Plan)
	{
		const VDS::Size2 ByCategory[5] = { { 225.0f, 92.5f }, { 245.0f, 102.5f }, { 280.0f, 105.0f }, { 600.0f, 127.5f }, { 825.0f, 127.5f } };
		std::vector<VDS::Size2> Sizes;
		for (const VDS::LayoutVehicle& V : Plan.Vehicles) Sizes.push_back(ByCategory[static_cast<int>(V.Category)]);
		return Sizes;
	}

	VDS::TrafficPlan BuildLayout(int Layout, int Vehicles, float SpeedKmh, std::vector<VDS::Size2>& Sizes,
		const std::vector<VDS::LayoutBox>& Taken = {})
	{
		VDS::TrafficPlan Plan = VDS::DesignLayout(Layout, Vehicles, SpeedKmh, VDS::VehicleCategory::SUV);
		Sizes = LargestSizes(Plan);
		VDS::SpaceLayout(Plan, Sizes, Taken);
		return Plan;
	}

	void TestTrafficLayoutRules()
	{
		const char* Names[VDS::Layouts::Count] = { "T-Bone", "Slip-Road", "Pile-up", "Gridlock", "Head-On", "Convoy", "Stress" };
		for (int Layout = 0; Layout < VDS::Layouts::Count; ++Layout)
		{
			const VDS::LayoutSettings Standard = VDS::GetStandardSettings(Layout);
			for (const int Vehicles : { 5, 6, Standard.Vehicles, 100, 150 })
			{
				for (const float Speed : { 20.0f, Standard.SpeedKmh, 160.0f })
				{
					std::vector<VDS::Size2> Sizes;
					const VDS::TrafficPlan Plan = BuildLayout(Layout, Vehicles, Speed, Sizes);
					const std::string Error = VDS::ValidateLayout(Plan, Sizes, Vehicles);
					const std::string Name = std::string(Names[Layout]) + " meets the layout rules with " + std::to_string(Vehicles)
						+ " vehicles at " + std::to_string(static_cast<int>(Speed)) + " km/h";
					Check(Error.empty(), Name.c_str(), Error.c_str());
				}
			}
		}
	}

	void TestTrafficSettingsAndHeadings()
	{
		using namespace VDS;
		Check(StepVehicleCount(Layouts::TBone, 20, 1) == 24 && StepVehicleCount(Layouts::TBone, 24, 1) == 25
			&& StepVehicleCount(Layouts::TBone, 25, -1) == 24 && StepVehicleCount(Layouts::TBone, 24, -1) == 20,
			"Vehicle numbers step through fives and the standard number");
		Check(StepVehicleCount(Layouts::Stress, 95, 1) == 99 && StepVehicleCount(Layouts::Stress, 99, 1) == 100
			&& StepVehicleCount(Layouts::Stress, 5, -1) == 5 && StepVehicleCount(Layouts::Stress, 150, 1) == 150,
			"Vehicle numbers stay between 5 and 150");
		Check(StepTrafficSpeed(70.0f, 1) == 75.0f && StepTrafficSpeed(70.0f, -1) == 65.0f && StepTrafficSpeed(20.0f, -1) == 20.0f
			&& StepTrafficSpeed(160.0f, 1) == 160.0f, "Speeds step in fives from 20 to 160 km/h");
		Check(SpacingStretch(Layouts::TBone, 20.0f) == 1.0f && SpacingStretch(Layouts::TBone, 140.0f) == 2.0f,
			"Spacing stretches above the standard speed only");

		bool bNear = true;
		for (int Layout = 0; Layout < Layouts::Count; ++Layout)
		{
			for (int Lane = 0; Lane < 4; ++Lane)
			{
				const bool bOncoming = ((Layout == Layouts::HeadOn || Layout == Layouts::Stress) && Lane >= 2)
					|| (Layout == Layouts::Convoy && Lane == 3);
				bNear &= TrafficHeadingDeg(Layout, 0.0f, Road::LaneY[Lane]) == (bOncoming ? 180.0f : 0.0f);
			}
			bNear &= TrafficHeadingDeg(Layout, 0.0f, Road::FarCentreY) == 180.0f;
		}
		Check(bNear, "Each near lane has its heading and the far carriageway drives towards -X");
		Check(TrafficHeadingDeg(Layouts::TBone, Road::TBoneHeroX, -2000.0f) == 90.0f
			&& TrafficHeadingDeg(Layouts::SlipRoad, 5000.0f, -1500.0f) == Road::SlipYawDeg, "Side and slip roads have their own headings");
	}

	void TestTrafficValidatorAndPlacing()
	{
		using namespace VDS;
		std::vector<Size2> Sizes;
		{
			TrafficPlan Plan = BuildLayout(Layouts::HeadOn, 39, 95.0f, Sizes);
			Plan.Props[0].YawDeg = 0.0f;
			Check(ValidateLayout(Plan, Sizes, 39).find("wrong way") != std::string::npos, "A wrong-way ramp is reported");
			bool bBehind = true;
			for (const LayoutVehicle& V : Plan.Vehicles)
			{
				if (!V.bPlayer && NearLaneIndex(V.Y) < 2) bBehind &= (NearLaneIndex(V.Y) == 0) == (V.X < 0.0f);
			}
			Check(bBehind, "In Head-On only the outer lane of the player's side comes up from behind");
		}
		{
			TrafficPlan Plan = BuildLayout(Layouts::Pileup, 14, 70.0f, Sizes);
			Plan.Vehicles[5].YawDeg = 180.0f;
			Check(ValidateLayout(Plan, Sizes, 14).find("both directions") != std::string::npos, "A two-way lane is reported");
		}
		{
			TrafficPlan Plan = BuildLayout(Layouts::Pileup, 14, 70.0f, Sizes);
			Plan.Vehicles[5].X = Plan.Vehicles[1].X;
			Plan.Vehicles[5].Y = Plan.Vehicles[1].Y;
			Check(ValidateLayout(Plan, Sizes, 14).find("overlaps") != std::string::npos, "An overlap is reported");
		}
		{
			TrafficPlan Plan = BuildLayout(Layouts::Pileup, 14, 70.0f, Sizes);
			Plan.Props.push_back({ 20000.0f, Road::LaneY[2], 0.0f, LayoutPropType::Blockade });
			Check(ValidateLayout(Plan, Sizes, 14).find("by itself") != std::string::npos, "Traffic that would crash by itself is reported");
		}
		{
			const LayoutBox Placed{ 2800.0f, Road::LaneY[1], 90.0f, { 280.0f, 105.0f } };
			const TrafficPlan Plan = BuildLayout(Layouts::Stress, 99, 90.0f, Sizes, { Placed });
			bool bClear = true;
			for (size_t i = 0; i < Plan.Vehicles.size(); ++i)
			{
				bClear &= !BoxesTouch(Placed, { Plan.Vehicles[i].X, Plan.Vehicles[i].Y, Plan.Vehicles[i].YawDeg, Sizes[i] }, 0.0f);
			}
			for (const LayoutProp& P : Plan.Props)
			{
				bClear &= !BoxesTouch(Placed, { P.X, P.Y, P.YawDeg, GetPropHalfSize(P.Type) }, 0.0f);
			}
			Check(bClear, "A rebuilt layout keeps clear of what the player placed");
		}
		{
			LayoutBox OnRoad{ 1000.0f, -180.0f, 0.0f, { 370.0f, 220.0f } };
			MoveOntoRoad(Layouts::Pileup, OnRoad);
			LayoutBox Beside{ 1000.0f, -3000.0f, 0.0f, { 370.0f, 220.0f } };
			MoveOntoRoad(Layouts::Pileup, Beside);
			Check(OnRoad.X == 1000.0f && OnRoad.Y == -180.0f && Beside.Y == -Road::HalfW + 220.0f,
				"A place off the road moves to the nearest edge where the object fits");
			LayoutBox Side{ 8600.0f, -3000.0f, 90.0f, { 225.0f, 92.5f } };
			MoveOntoRoad(Layouts::TBone, Side);
			Check(std::fabs(Side.X - (Road::SideRoadCentreX + Road::SideRoadHalfW - 92.5f)) < 0.1f && std::fabs(Side.Y + 3000.0f) < 0.1f,
				"A place beside the side road moves onto it");
			bool bSlipKept = true;
			const LayoutVehicle Hero = GetHeroStart(Layouts::SlipRoad);
			LayoutBox Slip{ Hero.X, Hero.Y, Hero.YawDeg, { 245.0f, 102.5f } };
			MoveOntoRoad(Layouts::SlipRoad, Slip);
			bSlipKept = std::fabs(Slip.X - Hero.X) < 0.5f && std::fabs(Slip.Y - Hero.Y) < 0.5f;
			Check(bSlipKept, "A place on the slip road stays put");

			LayoutBox Far{ 1000.0f, Road::FarCentreY + 180.0f, 0.0f, { 245.0f, 102.5f } };
			LayoutBox Reserve{ 1000.0f, Road::CentralBarrierY + 20.0f, 0.0f, { 245.0f, 102.5f } };
			MoveOntoRoad(Layouts::Pileup, Far);
			MoveOntoRoad(Layouts::Pileup, Reserve);
			Check(Far.Y == Road::FarCentreY + 180.0f && std::fabs(Reserve.Y - (Road::FarMinY + 102.5f)) < 0.1f
				&& TrafficHeadingDeg(Layouts::Pileup, Far.X, Far.Y) == 180.0f, "The far carriageway takes placed objects, towards -X");

			LayoutBox Past{ Road::MaxX + 500.0f, 0.0f, 0.0f, { 245.0f, 102.5f } };
			MoveOntoRoad(Layouts::Pileup, Past);
			Check(std::fabs(Past.X - (Road::MaxX - 2.0f * Road::BarrierHalfW - 245.0f)) < 0.5f, "A place past the end stops at the end barrier");

			float HeadOnY = -1.0f, ConvoyY = -1.0f, NoneY = -1.0f;
			Check(GetContraflowDivider(Layouts::HeadOn, HeadOnY) && GetContraflowDivider(Layouts::Convoy, ConvoyY)
				&& !GetContraflowDivider(Layouts::Pileup, NoneY) && HeadOnY == 0.0f && ConvoyY == 360.0f,
				"Contraflow layouts are divided between their two directions");
			Check(Road::MinX + Road::CentreStretch * Road::StretchLength == Road::CentreMinX
				&& Road::MinX + Road::StretchCount * Road::StretchLength == Road::MaxX, "The stretches cover the whole road");
		}
	}

	void TestShoulderDrums()
	{
		using namespace VDS;
		int Wrong = 0, InLane = 0, OnPeople = 0;
		for (const int Layout : { Layouts::HeadOn, Layouts::Convoy, Layouts::Stress })
		{
			for (const int Vehicles : { 5, 6, GetStandardSettings(Layout).Vehicles, 100, 150 })
			{
				for (const float Speed : { 20.0f, GetStandardSettings(Layout).SpeedKmh, 160.0f })
				{
					std::vector<Size2> Sizes;
					const TrafficPlan Design = DesignLayout(Layout, Vehicles, Speed, VehicleCategory::SUV);
					const TrafficPlan Plan = BuildLayout(Layout, Vehicles, Speed, Sizes, {});
					int Drum = 0;
					for (size_t p = 0; p < Plan.Props.size(); ++p)
					{
						const LayoutProp& P = Plan.Props[p];
						if (P.Type != LayoutPropType::Drums) continue;
						const float Side = (Drum++ % 2 == 0) ? -1.0f : 1.0f;
						// The first jackknifed convoy lorry reaches across the shoulder, so the drum there stands just short of it.
						const float Moved = Layout == Layouts::Convoy && Drum == 1 ? 700.0f : 0.0f;
						Wrong += std::fabs(P.X - Design.Props[p].X) > Moved || P.Y != Side * Road::ShoulderDrumY ? 1 : 0;
						const float Edge = std::fabs(P.Y) - GetPropHalfSize(P.Type).Y;
						InLane += Edge < Road::LaneY[3] + 180.0f || std::fabs(P.Y) + GetPropHalfSize(P.Type).Y > Road::HalfW ? 1 : 0;
						for (int i = 0; i < 4; ++i)
						{
							const LayoutBox Person{ Road::ShoulderPeopleX[i], (i % 2 == 0 ? -1.0f : 1.0f) * Road::ShoulderPeopleY, 0.0f,
								{ Road::ShoulderPersonHalf, Road::ShoulderPersonHalf } };
							OnPeople += BoxesTouch({ P.X, P.Y, P.YawDeg, GetPropHalfSize(P.Type) }, Person, 0.0f) ? 1 : 0;
						}
					}
				}
			}
		}
		Check(Wrong == 0, "Contraflow drums stand on the hard shoulders at or near their design places", std::to_string(Wrong).c_str());
		Check(InLane == 0, "Contraflow drums are out of every lane and clear of the barrier", std::to_string(InLane).c_str());
		Check(OnPeople == 0, "Contraflow drums are clear of the people on the shoulders", std::to_string(OnPeople).c_str());

		int OnWaiting = 0;
		for (int Layout = 0; Layout < Layouts::Count; ++Layout)
		{
			for (const int Vehicles : { 5, GetStandardSettings(Layout).Vehicles, 50, 100, 150 })
			{
				for (const float Speed : { 20.0f, GetStandardSettings(Layout).SpeedKmh, 160.0f })
				{
					for (const bool bFlow : { false, true })
					{
						TrafficPlan Plan = DesignLayout(Layout, Vehicles, Speed, VehicleCategory::SUV);
						if (bFlow) OpenLanesForFlow(Plan);
						const std::vector<Size2> Sizes = LargestSizes(Plan);
						SpaceLayout(Plan, Sizes, {});
						for (const float X : UK::WaitingX)
						{
							if (!IsClearOfOpenings(Layout, X - UK::WaitingApart, X + UK::WaitingApart, UK::WaitingY)) continue;
							const LayoutBox Pair{ X, UK::WaitingY, 0.0f, { UK::WaitingApart + Road::ShoulderPersonHalf, Road::ShoulderPersonHalf } };
							for (const LayoutProp& P : Plan.Props) OnWaiting += BoxesTouch({ P.X, P.Y, P.YawDeg, GetPropHalfSize(P.Type) }, Pair, 20.0f) ? 1 : 0;
							for (size_t i = 0; i < Plan.Vehicles.size(); ++i)
							{
								const LayoutVehicle& V = Plan.Vehicles[i];
								OnWaiting += BoxesTouch({ V.X, V.Y, V.YawDeg, Sizes[i] }, Pair, 20.0f) ? 1 : 0;
							}
						}
					}
				}
			}
		}
		Check(OnWaiting == 0, "The people who wait beside the M1 are clear of every layout's vehicles and objects", std::to_string(OnWaiting).c_str());
	}

	void TestSavedLayoutChoice()
	{
		using namespace VDS;
		// Loaded from a scene: 120 km/h and 60 vehicles, over a saved 70 and 24.
		const LayoutSettings Saved{ 70.0f, 24 };
		const LayoutSettings Loaded{ 120.0f, 60 };
		const LayoutSettings Faster = MergeChangedSettings(Saved, Loaded, { 125.0f, 60 });
		const LayoutSettings More = MergeChangedSettings(Saved, Loaded, { 120.0f, 65 });
		Check(Faster.SpeedKmh == 125.0f && Faster.Vehicles == 24, "A speed step after a load saves the speed only");
		Check(More.SpeedKmh == 70.0f && More.Vehicles == 65, "A vehicle step after a load saves the number only");
	}

	void TestCityWallsMeetBoxes()
	{
		using namespace VDS;
		const float BoxStart = CityBoxStartCm(CityMaxDrawDistanceCm);
		int Holes = 0;
		for (const float Height : { 5000.0f, 10000.0f, 18000.0f, 25000.0f, 40000.0f })
		{
			for (const float Width : { 2000.0f, 5000.0f, 10000.0f })
			{
				const Vec3 BoxCentre(0.0f, 0.0f, Height * 0.5f);
				const float Half = Width * 0.5f;
				// Wall components: the whole shell, the top tenth, the ground floor and one face.
				struct FWall { Vec3 Centre; Vec3 Extent; };
				const FWall Walls[] = {
					{ BoxCentre, Vec3(Half, Half, Height * 0.5f) },
					{ Vec3(0.0f, 0.0f, Height * 0.95f), Vec3(Half, Half, Height * 0.05f) },
					{ Vec3(0.0f, 0.0f, 250.0f), Vec3(Half, Half, 250.0f) },
					{ Vec3(-Half, 0.0f, Height * 0.5f), Vec3(0.0f, Half, Height * 0.5f) },
				};
				for (const FWall& Wall : Walls)
				{
					const float Offset = std::sqrt(LengthSq(Wall.Centre - BoxCentre));
					const float Radius = std::sqrt(LengthSq(Wall.Extent));
					for (float Away = 0.0f; Away <= 120000.0f; Away += 250.0f)
					{
						for (const float EyeZ : { 200.0f, 5000.0f, Height })
						{
							for (const float Side : { -1.0f, 1.0f })
							{
								const Vec3 Eye(Side * Away, Away * 0.3f, EyeZ);
								const bool bBox = std::sqrt(LengthSq(Eye - BoxCentre)) >= BoxStart;
								const bool bComponent = std::sqrt(LengthSq(Eye - Wall.Centre)) - Radius <= CityWallComponentLimitCm(Offset, Radius);
								bool bPieces = true;
								// The corners of its bounds are the furthest that a piece can be.
								for (int Corner = 0; Corner < 8; ++Corner)
								{
									const Vec3 At(Wall.Centre.x + (Corner & 1 ? Wall.Extent.x : -Wall.Extent.x),
										Wall.Centre.y + (Corner & 2 ? Wall.Extent.y : -Wall.Extent.y),
										Wall.Centre.z + (Corner & 4 ? Wall.Extent.z : -Wall.Extent.z));
									bPieces &= std::sqrt(LengthSq(Eye - At)) <= CityWallPieceDrawDistanceCm(Offset, Radius);
								}
								if (!bBox && !(bComponent && bPieces)) ++Holes;
							}
						}
					}
				}
			}
		}
		Check(Holes == 0, "From every distance a tower of 50 to 400 m has its walls or its box", std::to_string(Holes).c_str());
	}

	void TestCityBackWall()
	{
		using namespace VDS;
		std::vector<CityPiece> Pieces;
		std::vector<bool> Expected;
		// Walls of pieces 3 m square and 30 cm thick, up to Height, from Base.
		const auto FlatWall = [&](float X0, float X1, float Y, float Base, float Height, bool bHidden)
		{
			for (float X = X0; X < X1 - 1.0f; X += 300.0f)
				for (float Z = Base; Z < Height; Z += 300.0f)
				{
					Pieces.push_back({ X, X + 300.0f, Y - 15.0f, Y + 15.0f, Z, Z + 300.0f });
					Expected.push_back(bHidden);
				}
		};
		const auto SideWall = [&](float X, float Y0, float Y1, float Base, float Height)
		{
			for (float Y = Y0; Y < Y1 - 1.0f; Y += 300.0f)
				for (float Z = Base; Z < Height; Z += 300.0f)
				{
					Pieces.push_back({ X - 15.0f, X + 15.0f, Y, Y + 300.0f, Z, Z + 300.0f });
					Expected.push_back(false);
				}
		};
		// A plain tower, with its roof.
		FlatWall(0.0f, 3000.0f, 0.0f, 0.0f, 6000.0f, false);
		FlatWall(0.0f, 3000.0f, 3000.0f, 0.0f, 6000.0f, true);
		SideWall(0.0f, 0.0f, 3000.0f, 0.0f, 6000.0f);
		SideWall(3000.0f, 0.0f, 3000.0f, 0.0f, 6000.0f);
		Pieces.push_back({ 0.0f, 3000.0f, 0.0f, 1500.0f, 6000.0f, 6030.0f });
		Expected.push_back(false);
		Check(FindCityBackWall(Pieces) == Expected, "A plain tower loses its back wall and nothing else");

		// An L: the wing at the right starts half way back, so its front shows, and so does a tower set back on a podium.
		Pieces.clear();
		Expected.clear();
		FlatWall(0.0f, 1500.0f, 0.0f, 0.0f, 3000.0f, false);
		FlatWall(1500.0f, 3000.0f, 1500.0f, 0.0f, 3000.0f, false);
		FlatWall(0.0f, 3000.0f, 3000.0f, 0.0f, 3000.0f, true);
		FlatWall(0.0f, 3000.0f, 2100.0f, 3000.0f, 6000.0f, false);
		FlatWall(0.0f, 3000.0f, 3000.0f, 3000.0f, 6000.0f, true);
		Check(FindCityBackWall(Pieces) == Expected, "Fronts that stand back from the road are kept");

		// Two slabs, one behind the other: between them the far one's front shows from the side.
		Pieces.clear();
		Expected.clear();
		FlatWall(0.0f, 3000.0f, 0.0f, 0.0f, 3000.0f, false);
		FlatWall(0.0f, 3000.0f, 900.0f, 0.0f, 3000.0f, false);
		FlatWall(0.0f, 3000.0f, 2100.0f, 0.0f, 3000.0f, false);
		FlatWall(0.0f, 3000.0f, 3000.0f, 0.0f, 3000.0f, true);
		// A thin free-standing screen has no back to lose.
		FlatWall(6000.0f, 9000.0f, 0.0f, 0.0f, 3000.0f, false);
		FlatWall(6000.0f, 9000.0f, 200.0f, 0.0f, 3000.0f, false);
		Check(FindCityBackWall(Pieces) == Expected, "Of two slabs only the last wall goes, and a thin screen stays whole");
		Check(FindCityBackWall({}).empty(), "A tower of no pieces is no trouble");

		// At the back a slanting panel, one turned a little, and a corner block take part of a side with them.
		Pieces.clear();
		Expected.clear();
		FlatWall(0.0f, 3000.0f, 0.0f, 0.0f, 3000.0f, false);
		Pieces.push_back({ 0.0f, 290.0f, 2900.0f, 3050.0f, 0.0f, 300.0f });
		Pieces.back().bSquare = false;
		Pieces.push_back({ 300.0f, 580.0f, 2850.0f, 2980.0f, 300.0f, 600.0f });
		Pieces.push_back({ 2600.0f, 3000.0f, 2800.0f, 3000.0f, 600.0f, 900.0f });
		const std::vector<bool> Cut = FindCityBackWall(Pieces);
		const std::size_t First = Expected.size();
		Check(!Cut[First] && !Cut[First + 2], "Turned panels and corner blocks at the back are kept");
	}

	void TestCityDetail()
	{
		using namespace VDS;
		Check(std::fabs(CityDrawDistanceCm(100.0f) - 25500.0f) < 0.1f, "A tower part is drawn to 255 times its radius");
		const float PixelsAcross = 2.0f * 100.0f / CityDrawDistanceCm(100.0f) * 640.0f;
		Check(PixelsAcross > 4.8f && PixelsAcross < 5.2f, "It is about 5 pixels across there at 1280 wide and 90 degrees");
		Check(CityDrawDistanceCm(0.0f) == CityMinDrawDistanceCm && CityDrawDistanceCm(20.0f) == CityMinDrawDistanceCm,
			"Small parts are drawn to 120 m");
		Check(CityDrawDistanceCm(5000.0f) == CityMaxDrawDistanceCm, "Large parts stop at 500 m");
		const float BoxStart = CityBoxStartCm(CityMaxDrawDistanceCm);
		Check(BoxStart < CityMaxDrawDistanceCm && BoxStart > 45000.0f, "The box starts a little before the walls stop");
		bool bSame = true;
		for (const float Scale : { 0.4f, 1.0f, 3.0f, 10.0f })
		{
			bSame &= std::fabs(CityUnscaledCm(25500.0f, Scale) * Scale - 25500.0f) < 0.1f;
		}
		Check(bSame, "The view distance setting does not move where a tower part stops");
		Check(std::isfinite(CityUnscaledCm(25500.0f, 0.0f)), "A view distance scale of nothing does not divide by nothing");
		// The engine draws a box once its far edge is past the limit times the view distance scale.
		const float BoxRadius = 12000.0f;
		bool bStarts = CityBoxMinDrawCm(0.0f, BoxRadius, 0.6f) == 0.0f;
		for (const float Scale : { 0.4f, 0.6f, 1.0f, 3.0f })
		{
			const float Limit = CityBoxMinDrawCm(BoxStart, BoxRadius, Scale) * Scale;
			bStarts &= BoxStart - 10.0f + BoxRadius < Limit && BoxStart + 10.0f + BoxRadius > Limit;
		}
		Check(bStarts, "A box starts the same distance from its middle at every view distance setting");
		Check(std::fabs(CityWindowExposure(3.0f, 1.0f) - 3.0f) < 0.001f && std::fabs(CityWindowExposure(3.0f, 0.25f) - 1.0f) < 0.001f
			&& std::isfinite(CityWindowExposure(3.0f, 0.0f)) && CityWindowExposure(3.0f, 0.0f) < -8.0f,
			"Window brightness is set in stops, and no light at all is still a number");
		// A tower 50 m square and 400 m tall, wider of bounds than any expected, is not looked at from 1.3 km.
		const float Radius = std::sqrt(2500.0f * 2500.0f * 2.0f + 20000.0f * 20000.0f);
		Check(CityMaxDrawDistanceCm + Radius < 75000.0f, "A large part of a very tall tower is off at 750 m");
		Check(CityIsWall(9.0f, 50.0f, 100.0f) && !CityIsWall(8.0f, 50.0f, 100.0f) && CityIsWall(5.0f, 5.0f, 100.0f)
			&& !CityIsWall(0.0f, 0.0f, 0.0f), "Walls are the components with much of the surface, and always the largest");
		Check(CityUsesTower(5342) && CityUsesTower(CityMaxTowerInstances) && !CityUsesTower(23669),
			"The cheap city leaves out towers of very many pieces");
		TestCityWallsMeetBoxes();
		TestCityBackWall();
	}

	void TestHills()
	{
		using namespace VDS;
		bool bFlatInside = true;
		bool bInLimits = true;
		bool bCrest = true;
		bool bSmooth = true;
		float Lowest = 1e9f;
		float Highest = 0.0f;
		for (float X = Road::MinX - HillPastEndCm; X <= Road::MaxX + HillPastEndCm; X += 970.0f)
		{
			for (const float Side : { -1.0f, 1.0f })
			{
				bFlatInside &= HillHeightCm(X, Side * HillInnerY) == 0.0f && HillSurfaceCm(X, Side * HillInnerY) == 0.0f
					&& HillHeightCm(X, Side * 15000.0f) == 0.0f && HillHeightCm(X, 0.0f) == 0.0f;
				float Before = 0.0f;
				for (float Y = HillInnerY; Y <= HillOuterY; Y += 500.0f)
				{
					const float Height = HillHeightCm(X, Side * Y);
					bInLimits &= Height >= 0.0f && Height <= HillMaxCrestCm;
					// No steeper than one in one.
					bSmooth &= std::fabs(Height - Before) < 500.0f;
					Before = Height;
					if (Y >= HillInnerY + HillRiseCm)
					{
						bCrest &= Height >= HillMinCrestCm;
						Lowest = std::min(Lowest, Height);
						Highest = std::max(Highest, Height);
					}
				}
			}
		}
		Check(bFlatInside, "The hills are flat up to their inner edge");
		Check(bInLimits && bCrest && bSmooth, "They rise smoothly to between 15 and 60 m");
		Check(Highest - Lowest > 1500.0f, "Their crest rolls");

		bool bSeams = true;
		for (int Stretch = 1; Stretch < Road::StretchCount; ++Stretch)
		{
			const float Seam = Road::MinX + Stretch * Road::StretchLength;
			for (float Y = -HillOuterY; Y <= HillOuterY; Y += 1700.0f)
			{
				bSeams &= std::fabs(HillHeightCm(Seam - 1.0f, Y) - HillHeightCm(Seam + 1.0f, Y)) < 2.0f
					&& std::fabs(HillSurfaceCm(Seam - 1.0f, Y) - HillSurfaceCm(Seam + 1.0f, Y)) < 2.0f;
			}
		}
		Check(bSeams && std::fmod(Road::StretchLength, HillCellCm) == 0.0f && std::fmod(HillPastEndCm, HillCellCm) == 0.0f
			&& std::fmod(HillOuterY - HillInnerY, HillCellCm) == 0.0f, "Neighbouring stretches meet");

		bool bCorners = true;
		bool bContinuous = true;
		for (int i = 0; i < 2000; ++i)
		{
			const float X = Road::MinX + (i % 150) * HillCellCm;
			const float Y = ((i & 1) ? 1.0f : -1.0f) * (HillInnerY + (i % 11) * HillCellCm);
			bCorners &= std::fabs(HillSurfaceCm(X, Y) - HillHeightCm(X, Y)) < 1.0f;
			const float Px = X + (i % 37) * 107.0f;
			const float Py = Y + (i % 31) * 119.0f;
			bContinuous &= std::fabs(HillSurfaceCm(Px, Py) - HillSurfaceCm(Px + 1.0f, Py + 1.0f)) < 3.0f;
		}
		Check(bCorners && bContinuous, "The drawn surface passes through the hill's corners without steps");
		// The second row of towers stands to about 150 m out, and is taken to be no more than 60 m deep.
		Check(HillInnerY >= 21000.0f, "The hills begin beyond the towers");
	}

	void TestUKMotorway()
	{
		using namespace VDS;
		// The road the map was measured along is straight and mapped only this far.
		Check(UK::RoadX(1000.0f) == Road::MinX && UK::RoadX(7000.0f) == Road::MaxX, "The game's road is metres 1000 to 7000 of the M1");

		bool bBridges = UK::BridgeXs().size() == 4;
		for (const float X : UK::BridgeXs())
		{
			bBridges &= X > Road::MinX + 1000.0f && X < Road::MaxX - 1000.0f;
			for (const int Layout : { Layouts::TBone, Layouts::SlipRoad })
			{
				for (float Y = -Road::HalfW; Y >= Road::SideRoadEndY; Y -= 100.0f)
				{
					bBridges &= IsClearOfOpenings(Layout, X - UK::BridgeHalfWidth, X + UK::BridgeHalfWidth, Y);
				}
			}
		}
		Check(bBridges, "Bridges stand on the road, clear of the joining roads");

		const float Bridge = UK::BridgeXs()[2];
		Check(UK::IsUnderBridge(Bridge + 1300.0f, 6000.0f, 900.0f) && !UK::IsUnderBridge(Bridge + 1400.0f, 6000.0f, 900.0f)
			&& !UK::IsUnderBridge(Bridge, EmbankmentTopMaxY + 950.0f, 900.0f), "Trees are kept clear of a bridge's whole length");

		bool bGantries = UK::Gantries().size() == 18;
		int Signs = 0;
		for (const UK::Gantry& Each : UK::Gantries())
		{
			bGantries &= Each.X > Road::MinX && Each.X < Road::MaxX;
			for (const float X : UK::BridgeXs()) bGantries &= std::fabs(Each.X - X) > UK::BridgeHalfWidth + 500.0f;
			if (!Each.bNear) continue;
			for (const int Layout : { Layouts::TBone, Layouts::SlipRoad }) bGantries &= IsClearOfOpenings(Layout, Each.X - 45.0f, Each.X + 45.0f, -Road::HalfW - 165.0f);
		}
		Check(bGantries, "Gantries stand on the road, clear of bridges and joining roads");

		// One set for each direction, in the order a driver meets them.
		std::vector<std::string> North, South;
		for (const UK::Gantry& Each : UK::Gantries())
		{
			if (Each.Sign.Junction == 0) continue;
			++Signs;
			const std::string Text = std::to_string(Each.Sign.Junction) + ":" + Each.Sign.Distance;
			if (Each.bNear) North.push_back(Text); else South.insert(South.begin(), Text);
		}
		Check(North == std::vector<std::string>({ "9:1 m", "9:2/3 m", "9:1/3 m", "9:", "10:1 m", "10:2/3 m", "10:1/3 m", "10:" }),
			"Northbound signs count down to junctions 9 and 10");
		Check(South == std::vector<std::string>({ "9:2/3 m", "9:" }) && Signs == 10, "Southbound signs count down to junction 9");

		int Lamps = 0;
		bool bLamps = true;
		for (float X = Road::LampX - 41.0f * Road::LampSpacing; X <= Road::MaxX; X += Road::LampSpacing)
		{
			if (!UK::HasLamp(X)) continue;
			++Lamps;
			for (const float Bridge : UK::BridgeXs()) bLamps &= std::fabs(X - Bridge) >= UK::BridgeHalfWidth + 100.0f;
			for (const UK::Gantry& Each : UK::Gantries()) bLamps &= std::fabs(X - Each.X) >= 150.0f;
		}
		Check(bLamps && Lamps > 120, "Lamps line the central reserve, clear of bridges and gantries");

		// Stretches are built one at a time, so no line or stud may be lost or doubled where they meet.
		const std::vector<float> Whole = UK::LaneLineXs(Road::MinX, Road::MaxX);
		std::vector<float> Parts;
		size_t Studs = 0;
		for (int i = 0; i < Road::StretchCount; ++i)
		{
			const float X0 = Road::MinX + i * Road::StretchLength;
			for (const float X : UK::LaneLineXs(X0, X0 + Road::StretchLength)) Parts.push_back(X);
			Studs += UK::PlanStuds(Layouts::SlipRoad, X0, X0 + Road::StretchLength).size();
		}
		bool bEven = Whole.size() > 600;
		for (size_t i = 1; i < Whole.size(); ++i) bEven &= std::fabs(Whole[i] - Whole[i - 1] - UK::LaneLineModule) < 0.5f;
		Check(Parts == Whole && bEven, "Lane lines are 9 m apart, across the joins as well");

		const std::vector<UK::Stud> AllStuds = UK::PlanStuds(Layouts::SlipRoad, Road::MinX, Road::MaxX);
		bool bColours = Studs == AllStuds.size();
		bool bOnLine = false;
		int Green = 0;
		for (const UK::Stud& Each : AllStuds)
		{
			const bool bCentral = std::fabs(Each.Y - Road::CentralBarrierY) < 400.0f;
			const bool bOuter = Each.Y < -700.0f || Each.Y > Road::FarCentreY + 700.0f;
			bColours &= (Each.Colour == UK::StudColour::Amber) == bCentral;
			bColours &= (Each.Colour == UK::StudColour::Red || Each.Colour == UK::StudColour::Green) == bOuter;
			if (Each.Colour == UK::StudColour::Green) { ++Green; bColours &= Each.Y < 0.0f && std::fabs(Each.X - Road::MergeX) < 4500.0f; }
			const float Along = Each.X - std::floor(Each.X / UK::LaneLineModule) * UK::LaneLineModule;
			bOnLine |= Along < UK::LaneLineLength;
		}
		Check(bColours && Green > 0 && Green < 6, "Studs are amber, white, red and green where a British driver expects them");
		Check(!bOnLine, "Studs lie in the gaps between lane lines");
		bool bNoGreen = true;
		for (const UK::Stud& Each : UK::PlanStuds(0, Road::MinX, Road::MaxX)) bNoGreen &= Each.Colour != UK::StudColour::Green;
		Check(bNoGreen, "No green studs without a slip road");

		bool bPlants = true, bHeights = true, bSame = true, bOpen = true;
		size_t Most = 0;
		int Kinds[UK::PlantKinds] = {};
		for (int Stretch = 0; Stretch < Road::StretchCount; ++Stretch)
		{
			for (const int Layout : { 0, static_cast<int>(Layouts::TBone), static_cast<int>(Layouts::SlipRoad) })
			{
				const std::vector<UK::Plant> Plants = UK::PlanVerge(Layout, Stretch);
				const std::vector<UK::Plant> Again = UK::PlanVerge(Layout, Stretch);
				bSame &= Plants.size() == Again.size() && Plants.front().X == Again.front().X && Plants.back().Y == Again.back().Y;
				Most = std::max(Most, Plants.size());
				for (const UK::Plant& Each : Plants)
				{
					++Kinds[static_cast<int>(Each.Kind)];
					bPlants &= Each.Y <= -Road::HalfW - 2.0f * Road::BarrierHalfW - UK::PlantClearCm || Each.Y >= Road::FarMaxY + 2.0f * Road::BarrierHalfW + UK::PlantClearCm;
					bPlants &= std::fabs(Each.Y) < EmbankmentTopMaxY && Each.Rank >= 0.0f && Each.Rank < 1.0f;
					bHeights &= Each.Z == UK::VergeHeight(Each.Y);
					bOpen &= IsClearOfOpenings(Layout, Each.X, Each.X, Each.Y);
				}
			}
		}
		Check(bPlants && bOpen, "Plants keep off the roads");
		Check(bHeights && UK::VergeHeight(-EmbankmentTopMinY) == EmbankmentTopZ && UK::VergeHeight(3000.0f) < 0.0f, "Plants stand on the ground");
		Check(bSame, "Plants are the same every time");
		Check(Most < 12000 && Kinds[0] > 0 && Kinds[1] > 0 && Kinds[2] > 0 && Kinds[3] > 0, "Every kind grows, and no stretch has too many");
	}

	void TestLampColumns()
	{
		using namespace VDS;
		Check(HasCityLamp(Road::CentreMinX) && HasCityLamp(20000.0f) && !HasCityLamp(Road::CentreMinX - 1.0f) && !HasCityLamp(Road::CentreMaxX),
			"City lamps stand only along the original stretch");
		bool bClear = true;
		bool bSpaced = true;
		int Columns = 0;
		float Last = -1e9f;
		for (float X = Road::LampX - 41.0f * Road::LampSpacing; X <= Road::MaxX; X += Road::LampSpacing)
		{
			if (!HasMotorwayColumn(X)) continue;
			++Columns;
			bClear &= !HasCityLamp(X) && std::fabs(std::remainder(X - Road::BridgeX, Road::BridgeSpacing)) >= 400.0f
				&& std::fabs(std::remainder(X - Road::GantryX, Road::GantrySpacing)) >= 150.0f;
			// A column left out for a bridge or gantry leaves at most one gap of two spaces, apart from the city.
			bSpaced &= Last < -1e8f || X - Last <= 2.0f * Road::LampSpacing + 1.0f || (Last < Road::CentreMinX && X >= Road::CentreMaxX);
			Last = X;
		}
		Check(bClear && Columns > 100, "Plain columns keep clear of the city, footbridges and gantries");
		Check(bSpaced, "They run on without long gaps");
		Check(Road::LampSpacing <= 5000.0f, "They are no more than 50 m apart");
	}

	void TestTrees()
	{
		using namespace VDS;
		const std::vector<SceneryTree> Trees = PlanTrees();
		const std::vector<SceneryTree> Again = PlanTrees();
		bool bSame = Again.size() == Trees.size();
		for (size_t i = 0; bSame && i < Trees.size(); ++i) bSame = Trees[i].X == Again[i].X && Trees[i].Y == Again[i].Y && Trees[i].Kind == Again[i].Kind;
		Check(static_cast<int>(Trees.size()) == TreeCount && bSame, "1,200 trees, the same every time");

		bool bSizes = true;
		bool bClear = true;
		bool bGround = true;
		int Kinds[TreeKinds] = {};
		int OnBank = 0;
		std::vector<float> Along;
		for (const SceneryTree& Tree : Trees)
		{
			const float Out = std::fabs(Tree.Y);
			bSizes &= Tree.Scale >= 0.8f && Tree.Scale <= 1.25f && Tree.YawDeg >= 0.0f && Tree.YawDeg <= 360.0f && Tree.Kind >= 0 && Tree.Kind < TreeKinds;
			if (Tree.Kind >= 0 && Tree.Kind < TreeKinds) ++Kinds[Tree.Kind];
			// Outside the banks' toes, so beyond 12 m from the outer barriers, clear of the side and slip roads, and never
			// between a driver and a gantry sign, both of which are inside them.
			bClear &= Out - TreeMaxReachCm > EmbankmentToeY && Out - TreeMaxReachCm > -Road::SideRoadEndY
				&& Out - TreeMaxReachCm > Road::OuterBarrierY + 1200.0f && Tree.X >= Road::MinX && Tree.X <= Road::MaxX;
			if (Out <= EmbankmentTopMaxY)
			{
				++OnBank;
				bGround &= Out >= EmbankmentTopMinY && std::fabs(Tree.Z - (EmbankmentTopZ - 20.0f)) < 0.1f;
				if (Tree.Y < 0.0f) Along.push_back(Tree.X);
			}
			else
			{
				// Past the towers, on the lower part of the rise.
				bClear &= Out - TreeMaxReachCm > 21000.0f;
				bGround &= Out < HillInnerY + 0.7f * HillRiseCm && std::fabs(Tree.Z - (HillSurfaceCm(Tree.X, Tree.Y) - 20.0f)) < 0.1f;
			}
		}
		Check(bSizes && Kinds[0] > 200 && Kinds[1] > 200 && Kinds[2] > 200, "Three kinds, turned and sized at random");
		Check(bClear, "No tree stands near the road, on a joining road, among the towers or before a sign");
		Check(bGround && OnBank == 400, "Each stands on the bank top or the hill");
		std::sort(Along.begin(), Along.end());
		int Gaps = 0;
		for (size_t i = 1; i < Along.size(); ++i) Gaps += Along[i] - Along[i - 1] > 4000.0f ? 1 : 0;
		Check(Gaps >= 20, "They grow in clumps with gaps between");
	}

	void TestRandomRebuildsAndPlacements()
	{
		using namespace VDS;
		unsigned State = 12345u;
		auto Next = [&State]() { State = State * 1103515245u + 12345u; return (State >> 8) & 0xFFFFFFu; };
		auto Between = [&Next](float Min, float Max) { return Min + (Max - Min) * (Next() / 16777215.0f); };
		auto RandomHalf = [&Next]()
		{
			const Size2 Sizes[8] = { { 225.0f, 95.0f }, { 245.0f, 105.0f }, { 280.0f, 105.0f }, { 620.0f, 130.0f }, { 825.0f, 130.0f },
				{ 370.0f, 220.0f }, { 60.0f, 210.0f }, { 95.0f, 95.0f } };
			return Sizes[Next() % 8];
		};

		int WrongHeadings = 0;
		for (int i = 0; i < 90000; ++i)
		{
			const int Layout = static_cast<int>(Next() % Layouts::Count);
			const float Turn = 15.0f * (Next() % 24);
			LayoutBox Box{ Between(-2000.0f, 16000.0f), Between(-6500.0f, 4500.0f), 0.0f, RandomHalf() };
			FitPlacement(Layout, Turn, Box);
			const float Off = std::fabs(std::remainder(Box.YawDeg - Turn - TrafficHeadingDeg(Layout, Box.X, Box.Y), 360.0f));
			WrongHeadings += Off > 1.0f ? 1 : 0;
		}
		Check(WrongHeadings == 0, "A placed object faces as the road it ends on", std::to_string(WrongHeadings).c_str());

		LayoutBox PastSideRoad{ 3107.0f, -5376.0f, 0.0f, GetPropHalfSize(LayoutPropType::Ramp) };
		FitPlacement(Layouts::TBone, 0.0f, PastSideRoad);
		Check(std::fabs(PastSideRoad.YawDeg - TrafficHeadingDeg(Layouts::TBone, PastSideRoad.X, PastSideRoad.Y)) < 1.0f,
			"A ramp aimed past the end of the side road faces its road");

		int Overlaps = 0, HeroBlocked = 0;
		for (int i = 0; i < 30000; ++i)
		{
			const int Layout = static_cast<int>(Next() % Layouts::Count);
			std::vector<LayoutBox> Placed;
			for (int n = 1 + static_cast<int>(Next() % 5); n > 0; --n)
			{
				LayoutBox Box{ Between(-3000.0f, 14000.0f), Between(-3500.0f, 1000.0f), 0.0f, RandomHalf() };
				FitPlacement(Layout, 15.0f * (Next() % 24), Box);
				Placed.push_back(Box);
			}
			// Mostly the smaller numbers, so that the run stays quick.
			const int Vehicles = 5 + static_cast<int>(Next() % (i % 20 == 0 ? 146 : 40));
			std::vector<Size2> Sizes;
			const TrafficPlan Plan = BuildLayout(Layout, Vehicles, Between(20.0f, 160.0f), Sizes, Placed);
			auto TouchesPlaced = [&Placed](const LayoutBox& Box)
			{
				return std::any_of(Placed.begin(), Placed.end(), [&Box](const LayoutBox& Other) { return BoxesTouch(Box, Other, 0.0f); });
			};
			std::vector<LayoutBox> Others = Placed;
			for (size_t v = 0; v < Plan.Vehicles.size(); ++v)
			{
				const LayoutBox Box{ Plan.Vehicles[v].X, Plan.Vehicles[v].Y, Plan.Vehicles[v].YawDeg, Sizes[v] };
				if (Plan.Vehicles[v].bPlayer) continue;
				Overlaps += TouchesPlaced(Box) ? 1 : 0;
				Others.push_back(Box);
			}
			for (const LayoutProp& P : Plan.Props)
			{
				const LayoutBox Box{ P.X, P.Y, P.YawDeg, GetPropHalfSize(P.Type) };
				Overlaps += TouchesPlaced(Box) ? 1 : 0;
				Others.push_back(Box);
			}
			LayoutBox Hero{ Plan.Vehicles[0].X, Plan.Vehicles[0].Y, Plan.Vehicles[0].YawDeg, Sizes[0] };
			MoveClear(Layout, Hero, Others);
			HeroBlocked += std::any_of(Others.begin(), Others.end(), [&Hero](const LayoutBox& Other) { return BoxesTouch(Hero, Other, 0.0f); }) ? 1 : 0;
		}
		Check(Overlaps == 0, "Rebuilt layouts never overlap what the player placed", std::to_string(Overlaps).c_str());
		Check(HeroBlocked == 0, "The player's start moves clear of what is around it", std::to_string(HeroBlocked).c_str());
	}

	/** True when no two shown cars in a lane overlap. */
	bool FarCarsApart(const VDS::FarTraffic& Traffic)
	{
		const std::vector<VDS::FarCar>& Cars = Traffic.GetCars();
		for (size_t i = 0; i < Cars.size(); ++i)
		{
			for (size_t j = i + 1; j < Cars.size(); ++j)
			{
				if (!Cars[i].bShown || !Cars[j].bShown || Cars[i].Lane != Cars[j].Lane) continue;
				if (std::abs(Cars[i].X - Cars[j].X) < (Cars[i].LengthCm + Cars[j].LengthCm) * 0.5 - 0.01) return false;
			}
		}
		return true;
	}

	bool FarCarsInWindow(const VDS::FarTraffic& Traffic, float CameraX)
	{
		const double Camera = std::min(std::max(CameraX, VDS::Road::MinX), VDS::Road::MaxX);
		for (const VDS::FarCar& Car : Traffic.GetCars())
		{
			if (!Car.bShown) continue;
			if (std::abs(Car.X - Camera) > VDS::FarWindowCm + 0.01) return false;
			if (Car.X < VDS::Road::MinX - 0.01 || Car.X > VDS::Road::MaxX + 0.01) return false;
		}
		return true;
	}

	int FarShown(const VDS::FarTraffic& Traffic)
	{
		int Shown = 0;
		for (const VDS::FarCar& Car : Traffic.GetCars()) Shown += Car.bShown ? 1 : 0;
		return Shown;
	}

	void TestMarkedVehicle()
	{
		using namespace VDS;
		const double Expected[Layouts::Count] = { 180000.0, 180000.0, 80000.0, 120000.0, 30000.0, 80000.0, 120000.0 };
		const char* Names[Layouts::Count] = { "T-Bone", "Slip-Road", "Pile-up", "Gridlock", "Head-On", "Convoy", "Stress" };
		for (int Layout = 0; Layout < Layouts::Count; ++Layout)
		{
			const std::string Name = Names[Layout];
			Check(GetChallengeSpec(ChallengeMode::PileUp, Layout).TargetBonus == Expected[Layout], (Name + ": the bonus is 40% of bronze").c_str());

			const LayoutSettings Standard = GetStandardSettings(Layout);
			std::vector<Size2> Sizes;
			const TrafficPlan Plan = BuildLayout(Layout, Standard.Vehicles, Standard.SpeedKmh, Sizes);
			const LayoutVehicle& Player = Plan.Vehicles[0];
			std::vector<TargetCandidate> All;
			for (size_t i = 1; i < Plan.Vehicles.size(); ++i)
			{
				const LayoutVehicle& V = Plan.Vehicles[i];
				All.push_back({ static_cast<uint32_t>(i), V.X, V.Y, V.YawDeg, V.SpeedShare * Standard.SpeedKmh / 3.6f,
					false, V.SpeedShare <= 0.0f, Sizes[i].X, Sizes[i].Y });
			}
			auto Pick = [&](int Attempt)
			{
				return PickTarget(All.data(), All.size(), Player.X, Player.Y, Player.YawDeg, Layout, Attempt);
			};

			// Every mark over a full cycle of attempts: nothing parked in the way, and at a junction due at the right time.
			const bool bJunction = Layout == Layouts::TBone || Layout == Layouts::SlipRoad;
			bool bOpen = true, bTimed = true, bLasting = true, bAgain = true;
			for (int Attempt = 0; Attempt <= static_cast<int>(All.size()); ++Attempt)
			{
				const uint32_t Id = Pick(Attempt);
				if (Id == 0) { bOpen = false; continue; }
				const TargetCandidate& V = All[Id - 1];
				for (const TargetCandidate& Wall : All)
				{
					if (!Wall.bParked || Wall.X >= V.X || Wall.X <= Player.X) continue;
					const LayoutBox Box{ Wall.X, Wall.Y, Wall.HeadingDeg, { Wall.HalfLengthCm, Wall.HalfWidthCm } };
					// A car's width of the lane, all the way from the player to the marked vehicle.
					const LayoutBox Lane{ (Player.X + V.X) * 0.5f, V.Y, 0.0f, { (V.X - Player.X) * 0.5f, 90.0f } };
					bOpen &= !BoxesTouch(Box, Lane, 0.0f);
				}
				if (!bJunction)
				{
					// None of the standard layouts has to fall back on one that is soon gone.
					if (std::cos(V.HeadingDeg * 3.14159265f / 180.0f) < 0.0f) bLasting &= V.X - Player.X >= V.SpeedMps * 500.0f - 0.01f;
					// Driven past before anything is touched: the next mark is ahead of the player again.
					const float Past = V.X + 1100.0f;
					bAgain &= IsMarkLeftBehind(Past, Player.Y, Player.YawDeg, V.X, V.Y, Layout)
						&& !IsMarkLeftBehind(V.X + 900.0f, Player.Y, Player.YawDeg, V.X, V.Y, Layout);
					const uint32_t Next = PickTarget(All.data(), All.size(), Past, Player.Y, Player.YawDeg, Layout, Attempt);
					bAgain &= Next != Id && (Next == 0 || All[Next - 1].X > Past);
					continue;
				}
				const float Heading = Player.YawDeg * 3.14159265f / 180.0f;
				const float PlayerCm = (V.Y - Player.Y) / std::sin(Heading);
				const float Theirs = (Player.X + PlayerCm * std::cos(Heading) - V.X) / (V.SpeedMps * 100.0f);
				const float Mine = 1.5f + PlayerCm / (60.0f / 3.6f * 100.0f);
				bTimed &= Theirs >= 0.6f * Mine - 0.01f && Theirs <= 1.6f * Mine + 0.01f;
			}
			Check(bOpen, (Name + ": nothing parked stands before a marked vehicle").c_str());
			if (!bJunction)
			{
				Check(bLasting, (Name + ": no oncoming mark is gone within 5 s").c_str());
				Check(bAgain, (Name + ": a mark left behind gives way to one ahead").c_str());
			}
			if (bJunction) Check(bTimed, (Name + ": every mark crosses when the player can be there").c_str());

			std::set<uint32_t> Marked;
			bool bFine = true, bDiffers = true, bSame = true;
			for (int Attempt = 0; Attempt < 40; ++Attempt)
			{
				const uint32_t Id = Pick(Attempt);
				Marked.insert(Id);
				bSame &= Pick(Attempt) == Id;
				bDiffers &= Pick(Attempt + 1) != Id;
				if (Id == 0) { bFine = false; continue; }
				const TargetCandidate& V = All[Id - 1];
				bFine &= !V.bParked;
				if (std::fabs(Player.Y) <= Road::HalfW) bFine &= NearLaneIndex(V.Y) != NearLaneIndex(Player.Y) && V.X > Player.X;
			}
			std::cout << "  " << Name << ": " << Marked.size() << " vehicles take turns\n";
			Check(bFine, (Name + ": the marked vehicle is moving traffic, ahead and out of the player's lane").c_str());
			Check(bSame && (Marked.size() < 2 || bDiffers), (Name + ": the same attempt gives the same mark, the next another").c_str());

			// The order the vehicles are listed in makes no difference.
			std::vector<TargetCandidate> Turned(All.rbegin(), All.rend());
			Check(PickTarget(Turned.data(), Turned.size(), Player.X, Player.Y, Player.YawDeg, Layout, 3) == Pick(3),
				(Name + ": picking does not depend on the order").c_str());
		}

		// A player in lane 1 at the start of the road.
		auto At = [](uint32_t Id, float X, int Lane, bool bDamaged = false, bool bParked = false)
		{
			return TargetCandidate{ Id, X, Road::LaneY[Lane], 0.0f, bParked ? 0.0f : 20.0f, bDamaged, bParked };
		};
		auto Pick = [](const std::vector<TargetCandidate>& Vehicles, int Attempt)
		{
			return PickTarget(Vehicles.data(), Vehicles.size(), 0.0f, Road::LaneY[1], 0.0f, Layouts::Pileup, Attempt);
		};
		Check(Pick({ At(1, 1000.0f, 1), At(2, 5000.0f, 2) }, 0) == 2, "The player's own lane is passed over");
		Check(Pick({ At(1, 1000.0f, 1), At(2, -5000.0f, 2) }, 0) == 1, "The player's own lane only when nothing else is ahead");
		Check(Pick({ At(1, -1000.0f, 0) }, 0) == 0 && Pick({}, 0) == 0, "Nothing ahead, nothing marked");
		Check(Pick({ At(1, 900.0f, 0, true), At(2, 950.0f, 2, false, true), At(3, 5000.0f, 3) }, 0) == 3,
			"Damaged and parked vehicles are passed over");
		Check(Pick({ At(1, 900.0f, 0, false, true) }, 0) == 1, "Parked traffic can be marked when all of it is parked");

		TargetCandidate Wall = At(1, 2000.0f, 2, false, true);
		Wall.HeadingDeg = 90.0f;
		Wall.HalfLengthCm = 300.0f;
		Wall.HalfWidthCm = 120.0f;
		Check(Pick({ Wall, At(2, 5000.0f, 2), At(3, 9000.0f, 0) }, 0) == 3, "One behind a parked vehicle across its lane is not marked");
		Check(Pick({ Wall, At(2, 1000.0f, 2), At(3, 9000.0f, 0) }, 0) == 2, "One short of the parked vehicle can be");

		auto Coming = [&At](uint32_t Id, float X)
		{
			TargetCandidate V = At(Id, X, 2);
			V.HeadingDeg = 180.0f;
			return V;
		};
		Check(Pick({ Coming(1, 6000.0f), At(2, 5000.0f, 3) }, 0) == 2 && Pick({ Coming(1, 6000.0f), At(2, 5000.0f, 3) }, 1) == 2,
			"An oncoming vehicle soon past is passed over");
		Check(Pick({ Coming(1, 12000.0f) , Coming(2, 6000.0f) }, 0) == 1, "One with 5 s still to come is marked first");
		Check(Pick({ Coming(1, 6000.0f) }, 0) == 1, "One soon past is marked when none other fits");
		Check(!IsMarkLeftBehind(0.0f, -3200.0f, 90.0f, -5000.0f, -5000.0f, Layouts::TBone), "Junction marks come round again");

		// Each kind of vehicle has its own damage at which it is wrecked.
		const float BusLimit = GetWreckRatio(VehicleCategory::Bus);
		Check(GetWreckRatio(VehicleCategory::Car) >= BusLimit && GetWreckRatio(VehicleCategory::Van) >= BusLimit
			&& GetWreckRatio(VehicleCategory::Car) <= 0.05f && BusLimit > 0.0001f && GetWreckRatio(VehicleCategory::Lorry) > 0.0001f, "A heavier vehicle is wrecked by less damage, never by none");
		{
			ChallengeRun Crash = DrivenRun(ChallengeMode::PileUp, 0);
			Crash.SetInvolved();
			ChallengeDamage Hit;
			Hit.VehicleId = 9;
			Hit.BaseValue = 10000.0;
			Hit.WreckRatio = 0.002f;
			Hit.AddedRatio = 0.0015f;
			Crash.RecordDamage(Hit);
			const int Early = Crash.GetWrecks();
			Crash.RecordDamage(Hit);
			Check(Early == 0 && Crash.GetWrecks() == 1, "A heavy vehicle is wrecked at its own limit");
		}

		// At the T-Bone junction nothing due at the right time: the nearest still coming.
		const LayoutVehicle Hero = GetHeroStart(Layouts::TBone);
		const std::vector<TargetCandidate> Far = { At(1, -60000.0f, 0), At(2, -30000.0f, 1), At(3, 9000.0f, 2) };
		Check(PickTarget(Far.data(), Far.size(), Hero.X, Hero.Y, Hero.YawDeg, Layouts::TBone, 0) == 2,
			"With none due in time, the nearest one still coming is marked");

		auto Wreck = [](ChallengeRun& Run, uint32_t Id)
		{
			ChallengeDamage Damage;
			Damage.VehicleId = Id;
			Damage.BaseValue = 10000.0;
			Damage.AddedRatio = 0.5f;
			Run.RecordDamage(Damage);
		};
		ChallengeRun Run = DrivenRun(ChallengeMode::PileUp, 0);
		Run.SetTarget(2);
		Wreck(Run, 2);
		Check(!Run.IsTargetWrecked() && Run.GetScore() == 0.0, "No bonus before the player is involved");
		Run.SetInvolved();
		Wreck(Run, 1);
		const double Before = Run.GetScore();
		Check(!Run.IsTargetWrecked() && Run.GetTargetBonus() == 0.0, "Another wreck earns no bonus");
		Wreck(Run, 2);
		const double Earned = Run.GetScore() - Before;
		// Half of 10,000 in damage, 5,000 for the wreck and the bonus.
		Check(Run.IsTargetWrecked() && Run.GetTargetBonus() == 180000.0 && std::fabs(Earned - 190000.0) < 0.01,
			"Wrecking the marked vehicle adds the bonus");
		Wreck(Run, 2);
		Run.SetTarget(3);
		Wreck(Run, 3);
		Check(Run.GetTarget() == 2 && Run.GetTargetBonus() == 180000.0, "The bonus is given once");

		ChallengeRun Other = DrivenRun(ChallengeMode::RushHour, 0);
		Other.SetTarget(2);
		Other.SetInvolved();
		Wreck(Other, 2);
		Check(Other.GetSpec().TargetBonus == 0.0 && !Other.IsTargetWrecked(), "Only Pile-Up marks a vehicle");
	}

	// A drive at a layout's traffic until the first thing touched: a plain car, everything else carrying on as it started.
	// `aim` steers with the same random errors as the test bot; `flat` is full throttle and straight. True for the mark.
	// Off the junctions a mark left behind is replaced, as in the game.
	bool TouchesMarkFirst(int Layout, int Seed, bool bAim)
	{
		using namespace VDS;
		constexpr float Tick = 1.0f / 30.0f;
		const LayoutSettings Standard = GetStandardSettings(Layout);
		std::vector<Size2> Sizes;
		const TrafficPlan Plan = BuildLayout(Layout, Standard.Vehicles, Standard.SpeedKmh, Sizes);
		const LayoutVehicle& Player = Plan.Vehicles[0];
		std::vector<TargetCandidate> Candidates;
		std::vector<BotObject> Objects;
		for (size_t i = 1; i < Plan.Vehicles.size(); ++i)
		{
			const LayoutVehicle& V = Plan.Vehicles[i];
			const float Speed = V.SpeedShare * Standard.SpeedKmh / 3.6f;
			Candidates.push_back({ static_cast<uint32_t>(i), V.X, V.Y, V.YawDeg, Speed, false, V.SpeedShare <= 0.0f, Sizes[i].X, Sizes[i].Y });
			const float Angle = V.YawDeg * 3.14159265f / 180.0f;
			const float Along = Speed * 100.0f;
			Objects.push_back({ { V.X, V.Y, V.YawDeg, Sizes[i] }, std::cos(Angle) * Along, std::sin(Angle) * Along, false });
		}
		for (const LayoutProp& P : Plan.Props) Objects.push_back({ { P.X, P.Y, P.YawDeg, GetPropHalfSize(P.Type) }, 0.0f, 0.0f, false });
		uint32_t Mark = PickTarget(Candidates.data(), Candidates.size(), Player.X, Player.Y, Player.YawDeg, Layout, Seed);
		if (Mark == 0) return false;
		Objects[Mark - 1].bMark = true;

		const bool bJunction = Layout == Layouts::TBone || Layout == Layouts::SlipRoad;
		std::mt19937 Random(static_cast<unsigned>(Seed) * 77u + 5u);
		auto Between = [&Random](float A, float B) { return A + (B - A) * static_cast<float>(Random() % 10000) / 10000.0f; };
		BotAimInput In;
		In.Car = { Player.X, Player.Y, Player.YawDeg, 0.0f, 0.0f, 1.09f, 288.0f };
		In.Half = Sizes[0];
		In.StartX = Player.X;
		In.StartY = Player.Y;
		In.StartYawDeg = Player.YawDeg;
		In.Layout = Layout;
		// On the Head-On layout, as slow to set off as a person may be.
		const bool bSlow = Layout == Layouts::HeadOn;
		In.DelaySeconds = bAim ? Between(bSlow ? 0.3f : 0.0f, bSlow ? 3.0f : 0.6f) : 0.0f;

		BotAimCommand Command;
		float SetOffAt = bJunction && bAim ? -1.0f : In.DelaySeconds;
		float Error = 0.0f, Wanted = 0.0f, ErrorWait = 0.0f, PlanWait = 0.0f;
		for (int Frame = 0; Frame < 900; ++Frame)
		{
			const float Time = static_cast<float>(Frame) * Tick;
			In.bWaiting = SetOffAt < 0.0f;
			const bool bGo = SetOffAt >= 0.0f && Time >= SetOffAt;
			PlanWait -= Tick;
			if (bAim && PlanWait <= 0.0f && (bGo || In.bWaiting))
			{
				PlanWait = In.bWaiting ? 0.0f : 0.09f;
				Command = PlanAim(In, Objects, Command);
				if (In.bWaiting && (Command.bSetOff || Time >= 20.0f))
				{
					SetOffAt = Time + In.DelaySeconds;
					PlanWait = 0.0f;
				}
			}
			if (bGo)
			{
				float Steer = 0.0f;
				if (bAim)
				{
					ErrorWait -= Tick;
					if (ErrorWait <= 0.0f)
					{
						Wanted = Between(-0.2f, 0.2f);
						ErrorWait = Between(0.5f, 1.5f);
					}
					Error += (Wanted - Error) * std::min(1.0f, Tick * 2.0f);
					Steer = AimSteer(In, Command.Offset) + Error;
				}
				StepBotCar(In.Car, Steer, bAim ? Command.Throttle : 1.0f, In.Friction, Tick);
			}

			const LayoutBox Own{ In.Car.X, In.Car.Y, In.Car.YawDeg, In.Half };
			for (BotObject& Object : Objects)
			{
				Object.Box.X += Object.VelX * Tick;
				Object.Box.Y += Object.VelY * Tick;
				// Junction traffic comes round again.
				if (bJunction && Object.VelX > 0.0f && Object.Box.X > Plan.LoopMinX + Plan.LoopLength
					&& std::fabs(Object.Box.X - In.Car.X) >= 10000.0f)
				{
					Object.Box.X -= Plan.LoopLength;
				}
			}
			for (const BotObject& Object : Objects)
			{
				if (BoxesTouch(Own, Object.Box, 0.0f)) return Object.bMark;
			}
			if (Mark != 0 && IsMarkLeftBehind(In.Car.X, In.Car.Y, Player.YawDeg, Objects[Mark - 1].Box.X, Objects[Mark - 1].Box.Y, Layout))
			{
				for (size_t i = 0; i < Candidates.size(); ++i)
				{
					Candidates[i].X = Objects[i].Box.X;
					Candidates[i].Y = Objects[i].Box.Y;
				}
				Objects[Mark - 1].bMark = false;
				Mark = PickTarget(Candidates.data(), Candidates.size(), In.Car.X, In.Car.Y, Player.YawDeg, Layout, Seed);
				if (Mark != 0) Objects[Mark - 1].bMark = true;
			}
			if (!bJunction && std::fabs(In.Car.Y) + In.Half.Y > Road::HalfW) return false;
		}
		return false;
	}

	void TestBotAim()
	{
		const char* Names[VDS::Layouts::Count] = { "T-Bone", "Slip-Road", "Pile-up", "Gridlock", "Head-On", "Convoy", "Stress" };
		constexpr int Seeds = 50;
		for (int Layout = 0; Layout < VDS::Layouts::Count; ++Layout)
		{
			int Aimed = 0, Flat = 0;
			for (int Seed = 0; Seed < Seeds; ++Seed)
			{
				Aimed += TouchesMarkFirst(Layout, Seed, true) ? 1 : 0;
				Flat += TouchesMarkFirst(Layout, Seed, false) ? 1 : 0;
			}
			std::cout << "  " << Names[Layout] << ": aim touches the mark first in " << Aimed << " of " << Seeds << ", flat in " << Flat << "\n";
			Check(Aimed * 10 >= Seeds * 4 && Aimed >= Flat * 3 / 2 + 5,
				(std::string(Names[Layout]) + ": the aim driver mostly meets the marked vehicle, and flat out seldom does").c_str());
		}
	}

	struct RoadDrive
	{
		float LongestStand = 0.0f;
		float ShoulderSeconds = 0.0f;
		float TopKmh = 0.0f;
		bool bTouched = false; // the traffic
		float EndYaw = 0.0f;
		float EndX = 0.0f;
		float BarrierKmh = 0.0f; // the hardest it ran into one
		float RightAt = 0.0f; // from when on it stayed in the lanes, along the road
	};

	// Half a minute at a junction in the car the game drives, between barriers that stop it dead. bFollow: as the test bot
	// does now; otherwise as it did before, flat out and straight, then with only its steering errors.
	// Place: start there instead, already following the road. Wrecks: they do not move.
	RoadDrive DriveOnRoad(int Layout, int Seed, bool bFollow, bool bTraffic, const VDS::LayoutBox* Place = nullptr,
		const std::vector<VDS::LayoutBox>& Wrecks = {}, float TrafficX = -13000.0f, float GripG = 0.0f, float Friction = 0.0f)
	{
		using namespace VDS;
		constexpr float Tick = 1.0f / 30.0f;
		constexpr float Degrees = 57.29578f;
		LayoutVehicle Start = GetHeroStart(Layout);
		if (Place)
		{
			Start.X = Place->X;
			Start.Y = Place->Y;
			Start.YawDeg = Place->YawDeg;
		}
		const Size2 Half{ 225.0f, 92.0f };
		CarHandlingSpec Spec;
		if (GripG > 0.0f) Spec.GripG = GripG;
		if (Friction > 0.0f) Spec.RoadFriction = Friction;
		CarHandlingState Handling;
		CarWheel Wheels[4];
		for (int i = 0; i < 4; ++i)
		{
			Wheels[i].bFront = i < 2;
			Wheels[i].X = i < 2 ? 144.0f : -144.0f;
			Wheels[i].Y = i % 2 ? 85.0f : -85.0f;
		}
		std::vector<BotObject> Traffic;
		// At the T-Bone it comes by once the car has missed everything and met the barrier.
		if (bTraffic) Traffic.push_back({ { Start.X + (Layout == Layouts::TBone ? TrafficX : 9000.0f), Road::LaneY[Seed % 4], 0.0f, Half }, 1900.0f, 0.0f, true });

		for (const LayoutBox& Wreck : Wrecks) Traffic.push_back({ Wreck, 0.0f, 0.0f, false });

		std::mt19937 Random(static_cast<unsigned>(Seed) * 31u + 7u);
		auto Between = [&Random](float A, float B) { return A + (B - A) * static_cast<float>(Random() % 10000) / 10000.0f; };
		float X = Start.X, Y = Start.Y, Yaw = Start.YawDeg / Degrees, Wx = 0.0f, Wy = 0.0f, Rate = 0.0f;
		float Error = 0.0f, Wanted = 0.0f, ErrorWait = 0.0f, Held = 0.0f, Stand = 0.0f;
		bool bOnRoad = Place != nullptr;
		bool bLeft = bOnRoad; // out of the side road
		BotRoadState State;
		RoadDrive Out;
		for (float Time = 0.0f; Time < 30.0f && !Out.bTouched; Time += Tick)
		{
			const float C = std::cos(Yaw), S = std::sin(Yaw);
			const float Forward = Wx * C + Wy * S;
			ErrorWait -= Tick;
			if (ErrorWait <= 0.0f)
			{
				Wanted = Between(-0.2f, 0.2f);
				ErrorWait = Between(0.5f, 1.5f);
			}
			Error += (Wanted - Error) * std::min(1.0f, Tick * 2.0f);
			BotControls Do{ Time < 3.0f ? std::remainder(Start.YawDeg - Yaw * Degrees, 360.0f) * 0.02f : 0.0f, 1.0f };
			Held = std::fabs(Forward) < 60.0f ? Held + Tick : 0.0f;
			bOnRoad = bOnRoad || Held > 1.0f || Time >= 3.0f || HasCrossedJunction(Layout, Y);
			const BotCar Car{ X, Y, Yaw * Degrees, Rate * Degrees, Forward, Spec.GripG, Spec.WheelBaseCm };
			if (bFollow && Layout == Layouts::TBone && !bLeft)
			{
				Do = LeaveSideRoad(Car, Half, Traffic, Spec.RoadFriction, Start.YawDeg, bLeft);
				bLeft = bLeft || (Y > -Road::HalfW && Held > 1.0f) || HasCrossedJunction(Layout, Y);
				bOnRoad = bLeft;
			}
			if (bFollow && bOnRoad)
			{
				Do = FollowRoad(Car, Half, Traffic, Spec.RoadFriction, Tick, State);
			}
			CarControls Controls;
			Controls.Steer = std::clamp(Do.Steer + Error, -1.0f, 1.0f);
			Controls.Throttle = Do.Throttle;
			const CarForces Forces = StepCarHandling(Spec, Wheels, { Forward, Wy * C - Wx * S, Rate }, Controls, Handling, Tick);
			float Fx = 0.0f, Fy = 0.0f, Turn = Forces.YawTorque;
			for (int i = 0; i < 4; ++i)
			{
				Fx += Forces.Forward[i];
				Fy += Forces.Right[i];
				Turn += Wheels[i].X * Forces.Right[i] - Wheels[i].Y * Forces.Forward[i];
			}
			Wx = (Wx + (Fx * C - Fy * S) / Spec.MassKg * Tick) * (1.0f - 0.08f * Tick);
			Wy = (Wy + (Fx * S + Fy * C) / Spec.MassKg * Tick) * (1.0f - 0.08f * Tick);
			Rate = (Rate + Turn / Spec.YawInertia * Tick) * (1.0f - 0.55f * Tick);
			const float NextYaw = Yaw + Rate * Tick;
			const float Reach = Half.X * std::fabs(std::sin(NextYaw)) + Half.Y * std::fabs(std::cos(NextYaw));
			float NextY = Y + Wy * Tick;
			// Against a wreck it stops, unless it is moving off.
			bool bAgainst = false;
			for (const LayoutBox& Wreck : Wrecks)
			{
				bAgainst = bAgainst || ((Wreck.X - X) * Wx + (Wreck.Y - Y) * Wy > 0.0f && BoxesTouch({ X + Wx * Tick, NextY, NextYaw * Degrees, Half }, Wreck, 0.0f));
			}
			if (bAgainst)
			{
				Wx = Wy = Rate = 0.0f;
			}
			else
			{
				// A barrier takes the speed into it and pushes the car's corners out. The near one only once the car has come in over it.
				const float Far = Road::HalfW - Reach;
				if (NextY > Far || (NextY < -Far && (Y > -700.0f || Place)))
				{
					Out.BarrierKmh = std::max(Out.BarrierKmh, std::fabs(Wy) * 0.036f);
					NextY = std::clamp(NextY, -Far, Far);
					Wy = 0.0f;
					Wx *= 1.0f - 2.0f * Tick;
					Rate *= 0.5f;
				}
				Y = NextY;
				Yaw = NextYaw;
			}
			X += Wx * Tick;

			const float Speed = std::hypot(Wx, Wy);
			Stand = Speed < 60.0f ? Stand + Tick : 0.0f;
			Out.LongestStand = std::max(Out.LongestStand, Stand);
			Out.TopKmh = std::max(Out.TopKmh, Speed * 0.036f);
			if (std::fabs(Y) > 720.0f && Y > -Road::HalfW && Speed > 1500.0f && std::fabs(std::sin(Yaw)) < 0.3f) Out.ShoulderSeconds += Tick;
			for (BotObject& Object : Traffic)
			{
				Object.Box.X += Object.VelX * Tick;
				Out.bTouched = Out.bTouched || (Object.bMark && BoxesTouch({ X, Y, Yaw * Degrees, Half }, Object.Box, 0.0f));
			}
			Out.RightAt = std::fabs(Yaw * Degrees - 360.0f * std::round(Yaw * Degrees / 360.0f)) < 15.0f && std::fabs(Y) < 720.0f ? Out.RightAt : Time;
		}
		Out.EndX = X;
		Out.EndYaw = std::remainder(Yaw * Degrees, 360.0f);
		return Out;
	}

	void TestBotOnRoad()
	{
		using namespace VDS;
		constexpr int Seeds = 50;
		for (const int Layout : { Layouts::TBone, Layouts::SlipRoad })
		{
			const char* Name = Layout == Layouts::TBone ? "T-Bone" : "Slip-Road";
			for (const bool bFollow : { false, true })
			{
				RoadDrive Worst;
				int Met = 0;
				for (int Seed = 0; Seed < Seeds; ++Seed)
				{
					const RoadDrive Empty = DriveOnRoad(Layout, Seed, bFollow, false);
					Worst.LongestStand = std::max(Worst.LongestStand, Empty.LongestStand);
					Worst.ShoulderSeconds = std::max(Worst.ShoulderSeconds, Empty.ShoulderSeconds);
					Worst.TopKmh = std::max(Worst.TopKmh, Empty.TopKmh);
					Worst.EndYaw = std::max(Worst.EndYaw, std::fabs(Empty.EndYaw));
					Met += DriveOnRoad(Layout, Seed, bFollow, true).bTouched ? 1 : 0;
				}
				std::cout << "  " << Name << (bFollow ? ", following the road" : ", as before") << ": at worst stands " << Worst.LongestStand
					<< " s, on the shoulder " << Worst.ShoulderSeconds << " s, " << Worst.TopKmh << " km/h, ends " << Worst.EndYaw
					<< " degrees off; meets a passing vehicle in " << Met << " of " << Seeds << "\n";
				if (!bFollow) continue;
				Check(Worst.LongestStand < 3.0f, (std::string(Name) + ": the test driver does not stay against a barrier").c_str());
				Check(Worst.ShoulderSeconds < 1.5f, (std::string(Name) + ": nor run along the hard shoulder").c_str());
				Check(Worst.TopKmh < 170.0f && Worst.EndYaw < 30.0f, (std::string(Name) + ": it waits for traffic, along the road").c_str());
				Check(Met >= Seeds * 9 / 10, (std::string(Name) + ": it meets a passing vehicle").c_str());
			}
		}

		// Out of the side road with traffic near or far: it meets what it can at speed, and never runs hard into the barrier.
		float Hardest = 0.0f, Before = 0.0f;
		int Hits = 0, Leaves = 0;
		for (float From = -12000.0f; From <= 2000.0f; From += 500.0f)
		{
			for (int Lane = 0; Lane < 4; ++Lane)
			{
				const RoadDrive Drive = DriveOnRoad(Layouts::TBone, 400 + Leaves, true, true, nullptr, {}, From);
				Hardest = std::max(Hardest, Drive.BarrierKmh);
				Before = std::max(Before, DriveOnRoad(Layouts::TBone, 400 + Leaves, false, true, nullptr, {}, From).BarrierKmh);
				Hits += Drive.bTouched ? 1 : 0;
				++Leaves;
			}
		}
		std::cout << "  Out of the side road: meets traffic in " << Hits << " of " << Leaves << ", into the barrier at " << Hardest << " km/h at most, before " << Before << "\n";
		// With less grip, and nothing to meet.
		float Slippery = 0.0f;
		for (const float GripG : { 0.98f, 1.09f })
		{
			for (const float Friction : { 0.92f, 0.76f, 0.56f })
			{
				for (int i = 0; i < 10; ++i)
				{
					Slippery = std::max(Slippery, DriveOnRoad(Layouts::TBone, 600 + i, true, false, nullptr, {}, 0.0f, GripG, Friction).BarrierKmh);
				}
			}
		}
		// A wreck in the near lanes, with traffic it would meet beyond it.
		BotCar Out;
		Out.X = Road::TBoneHeroX;
		Out.Y = -1800.0f;
		Out.YawDeg = 90.0f;
		Out.SpeedCm = 1800.0f;
		const Size2 Body{ 225.0f, 92.0f };
		std::vector<BotObject> Objects{ { { Out.X, 540.0f, 0.0f, Body }, 0.0f, 0.0f, true } };
		bool bTurn = false;
		const float Open = LeaveSideRoad(Out, Body, Objects, 0.92f, 90.0f, bTurn).Throttle;
		Objects.push_back({ { Out.X, -540.0f, 0.0f, Body }, 0.0f, 0.0f, false });
		const float Barred = LeaveSideRoad(Out, Body, Objects, 0.92f, 90.0f, bTurn).Throttle;
		std::cout << "  Out of the side road with any grip and no traffic: into the barrier at " << Slippery << " km/h at most\n";
		Check(Slippery < 25.0f, "Nor in the rain or in the SUV");
		Check(Open == 1.0f && Barred < 0.0f, "A wreck in front of the traffic slows it as well");
		Check(Hardest < 25.0f, "The test driver does not run hard into the barrier from the side road");

		// From beside either barrier, facing any way.
		float Slowest = 0.0f;
		int Seed = 0;
		for (const float Y : { -750.0f, 750.0f })
		{
			for (float Yaw = 0.0f; Yaw < 360.0f; Yaw += 15.0f)
			{
				const LayoutBox Place{ 20000.0f, Y, Yaw, {} };
				Slowest = std::max(Slowest, DriveOnRoad(Layouts::TBone, ++Seed, true, false, &Place).RightAt);
			}
		}
		// And from behind a wreck across its lane.
		int Past = 0, Tries = 0;
		for (const float LaneY : Road::LaneY)
		{
			for (float Yaw = -30.0f; Yaw <= 30.0f; Yaw += 10.0f)
			{
				const LayoutBox Place{ 20000.0f, LaneY, Yaw, {} };
				const LayoutBox Wreck{ 20400.0f, LaneY, 90.0f, { 225.0f, 92.0f } };
				++Tries;
				Past += DriveOnRoad(Layouts::TBone, ++Seed, true, false, &Place, { Wreck }).EndX > 22000.0f ? 1 : 0;
			}
		}
		// On the hard shoulder as well, touching one.
		for (const float Y : { -880.0f, -860.0f, 860.0f, 880.0f })
		{
			for (float Yaw = -6.0f; Yaw <= 6.0f; Yaw += 3.0f)
			{
				const LayoutBox Place{ 20000.0f, Y, Yaw, {} };
				++Tries;
				Past += DriveOnRoad(Layouts::TBone, ++Seed, true, false, &Place, { { 20325.0f, Y, 90.0f, { 225.0f, 92.0f } } }).EndX > 22000.0f ? 1 : 0;
			}
		}
		// A vehicle ahead does not hide a wreck beyond it.
		{
			const BotCar Car{ 20000.0f, Road::LaneY[1], 0.0f, 0.0f, 2500.0f };
			const Size2 Body{ 225.0f, 92.0f };
			std::vector<BotObject> Objects{ { { 21000.0f, Road::LaneY[1] + 20.0f, 0.0f, Body }, 3500.0f, 0.0f, true } };
			BotRoadState Before, After;
			const BotControls Free = FollowRoad(Car, Body, Objects, 0.85f, 0.03f, Before);
			Objects.push_back({ { 23500.0f, Road::LaneY[1], 90.0f, Body }, 0.0f, 0.0f, false });
			const BotControls Wreck = FollowRoad(Car, Body, Objects, 0.85f, 0.03f, After);
			Check(Wreck.Throttle < Free.Throttle - 0.5f || std::fabs(Wreck.Steer - Free.Steer) > 0.2f, "It sees a wreck beyond the vehicle it goes after");
		}
		// Two pairs side by side, one after the other, and two lorries with a gap between lanes.
		int Groups = 0, GroupTries = 0;
		for (const float LaneY : Road::LaneY)
		{
			const LayoutBox Place{ 20000.0f, LaneY, 0.0f, {} };
			const Size2 Body{ 225.0f, 92.0f };
			for (const float Gap : { 1000.0f, 1400.0f, 1800.0f, 2500.0f })
			{
				const std::vector<LayoutBox> Pairs{ { 21500.0f, Road::LaneY[0], 0.0f, Body }, { 21500.0f, Road::LaneY[1], 0.0f, Body },
					{ 21500.0f + Gap, Road::LaneY[2], 0.0f, Body }, { 21500.0f + Gap, Road::LaneY[3], 0.0f, Body } };
				++GroupTries;
				Groups += DriveOnRoad(Layouts::TBone, ++Seed, true, false, &Place, Pairs).EndX > 24500.0f ? 1 : 0;
			}
			const std::vector<LayoutBox> Lorries{ { 22000.0f, -600.0f, 90.0f, { 400.0f, 125.0f } }, { 22000.0f, 600.0f, 90.0f, { 400.0f, 125.0f } } };
			++GroupTries;
			Groups += DriveOnRoad(Layouts::TBone, ++Seed, true, false, &Place, Lorries).EndX > 24000.0f ? 1 : 0;
		}
		Check(Groups == GroupTries, "It gets through a staggered group of wrecks, and a gap between lanes");
		std::cout << "  Following the road: from beside a barrier, along it within " << Slowest << " s; past a wreck in " << Past << " of " << Tries
			<< "; past a group in " << Groups << " of " << GroupTries << "\n";
		Check(Slowest < 12.0f, "The test driver turns along the road from beside either barrier, facing any way");
		Check(Past == Tries, "It gets round a wreck in its lane");
	}

	struct FeedResult
	{
		float LongestWait = 0.0f; // between two vehicles reaching the player
		int Most = 0;
		bool bClear = true;
		int Wrecks = 0;
	};

	// Traffic drives into whatever stands in its lane. A player who stands still has the road blocked beside them.
	FeedResult RunFeed(int Layout, float PlayerX, float PlayerSpeed, bool bFeed, float SpeedKmh = 70.0f,
		float ViewSide = 1.0f, const std::vector<VDS::FeedVehicle>* OldPile = nullptr)
	{
		const float Cruise = SpeedKmh / 3.6f;
		const int Count = VDS::GetStandardSettings(Layout).Vehicles;
		std::vector<VDS::FeedVehicle> Cars;
		for (const VDS::LayoutVehicle& V : VDS::DesignLayout(Layout, Count, Cruise * 3.6f, VDS::VehicleCategory::SUV).Vehicles)
		{
			if (!V.bPlayer) Cars.push_back({ V.X, V.Y, Cruise, true, false });
		}
		const int Max = static_cast<int>(Cars.size()) + VDS::FeedExtraVehicles;
		if (OldPile) Cars = *OldPile; // everything wrecked already
		FeedResult Out;
		float Wait = 0.0f, Since = 0.0f;
		int Turn = 0;
		const float Dt = 0.25f;
		for (float T = 0.0f; T < 90.0f; T += Dt)
		{
			PlayerX += PlayerSpeed * 100.0f * Dt;
			if (PlayerX < VDS::Road::MinX + 15000.0f || PlayerX > VDS::Road::MaxX - 15000.0f) break; // nothing can come from past the end
			bool bNews = false;
			for (VDS::FeedVehicle& V : Cars)
			{
				if (!V.bCruising) continue;
				const float Before = V.X;
				V.X += V.SpeedMps * 100.0f * Dt;
				const float PlayerBefore = PlayerX - PlayerSpeed * 100.0f * Dt;
				if (PlayerSpeed != 0.0f && (Before < PlayerBefore) != (V.X < PlayerX)) bNews = true;
				bool bHit = PlayerSpeed == 0.0f && Before < PlayerX && V.X >= PlayerX;
				for (const VDS::FeedVehicle& W : Cars)
				{
					if (!W.bCruising && std::abs(W.Y - V.Y) < 200.0f && Before < W.X && V.X > W.X - 480.0f) bHit = true;
				}
				if (!bHit) continue;
				V.X = std::max(Before, V.X - 480.0f);
				V.bCruising = false;
				V.SpeedMps = 0.0f;
				// Into the pile round the player, or anywhere they can see.
				bNews |= std::abs(V.X - PlayerX) < 4500.0f || ((V.X - PlayerX) * ViewSide > 0.0f && std::abs(V.X - PlayerX) < 30000.0f);
				++Out.Wrecks;
			}
			Wait = bNews ? 0.0f : Wait + Dt;
			Out.LongestWait = std::max(Out.LongestWait, Wait);
			Since += Dt;
			if (bFeed)
			{
				for (VDS::FeedVehicle& V : Cars) V.bInView = (V.X - PlayerX) * ViewSide > 0.0f;
				const VDS::FeedStep Step = VDS::PlanTrafficFeed(Cars, PlayerX, PlayerSpeed, Cruise, Max, Turn, PlayerX - ViewSide * 600.0f, Since >= VDS::FeedIntervalSec);
				if (Step.What == VDS::FeedStep::Kind::Clear)
				{
					Out.bClear &= !Cars[Step.Index].bFixed && !Cars[Step.Index].bCruising
						&& (!Cars[Step.Index].bInView || std::abs(Cars[Step.Index].X - PlayerX) > VDS::FeedWreckFarCm);
					Cars.erase(Cars.begin() + Step.Index);
				}
				else if (Step.What == VDS::FeedStep::Kind::Pace)
				{
					Since = 0.0f;
					++Turn;
					Cars[Step.Index].SpeedMps = Step.SpeedMps;
				}
				else if (Step.What != VDS::FeedStep::Kind::None)
				{
					Since = 0.0f;
					++Turn;
					if (Step.What != VDS::FeedStep::Kind::Add) Cars.erase(Cars.begin() + Step.Index);
					for (const VDS::FeedVehicle& V : Cars)
					{
						Out.bClear &= std::abs(V.Y - Step.LaneY) > 200.0f || std::abs(V.X - Step.X) >= VDS::FeedClearCm;
					}
					Out.bClear &= std::abs(Step.X - PlayerX) >= VDS::FeedMinDistanceCm - 1.0f && Step.X > VDS::Road::MinX && Step.X < VDS::Road::MaxX - VDS::EndZoneCm;
					Cars.push_back({ Step.X, Step.LaneY, Step.SpeedMps, true, false });
				}
			}
			Out.Most = std::max(Out.Most, static_cast<int>(Cars.size()));
		}
		return Out;
	}

	struct FlowResult
	{
		int Hits = 0;        // by those who look where they are going
		int LateHits = 0;
		int HitPlayer = 0;
		int Most = 0;
		int Sent = 0;
		int Passed = 0;      // the player
		int Changes = 0;
		int MostQueued = 0;
		int Stuck = 0;       // stood between two lanes for ten seconds
		float LongestQuiet = 0.0f; // with nothing sent
		bool bPlacedWell = true;
		bool bKeptSeen = true;     // no wreck in view and near was taken away
	};

	// A motorway in free play: traffic as the arena drives it, a player at a steady speed or standing, and what already lies on the road.
	FlowResult RunFlow(int Layout, int Count, float SpeedKmh, float PlayerX, float PlayerY, float PlayerSpeed, const std::vector<VDS::FlowVehicle>& Lying,
		float LateShare, float Seconds, float Grip = 1.0f, bool bPrint = false, int ViewDistance = 3, bool bSeesBehind = false)
	{
		const float Cruise = SpeedKmh / 3.6f;
		constexpr float Dt = 0.05f;
		FlowResult Out;
		int Maximum = 0;
		const VDS::FeedRules Rules = VDS::GetHighwayFeedRules(Count, Maximum, ViewDistance);
		struct Motion
		{
			float Yaw = 0.0f; // radians
			float YawRate = 0.0f;
			float Still = 0.0f;
			float Queued = 0.0f;
			bool bShoved = false; // the player has driven into it
			float FromX = 0.0f; // where it was given its order
			float FromY = 0.0f;
		};
		std::vector<VDS::FlowVehicle> Cars; // the player first
		std::vector<Motion> Moves;          // as Cars
		const auto Remove = [&](int Index)
		{
			Cars.erase(Cars.begin() + Index);
			Moves.erase(Moves.begin() + Index);
		};
		VDS::FlowVehicle Player;
		Player.X = PlayerX;
		Player.Y = PlayerY;
		Player.SpeedMps = PlayerSpeed;
		Player.bPlayer = true;
		Cars.push_back(Player);
		int Drivers = 0;
		const auto AddCar = [&](float X, float Y, float Speed, float HalfAlong)
		{
			VDS::FlowVehicle V;
			V.X = X;
			V.Y = V.LaneY = Y;
			V.HalfAlongCm = HalfAlong;
			V.HalfAcrossCm = HalfAlong > 400.0f ? 128.0f : 95.0f;
			V.SpeedMps = V.WantedMps = Speed;
			V.bDrives = true;
			const float Draw = 0.618034f * static_cast<float>(++Drivers);
			V.bLate = Draw - std::floor(Draw) < LateShare;
			Cars.push_back(V);
		};
		const auto HalfLength = [](VDS::VehicleCategory Category)
		{
			return Category == VDS::VehicleCategory::Lorry ? 825.0f : Category == VDS::VehicleCategory::Bus ? 600.0f : Category == VDS::VehicleCategory::Van ? 290.0f : 235.0f;
		};
		std::vector<VDS::VehicleCategory> Kinds;
		VDS::TrafficPlan Plan = VDS::DesignLayout(Layout, Count, SpeedKmh, VDS::VehicleCategory::SUV);
		VDS::OpenLanesForFlow(Plan);
		std::vector<VDS::Size2> Sizes;
		for (const VDS::LayoutVehicle& V : Plan.Vehicles) Sizes.push_back({ HalfLength(V.Category), 110.0f });
		VDS::SpaceLayout(Plan, Sizes, {});
		// Ramps, barriers and drums, which never move here.
		std::vector<VDS::FlowVehicle> Props;
		for (const VDS::LayoutProp& P : Plan.Props)
		{
			const VDS::Size2 Half = VDS::GetPropHalfSize(P.Type);
			VDS::FlowVehicle V;
			V.X = P.X;
			V.Y = P.Y;
			V.HalfAlongCm = Half.X;
			V.HalfAcrossCm = Half.Y;
			V.bObstacle = V.bProp = true;
			Props.push_back(V);
		}
		for (const VDS::LayoutVehicle& V : Plan.Vehicles)
		{
			if (!V.bPlayer) Kinds.push_back(V.Category);
			if (V.bPlayer || V.SpeedShare <= 0.0f) continue;
			bool bFree = std::abs(V.X - PlayerX) > 1500.0f || std::abs(V.Y - PlayerY) > 250.0f;
			for (const VDS::FlowVehicle& W : Lying) bFree &= std::abs(W.Y - V.Y) > 400.0f || (std::abs(W.X - V.X) > 1500.0f && (W.X < V.X || W.X - V.X > VDS::RoomNeededCm(Cruise, 0.0f) + 1000.0f));
			if (PlayerSpeed < 1.0f && V.X < PlayerX && PlayerX - V.X < VDS::RoomNeededCm(Cruise, 0.0f) + 1000.0f) bFree = false;
			if (bFree) AddCar(V.X, V.Y, Cruise * V.SpeedShare, HalfLength(V.Category));
		}
		for (const VDS::FlowVehicle& W : Lying) Cars.push_back(W);
		Cars.insert(Cars.end(), Props.begin(), Props.end());
		std::vector<VDS::FlowOrder> Orders;
		Moves.resize(Cars.size());
		float Since = 0.0f;
		int Turn = 0;
		const int Steps = static_cast<int>(Seconds / Dt);
		for (int Tick = 0; Tick < Steps; ++Tick)
		{
			if (Tick % 5 == 0)
			{
				// Look and order, as the arena does four times a second.
				std::vector<VDS::FeedVehicle> Seen;
				int Queued = 0;
				for (size_t i = 1; i < Cars.size(); ++i)
				{
					const VDS::FlowVehicle& V = Cars[i];
					VDS::FeedVehicle F;
					F.X = V.X;
					F.Y = V.Y;
					F.SpeedMps = V.SpeedMps;
					F.HalfAcrossCm = V.bProp ? 250.0f : V.HalfAcrossCm;
					F.bFixed = V.bProp;
					F.bCruising = V.bDrives && V.SpeedMps > std::min(3.0f, 0.5f * V.WantedMps);
					F.bQueued = V.bDrives && !F.bCruising;
					if (F.bCruising) F.SpeedMps = V.WantedMps;
					F.bInView = V.X > Cars[0].X || bSeesBehind;
					Moves[i].Queued = F.bQueued ? Moves[i].Queued + VDS::FlowStepSec : 0.0f;
					F.StandingSec = Moves[i].Queued;
					Queued += F.bQueued ? 1 : 0;
					Seen.push_back(F);
				}
				Out.MostQueued = std::max(Out.MostQueued, Queued);
				const VDS::FeedStep Step = VDS::PlanTrafficFeed(Seen, Cars[0].X, PlayerSpeed, Cruise, Maximum, Turn, Cars[0].X - 600.0f,
					Since >= VDS::HighwayFeedIntervalSec, Rules);
				if (Step.What != VDS::FeedStep::Kind::None && Step.What != VDS::FeedStep::Kind::Clear)
				{
					Out.LongestQuiet = std::max(Out.LongestQuiet, Since);
					Since = 0.0f;
					++Turn;
					++Out.Sent;
				}
				if (Step.What == VDS::FeedStep::Kind::Clear || Step.What == VDS::FeedStep::Kind::Replace)
				{
					const VDS::FlowVehicle& Old = Cars[Step.Index + 1];
					Out.bKeptSeen &= !Old.bDrives && std::abs(Old.X - Cars[0].X) > (Old.X > Cars[0].X ? VDS::FeedWreckFarCm : 2999.0f);
					Remove(Step.Index + 1);
				}
				else if (Step.What == VDS::FeedStep::Kind::Move)
				{
					Remove(Step.Index + 1);
				}
				if (Step.What == VDS::FeedStep::Kind::Pace) Cars[Step.Index + 1].WantedMps = Step.SpeedMps;
				if (Step.What == VDS::FeedStep::Kind::Move || Step.What == VDS::FeedStep::Kind::Add || Step.What == VDS::FeedStep::Kind::Replace)
				{
					for (const VDS::FlowVehicle& V : Cars) Out.bPlacedWell &= std::abs(V.Y - Step.LaneY) > 200.0f || std::abs(V.X - Step.X) >= VDS::FeedClearCm;
					Out.bPlacedWell &= Step.X > VDS::Road::MinX && Step.X < VDS::Road::MaxX - VDS::EndZoneCm;
					AddCar(Step.X, Step.LaneY, Step.SpeedMps, HalfLength(Kinds[static_cast<size_t>(Turn) % Kinds.size()]));
					Moves.emplace_back();
				}
				Since += VDS::FlowStepSec;
				for (size_t i = 1; i < Cars.size(); ++i)
				{
					Cars[i].YawDeg = Moves[i].Yaw * 57.29578f;
					Moves[i].FromX = Cars[i].X;
					Moves[i].FromY = Cars[i].Y;
				}
				Orders = VDS::PlanTrafficFlow(Cars, Grip);
				for (size_t i = 1; i < Cars.size(); ++i)
				{
					if (!Cars[i].bDrives) continue;
					Cars[i].SinceChangeSec = Orders[i].bChangesLane ? 0.0f : Cars[i].SinceChangeSec + VDS::FlowStepSec;
					Out.Changes += Orders[i].bChangesLane ? 1 : 0;
					Cars[i].LaneY = Orders[i].LaneY;
				}
			}
			Cars[0].X += PlayerSpeed * 100.0f * Dt;
			for (size_t i = 1; i < Cars.size(); ++i)
			{
				VDS::FlowVehicle& V = Cars[i];
				if (!V.bDrives) continue;
				// The cruise control of AVDSDestructibleVehicle, with a little drag.
				const float Target = Orders[i].TargetMps;
				const float Error = Target - V.SpeedMps;
				float Throttle = Error > 0.4f ? std::min(1.0f, 0.16f * Error) : (Error < -1.5f ? -0.4f : 0.22f);
				if (Target <= 0.1f) V.SpeedMps -= std::min(3.5f * V.SpeedMps, 9.0f) * Dt * Grip;
				else V.SpeedMps += (Throttle * 14.8f * Grip - 0.17f * V.SpeedMps) * Dt;
				V.SpeedMps = V.SpeedMps < 0.05f ? 0.0f : V.SpeedMps;
				const float Before = V.X;
				// Its steering and the torque that turns it, against the tyres. The steering holds for the frame.
				Motion& M = Moves[i];
				const float Heading = Orders[i].HeadingDeg / 57.29578f;
				const float Lateral = (M.FromY - V.Y) * std::cos(Heading) - (M.FromX - V.X) * std::sin(Heading);
				const float Steer = Target <= 0.1f ? 0.0f : std::clamp(0.002f * Lateral + 0.025f * (Heading - M.Yaw) * 57.29578f, -0.6f, 0.6f);
				const float Inertia = (V.HalfAlongCm * V.HalfAlongCm + V.HalfAcrossCm * V.HalfAcrossCm) / 3.0f;
				const float Arm = 0.62f * V.HalfAlongCm;
				const float Turning = std::abs(Steer) > 0.01f && V.SpeedMps > 0.4f
					? Steer * std::clamp(V.SpeedMps / 9.0f, 0.25f, 1.0f) * (V.HalfAlongCm > 400.0f ? 1.7f : 2.9f) * 180000.0f / Inertia : 0.0f;
				const float Damping = (Target <= 0.1f ? 2.1f : 8.2f) * Grip * Arm * Arm / Inertia + 0.55f;
				for (int Sub = 0; Sub < 5; ++Sub)
				{
					M.YawRate += (Turning - Damping * M.YawRate) * Dt / 5.0f;
					M.Yaw += M.YawRate * Dt / 5.0f;
				}
				V.X += V.SpeedMps * 100.0f * Dt * std::cos(M.Yaw);
				V.Y += V.SpeedMps * 100.0f * Dt * std::sin(M.Yaw);
				const float StillBefore = M.Still;
				M.Still = V.SpeedMps < 0.3f && std::abs(V.Y - V.LaneY) > 60.0f ? M.Still + Dt : 0.0f;
				if (StillBefore < 10.0f && M.Still >= 10.0f)
				{
					++Out.Stuck;
					if (bPrint) std::cout << "    stuck at " << Tick * Dt << " s: " << V.X << "," << V.Y << " for lane " << V.LaneY << ", half length " << V.HalfAlongCm << "\n";
				}
				if (Before < Cars[0].X && V.X >= Cars[0].X) ++Out.Passed;
				for (size_t k = 0; k < Cars.size(); ++k)
				{
					VDS::FlowVehicle& W = Cars[k];
					if (k == i || std::abs(W.X - V.X) > W.HalfAlongCm + V.HalfAlongCm + 200.0f
						|| !VDS::BoxesTouch({ V.X, V.Y, M.Yaw * 57.29578f, { V.HalfAlongCm, V.HalfAcrossCm } },
							{ W.X, W.Y, Moves[k].Yaw * 57.29578f, { W.HalfAlongCm, W.HalfAcrossCm } }, 0.0f)) continue;
					if (k == 0 && PlayerSpeed > V.SpeedMps) M.bShoved = true;
					if (k == 0 && M.bShoved) continue; // the player's own doing, and it goes on inside the player here
					const VDS::FlowVehicle* Cause = W.X > V.X || !W.bDrives ? &V : &W;
					if (k == 0) ++Out.HitPlayer;
					if (Cause->bLate) ++Out.LateHits;
					else
					{
						++Out.Hits;
						if (bPrint) std::cout << "    hit at " << Tick * Dt << " s: " << V.X << "," << V.Y << " at " << V.SpeedMps << " (lane " << V.LaneY << ") into " << W.X << "," << W.Y
							<< " at " << W.SpeedMps << (W.bDrives ? " driving" : " lying") << " lane " << W.LaneY << "\n";
					}
					V.bDrives = false;
					V.bObstacle = true;
					V.SpeedMps = 0.0f;
					if (k != 0)
					{
						W.bDrives = false;
						W.bObstacle = true;
						W.SpeedMps = 0.0f;
					}
					break;
				}
			}
			Out.Most = std::max(Out.Most, static_cast<int>(Cars.size() - Props.size()) - 1);
		}
		Out.LongestQuiet = std::max(Out.LongestQuiet, Since);
		return Out;
	}

	void PrintFlow(const char* Name, const FlowResult& R)
	{
		std::cout << "  " << Name << ": " << R.Sent << " sent, longest quiet " << R.LongestQuiet << " s, " << R.Passed << " past the player, " << R.Changes << " lane changes, at most "
			<< R.MostQueued << " queued and " << R.Most << " vehicles; " << R.Hits << " attentive and " << R.LateHits << " late crashes, " << R.HitPlayer << " into the player, " << R.Stuck << " stuck\n";
	}

	VDS::FlowVehicle LyingAt(float X, float Y, float HalfAlong = 230.0f, float HalfAcross = 150.0f)
	{
		VDS::FlowVehicle V;
		V.X = X;
		V.Y = Y;
		V.HalfAlongCm = HalfAlong;
		V.HalfAcrossCm = HalfAcross;
		V.bObstacle = true;
		return V;
	}

	void TestTrafficFlow()
	{
		for (const int Layout : { VDS::Layouts::Pileup, VDS::Layouts::Gridlock })
		{
			const VDS::LayoutSettings Standard = VDS::GetStandardSettings(Layout);
			const std::string Name = Layout == VDS::Layouts::Pileup ? "Pile-up" : "Gridlock";
			int Maximum = 0;
			const VDS::FeedRules Rules = VDS::GetHighwayFeedRules(Standard.Vehicles, Maximum);
			// The player drives among them: nobody attentive runs into anything, and there is always more road traffic.
			for (const float Speed : { 0.0f, 8.0f, 14.0f, 20.0f, 30.0f, 45.0f, 60.0f })
			{
				const FlowResult R = RunFlow(Layout, Standard.Vehicles, Standard.SpeedKmh, 0.0f, -180.0f, Speed, {}, 0.0f, 65.0f);
				PrintFlow((Name + ", player at " + std::to_string(static_cast<int>(Speed)) + " m/s").c_str(), R);
				Check(R.Hits == 0 && R.bPlacedWell && R.bKeptSeen && R.Most <= Maximum + Rules.LastVehicles && R.Sent > 5,
					(Name + ": motorway traffic keeps coming and keeps its distance").c_str());
			}
			// Standing anywhere near the layout's own barriers, ramps and drums: there is a way past them, for late drivers too.
			for (const float X : { 0.0f, 2000.0f, 4000.0f, 8000.0f, 15000.0f, 30000.0f })
			{
				const FlowResult R = RunFlow(Layout, Standard.Vehicles, Standard.SpeedKmh, X, -180.0f, 0.0f, {}, 0.0f, 180.0f);
				const FlowResult L = RunFlow(Layout, Standard.Vehicles, Standard.SpeedKmh, X, -180.0f, 0.0f, {}, 0.15f, 180.0f);
				PrintFlow((Name + ", standing at " + std::to_string(static_cast<int>(X))).c_str(), R);
				PrintFlow("    with 15% late", L);
				Check(R.Passed >= 30 && R.Hits <= 1 && L.Passed >= 15 && L.LateHits <= 18, (Name + ": the layout's own barriers don't hold traffic up").c_str());
			}
			// A crash in one lane: they go round it. In all four: they queue.
			const std::vector<VDS::FlowVehicle> One = { LyingAt(600.0f, -180.0f) };
			const FlowResult Round = RunFlow(Layout, Standard.Vehicles, Standard.SpeedKmh, 0.0f, -180.0f, 0.0f, One, 0.0f, 120.0f, 1.0f, true);
			PrintFlow((Name + ", crash in one lane").c_str(), Round);
			Check(Round.Hits == 0 && Round.Passed >= 15 && Round.Changes > 0 && Round.LongestQuiet < 20.0f, (Name + ": traffic changes lane to get past a crash").c_str());
			const FlowResult Two = RunFlow(Layout, Standard.Vehicles, Standard.SpeedKmh, 0.0f, -180.0f, 0.0f, { LyingAt(600.0f, -180.0f), LyingAt(700.0f, 180.0f) }, 0.0f, 120.0f, 1.0f, true);
			PrintFlow((Name + ", crash in two lanes").c_str(), Two);
			Check(Two.Hits == 0 && Two.Passed >= 12 && Two.Stuck <= 1, (Name + ": traffic gets past a crash in two lanes without getting stuck").c_str());
			std::vector<VDS::FlowVehicle> All;
			for (const float LaneY : VDS::Road::LaneY) All.push_back(LyingAt(600.0f, LaneY));
			const FlowResult Queue = RunFlow(Layout, Standard.Vehicles, Standard.SpeedKmh, 0.0f, -180.0f, 0.0f, All, 0.0f, 120.0f, 1.0f, true);
			PrintFlow((Name + ", road blocked").c_str(), Queue);
			Check(Queue.Hits == 0 && Queue.Passed == 0 && Queue.MostQueued >= 8, (Name + ": traffic queues behind a blocked road without hitting it").c_str());
			const FlowResult Late = RunFlow(Layout, Standard.Vehicles, Standard.SpeedKmh, 0.0f, -180.0f, 0.0f, All, 0.25f, 120.0f);
			PrintFlow((Name + ", road blocked, one in four late").c_str(), Late);
			Check(Late.LateHits >= 2 && Late.Most <= Maximum + Rules.LastVehicles, (Name + ": some brake too late and join the crash").c_str());
		}

		// On a slow PC fewer come, but they keep coming, and no more stand about; also when the player looks back and sees them all.
		for (const int Layout : { VDS::Layouts::Pileup, VDS::Layouts::Gridlock })
		{
			const VDS::LayoutSettings Standard = VDS::GetStandardSettings(Layout);
			for (int ViewDistance = 0; ViewDistance <= 3; ++ViewDistance)
			{
				int Maximum = 0;
				const VDS::FeedRules Rules = VDS::GetHighwayFeedRules(Standard.Vehicles, Maximum, ViewDistance);
				for (const bool bSeesBehind : { false, true })
				{
					const FlowResult R = RunFlow(Layout, Standard.Vehicles, Standard.SpeedKmh, 0.0f, -180.0f, 0.0f, {}, 0.15f, 120.0f, 1.0f, false, ViewDistance, bSeesBehind);
					PrintFlow(("Layout " + std::to_string(Layout) + ", view distance " + std::to_string(ViewDistance) + (bSeesBehind ? ", looking back" : "")).c_str(), R);
					Check(R.Most <= Maximum + Rules.LastVehicles && (ViewDistance > 0 || Maximum == Standard.Vehicles) && R.Passed >= 10 && R.Hits <= 1 && R.bKeptSeen,
						"Motorway traffic keeps coming at every graphics level, within its number");
				}
			}
		}

		// A jam nobody looks at does not stop the rest for good, on any graphics level.
		std::mt19937 Jams(7);
		float Quietest = 0.0f;
		for (int Case = 0; Case < 36; ++Case)
		{
			std::vector<VDS::FlowVehicle> Lying;
			for (int i = 0; i < Case % 4; ++i)
			{
				Lying.push_back(LyingAt(std::uniform_real_distribution<float>(-2000.0f, 5000.0f)(Jams), VDS::Road::LaneY[(Case + i) % 4]));
			}
			const int Layout = Case % 2 == 0 ? VDS::Layouts::Pileup : VDS::Layouts::Gridlock;
			const VDS::LayoutSettings Standard = VDS::GetStandardSettings(Layout);
			const FlowResult R = RunFlow(Layout, Standard.Vehicles, Standard.SpeedKmh, 0.0f, -180.0f, 0.0f, Lying, 0.15f, 240.0f, 1.0f, false, Case / 12);
			Quietest = std::max(Quietest, R.LongestQuiet);
		}
		std::cout << "  the longest with nothing sent, in 36 runs of four minutes: " << Quietest << " s\n";
		Check(Quietest < 40.0f, "Motorway traffic keeps coming for four minutes at every graphics level");

		// With lanes opened for it, a layout is still sound at any number and speed.
		bool bSound = true;
		for (const int Layout : { VDS::Layouts::Pileup, VDS::Layouts::Gridlock })
		{
			for (int Count = 5; Count <= 100; Count += 5)
			{
				for (float SpeedKmh = 20.0f; SpeedKmh <= 160.0f; SpeedKmh += 20.0f)
				{
					VDS::TrafficPlan Plan = VDS::DesignLayout(Layout, Count, SpeedKmh, VDS::VehicleCategory::SUV);
					VDS::OpenLanesForFlow(Plan);
					std::vector<VDS::Size2> Sizes;
					for (const VDS::LayoutVehicle& V : Plan.Vehicles)
					{
						Sizes.push_back({ V.Category == VDS::VehicleCategory::Lorry ? 825.0f : V.Category == VDS::VehicleCategory::Bus ? 600.0f : 235.0f, 110.0f });
					}
					VDS::SpaceLayout(Plan, Sizes, {});
					const std::string Broken = VDS::ValidateLayout(Plan, Sizes, Count);
					if (!Broken.empty() && bSound) std::cout << "  layout " << Layout << ", " << Count << " at " << SpeedKmh << " km/h: " << Broken << "\n";
					bSound &= Broken.empty();
				}
			}
		}
		Check(bSound, "Layouts with lanes opened for the traffic are still sound");

		// Crashes of any shape, any speed of traffic, number and grip, with the player standing by or driving through.
		std::mt19937 Random(20270102);
		const auto Between = [&Random](float Low, float High) { return std::uniform_real_distribution<float>(Low, High)(Random); };
		int Cars = 0, Hits = 0, Stuck = 0, Bad = 0;
		for (int Case = 0; Case < 300; ++Case)
		{
			std::vector<VDS::FlowVehicle> Lying;
			const int Number = static_cast<int>(Between(0.0f, 12.9f));
			for (int i = 0; i < Number; ++i) Lying.push_back(LyingAt(Between(-3000.0f, 6000.0f), Between(-700.0f, 700.0f), Between(95.0f, 400.0f), Between(95.0f, 300.0f)));
			const int Count = static_cast<int>(Between(5.0f, 60.0f));
			const float SpeedKmh = std::round(Between(4.0f, 32.0f)) * 5.0f;
			const float Speed = Case % 2 == 0 ? 0.0f : std::round(Between(0.0f, 50.0f));
			const float Grip = Case % 3 == 0 ? 0.6f : 1.0f;
			const FlowResult R = RunFlow(Case % 4 < 2 ? 2 : 3, Count, SpeedKmh, 0.0f, VDS::Road::LaneY[Case % 4], Speed, Lying, 0.0f, 60.0f, Grip);
			Cars += R.Sent;
			Hits += R.Hits;
			Stuck += R.Stuck;
			if (R.bPlacedWell && R.bKeptSeen && R.Hits <= 1) continue;
			if (++Bad <= 12) std::cout << "  case " << Case << ": " << Number << " lying, " << Count << " at " << SpeedKmh << " km/h, grip " << Grip << ", player " << Speed
				<< " m/s: " << R.Hits << " hits" << (R.bPlacedWell ? "" : ", placed badly") << (R.bKeptSeen ? "" : ", took a seen wreck") << "\n";
		}
		std::cout << "  " << Hits << " attentive crashes and " << Stuck << " stuck among " << Cars << " vehicles sent in 300 runs\n";
		Check(Bad <= 3 && Hits * 100 <= Cars && Stuck * 100 <= Cars, "Attentive traffic hardly ever runs into anything or gets stuck, whatever lies on the road");
	}

	void TestTrafficFeed()
	{
		const char* Names[2] = { "T-Bone", "Slip road" };
		for (int Layout = 0; Layout < 2; ++Layout)
		{
			const int Count = VDS::GetStandardSettings(Layout).Vehicles;
			for (const float Speed : { 0.0f, -15.0f, -45.0f, 5.0f, 10.0f, 15.0f, 17.0f, 18.0f, 19.0f, 20.0f, 21.0f, 24.0f, 30.0f, 50.0f })
			{
				const FeedResult Without = RunFeed(Layout, 8000.0f, Speed, false);
				const FeedResult With = RunFeed(Layout, 8000.0f, Speed, true);
				std::cout << "  " << Names[Layout] << ", player at " << Speed << " m/s: longest wait " << Without.LongestWait << " s without the feed, "
					<< With.LongestWait << " s with it; " << With.Wrecks << " run into something, at most " << With.Most << " vehicles\n";
				// Standing still, or meeting traffic, is never quiet for long. One sent takes up to half a minute to reach a player near its own speed.
				Check(With.LongestWait <= (Speed <= 0.0f ? 10.0f : 30.0f) && With.bClear && With.Most <= Count + VDS::FeedExtraVehicles + VDS::FeedLastVehicles,
					(std::string(Names[Layout]) + ": Rush Hour traffic keeps coming, clear of other vehicles and the player").c_str());
			}
		}
		// Other traffic speeds, with the player slower than, near and faster than each.
		bool bAllSpeeds = true;
		for (const float SpeedKmh : { 20.0f, 25.0f, 30.0f, 40.0f, 55.0f, 100.0f, 160.0f })
		{
			for (float Speed = -20.0f; Speed <= 50.0f; Speed += 1.0f)
			{
				const FeedResult Out = RunFeed(0, 8000.0f, Speed, true, SpeedKmh);
				const bool bGood = Out.bClear && Out.LongestWait <= 31.0f;
				if (!bGood) std::cout << "  traffic at " << SpeedKmh << " km/h, player at " << Speed << " m/s: longest wait " << Out.LongestWait << " s\n";
				bAllSpeeds &= bGood;
			}
		}
		Check(bAllSpeeds, "Rush Hour traffic keeps coming whatever its speed");

		// Everything wrecked already, in piles of any shape, and the player anywhere near them, standing or driving, looking either way.
		std::mt19937 Random(20270101);
		const auto Between = [&Random](float Low, float High) { return std::uniform_real_distribution<float>(Low, High)(Random); };
		int Quiet = 0;
		for (int Case = 0; Case < 400; ++Case)
		{
			std::vector<VDS::FeedVehicle> Wrecks;
			const float Player = Between(-20000.0f, 60000.0f);
			const float Middle = Player + Between(-26000.0f, 10000.0f);
			const float Length = Between(500.0f, 12000.0f);
			const int Number = static_cast<int>(Between(10.0f, 47.9f));
			for (int i = 0; i < Number; ++i)
			{
				VDS::FeedVehicle V;
				V.X = Middle + Between(-0.5f, 0.5f) * Length;
				V.Y = Between(-800.0f, 800.0f);
				V.HalfAcrossCm = Between(90.0f, 400.0f);
				Wrecks.push_back(V);
			}
			const float Speed = Case % 3 == 0 ? std::round(Between(-30.0f, 45.0f)) : 0.0f;
			const float View = Case % 2 == 0 ? 1.0f : -1.0f;
			const FeedResult Out = RunFeed(0, Player, Speed, true, 70.0f, View, &Wrecks);
			if (Out.bClear && Out.LongestWait <= 32.0f && Out.Most <= 48) continue;
			++Quiet;
			if (Quiet <= 12) std::cout << "  pile of " << Number << " at " << (Middle - Player) / 100.0f << " m, " << Length / 100.0f << " m long, player at " << Speed
				<< " m/s looking " << View << ": longest wait " << Out.LongestWait << " s, most " << Out.Most << (Out.bClear ? "" : ", placed badly") << "\n";
		}
		std::cout << "  " << Quiet << " of 400 runs among old piles went quiet\n";
		Check(Quiet == 0, "Rush Hour traffic keeps coming past and into old piles of any shape");

		// Every vehicle wrecked in view round a player who stands still: still more come, up to the last few.
		std::vector<VDS::FeedVehicle> Pile(36);
		for (size_t i = 0; i < Pile.size(); ++i)
		{
			Pile[i].X = 8000.0f + 100.0f * static_cast<float>(i % 9);
			Pile[i].Y = VDS::Road::LaneY[i % 4];
			Pile[i].bInView = true;
		}
		const bool bMore = VDS::PlanTrafficFeed(Pile, 8000.0f, 0.0f, 19.4f, 36, 0, 8000.0f).What == VDS::FeedStep::Kind::Add;
		Pile[8].bInView = false; // 8 m off, too near to go; the next is not
		Pile[17].X = 9300.0f;
		Pile[17].bInView = false;
		const VDS::FeedStep Gone = VDS::PlanTrafficFeed(Pile, 8000.0f, 0.0f, 19.4f, 36, 0, 8000.0f);
		Check(bMore && Gone.What == VDS::FeedStep::Kind::Replace && Gone.Index == 17, "Traffic still comes when everything is wrecked round the player");

		// Old wrecks block three lanes between the traffic and the player.
		std::vector<VDS::FeedVehicle> Old(3);
		for (int i = 0; i < 3; ++i)
		{
			Old[i].X = 8000.0f - 10000.0f;
			Old[i].Y = VDS::Road::LaneY[i];
			Old[i].bInView = true;
		}
		VDS::FeedVehicle Last = Old[0];
		Last.X = 8000.0f - VDS::FeedDistanceCm + 4000.0f;
		Last.Y = VDS::Road::LaneY[3];
		Last.SpeedMps = 19.4f;
		Last.bCruising = true;
		Old.push_back(Last);
		bool bOpenLane = true;
		for (int Turn = 0; Turn < 4; ++Turn) bOpenLane &= VDS::PlanTrafficFeed(Old, 8000.0f, 0.0f, 19.4f, 30, Turn, 8000.0f).LaneY == VDS::Road::LaneY[3];
		Check(bOpenLane, "Fed traffic takes the lane with no old wreck in it");

		// With a lane open but full, or no place on the road for traffic to come from, no wreck is cleared.
		bool bLeft = true;
		std::vector<VDS::FeedVehicle> Some;
		for (int i = 0; i < 9; ++i)
		{
			VDS::FeedVehicle V;
			V.X = 8000.0f - 5000.0f - 700.0f * static_cast<float>(i / 3);
			V.Y = VDS::Road::LaneY[i % 3];
			Some.push_back(V);
		}
		std::vector<VDS::FeedVehicle> Full = Some;
		for (float Off = 10000.0f; Off < 42000.0f; Off += 3000.0f) Full.push_back({ 8000.0f - Off, VDS::Road::LaneY[3], 19.4f, true });
		for (int Turn = 0; Turn < 4; ++Turn) bLeft &= VDS::PlanTrafficFeed(Full, 8000.0f, 0.0f, 19.4f, 60, Turn, 8000.0f, false).What == VDS::FeedStep::Kind::None;
		std::vector<VDS::FeedVehicle> Spaced = Some; // no room between them for one more, though fewer than may come at once
		for (int i = 0; i < 5; ++i) Spaced.push_back({ 8000.0f - 13000.0f - 6500.0f * static_cast<float>(i), VDS::Road::LaneY[3], 19.4f, true });
		for (int Turn = 0; Turn < 4; ++Turn) bLeft &= VDS::PlanTrafficFeed(Spaced, 8000.0f, 0.0f, 19.4f, 60, Turn, 8000.0f).What == VDS::FeedStep::Kind::None;
		const float NearEnd = VDS::Road::MinX + 12500.0f;
		for (VDS::FeedVehicle& V : Some) V.X += NearEnd - 8000.0f;
		Some.push_back(Some[0]);
		Some.back().Y = VDS::Road::LaneY[3];
		bLeft &= VDS::PlanTrafficFeed(Some, NearEnd, 0.0f, 19.4f, 30, 0, NearEnd).What == VDS::FeedStep::Kind::None;
		for (VDS::FeedVehicle& V : Some) V.X += 8000.0f - NearEnd;
		bLeft &= VDS::PlanTrafficFeed(Some, 8000.0f, 0.0f, 19.4f, 30, 0, 8000.0f).What == VDS::FeedStep::Kind::Clear;
		Check(bLeft, "Old wrecks are cleared only when they block every lane that traffic could come along");

		// At an end of the road there may be nothing that fits, but nothing is put off the road either.
		for (const float X : { VDS::Road::MinX + 600.0f, VDS::Road::MaxX - 600.0f })
		{
			const VDS::FeedStep Slow = VDS::PlanTrafficFeed({}, X, 0.0f, 19.4f, 30, 0, X);
			const VDS::FeedStep Fast = VDS::PlanTrafficFeed({}, X, 60.0f, 19.4f, 30, 0, X);
			for (const VDS::FeedStep& S : { Slow, Fast })
			{
				Check(S.What == VDS::FeedStep::Kind::None || (S.X > VDS::Road::MinX && S.X < VDS::Road::MaxX - VDS::EndZoneCm
					&& std::abs(S.X - X) >= VDS::FeedMinDistanceCm - 1.0f), "Fed traffic stays on the road at its ends");
			}
		}

		// A lorry across the road takes up three lanes, and a prop is in the way but is never moved or counted.
		VDS::FeedVehicle Lorry;
		Lorry.X = 8000.0f - VDS::FeedDistanceCm;
		Lorry.Y = -180.0f;
		VDS::FeedVehicle Drums;
		Drums.X = Lorry.X + 500.0f;
		Drums.Y = 540.0f;
		Drums.bFixed = true;
		Lorry.HalfAcrossCm = 500.0f;
		bool bPastBoth = true;
		const auto IsClearOf = [](const VDS::FeedStep& S, const VDS::FeedVehicle& V)
		{
			return std::abs(S.LaneY - V.Y) >= V.HalfAcrossCm + VDS::FeedHalfWidthCm || std::abs(S.X - V.X) >= VDS::FeedClearCm;
		};
		for (int Turn = 0; Turn < 4; ++Turn)
		{
			const VDS::FeedStep Both = VDS::PlanTrafficFeed({ Lorry, Drums }, 8000.0f, 0.0f, 19.4f, 30, Turn, 8000.0f);
			bPastBoth &= Both.What == VDS::FeedStep::Kind::Add && IsClearOf(Both, Lorry) && IsClearOf(Both, Drums);
			const VDS::FeedStep Free = VDS::PlanTrafficFeed({ Lorry }, 8000.0f, 0.0f, 19.4f, 30, Turn, 8000.0f);
			bPastBoth &= Free.What == VDS::FeedStep::Kind::Add && Free.LaneY == 540.0f;
		}
		VDS::FeedVehicle FarDrums = Drums;
		FarDrums.X = 90000.0f;
		bPastBoth &= VDS::PlanTrafficFeed({ FarDrums }, 8000.0f, 0.0f, 19.4f, 1, 0, 8000.0f).What == VDS::FeedStep::Kind::Add;
		Lorry.X = 90000.0f;
		bPastBoth &= VDS::PlanTrafficFeed({ FarDrums, Lorry }, 8000.0f, 0.0f, 19.4f, 1, 0, 8000.0f).Index == 1;
		Check(bPastBoth, "Fed traffic keeps clear of a lorry lying across the road and of props");

		// A fresh car, with the traffic far past the junction: it is put back where the layout starts with it.
		for (const int Layout : { VDS::Layouts::TBone, VDS::Layouts::SlipRoad })
		{
			const float MeetX = Layout == VDS::Layouts::TBone ? VDS::Road::SideRoadCentreX : VDS::Road::MergeX;
			const float Mps = 70.0f / 3.6f;
			std::vector<VDS::FeedSpot> Spots;
			for (const VDS::LayoutVehicle& V : VDS::DesignLayout(Layout, 24, 70.0f, VDS::VehicleCategory::SUV).Vehicles)
			{
				if (!V.bPlayer) Spots.push_back({ V.X, V.Y });
			}
			bool bGood = true;
			int Least = 99;
			for (int Case = 0; Case < 300; ++Case)
			{
				// Wrecks anywhere, some at the junction, among up to 36 vehicles.
				std::vector<VDS::FeedVehicle> Road;
				const int Number = static_cast<int>(Between(5.0f, 36.9f));
				const int Wrecks = Case == 0 ? 0 : static_cast<int>(Between(0.0f, static_cast<float>(Number)));
				for (int i = 0; i < Number; ++i)
				{
					VDS::FeedVehicle V;
					V.Y = i < Wrecks ? Between(-800.0f, 800.0f) : VDS::Road::LaneY[i % 4];
					V.X = i < Wrecks ? MeetX + Between(Case % 2 == 0 ? 0.0f : -8000.0f, 60000.0f) : MeetX + Between(16000.0f, 60000.0f);
					V.bCruising = i >= Wrecks;
					V.SpeedMps = V.bCruising ? Mps : 0.0f;
					V.bInView = V.X > MeetX - 3000.0f;
					V.bFixed = i < Wrecks && i % 7 == 6;
					Road.push_back(V);
				}
				std::vector<VDS::FeedVehicle> Sent;
				for (int Frame = 0; Frame < 20; ++Frame)
				{
					const VDS::FeedStep S = VDS::PlanFreshTraffic(Road, Spots, MeetX, Mps, 36);
					if (S.What == VDS::FeedStep::Kind::None) break;
					if (S.What != VDS::FeedStep::Kind::Add)
					{
						const VDS::FeedVehicle& Old = Road[S.Index];
						bGood &= !Old.bFixed && Old.bCruising == (S.What == VDS::FeedStep::Kind::Move);
						Road.erase(Road.begin() + S.Index);
					}
					for (const VDS::FeedVehicle& V : Road)
					{
						const bool bLane = std::abs(V.Y - S.LaneY) < V.HalfAcrossCm + VDS::FeedHalfWidthCm;
						bGood &= !bLane || (std::abs(V.X - S.X) >= VDS::FeedClearCm && (V.bCruising || V.X < S.X || V.X > MeetX - VDS::FeedPileCm));
					}
					for (VDS::FeedVehicle& V : Road) V.X += V.bCruising ? Mps * 100.0f / 30.0f : 0.0f;
					Road.push_back({ S.X, S.LaneY, S.SpeedMps, true });
					Sent.push_back(Road.back());
				}
				bGood &= Sent.size() <= VDS::FreshTrafficVehicles && Road.size() <= 48;
				if (Case % 2 == 0) Least = std::min(Least, static_cast<int>(Sent.size()));
				// Some reach the junction as the player does, and all before the next car can be had.
				if (Case % 2 == 0)
				{
					int Together = 0;
					for (const VDS::FeedVehicle& V : Sent)
					{
						const float At = (MeetX - V.X) / (Mps * 100.0f);
						bGood &= At > 0.0f && At < VDS::FreshCarSeconds;
						Together += std::abs(At - VDS::FreshMeetSec) < 1.5f ? 1 : 0;
					}
					bGood &= Together >= 3;
				}
			}
			std::cout << "  A fresh car on layout " << Layout << " meets at least " << Least << " vehicles\n";
			Check(bGood && Least >= VDS::FreshTrafficVehicles - 1, "A fresh car finds traffic at the junction as the first one did");
			// A player who waits at the start still has traffic to drive into, whenever they set off.
			{
				const float StartX = VDS::GetHeroStart(Layout).X;
				std::vector<VDS::FeedVehicle> Road;
				for (int i = 0; i < 24; ++i) Road.push_back({ MeetX + 20000.0f + 1500.0f * static_cast<float>(i), VDS::Road::LaneY[i % 4], Mps, true });
				float LastAt = 1.0f, LongestGap = 0.0f, FedAt = 0.0f;
				int Turn = 0, Left = VDS::FreshTrafficVehicles;
				size_t Most = 0;
				bool bClear = true;
				for (float T = 0.0f; T < 40.0f; T += 0.05f)
				{
					for (VDS::FeedVehicle& V : Road)
					{
						const float Before = V.X;
						V.X += V.SpeedMps * 5.0f;
						V.bInView = V.X > StartX;
						if (Before >= MeetX || V.X < MeetX) continue;
						LongestGap = std::max(LongestGap, T - LastAt);
						LastAt = T;
					}
					VDS::FeedStep S;
					if (Left-- > 0) S = VDS::PlanFreshTraffic(Road, Spots, MeetX, Mps, 36);
					if (S.What == VDS::FeedStep::Kind::None)
						S = VDS::PlanTrafficFeed(Road, StartX, 0.0f, Mps, 36, Turn, StartX - 600.0f, T - FedAt >= VDS::FeedIntervalSec, VDS::GetFreshFeedRules());
					if (S.What == VDS::FeedStep::Kind::None) continue;
					FedAt = T;
					++Turn;
					if (S.What == VDS::FeedStep::Kind::Pace)
					{
						Road[S.Index].SpeedMps = S.SpeedMps;
						continue;
					}
					if (S.What != VDS::FeedStep::Kind::Add) Road.erase(Road.begin() + S.Index);
					for (const VDS::FeedVehicle& V : Road) bClear &= std::abs(V.Y - S.LaneY) > 200.0f || std::abs(V.X - S.X) >= VDS::FeedClearCm;
					Road.push_back({ S.X, S.LaneY, S.SpeedMps, true });
					Most = std::max(Most, Road.size());
				}
				std::cout << "  and while the player waits, one at least every " << LongestGap << " s, " << Most << " vehicles at most\n";
				Check(bClear && LongestGap < 4.5f && Most <= 36, "Traffic keeps passing a fresh car that waits");
			}
			// What is on its way already counts.
			std::vector<VDS::FeedVehicle> Coming;
			for (int i = 0; i < VDS::FreshTrafficVehicles; ++i) Coming.push_back({ MeetX - 2000.0f - 3600.0f * static_cast<float>(i / 4), VDS::Road::LaneY[i % 4], Mps, true });
			Check(VDS::PlanFreshTraffic(Coming, Spots, MeetX, Mps, 36).What == VDS::FeedStep::Kind::None, "None is added to traffic that is on its way already");
		}

		// A new vehicle with a used id scores again, and the old one's score stays.
		VDS::ChallengeRun Run;
		Run.Start(VDS::GetChallengeSpec(VDS::ChallengeMode::RushHour, 0));
		Run.NoteInput(1.0f, false);
		VDS::ChallengeDamage Hit;
		Hit.VehicleId = 5;
		Hit.bTouchedByPlayer = true;
		Hit.BaseValue = 20000.0;
		Hit.AddedRatio = 1.0f;
		Run.RecordDamage(Hit);
		const double Once = Run.GetScore();
		Run.ForgetVehicle(5);
		const bool bKept = Run.GetScore() == Once && Run.GetWrecks() == 1 && !Run.IsWreck(5, true);
		Run.RecordDamage(Hit);
		Check(bKept && Run.GetWrecks() == 2 && Run.GetScore() == 2.0 * Once, "A vehicle with the id of one taken away counts afresh");
	}

	void TestFarTraffic()
	{
		const std::vector<VDS::FarLook> Lengths = { { 420.0f, 95.0f }, { 480.0f, 100.0f }, { 1650.0f, 135.0f }, { 450.0f, 90.0f }, { 700.0f, 120.0f } };
		const std::vector<VDS::FarObstacle> None;

		VDS::FarTraffic A, B;
		A.Reset(40, Lengths, 7, 0.0f, None);
		B.Reset(40, Lengths, 7, 0.0f, None);
		for (int i = 0; i < 600; ++i)
		{
			A.Step(0.033f, static_cast<float>(i) * 60.0f, None);
			B.Step(0.033f, static_cast<float>(i) * 60.0f, None);
		}
		bool bSame = A.GetCars().size() == 40 && B.GetCars().size() == 40;
		int InLane[4] = { 0, 0, 0, 0 };
		bool bSpeeds = true;
		for (size_t i = 0; bSame && i < 40; ++i)
		{
			const VDS::FarCar& Car = A.GetCars()[i];
			bSame = Car.X == B.GetCars()[i].X && Car.bShown == B.GetCars()[i].bShown;
			++InLane[Car.Lane];
			bSpeeds = bSpeeds && std::abs(Car.CruiseCmS * 0.036f / VDS::FarLaneSpeedKmh(Car.Lane) - 1.0f) <= 0.0401f;
		}
		Check(bSame, "Far traffic is the same for the same seed");
		Check(InLane[0] == 10 && InLane[1] == 10 && InLane[2] == 10 && InLane[3] == 10, "Far traffic is spread over the four lanes");
		Check(bSpeeds && VDS::FarLaneSpeedKmh(0) == 118.0f && VDS::FarLaneSpeedKmh(3) == 88.0f
			&& VDS::FarLaneY(0) < VDS::FarLaneY(3), "Far cars are within 4% of their lane's speed, fastest by the central barrier");
		Check(FarShown(A) >= 36 && FarCarsApart(A) && FarCarsInWindow(A, 599 * 60.0f),
			"Far cars come back at the other edge and stay round a moving camera");

		VDS::FarTraffic Many;
		Many.Reset(500, Lengths, 1, 0.0f, None);
		Check(static_cast<int>(Many.GetCars().size()) == VDS::MaxFarCars, "Far traffic is limited to 60 cars");
		Many.Reset(0, Lengths, 1, 0.0f, None);
		const bool bNoneAsked = Many.GetCars().empty();
		Many.Reset(20, std::vector<VDS::FarLook>(), 1, 0.0f, None);
		Check(bNoneAsked && Many.GetCars().empty(), "No far traffic when none is asked for or there are no looks");

		// A wreck in the lane by the central barrier, with the camera still.
		const float Lane0 = VDS::FarLaneY(0);
		const std::vector<VDS::FarObstacle> Wreck = { { -30200.0f, -29800.0f, Lane0 - 100.0f, Lane0 + 100.0f } };
		VDS::FarTraffic Queue;
		Queue.Reset(16, Lengths, 3, 0.0f, None);
		for (int i = 0; i < 3000; ++i) Queue.Step(0.05f, 0.0f, Wreck);
		double Closest = 1.0e12;
		bool bStopped = false;
		for (const VDS::FarCar& Car : Queue.GetCars())
		{
			const double Gap = Car.X - Car.LengthCm * 0.5 - Wreck[0].MaxX; // from nose to the wreck
			if (!Car.bShown || Car.Lane != 0 || Gap < -1.0 || Gap >= Closest) continue;
			Closest = Gap;
			bStopped = Car.SpeedCmS < 1.0f;
		}
		Check(bStopped && std::abs(Closest - VDS::FarStopShortCm) < 25.0, "A far car stops 8 m short of a wreck");
		for (int i = 0; i < 600; ++i) Queue.Step(0.05f, 0.0f, None);
		bool bMoving = true;
		for (const VDS::FarCar& Car : Queue.GetCars()) bMoving = bMoving && (!Car.bShown || Car.SpeedCmS > 1500.0f);
		Check(bMoving && FarCarsApart(Queue), "Far cars drive on when the lane clears");

		// Ordinary following: after a minute each car is at least a headway behind, and braking was never harder than allowed.
		VDS::FarTraffic Follow;
		Follow.Reset(60, Lengths, 11, 0.0f, None);
		std::vector<VDS::FarCar> Before = Follow.GetCars();
		bool bBrakes = true;
		for (int i = 0; i < 2400; ++i)
		{
			Follow.Step(0.025f, 0.0f, None);
			for (size_t c = 0; c < Before.size(); ++c)
			{
				const VDS::FarCar& Car = Follow.GetCars()[c];
				if (i > 400 && Car.bShown && Before[c].bShown)
				{
					bBrakes = bBrakes && Before[c].SpeedCmS - Car.SpeedCmS <= VDS::FarBrakeCmS2 * 0.025f + 0.5f;
				}
			}
			Before = Follow.GetCars();
		}
		bool bHeadway = true;
		for (const VDS::FarCar& Car : Before)
		{
			for (const VDS::FarCar& Lead : Before)
			{
				if (!Car.bShown || !Lead.bShown || Car.Lane != Lead.Lane || Lead.X >= Car.X) continue;
				const double Gap = Car.X - Lead.X - (Car.LengthCm + Lead.LengthCm) * 0.5;
				bHeadway = bHeadway && Gap >= VDS::FarHeadwaySec * Car.SpeedCmS * 0.95;
			}
		}
		Check(bHeadway, "Far cars keep 1.5 s behind the one in front");
		Check(bBrakes, "Far cars brake no harder than 7 m/s2 behind each other");

		// Random cases: any time step, camera jumps, obstacles coming and going anywhere, on top of cars too.
		std::mt19937 Rng(12345);
		auto Between = [&Rng](float Low, float High) { return Low + (High - Low) * static_cast<float>(Rng() % 100001u) / 100000.0f; };
		bool bApart = true, bWindow = true, bThrough = true, bBack = true, bFinite = true;
		for (int Case = 0; Case < 300; ++Case)
		{
			float Camera = Between(-250000.0f, 480000.0f);
			std::vector<VDS::FarObstacle> Obstacles;
			VDS::FarTraffic Traffic;
			Traffic.Reset(static_cast<int>(Between(0.0f, 60.0f)), Lengths, static_cast<uint32_t>(Case), Camera, Obstacles);
			float LastCamera = Camera;
			for (int i = 0; i < 200; ++i)
			{
				if (Rng() % 20 == 0) Camera += Between(-200000.0f, 200000.0f);
				else if (Rng() % 2 == 0) Camera += Between(-6000.0f, 6000.0f);
				if (Rng() % 10 == 0)
				{
					Obstacles.clear();
					for (int o = static_cast<int>(Rng() % 5); o > 0; --o)
					{
						float X = Camera + Between(-90000.0f, 90000.0f);
						if (!Traffic.GetCars().empty() && Rng() % 2 == 0)
						{
							X = static_cast<float>(Traffic.GetCars()[Rng() % Traffic.GetCars().size()].X) + Between(-400.0f, 400.0f);
						}
						const float Y = Between(VDS::Road::FarMinY, VDS::Road::FarMaxY);
						const float Half = Between(20.0f, 900.0f);
						Obstacles.push_back({ X - Half, X + Half, Y - 90.0f, Y + 90.0f, Rng() % 4 == 0 ? Between(-5000.0f, 5000.0f) : 0.0f });
					}
				}
				const float Dt = Rng() % 8 == 0 ? Between(0.0f, 5.0f) : Between(0.001f, 0.05f);
				const bool bJumped = std::abs(std::min(std::max(Camera, VDS::Road::MinX), VDS::Road::MaxX)
					- std::min(std::max(LastCamera, VDS::Road::MinX), VDS::Road::MaxX)) > VDS::FarWindowCm * 0.5;
				LastCamera = Camera;
				if (Rng() % 30 == 0)
				{
					Traffic.Settle(Obstacles);
					bApart = bApart && FarCarsApart(Traffic);
				}
				const std::vector<VDS::FarCar> Was = Traffic.GetCars();
				Traffic.Step(Dt, Camera, Obstacles);
				bApart = bApart && FarCarsApart(Traffic);
				if (Dt > 0.0f) bWindow = bWindow && FarCarsInWindow(Traffic, Camera);
				for (size_t c = 0; c < Was.size(); ++c)
				{
					const VDS::FarCar& Car = Traffic.GetCars()[c];
					bFinite = bFinite && std::isfinite(Car.X) && Car.SpeedCmS >= 0.0f && Car.SpeedCmS <= Car.CruiseCmS + 0.5f;
					// A car that drove (not one put somewhere new) never backs up, moves far or passes into anything.
					const double Moved = Was[c].X - Car.X;
					if (bJumped || !Was[c].bShown || !Car.bShown || std::abs(Moved) > Car.CruiseCmS * VDS::FarMaxStepSec + 1.0) continue;
					bBack = bBack && Moved >= -0.01;
					for (const VDS::FarObstacle& O : Obstacles)
					{
						const float LaneY = VDS::FarLaneY(Car.Lane);
						if (O.MaxY <= LaneY - Car.HalfWidthCm || O.MinY >= LaneY + Car.HalfWidthCm) continue;
						const double Half = Car.LengthCm * 0.5;
						if (Was[c].X - Half >= O.MaxX) bThrough = bThrough && Car.X - Half >= O.MaxX - 0.01;
					}
				}
			}
		}
		Check(bApart, "Far cars never overlap: random steps, camera jumps and obstacles");
		Check(bWindow, "Shown far cars are always within the window and the road");
		Check(bThrough, "A far car never drives into something ahead of it");
		Check(bBack && bFinite, "Far cars never back up or exceed their speed");

		// Something comes into the lane from the side, its near edge already behind a car's nose.
		VDS::FarTraffic Side;
		Side.Reset(8, Lengths, 9, 0.0f, None);
		Side.Step(0.05f, 0.0f, None);
		size_t Struck = 0;
		while (Struck < Side.GetCars().size() && (!Side.GetCars()[Struck].bShown || Side.GetCars()[Struck].Lane != 0)) ++Struck;
		bool bGently = Struck < Side.GetCars().size();
		if (bGently)
		{
			const VDS::FarCar At = Side.GetCars()[Struck];
			const float Nose = static_cast<float>(At.X) - At.LengthCm * 0.5f;
			const std::vector<VDS::FarObstacle> Beside = { { Nose - 200.0f, Nose + 100.0f, Lane0 + 90.0f, Lane0 + 300.0f } };
			Side.Step(0.05f, 0.0f, Beside);
			const float Lost = At.SpeedCmS - Side.GetCars()[Struck].SpeedCmS;
			bGently = Lost > 0.0f && Lost <= VDS::FarCrashBrakeCmS2 * 0.05f + 0.5f;
		}
		Check(bGently, "A far car brakes, not stops dead, for something already beside its nose");

		// A faster cruising vehicle comes up behind: the cars just ahead of it go, and come back once it has gone.
		VDS::FarTraffic Chase;
		Chase.Reset(16, Lengths, 4, 0.0f, None);
		size_t Ahead = 0;
		while (Ahead < Chase.GetCars().size() && (!Chase.GetCars()[Ahead].bShown || Chase.GetCars()[Ahead].Lane != 1
			|| std::abs(Chase.GetCars()[Ahead].X) > 40000.0)) ++Ahead;
		bool bGone = Ahead < Chase.GetCars().size();
		if (bGone)
		{
			const VDS::FarCar At = Chase.GetCars()[Ahead];
			const float Nose = static_cast<float>(At.X) + At.LengthCm * 0.5f + 1500.0f; // the vehicle's, 15 m behind
			const float Lane1 = VDS::FarLaneY(1);
			std::vector<VDS::FarObstacle> Behind = { { Nose, Nose + 450.0f, Lane1 - 90.0f, Lane1 + 90.0f, At.SpeedCmS - 100.0f } };
			VDS::FarTraffic Slower = Chase;
			Slower.Step(0.01f, 0.0f, Behind);
			bGone = Slower.GetCars()[Ahead].bShown;
			Behind[0].ChaseCmS = At.SpeedCmS + 1000.0f;
			Chase.Step(0.01f, 0.0f, Behind);
			bGone = bGone && !Chase.GetCars()[Ahead].bShown;
			for (int i = 0; i < 400; ++i) Chase.Step(0.05f, 0.0f, None);
			bGone = bGone && Chase.GetCars()[Ahead].bShown;
		}
		Check(bGone, "Far cars ahead of a faster cruising vehicle are hidden and come back later");

		// Staging: something put on a car hides it, and it returns where it was; nothing else moves.
		VDS::FarTraffic Still;
		Still.Reset(16, Lengths, 6, 0.0f, None);
		const std::vector<VDS::FarCar> Set = Still.GetCars();
		size_t Under = 0;
		while (Under < Set.size() && !Set[Under].bShown) ++Under;
		bool bSettled = Under < Set.size();
		if (bSettled)
		{
			const float X = static_cast<float>(Set[Under].X);
			const float Y = VDS::FarLaneY(Set[Under].Lane);
			bSettled = Still.Settle({ { X - 100.0f, X + 100.0f, Y - 100.0f, Y + 100.0f } }) && !Still.GetCars()[Under].bShown;
			for (size_t i = 0; i < Set.size(); ++i) bSettled = bSettled && Still.GetCars()[i].X == Set[i].X;
			bSettled = bSettled && Still.Settle(None) && Still.GetCars()[Under].bShown && !Still.Settle(None);
		}
		Check(bSettled, "In staging a far car under something is hidden, and shown again when it is clear");

		// Something shoved along beside a car's nose at 120 km/h: a crash stop, then it waits.
		VDS::FarTraffic Shove;
		Shove.Reset(4, Lengths, 2, 0.0f, None);
		size_t Fast = 0;
		while (Fast < 3 && Shove.GetCars()[Fast].Lane != 0) ++Fast;
		const double Before120 = Shove.GetCars()[Fast].DrivenCm;
		auto BesideNose = [&Shove, Fast, Lane0]()
		{
			const VDS::FarCar& Car = Shove.GetCars()[Fast];
			const float Nose = static_cast<float>(Car.X) - Car.LengthCm * 0.5f;
			return std::vector<VDS::FarObstacle>{ { Nose - 200.0f, Nose + 100.0f, Lane0 + 60.0f, Lane0 + 300.0f } };
		};
		bool bCrash = Shove.GetCars()[Fast].bShown && Shove.GetCars()[Fast].CruiseCmS >= 120.0f / 0.036f * 0.94f;
		for (int i = 0; i < 300; ++i) Shove.Step(0.01f, 0.0f, BesideNose());
		const double Stopped = Shove.GetCars()[Fast].DrivenCm - Before120;
		bCrash = bCrash && Shove.GetCars()[Fast].SpeedCmS == 0.0f && Stopped > 0.0 && Stopped <= 2500.0;
		const double Waiting = Shove.GetCars()[Fast].X;
		for (int i = 0; i < 300; ++i) Shove.Step(0.01f, 0.0f, BesideNose());
		bCrash = bCrash && Shove.GetCars()[Fast].X == Waiting;
		for (int i = 0; i < 100; ++i) Shove.Step(0.01f, 0.0f, None);
		Check(bCrash && Shove.GetCars()[Fast].SpeedCmS > 0.0f, "A far car struck alongside stops within 25 m and waits until it is clear");

		// At the road's ends cars go before their noses reach the barrier, and come in wholly on the road.
		bool bEnds = true;
		for (const float End : { VDS::Road::MinX, VDS::Road::MaxX })
		{
			VDS::FarTraffic At;
			At.Reset(60, Lengths, 8, End, None);
			for (int i = 0; i < 3000; ++i)
			{
				At.Step(0.05f, End, None);
				for (const VDS::FarCar& Car : At.GetCars())
				{
					if (!Car.bShown) continue;
					bEnds = bEnds && Car.X - Car.LengthCm * 0.5 >= VDS::Road::MinX + VDS::FarEndSpareCm - 0.01
						&& Car.X + Car.LengthCm * 0.5 <= VDS::Road::MaxX - VDS::FarEndSpareCm + 0.01;
				}
			}
			bEnds = bEnds && FarShown(At) > 20;
		}
		Check(bEnds, "Far cars stay clear of the road's end barriers");

		// A wide car meets something that a narrow one in the same lane would pass.
		bool bWide = true;
		for (const float HalfWidth : { 90.0f, 140.0f })
		{
			VDS::FarTraffic Wide;
			Wide.Reset(4, { { 500.0f, HalfWidth } }, 2, 0.0f, None);
			const VDS::FarCar At = Wide.GetCars()[0];
			const float X = static_cast<float>(At.X);
			const float Y = VDS::FarLaneY(At.Lane);
			const bool bHit = Wide.Settle({ { X - 100.0f, X + 100.0f, Y + 120.0f, Y + 200.0f } });
			bWide = bWide && At.bShown && bHit == (HalfWidth > 120.0f) && Wide.GetCars()[0].bShown == (HalfWidth < 120.0f);
		}
		Check(bWide, "Each far car's own width decides what is in its lane");

		// An oncoming cruising vehicle: the cars close in front of it go.
		VDS::FarTraffic Meet;
		Meet.Reset(4, Lengths, 2, 0.0f, None);
		const VDS::FarCar Met = Meet.GetCars()[0];
		const float MetNose = static_cast<float>(Met.X) - Met.LengthCm * 0.5f;
		const float MetY = VDS::FarLaneY(Met.Lane);
		std::vector<VDS::FarObstacle> Oncoming = { { MetNose - 2000.0f, MetNose - 1500.0f, MetY - 90.0f, MetY + 90.0f } };
		VDS::FarTraffic Parked = Meet;
		Parked.Step(0.01f, 0.0f, Oncoming);
		Oncoming[0].ChaseCmS = -2000.0f;
		Meet.Step(0.01f, 0.0f, Oncoming);
		Check(Met.bShown && Parked.GetCars()[0].bShown && !Meet.GetCars()[0].bShown,
			"Far cars close in front of an oncoming cruising vehicle are hidden");

		// After all that, an empty road fills up again.
		VDS::FarTraffic Refill;
		Refill.Reset(40, Lengths, 5, 0.0f, None);
		for (int i = 0; i < 100; ++i) Refill.Step(0.05f, 100000.0f + static_cast<float>(i) * 10.0f, None);
		for (int i = 0; i < 2000; ++i) Refill.Step(0.05f, 101000.0f, None);
		Check(FarShown(Refill) >= 36, "Far cars that wait for room come back");
	}

	/** Damage worth enough for any medal, on top of the wreck. */
	void Rich(VDS::ChallengeRun& Run, uint32_t Id)
	{
		Run.RecordDamage({ Id, false, false, 2000000.0, 1.0f, 0, 0, 0.0f });
	}

	/** Lets a run settle, or a timed one run out. */
	void Finish(VDS::ChallengeRun& Run)
	{
		Advance(Run, 120.0f);
	}

	void TestJobs()
	{
		using Mode = VDS::ChallengeMode;

		bool bOrder = true;
		int Found = 0;
		for (int i = 0; i < VDS::JobCount; ++i)
		{
			const VDS::Job& Job = VDS::GetJob(i);
			const Mode M = i < 7 ? Mode::PileUp : i < 9 ? Mode::RushHour : Mode::SetPiece;
			const int Layout = i < 7 ? i : i - 7;
			bOrder = bOrder && Job.Mode == M && Job.Layout == Layout && VDS::FindJob(M, Layout) == i
				&& VDS::ModeSupportsLayout(M, Layout);
			for (const VDS::JobAim& Aim : Job.Aims) bOrder = bOrder && Aim.Text && Aim.Text[0];
		}
		for (int m = 0; m < VDS::ChallengeModeCount; ++m)
		{
			for (int l = -1; l <= VDS::ChallengeLayoutCount; ++l) Found += VDS::FindJob(static_cast<Mode>(m), l) >= 0 ? 1 : 0;
		}
		Check(bOrder && Found == VDS::JobCount, "The eleven jobs are in order, and nothing else is a job");

		int All = 0;
		for (int i = 0; i < VDS::JobCount; ++i) All += VDS::GetJobPoints(4, 7);
		Check(All == 77 && VDS::MaxPoints == 77 && VDS::GetJobPoints(0, 0) == 0 && VDS::GetJobPoints(1, 0) == 1
			&& VDS::GetJobPoints(3, 5) == 5 && VDS::GetJobPoints(0, 7) == 3, "There are 77 points in all");

		const int At[7] = { 0, 6, 12, 24, 40, 60, 77 };
		const char* const Names[7] = { "Learner", "Bumper", "Wrecker", "Smasher", "Demolisher", "Crash Expert", "Pileup Legend" };
		bool bRanks = true;
		for (int r = 0; r < 7; ++r)
		{
			bRanks = bRanks && VDS::GetRank(At[r]) == r && std::string(VDS::GetRankName(r)) == Names[r];
			if (r > 0) bRanks = bRanks && VDS::GetRank(At[r] - 1) == r - 1 && VDS::PointsToNextRank(At[r] - 1) == 1;
			bRanks = bRanks && VDS::PointsToNextRank(At[r]) == (r < 6 ? At[r + 1] - At[r] : 0);
		}
		Check(bRanks, "Ranks start at their points, and say how far the next is");
	}

	void TestJobAims()
	{
		using Mode = VDS::ChallengeMode;
		using End = VDS::ChallengeEnd;
		const VDS::JobFacts None;
		VDS::ChallengeFacts Busy;
		Busy.bTrafficInbound = true;

		// Pile-Up: the marked vehicle, and the number wrecked.
		const int Numbers[7] = { 15, 15, 10, 18, 8, 20, 30 };
		bool bMarked = true;
		bool bWrecks = true;
		for (int Layout = 0; Layout < 7; ++Layout)
		{
			for (const bool bHit : { true, false })
			{
				VDS::ChallengeRun Run = StartRun(Mode::PileUp, Layout);
				Run.SetTarget(500);
				Damage(Run, bHit ? 500 : 501);
				Finish(Run);
				bMarked = bMarked && (VDS::GetAimsMet(Run, None) & 1) == (bHit ? 1 : 0);
			}
			for (const int Short : { 0, 1 })
			{
				VDS::ChallengeRun Run = StartRun(Mode::PileUp, Layout);
				for (int i = 0; i < Numbers[Layout] - Short; ++i) Damage(Run, i + 1);
				const bool bUnfinished = VDS::GetAimsMet(Run, None) == 0;
				Finish(Run);
				bWrecks = bWrecks && bUnfinished && (VDS::GetAimsMet(Run, None) & 2) == (Short ? 0 : 2);
			}
		}
		Check(bMarked, "Aim: wreck the marked vehicle");
		Check(bWrecks, "Aim: Pile-Up's number of wrecks on each layout, and only once finished");

		bool bClose = true;
		for (int Layout = 0; Layout < 2; ++Layout)
		{
			for (const bool bShut : { true, false })
			{
				VDS::ChallengeRun Run = StartRun(Mode::PileUp, Layout);
				Damage(Run, 1);
				Finish(Run);
				VDS::JobFacts Facts;
				Facts.bRoadClosed = bShut;
				bClose = bClose && (VDS::GetAimsMet(Run, Facts) & 4) == (bShut ? 4 : 0);
			}
		}
		Check(bClose, "Aim: close the road");

		bool bBlast = true;
		for (int Layout = 2; Layout < 7; ++Layout)
		{
			for (const uint32_t Caught : { 3u, 2u })
			{
				VDS::ChallengeRun Run = StartRun(Mode::PileUp, Layout);
				for (uint32_t Id = 1; Id <= 5; ++Id) Damage(Run, Id);
				Run.TryBlast();
				for (uint32_t Id = 0; Id < Caught; ++Id) Damage(Run, 100 + Id);
				Finish(Run);
				bBlast = bBlast && Run.GetBestBlast() == static_cast<int>(Caught)
					&& (VDS::GetAimsMet(Run, None) & 4) == (Caught == 3 ? 4 : 0);
			}
		}
		Check(bBlast, "Aim: catch three with one blast");
		{
			VDS::ChallengeRun Run = StartRun(Mode::PileUp, 2);
			for (uint32_t Id = 1; Id <= 5; ++Id) Damage(Run, Id);
			Run.TryBlast();
			Damage(Run, 6);
			Damage(Run, 7);
			Advance(Run, 2.5f);
			for (uint32_t Id = 8; Id <= 12; ++Id) Damage(Run, Id); // too late to count, but earns the next
			const bool bSecond = Run.TryBlast();
			Damage(Run, 13);
			Damage(Run, 14);
			Finish(Run);
			Check(bSecond && Run.GetBestBlast() == 2 && (VDS::GetAimsMet(Run, None) & 4) == 0, "Two blasts do not add up");
			Run.Start(VDS::GetChallengeSpec(Mode::PileUp, 2));
			Check(Run.GetBestBlast() == 0, "A new run forgets the best blast");
		}

		// Rush Hour. Wrecks: how many, each worth Value; FreshCars: taken before time runs out.
		const auto Rush = [&](int Layout, uint32_t Wrecks, double Value, int FreshCars)
		{
			VDS::ChallengeRun Run = StartRun(Mode::RushHour, Layout);
			for (uint32_t Id = 1; Id <= Wrecks; ++Id) Run.RecordDamage({ Id, false, false, Value, 1.0f, 0, 0, 0.0f });
			for (int i = 0; i < FreshCars; ++i) Run.NoteFreshCar();
			Finish(Run);
			return VDS::GetAimsMet(Run, None);
		};
		bool bRush = true;
		bool bCars = true;
		for (int Layout = 0; Layout < 2; ++Layout)
		{
			bRush = bRush && (Rush(Layout, 25, 100.0, 0) & 1) && !(Rush(Layout, 24, 100.0, 0) & 1);
			bCars = bCars && (Rush(Layout, 10, 100000.0, 2) & 2) && !(Rush(Layout, 10, 100000.0, 3) & 2)
				&& !(Rush(Layout, 10, 100.0, 0) & 2);
		}
		Check(bRush, "Aim: wreck 25 in Rush Hour");
		Check(bCars, "Aim: three cars or fewer, with a medal");

		// Crashes kept scoring for about Seconds, then left to stop.
		const auto Spell = [](VDS::ChallengeRun& Run, float Seconds)
		{
			for (float Left = Seconds - Run.GetSpec().ChainSeconds; Left > 0.05f; Left -= 1.0f)
			{
				Run.KeepChain();
				Advance(Run, std::min(1.0f, Left));
			}
			Run.KeepChain();
			Advance(Run, Run.GetSpec().ChainSeconds + 1.0f);
		};
		bool bLong = true;
		for (const float Seconds : { 20.3f, 19.6f })
		{
			VDS::ChallengeRun Run = StartRun(Mode::RushHour, 0);
			Damage(Run, 1);
			Spell(Run, Seconds);
			const bool bStopped = !Run.IsChainLive();
			Finish(Run);
			bLong = bLong && bStopped && std::fabs(Run.GetBestChainSeconds() - Seconds) < 0.25f
				&& ((VDS::GetAimsMet(Run, None) & 4) != 0) == (Seconds > 20.0f);
		}
		Check(bLong, "Aim: keep one crash scoring for 20 s");
		{
			VDS::ChallengeRun Run = StartRun(Mode::RushHour, 0);
			Damage(Run, 1);
			Spell(Run, 12.0f);
			Run.KeepChain();
			Spell(Run, 12.0f);
			Finish(Run);
			Check(Run.GetBestChainSeconds() < 13.5f && (VDS::GetAimsMet(Run, None) & 4) == 0, "Two spells do not add up");
			Run.Start(VDS::GetChallengeSpec(Mode::RushHour, 0));
			Check(Run.GetBestChainSeconds() == 0.0f, "A new run forgets the longest spell");
		}

		// Set Piece.
		bool bReach = true;
		bool bCredits = true;
		bool bDrums = true;
		for (int Layout = 2; Layout < 4; ++Layout)
		{
			const auto Chain = [&](uint32_t Wrecks, bool bMedal, const VDS::JobFacts& Facts)
			{
				VDS::ChallengeRun Run = StartRun(Mode::SetPiece, Layout);
				for (uint32_t Id = 1; Id <= Wrecks; ++Id)
				{
					if (bMedal) Rich(Run, Id);
					else Damage(Run, Id);
				}
				Finish(Run);
				return VDS::GetAimsMet(Run, Facts);
			};
			bReach = bReach && (Chain(8, false, None) & 1) && !(Chain(7, false, None) & 1);
			bCredits = bCredits && (Chain(1, true, { 3, false }) & 2) && !(Chain(1, true, { 2, false }) & 2)
				&& !(Chain(1, false, { 10, false }) & 2);
			bDrums = bDrums && (Chain(1, false, { 0, true }) & 4) && !(Chain(1, false, None) & 4);
		}
		Check(bReach, "Aim: reach 8 vehicles with the chain");
		Check(bCredits, "Aim: 3 credits unspent, with a medal");
		Check(bDrums, "Aim: set off drums");

		bool bNothing = true;
		for (int i = 0; i < VDS::JobCount; ++i)
		{
			VDS::ChallengeRun Run = StartRun(VDS::GetJob(i).Mode, VDS::GetJob(i).Layout);
			Finish(Run);
			bNothing = bNothing && Run.GetEndReason() == End::NoCrash && VDS::GetAimsMet(Run, { 10, true }) == 0;
		}
		Check(bNothing, "A run that ends as no crash meets no aim");
		VDS::ChallengeRun Block = StartRun(Mode::Roadblock, 0);
		for (uint32_t Id = 1; Id <= 20; ++Id) Damage(Block, Id);
		Finish(Block);
		Check(VDS::GetAimsMet(Block, { 10, true }) == 0, "Roadblock is not a job");
	}

	void TestRoadClosed()
	{
		constexpr float Junction = 7750.0f;
		const float Lanes[4] = { VDS::Road::LaneY[0], VDS::Road::LaneY[1], VDS::Road::LaneY[2], VDS::Road::LaneY[3] };
		const auto Closed = [](const std::vector<VDS::ChallengeVehicle>& V)
		{
			return VDS::IsRoadClosed(V.data(), V.size(), Junction);
		};
		const auto Wreck = [](float X, float Y, float YawDeg = 0.0f, float HalfLength = 225.0f)
		{
			return Car(X, Y, 0.0f, true, YawDeg, HalfLength);
		};
		std::vector<VDS::ChallengeVehicle> Four;
		for (const float Y : Lanes) Four.push_back(Wreck(Junction + 1000.0f, Y));
		bool bEach = Closed(Four) && !VDS::IsRoadClosed(nullptr, 0, Junction);
		for (size_t Gone = 0; Gone < 4; ++Gone)
		{
			std::vector<VDS::ChallengeVehicle> Three = Four;
			Three.erase(Three.begin() + static_cast<std::ptrdiff_t>(Gone));
			bEach = bEach && !Closed(Three);
		}
		Check(bEach, "A wreck in every lane closes the road, and three lanes do not");

		// A lorry lying across lanes, with wrecked cars in the Others.
		const auto With = [&](float Y, float HalfLength, float YawDeg, std::initializer_list<int> Others)
		{
			std::vector<VDS::ChallengeVehicle> V = { Wreck(Junction, Y, YawDeg, HalfLength) };
			for (const int Lane : Others) V.push_back(Wreck(Junction - 3000.0f, Lanes[Lane]));
			return Closed(V);
		};
		bool bTwo = true;
		bool bThree = true;
		for (const float Yaw : { 90.0f, -90.0f, 60.0f, 130.0f })
		{
			bTwo = bTwo && With(-360.0f, 300.0f, Yaw, { 2, 3 }) && !With(-360.0f, 300.0f, Yaw, { 3 }) && !With(-360.0f, 300.0f, Yaw, { 2 });
			bThree = bThree && With(-180.0f, 450.0f, Yaw, { 3 }) && !With(-180.0f, 450.0f, Yaw, {}) && !With(-180.0f, 450.0f, Yaw, { 0 });
		}
		Check(bTwo, "A lorry across two lanes counts in both, at several angles");
		Check(bThree && With(-180.0f, 450.0f, 30.0f, { 3 }) && With(0.0f, 825.0f, 90.0f, {}) && With(-180.0f, 825.0f, 0.0f, { 0, 2, 3 }) && !With(-180.0f, 825.0f, 0.0f, { 0, 3 }),
			"A lorry counts in three or four lanes it lies across, and in one it lies along");
		{
			// On its side, and on its roof at an angle.
			VDS::ChallengeVehicle Side = Wreck(Junction, 0.0f, 90.0f, 825.0f);
			Side.Box.Axis[1] = { 0.0f, 0.0f, 1.0f };
			Side.Box.Axis[2] = { 1.0f, 0.0f, 0.0f };
			VDS::ChallengeVehicle Roof = Wreck(Junction, 0.0f, 60.0f, 825.0f);
			Roof.Box.Axis[1] = Roof.Box.Axis[1] * -1.0f;
			Roof.Box.Axis[2] = { 0.0f, 0.0f, -1.0f };
			// Stood on its nose it covers only one lane.
			VDS::ChallengeVehicle Up = Wreck(Junction, 0.0f, 90.0f, 825.0f);
			Up.Box.Axis[0] = { 0.0f, 0.0f, 1.0f };
			Up.Box.Axis[2] = { 0.0f, 1.0f, 0.0f };
			Check(Closed({ Side }) && Closed({ Roof }) && !Closed({ Up, Four[0], Four[3] }),
				"A wreck on its side or roof counts as far as it reaches along the ground");
		}

		const auto Fourth = [&](const VDS::ChallengeVehicle& Last)
		{
			std::vector<VDS::ChallengeVehicle> V = Four;
			V[3] = Last;
			return Closed(V);
		};
		VDS::ChallengeVehicle Moving = Four[3];
		Moving.Velocity = { 201.0f, 0.0f, 0.0f };
		VDS::ChallengeVehicle Creeping = Four[3];
		Creeping.Velocity = { 199.0f, 0.0f, 0.0f };
		VDS::ChallengeVehicle Whole = Four[3];
		Whole.bWreck = false;
		VDS::ChallengeVehicle Player = Four[3];
		Player.bPlayer = true;
		VDS::ChallengeVehicle Fallen = Four[3];
		Fallen.Box.Centre.z = -400.0f;
		Check(!Fourth(Moving) && Fourth(Creeping), "A moving wreck does not close its lane");
		Check(!Fourth(Whole) && Fourth(Player) && !Fourth(Fallen), "Only wrecks on the road count, the player's among them");

		// Nose to tail the car reaches 225 cm either side of its middle.
		Check(Fourth(Wreck(Junction + 6224.0f, Lanes[3])) && !Fourth(Wreck(Junction + 6226.0f, Lanes[3]))
			&& Fourth(Wreck(Junction - 6224.0f, Lanes[3])) && !Fourth(Wreck(Junction - 6226.0f, Lanes[3])),
			"A wreck more than 60 m from the junction does not count");

		// The car is 92 cm either side, and the lane's middle 60 cm.
		Check(Fourth(Wreck(Junction, Lanes[3] + 151.0f)) && !Fourth(Wreck(Junction, Lanes[3] + 153.0f))
			&& Fourth(Wreck(Junction, Lanes[3] - 151.0f)) && !Fourth(Wreck(Junction, Lanes[3] - 153.0f)),
			"A wreck that only clips a lane's edge does not count");

		bool bOff = true;
		for (const float Y : { -2000.0f, 900.0f, 1600.0f, VDS::Road::FarCentreY })
		{
			bOff = bOff && !Fourth(Wreck(Junction, Y)) && !Closed({ Wreck(Junction, Y) });
		}
		Check(bOff, "A wreck off the road counts in no lane");
	}

	void TestKeptProgress()
	{
		VDS::Progress Kept;
		Kept.Gore = 2;
		Kept.bCalmMenus = true;
		Kept.Best[0] = 1234567.0;
		Kept.Best[VDS::JobCount - 1] = 5.0;
		Kept.Aims[3] = 5;
		VDS::Progress Read;
		const std::string Text = VDS::WriteProgress(Kept);
		Check(VDS::ReadProgress(Text.c_str(), Read) && Read.Gore == 2 && Read.bCalmMenus && Read.Best[0] == 1234567.0
			&& Read.Best[VDS::JobCount - 1] == 5.0 && Read.Aims[3] == 5 && Read.Best[1] == 0.0, "Kept progress reads back as written");

		std::string Other = Text;
		const std::string Rules = "rules " + std::to_string(VDS::JobRulesVersion);
		Other.replace(Other.find(Rules), Rules.size(), "rules 999");
		Check(VDS::ReadProgress(Other.c_str(), Read) && Read.Best[0] == 0.0 && Read.Aims[3] == 5, "Scores under other rules are left out, aims stay");

		Read.Gore = 1;
		Check(!VDS::ReadProgress("", Read) && !VDS::ReadProgress(nullptr, Read) && !VDS::ReadProgress("pileup-lab-progress 2", Read) && Read.Gore == 1,
			"A file that is not progress changes nothing");
		Check(VDS::ReadProgress("pileup-lab-progress 1\nrules x\njob 99 5 5\njob -1 2 2\njob 2\ngore 77\n\xff\xfe", Read) && Read.Gore == 2 && Read.Best[2] == 0.0,
			"Broken lines are passed over");
	}

	void TestJobCodes()
	{
		using Result = VDS::CodeResult;
		const std::string Alphabet = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
		const auto Plain = [](const std::string& Code) { return Code.substr(0, 4) + Code.substr(5); };
		const auto Refused = [](const std::string& Text) { return VDS::ReadCode(Text.c_str()).Result == Result::NotACode; };

		std::mt19937 Random(7253);
		std::vector<std::string> Codes;
		bool bRead = true;
		for (int i = 0; i < 20000; ++i)
		{
			const int Job = static_cast<int>(Random() % VDS::JobCount);
			const uint32_t Score = i == 0 ? 0u : i == 1 ? 0xFFFFFFu : static_cast<uint32_t>(Random() & 0xFFFFFFu);
			const std::string Code = VDS::MakeCode(Job, Score);
			const VDS::CodeRead Read = VDS::ReadCode(Code.c_str());
			bRead = bRead && Code.size() == 9 && Code[4] == '-' && Plain(Code).find_first_not_of(Alphabet) == std::string::npos
				&& Read.Result == Result::Good && Read.Job == Job && Read.Score == Score;
			if (i < 400) Codes.push_back(Plain(Code));
		}
		Check(bRead, "20,000 codes read back");

		bool bWrong = true;
		bool bSwap = true;
		int Swaps = 0;
		for (const std::string& Code : Codes)
		{
			for (size_t At = 0; At < Code.size(); ++At)
			{
				for (const char Letter : Alphabet)
				{
					if (Letter == Code[At]) continue;
					std::string Typed = Code;
					Typed[At] = Letter;
					bWrong = bWrong && Refused(Typed);
				}
				if (At + 1 < Code.size() && Code[At] != Code[At + 1])
				{
					std::string Typed = Code;
					std::swap(Typed[At], Typed[At + 1]);
					bSwap = bSwap && Refused(Typed);
					++Swaps;
				}
			}
		}
		Check(bWrong, "Every single wrong character is refused");
		Check(bSwap && Swaps > 2000, "Every swap of two different neighbours is refused");

		bool bOther = true;
		for (int Version = 0; Version < 16; ++Version)
		{
			const VDS::CodeRead Read = VDS::ReadCode(VDS::MakeCode(3, 123456.0, Version).c_str());
			bOther = bOther && Read.Result == (Version == VDS::JobRulesVersion ? Result::Good : Result::OtherVersion)
				&& Read.Job == 3 && Read.Score == 123456u;
		}
		Check(bOther, "A code from other rules is read and told apart");

		bool bLoose = true;
		for (int i = 0; i < 400; ++i)
		{
			std::string Typed = " ";
			for (size_t At = 0; At < Codes[i].size(); ++At)
			{
				char C = Codes[i][At];
				if (C == '1') C = At % 2 ? 'i' : 'L';
				else if (C == '0') C = At % 2 ? 'o' : 'O';
				else if (C >= 'A' && C <= 'Z') C = static_cast<char>(C - 'A' + 'a');
				Typed += C;
				if (At % 3 == 1) Typed += At % 2 ? " - " : " ";
			}
			const VDS::CodeRead Read = VDS::ReadCode(Typed.c_str());
			const VDS::CodeRead Same = VDS::ReadCode(Codes[i].c_str());
			bLoose = bLoose && Read.Result == Result::Good && Read.Job == Same.Job && Read.Score == Same.Score;
		}
		Check(bLoose, "Reading ignores case, spaces and dashes, and takes I, L and O for digits");
		Check(Refused("") && Refused(Codes[0].substr(1)) && Refused(Codes[0] + "0") && Refused("UUUU-UUUU")
			&& Refused(Codes[0].substr(0, 7) + "U") && Refused(Codes[0].substr(0, 7) + "?") && VDS::ReadCode(nullptr).Result == Result::NotACode,
			"What is not eight letters of the alphabet is not a code");
		Check(VDS::ReadCode(VDS::MakeCode(0, 20000000.0).c_str()).Score == 0xFFFFFFu && VDS::ReadCode(VDS::MakeCode(0, -5.0).c_str()).Score == 0u
			&& VDS::ReadCode(VDS::MakeCode(0, 1000.6).c_str()).Score == 1001u && VDS::MakeCode(-1, 1.0).empty() && VDS::MakeCode(VDS::JobCount, 1.0).empty(),
			"Scores are kept in whole pounds within what a code holds");
		const std::string Near = Plain(VDS::MakeCode(0, 450000.0));
		const std::string Next = Plain(VDS::MakeCode(0, 450001.0));
		int Differ = 0;
		for (size_t i = 0; i < Near.size(); ++i) Differ += Near[i] != Next[i] ? 1 : 0;
		Check(Differ >= 4, "Similar scores give different codes");
	}

	void TestMenuFlow()
	{
		using Screen = VDS::MenuScreen;
		using Music = VDS::MusicState;
		using Mode = VDS::ChallengeMode;
		using Flow = VDS::MenuFlow;

		enum Move { Begin, Jobs, Choose, Quick, Free, Code, Accept, Options, Build, Go, Done, Pause, Resume, Again, Next, Setup, Quit, Back, Moves };
		const auto Make = [](Flow& F, int M, Mode Job)
		{
			switch (M)
			{
			case Begin: return F.Begin();
			case Jobs: return F.OpenJobs();
			case Choose: return F.ChooseJob(Job);
			case Quick: return F.QuickDrive(Job);
			case Free: return F.OpenFreeDrive();
			case Code: return F.OpenEnterCode();
			case Accept: return F.AcceptCode(Job);
			case Options: return F.OpenOptions();
			case Build: return F.OpenBuild();
			case Go: return F.StartDrive();
			case Done: return F.FinishRun();
			case Pause: return F.PauseDrive();
			case Resume: return F.Resume();
			case Again: return F.DriveAgain();
			case Next: return F.NextJob(Job);
			case Setup: return F.ChangeSetup();
			case Quit: return F.QuitToTitle();
			default: return F.Back();
			}
		};
		/** A flow after these moves, each of which must be allowed. */
		bool bPaths = true;
		const auto After = [&](std::initializer_list<int> Path, Mode Job, bool bFirst = false)
		{
			Flow F(bFirst);
			for (const int M : Path) bPaths = Make(F, M, Job) && bPaths;
			return F;
		};

		// Every move from every screen, as a job, as Set Piece and as Free Drive.
		struct Allowed { int Move; Screen To; };
		bool bMoves = true;
		const auto Only = [&](const Flow& From, Screen At, Mode Job, std::initializer_list<Allowed> List)
		{
			bMoves = bMoves && From.GetScreen() == At;
			for (int M = 0; M < Moves; ++M)
			{
				Flow F = From;
				const bool bDone = Make(F, M, Job);
				const Allowed* Found = nullptr;
				for (const Allowed& A : List) if (A.Move == M) Found = &A;
				const bool bGood = Found ? bDone && F.GetScreen() == Found->To
					: !bDone && F.GetScreen() == At && F.GetMusic() == From.GetMusic() && F.GetMode() == From.GetMode();
				if (!bGood) std::cerr << "  move " << M << " from screen " << static_cast<int>(At) << " mode " << static_cast<int>(Job) << "\n";
				bMoves = bMoves && bGood;
			}
		};

		Only(Flow(true), Screen::FirstStart, Mode::PileUp, { { Begin, Screen::Drive } });
		for (const Mode Job : { Mode::PileUp, Mode::RushHour, Mode::SetPiece })
		{
			const bool bSet = Job == Mode::SetPiece;
			const Screen Quicker = bSet ? Screen::Build : Screen::Drive;
			Only(Flow(), Screen::Title, Job, { { Jobs, Screen::Jobs }, { Free, Screen::Setup }, { Code, Screen::EnterCode }, { Options, Screen::Options } });
			Only(After({ Jobs }, Job), Screen::Jobs, Job, { { Choose, Screen::Setup }, { Quick, Quicker }, { Back, Screen::Title } });
			if (bSet)
			{
				Only(After({ Jobs, Choose }, Job), Screen::Setup, Job, { { Build, Screen::Build }, { Back, Screen::Jobs } });
			}
			else
			{
				Only(After({ Jobs, Choose }, Job), Screen::Setup, Job, { { Build, Screen::Build }, { Go, Screen::Drive }, { Back, Screen::Jobs } });
			}
			Only(After({ Jobs, Choose, Build }, Job), Screen::Build, Job, { { Go, Screen::Drive }, { Back, Screen::Setup } });
			const Flow Driving = After({ Jobs, Choose, Build, Go }, Job);
			Only(Driving, Screen::Drive, Job, { { Done, Screen::Results }, { Pause, Screen::Pause }, { Back, Screen::Pause } });
			Only(After({ Jobs, Choose, Build, Go, Done }, Job), Screen::Results, Job,
				{ { Jobs, Screen::Jobs }, { Again, Quicker }, { Next, Screen::Setup }, { Back, Screen::Jobs } });
			Only(After({ Jobs, Choose, Build, Go, Pause }, Job), Screen::Pause, Job, { { Resume, Screen::Drive }, { Again, Quicker },
				{ Setup, Screen::Setup }, { Options, Screen::Options }, { Quit, Screen::Title }, { Back, Screen::Drive } });
			Only(After({ Code }, Job), Screen::EnterCode, Job, { { Accept, Screen::Setup }, { Back, Screen::Title } });
			Only(After({ Code, Accept, Back }, Job), Screen::EnterCode, Job, { { Accept, Screen::Setup }, { Back, Screen::Title } });
		}
		Only(After({ Options }, Mode::PileUp), Screen::Options, Mode::PileUp, { { Back, Screen::Title } });
		Only(After({ Free }, Mode::PileUp), Screen::Setup, Mode::PileUp,
			{ { Build, Screen::Build }, { Go, Screen::Drive }, { Back, Screen::Title } });
		Only(After({ Free, Go, Done }, Mode::PileUp), Screen::Results, Mode::PileUp,
			{ { Jobs, Screen::Jobs }, { Again, Screen::Drive }, { Back, Screen::Setup } });
		Check(bMoves, "Each screen allows its own moves and refuses the rest");

		bool bRefused = true;
		for (const Mode Not : { Mode::FreePlay, Mode::Roadblock })
		{
			Flow A = After({ Jobs }, Mode::PileUp);
			Flow B = After({ Code }, Mode::PileUp);
			Flow C = After({ Free, Go, Done }, Mode::PileUp);
			Flow D = After({ Jobs, Choose, Go, Done }, Mode::PileUp);
			bRefused = bRefused && !A.ChooseJob(Not) && !A.QuickDrive(Not) && !B.AcceptCode(Not) && !C.NextJob(Mode::PileUp) && !D.NextJob(Not);
		}
		Check(bRefused, "Free Drive and Roadblock are not chosen as jobs, and no job follows Free Drive");

		// Back goes to where each was opened from.
		const auto Goes = [](Flow F, std::initializer_list<Screen> Screens)
		{
			for (const Screen S : Screens)
			{
				if (!F.Back() || F.GetScreen() != S) return false;
			}
			return true;
		};
		bool bBack = Goes(After({ Jobs, Choose, Go, Pause, Options }, Mode::PileUp), { Screen::Pause, Screen::Drive, Screen::Pause })
			&& Goes(After({ Options }, Mode::PileUp), { Screen::Title })
			&& Goes(After({ Jobs, Quick }, Mode::SetPiece), { Screen::Jobs, Screen::Title })
			&& Goes(After({ Code, Accept, Build }, Mode::PileUp), { Screen::Setup, Screen::EnterCode, Screen::Title })
			&& Goes(After({ Jobs, Choose, Go, Pause, Setup }, Mode::PileUp), { Screen::Pause, Screen::Drive })
			&& Goes(After({ Jobs, Choose, Build, Go, Pause, Again }, Mode::SetPiece), { Screen::Pause })
			&& Goes(After({ Jobs, Choose, Build, Go, Done, Again }, Mode::SetPiece), { Screen::Results, Screen::Jobs, Screen::Title })
			&& Goes(After({ Jobs, Choose, Go, Done, Next }, Mode::PileUp), { Screen::Results, Screen::Jobs })
			&& Goes(After({ Free, Go, Done }, Mode::PileUp), { Screen::Setup, Screen::Title })
			&& Goes(After({ Free, Go, Pause, Setup, Go, Done }, Mode::PileUp), { Screen::Setup, Screen::Title });
		Flow Title;
		Flow First(true);
		bBack = bBack && !Title.Back() && Title.GetScreen() == Screen::Title && !First.Back() && First.GetScreen() == Screen::FirstStart;
		Check(bBack, "Back goes to the screen each was opened from");
		{
			Flow F = After({ Jobs, Choose, Go, Done }, Mode::RushHour);
			F.NextJob(Mode::SetPiece);
			const bool bNext = F.GetMode() == Mode::SetPiece && !F.StartDrive();
			F.Back();
			Check(bNext && F.GetMode() == Mode::RushHour && F.DriveAgain() && F.GetScreen() == Screen::Drive,
				"Back from the next job returns to the results of the last one");
		}

		// Whatever is pressed, Back leads to the title or goes between driving and pause.
		std::mt19937 Random(99);
		bool bHome = true;
		for (int Trial = 0; Trial < 5000; ++Trial)
		{
			Flow F(Trial % 10 == 0);
			for (int i = 0; i < 40; ++i)
			{
				Make(F, static_cast<int>(Random() % Moves), static_cast<Mode>(Random() % VDS::ChallengeModeCount));
				Flow G = F;
				for (int Step = 0; Step < 12 && G.GetScreen() != Screen::Title; ++Step)
				{
					if (G.GetScreen() == Screen::Drive || G.GetScreen() == Screen::FirstStart) break;
					// Pause goes back to driving, so leave it by the menu.
					if (G.GetScreen() == Screen::Pause) bHome = G.QuitToTitle() && bHome;
					else bHome = G.Back() && bHome;
				}
				bHome = bHome && (G.GetScreen() == Screen::Title || G.GetScreen() == Screen::Drive || G.GetScreen() == Screen::FirstStart);
				const Music Now = F.GetMusic();
				const Screen At = F.GetScreen();
				if (At == Screen::Drive) bHome = bHome && Now == Music::Driving;
				else if (At == Screen::Results) bHome = bHome && Now == Music::Results;
				else if (At != Screen::Pause && At != Screen::Options) bHome = bHome && Now == Music::Menu;
			}
		}
		Check(bHome, "Back never gets stuck, and the music follows the screen");

		Flow F = After({ Jobs, Choose, Go, Pause }, Mode::PileUp);
		const bool bKept = F.GetMusic() == Music::Driving && F.OpenOptions() && F.GetMusic() == Music::Driving
			&& F.Back() && F.GetMusic() == Music::Driving && F.Resume() && F.GetMusic() == Music::Driving;
		Flow T = After({ Options }, Mode::PileUp);
		Check(bKept && T.GetMusic() == Music::Menu && Flow(true).GetMusic() == Music::Menu, "Pause and its options keep the driving music");
		Flow B = After({ Begin }, Mode::PileUp, true);
		Check(B.GetMode() == Mode::PileUp && B.FinishRun() && B.Back() && B.GetScreen() == Screen::Jobs, "The first start drives a Pile-Up");
		Check(bPaths, "Every path used by these tests is allowed");
	}

	void TestMenuChoices()
	{
		using namespace VDS;
		bool bStandard = true;
		for (int Layout = 0; Layout < ChallengeLayoutCount; ++Layout)
		{
			const LayoutSettings Standard = GetStandardSettings(Layout);
			const LayoutSettings Chosen = GetChosenSettings(Layout, 1, 1);
			bStandard = bStandard && Chosen.Vehicles == Standard.Vehicles && Chosen.SpeedKmh == Standard.SpeedKmh
				&& NearestAmount(Layout, Standard.Vehicles) == 1 && NearestSpeed(Layout, Standard.SpeedKmh) == 1;
		}
		Check(bStandard, "Standard amount and speed are the layout's own");
		Check(GetChosenSettings(0, 0, 0).Vehicles == 12 && GetChosenSettings(0, 0, 0).SpeedKmh == 40.0f
			&& GetChosenSettings(6, 3, 2).Vehicles == MaxTrafficVehicles && GetChosenSettings(6, 3, 2).SpeedKmh == 135.0f,
			"The menu's traffic choices are rounded and limited");
		Check(NearestAmount(0, 55) == 3 && NearestAmount(0, 5) == 0 && NearestSpeed(0, 160.0f) == 2, "Other settings show as the nearest choice");

		int Medals[JobCount] = {};
		int Aims[JobCount] = {};
		const bool bFirst = NextJobToWin(Medals, Aims) == 0 && NextJobToWin(Medals, Aims, 0) == 1;
		for (int i = 0; i < JobCount; ++i) Medals[i] = 2;
		Medals[4] = 1;
		Check(bFirst && NextJobToWin(Medals, Aims) == 4, "The next job is the one with the lowest medal");
		for (int i = 0; i < JobCount; ++i)
		{
			Medals[i] = 4;
			Aims[i] = 7;
		}
		Aims[5] = 3;
		Check(NextJobToWin(Medals, Aims) == 5 && NextJobToWin(Medals, Aims, 5) == 0, "With every medal won, the next job has an aim left");
		Check(GetRankStart(0) == 0 && GetRankStart(RankCount - 1) == MaxPoints && GetRank(GetRankStart(3)) == 3, "Each rank starts at its points");
	}

	void TestNextTile()
	{
		using Dir = VDS::MenuDirection;
		const Dir All[4] = { Dir::Left, Dir::Right, Dir::Up, Dir::Down };

		std::vector<VDS::MenuTile> Grid;
		for (int Row = 0; Row < 3; ++Row)
		{
			for (int Column = 0; Column < 4; ++Column) Grid.push_back({ Column * 110.0f, Row * 60.0f, 100.0f, 50.0f });
		}
		bool bGrid = true;
		for (int i = 0; i < 12; ++i)
		{
			const int Row = i / 4;
			const int Column = i % 4;
			const int Want[4] = { Column > 0 ? i - 1 : i, Column < 3 ? i + 1 : i, Row > 0 ? i - 4 : i, Row < 2 ? i + 4 : i };
			for (int d = 0; d < 4; ++d) bGrid = bGrid && VDS::NextTile(Grid, i, All[d]) == Want[d];
		}
		Check(bGrid, "On a grid each press moves one tile, and stays at the edges");

		// Three above two wider ones, then one off to the right.
		const std::vector<VDS::MenuTile> Rows = { { 0, 0, 100, 50 }, { 110, 0, 100, 50 }, { 220, 0, 100, 50 },
			{ 0, 60, 150, 50 }, { 170, 60, 150, 50 }, { 400, 130, 100, 50 } };
		Check(VDS::NextTile(Rows, 0, Dir::Down) == 3 && VDS::NextTile(Rows, 2, Dir::Down) == 4 && VDS::NextTile(Rows, 1, Dir::Down) == 3
			&& VDS::NextTile(Rows, 3, Dir::Up) == 0 && VDS::NextTile(Rows, 4, Dir::Up) == 2 && VDS::NextTile(Rows, 4, Dir::Down) == 5
			&& VDS::NextTile(Rows, 5, Dir::Up) == 2 && VDS::NextTile(Rows, 5, Dir::Left) == 4 && VDS::NextTile(Rows, 5, Dir::Right) == 5,
			"Uneven rows move to the nearest tile that way");
		const std::vector<VDS::MenuTile> Over = { { 0, 0, 100, 50 }, { 110, 60, 100, 50 }, { 600, 20, 100, 50 } };
		Check(VDS::NextTile(Over, 0, Dir::Right) == 2, "A tile in line comes before a nearer one that is not");

		std::vector<VDS::MenuTile> Holes = Grid;
		Holes[1].bEnabled = false;
		Holes[4].bEnabled = false;
		Holes[8].bEnabled = false;
		Check(VDS::NextTile(Holes, 0, Dir::Right) == 2 && VDS::NextTile(Holes, 0, Dir::Down) == 5 && VDS::NextTile(Holes, 4, Dir::Right) == 5,
			"Disabled tiles are skipped");
		for (VDS::MenuTile& Tile : Holes) Tile.bEnabled = false;
		bool bStay = true;
		for (const Dir D : All)
		{
			bStay = bStay && VDS::NextTile(Holes, 5, D) == 5 && VDS::NextTile({ Grid[0] }, 0, D) == 0
				&& VDS::NextTile({}, 0, D) == 0 && VDS::NextTile(Grid, -1, D) == -1 && VDS::NextTile(Grid, 12, D) == 12;
		}
		Check(bStay, "With one tile, none enabled or none chosen, the choice stays");
	}

	// The tiles of every menu screen, as VDSGameMenu.cpp places them. A change there wants the same change here.
	struct MenuPage
	{
		std::vector<VDS::MenuTile> Tiles;
		std::vector<bool> bStepped; // keeps left and right for its value

		void Add(float X, float Y, float W, float H, bool bEnabled = true, bool bStep = false)
		{
			Tiles.push_back({ X, Y, W, H, bEnabled });
			bStepped.push_back(bStep);
		}
		void Row(int Count, float X, float Step, float Y, float W, float H)
		{
			for (int i = 0; i < Count; ++i) Add(X + Step * i, Y, W, H);
		}
		// From every tile, every other enabled one can be got to with the four directions.
		bool AllReached() const
		{
			const VDS::MenuDirection All[4] = { VDS::MenuDirection::Left, VDS::MenuDirection::Right, VDS::MenuDirection::Up, VDS::MenuDirection::Down };
			const int Count = static_cast<int>(Tiles.size());
			for (int From = 0; From < Count; ++From)
			{
				if (!Tiles[From].bEnabled) continue;
				std::vector<bool> Seen(Count, false);
				std::vector<int> Open = { From };
				Seen[From] = true;
				while (!Open.empty())
				{
					const int At = Open.back();
					Open.pop_back();
					for (int d = bStepped[At] ? 2 : 0; d < 4; ++d)
					{
						const int Next = VDS::NextTile(Tiles, At, All[d]);
						if (!Seen[Next]) { Seen[Next] = true; Open.push_back(Next); }
					}
				}
				for (int i = 0; i < Count; ++i)
				{
					if (Tiles[i].bEnabled && !Seen[i])
					{
						std::cout << "  tile " << i << " not reached from tile " << From << "\n";
						return false;
					}
				}
			}
			return true;
		}
	};

	void TestMenuReach()
	{
		MenuPage FirstStart;
		FirstStart.Row(3, 140.0f, 345.0f, 270.0f, 310.0f, 180.0f);
		Check(FirstStart.AllReached(), "Every tile of the first start can be reached");

		MenuPage Title;
		for (int i = 0; i < 6; ++i) Title.Add(0.0f, 226.0f + 72.0f * i, 470.0f, 64.0f);
		Check(Title.AllReached(), "Every tile of the title can be reached");

		bool bJobs = true;
		for (const int Roads : { 7, 2 })
		{
			MenuPage Jobs;
			Jobs.Row(3, 46.0f, 290.0f, 104.0f, 276.0f, 74.0f);
			for (int i = 0; i < Roads; ++i) Jobs.Add(48.0f + 216.0f * (i % 4), 212.0f + 178.0f * (i / 4), 196.0f, 156.0f);
			Jobs.Add(970.0f, 530.0f, 272.0f, 66.0f);
			Jobs.Add(958.0f, 610.0f, 272.0f, 52.0f);
			bJobs = bJobs && Jobs.AllReached();
		}
		Check(bJobs, "Every tile of the job board can be reached");

		bool bSetup = true;
		for (const VDS::ChallengeMode Mode : { VDS::ChallengeMode::FreePlay, VDS::ChallengeMode::PileUp, VDS::ChallengeMode::RushHour, VDS::ChallengeMode::SetPiece })
		{
			for (const int Cars : { 5, 6 })
			{
				MenuPage Setup;
				for (int i = 0; i < 7; ++i) Setup.Add(150.0f + 109.4f * i, 104.0f, 99.4f, 84.0f, VDS::ModeSupportsLayout(Mode, i));
				Setup.Row(Cars, 150.0f, 127.6f, 210.0f, 117.6f, 84.0f);
				Setup.Row(4, 150.0f, 96.0f, 316.0f, 86.0f, 84.0f);
				Setup.Row(4, 614.0f, 74.5f, 316.0f, 64.5f, 84.0f);
				Setup.Row(4, 150.0f, 96.0f, 422.0f, 86.0f, 84.0f);
				Setup.Row(3, 614.0f, 99.0f, 422.0f, 89.0f, 84.0f);
				Setup.Row(3, 150.0f, 128.0f, 528.0f, 118.0f, 84.0f);
				Setup.Row(3, 614.0f, 99.0f, 528.0f, 89.0f, 84.0f);
				if (Mode == VDS::ChallengeMode::FreePlay) Setup.Add(958.0f, 522.0f, 280.0f, 52.0f);
				Setup.Add(970.0f, 590.0f, 272.0f, 66.0f);
				bSetup = bSetup && Setup.AllReached();
			}
		}
		Check(bSetup, "Every tile of the setup can be reached");

		bool bBuild = true;
		for (const int Affordable : { 8, 3, 1 })
		{
			for (const bool bUndo : { false, true })
			{
				MenuPage Build;
				for (int i = 0; i < 8; ++i) Build.Add(44.0f + 97.0f * i, 542.0f, 88.0f, 104.0f, i < Affordable);
				Build.Add(846.0f, 542.0f, 112.0f, 46.0f);
				Build.Add(834.0f, 602.0f, 112.0f, 46.0f, bUndo);
				Build.Add(990.0f, 562.0f, 240.0f, 66.0f);
				bBuild = bBuild && Build.AllReached();
			}
		}
		Check(bBuild, "Every tile of the building tray can be reached");

		MenuPage Results;
		Results.Add(870.0f, 444.0f, 184.0f, 66.0f);
		Results.Add(1074.0f, 444.0f, 184.0f, 66.0f);
		Results.Add(862.0f, 530.0f, 184.0f, 52.0f);
		Results.Add(1066.0f, 530.0f, 184.0f, 52.0f);
		Check(Results.AllReached(), "Every tile of the results can be reached");

		bool bPause = true;
		for (const int Kind : { 0, 1, 2 }) // a job, free drive, a replay
		{
			MenuPage Pause;
			const int Items = Kind == 2 ? 4 : 5;
			for (int i = 0; i < Items; ++i) Pause.Add(0.0f, 158.0f + 56.0f * i, 470.0f, 50.0f);
			if (Kind == 1)
			{
				for (int i = 0; i < 6; ++i) Pause.Add(44.0f + 220.0f * (i % 2), 462.0f + 60.0f * (i / 2), 200.0f, 46.0f);
			}
			if (Kind != 2)
			{
				Pause.Row(3, 838.0f, 138.0f, 148.0f, 126.0f, 82.0f);
				Pause.Row(3, 838.0f, 138.0f, 264.0f, 126.0f, 82.0f);
				Pause.Row(4, 838.0f, 104.0f, 380.0f, 92.0f, 82.0f);
				Pause.Row(4, 838.0f, 104.0f, 496.0f, 92.0f, 82.0f);
			}
			bPause = bPause && Pause.AllReached();
		}
		Check(bPause, "Every tile of the pause screen can be reached");

		bool bOptions = true;
		for (const int Volumes : { 0, 1, 4 })
		{
			MenuPage Options;
			float Y = 108.0f;
			for (const int Values : { 3, 2, 3, 2, 2 })
			{
				for (int i = 0; i < Values; ++i) Options.Add(810.0f - 150.0f * (Values - i) + 2.0f, Y + 7.0f, 140.0f, 40.0f);
				Y += 60.0f;
			}
			for (int v = 0; v < Volumes; ++v, Y += 60.0f) Options.Add(360.0f, Y + 7.0f, 440.0f, 40.0f, true, true);
			for (int i = 0; i < 3; ++i) Options.Add(930.0f, 130.0f + 76.0f * i, 290.0f, 56.0f);
			Options.Add(930.0f, 590.0f, 290.0f, 56.0f);
			bOptions = bOptions && Options.AllReached();
		}
		Check(bOptions, "Every tile of the options can be reached");

		bool bCode = true;
		for (const int Typed : { 0, 1, 2 }) // none, some, a good one
		{
			MenuPage Code;
			for (int i = 0; i < 32; ++i) Code.Add(326.0f + 80.0f * (i % 8), 272.0f + 70.0f * (i / 8), 68.0f, 58.0f);
			Code.Add(340.0f, 580.0f, 160.0f, 56.0f, Typed > 0);
			Code.Add(520.0f, 580.0f, 160.0f, 56.0f, Typed > 0);
			Code.Add(720.0f, 576.0f, 240.0f, 64.0f, Typed > 1);
			bCode = bCode && Code.AllReached();
		}
		Check(bCode, "Every tile of the code screen can be reached");
	}

	void TestDriveFeed()
	{
		using VDS::DriveBanner;
		const double Medals[4] = { 100.0, 300.0, 600.0, 1000.0 };
		Check(VDS::MedalBarFill(Medals, 0, 50.0) == 0.5f && VDS::MedalBarFill(Medals, 1, 50.0) == 0.0f
			&& VDS::MedalBarFill(Medals, 0, 200.0) == 1.0f && VDS::MedalBarFill(Medals, 1, 200.0) == 0.5f
			&& VDS::MedalBarFill(Medals, 3, 5000.0) == 1.0f && VDS::MedalBarFill(Medals, 4, 5000.0) == 0.0f,
			"Each medal bar fills from the medal before it to its own");

		double Shown = 0.0;
		bool bRising = true;
		for (int i = 0; i < 120; ++i)
		{
			const double Next = VDS::CountTowards(Shown, 500000.0, 1.0f / 60.0f);
			bRising = bRising && Next >= Shown && Next <= 500000.0;
			Shown = Next;
		}
		Check(bRising && Shown == 500000.0 && VDS::CountTowards(Shown, 20.0, 0.01f) == 20.0 && VDS::CountTowards(0.0, 9.0, 0.0f) == 0.0,
			"The total counts up to the true value within 2 s, and drops at once");

		VDS::DriveFeed Feed;
		VDS::DriveSample Now;
		Now.ToBeat = 40000.0;
		Feed.Update(Now, 0.1f);
		Check(Feed.GetLineCount() == 0 && Feed.GetBanner() == DriveBanner::None, "A run with nothing wrecked says nothing");

		Now.Elapsed = 1.0f;
		Now.Wrecks = 2;
		Now.Score = 30000.0;
		Feed.Update(Now, 0.1f);
		Check(Feed.GetLineCount() == 1 && Feed.GetLine(0).Kind == VDS::FeedKind::Wrecked && Feed.GetLine(0).Count == 2
			&& Feed.GetLine(0).Money == 30000.0 && Feed.GetBanner() == DriveBanner::FirstCrash,
			"Wrecks go in the feed with what they added, and the first has a banner");

		Now.Elapsed = 1.1f;
		Now.Wrecks = 3;
		Now.BlastBonus = 25000.0;
		Now.TargetBonus = 100000.0;
		Now.Score = 165000.0;
		Now.BlastsHeld = 1;
		Feed.Update(Now, 0.1f);
		Check(Feed.GetLineCount() == 4 && Feed.GetLine(0).Kind == VDS::FeedKind::Marked && Feed.GetLine(0).Money == 100000.0
			&& Feed.GetLine(1).Kind == VDS::FeedKind::BlastBonus && Feed.GetLine(1).Money == 25000.0
			&& Feed.GetLine(2).Money == 10000.0 && Feed.IsBeaten(),
			"Bonuses have their own lines, newest first, and are not counted twice");

		// First crash, then the marked vehicle, the blast and the total beaten, 1.5 s each.
		std::vector<DriveBanner> Seen{ Feed.GetBanner() };
		for (int i = 0; i < 100; ++i)
		{
			Feed.Update(Now, 0.1f);
			if (Feed.GetBanner() != Seen.back()) Seen.push_back(Feed.GetBanner());
		}
		Check(Seen == std::vector<DriveBanner>{ DriveBanner::FirstCrash, DriveBanner::Marked, DriveBanner::BlastEarned,
			DriveBanner::Beaten, DriveBanner::None } && Feed.GetLineCount() == 0 && Feed.IsBeaten(),
			"Banners take turns and the feed empties");

		for (int i = 0; i < 6; ++i)
		{
			++Now.Wrecks;
			Feed.Update(Now, 0.1f);
		}
		Check(Feed.GetLineCount() == VDS::DriveFeed::MaxLines && Feed.GetLine(0).Serial > Feed.GetLine(1).Serial,
			"The feed holds four lines at most");
		Feed.Update(Now, 3.0f);
		Check(Feed.GetLineCount() == 0, "Lines go after 3 s");

		Now.BlastsHeld = 2;
		Feed.Update(Now, 0.1f);
		Now.bTimeUp = true;
		Now.BlastsHeld = 3;
		Feed.Update(Now, 0.1f);
		Check(Feed.GetBanner() == DriveBanner::TimeUp, "Time up comes before anything waiting");
		Feed.Update(Now, 2.0f);
		Check(Feed.GetBanner() == DriveBanner::None, "And is shown once, with no blast earned after it");

		Now = VDS::DriveSample();
		Now.bChain = true;
		Feed.Update(Now, 0.1f);
		Check(Feed.GetLineCount() == 0 && !Feed.IsBeaten() && Feed.GetChainWrecks() == 0, "A new run starts afresh");
		Now.Elapsed = 1.0f;
		Now.Wrecks = 2;
		Feed.Update(Now, 0.1f);
		const int During = Feed.GetChainWrecks();
		Now.bChain = false;
		Feed.Update(Now, 0.1f);
		Now.bChain = true;
		Now.Wrecks = 3;
		Feed.Update(Now, 0.1f);
		Check(During == 2 && Feed.GetChainWrecks() == 1, "The chain counts the wrecks since it last began");

		const uint32_t LastSerial = Feed.GetLine(0).Serial;
		Now = VDS::DriveSample();
		Now.Wrecks = 1;
		Feed.Update(Now, 0.1f);
		Check(Feed.GetLineCount() == 1 && Feed.GetLine(0).Serial > LastSerial, "A new run's lines have serials of their own");

		// Damage in frames of its own, before and between the wrecks, with both bonuses.
		VDS::DriveFeed Spread;
		Now = VDS::DriveSample();
		double Sum = 0.0;
		uint32_t Counted = 0;
		for (int i = 1; i <= 90; ++i)
		{
			Now.Elapsed += 0.05f;
			Now.Score += 700.0;
			if (i % 30 == 0)
			{
				++Now.Wrecks;
				Now.Score += 5000.0;
			}
			if (i == 45)
			{
				Now.BlastBonus = 25000.0;
				Now.Score += 25000.0;
			}
			if (i == 60)
			{
				Now.TargetBonus = 100000.0;
				Now.Score += 100000.0;
			}
			Spread.Update(Now, 0.05f);
			for (int Line = Spread.GetLineCount() - 1; Line >= 0; --Line)
			{
				if (Spread.GetLine(Line).Serial <= Counted) continue;
				Counted = Spread.GetLine(Line).Serial;
				Sum += Spread.GetLine(Line).Money;
			}
		}
		Check(Sum == Now.Score && Counted == 5, "The lines add up to the score up to the last wreck");

		Now.ToBeat = Now.Score - 1.0;
		Spread.Update(Now, 0.1f);
		const bool bOver = Spread.IsBeaten();
		Now.Score -= 1000.0;
		Spread.Update(Now, 0.1f);
		const bool bBack = !Spread.IsBeaten();
		for (int i = 0; i < 100; ++i) Spread.Update(Now, 0.1f);
		Now.Score += 2000.0;
		Spread.Update(Now, 0.1f);
		Check(bOver && bBack && Spread.IsBeaten() && Spread.GetBanner() == DriveBanner::None,
			"Beaten goes back if the score falls below again, and has its banner once");
	}
}

int main(int argc, char** argv)
{
	std::cout << "=== Vehicle Destruction Sandbox — Native C++17 Core Tests ===\n";
	// With two numbers, only that part of the tests: "0 4" to "3 4" together run them all, side by side.
	const int Part = argc == 3 ? std::atoi(argv[1]) : 0;
	const int Parts = argc == 3 ? std::max(1, std::atoi(argv[2])) : 1;
	void (*const Tests[])() = {
		TestCrumpleZoneAndHardening,
		TestVertexDisplacementAndReset,
		TestDetachablePartsGlassAndDebris,
		TestVehicleParts,
		TestScenarioJsonRoundTrip,
		TestSavedScene,
		TestPlacedSceneLoads,
		TestOpenings,
		TestChainReactionScoringAndSimulator,
		TestStrainStressAndDeformedBounds,
		TestRealCrashFigures,
		TestRealCrashWindows,
		TestHeavyVehicleParts,
		TestLatchesGiveBeforeHinges,
		TestInjuryModel,
		TestSeverEase,
		TestChallengeRules,
		TestChallengeFacts,
		TestChallengeInvolvement,
		TestBlastBonus,
		TestEndQueue,
		TestTrafficLayoutRules,
		TestTrafficSettingsAndHeadings,
		TestTrafficValidatorAndPlacing,
		TestShoulderDrums,
		TestCityDetail,
		TestSavedLayoutChoice,
		TestRandomRebuildsAndPlacements,
		TestHills,
		TestLampColumns,
		TestUKMotorway,
		TestTrees,
		TestFarTraffic,
		TestTrafficFeed,
		TestTrafficFlow,
		TestMarkedVehicle,
		TestBotAim,
		TestJobs,
		TestJobAims,
		TestRoadClosed,
		TestJobCodes,
		TestKeptProgress,
		TestMenuFlow,
		TestNextTile,
		TestMenuChoices,
		TestMenuReach,
		TestDriveFeed,
		TestBotOnRoad,
	};
	int Index = 0;
	for (const auto Test : Tests)
	{
		if (Index++ % Parts != Part) continue;
		const auto Start = std::chrono::steady_clock::now();
		Test();
		const double Seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - Start).count();
		if (Seconds > 2.0) std::cout << "  (test " << Index << " took " << Seconds << " s)\n";
	}
	std::cout << "\nSummary: " << gPassed << " passed, " << gFailed << " failed.\n";
	return (gFailed == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
