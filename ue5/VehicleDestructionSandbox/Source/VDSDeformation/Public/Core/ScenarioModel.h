// Fictional closed-course highway scenario model with self-contained JSON serialisation
// and instant snapshot/reset support. Pure C++17 (no Unreal Engine headers).
#pragma once

#include "DeformationLattice.h"
#include "DeformationMath.h"
#include <cstdint>
#include <string>
#include <vector>

namespace VDS
{
	enum class HighwayLayout : uint8_t
	{
		Straightaway = 0,
		CurvedInterchange = 1,
		TunnelExit = 2,
		TollPlazaMerge = 3
	};

	enum class WeatherCondition : uint8_t
	{
		Clear = 0,
		Overcast = 1,
		Rain = 2,
		Fog = 3
	};

	enum class PropType : uint8_t
	{
		ConcreteBarrier = 0,
		WaterBarrel = 1,
		OverheadGantry = 2,
		TrafficCone = 3
	};

	struct EnvironmentalConditions
	{
		WeatherCondition Weather = WeatherCondition::Clear;
		float TimeOfDayHours = 14.5f; // 0..24
		float RoadFriction = 0.92f;   // 0.1..1.2
		float FogDensity = 0.02f;
	};

	struct PlacedVehicle
	{
		uint32_t Id = 0;
		VehicleCategory Category = VehicleCategory::Car;
		Vec3 PositionMeters;
		float YawDegrees = 0.0f;
		float InitialSpeedMps = 0.0f;
		bool bPlayerControlled = false;
		bool bAIControlled = true;
	};

	struct PlacedProp
	{
		uint32_t Id = 0;
		PropType Type = PropType::ConcreteBarrier;
		Vec3 PositionMeters;
		float YawDegrees = 0.0f;
		Vec3 Scale = { 1.0f, 1.0f, 1.0f };
	};

	/** An object the player placed. Brush is that of staging: car, SUV, van, bus, lorry, ramp, blockade, drums. */
	struct SceneObject
	{
		int Brush = 0;
		float X = 0.0f; // cm, as in TrafficLayout.h
		float Y = 0.0f;
		float YawDeg = 0.0f;
		int Variant = -1;  // the model of a vehicle; below zero: not recorded
	};

	/** What F5 saves and F9 restores. */
	struct SavedScene
	{
		int Mode = 0;      // as ChallengeMode
		int Layout = 0;    // as Layouts
		float SpeedKmh = 70.0f;
		int Vehicles = 24;
		int Hero = 1;      // the vehicle selector's choice
		int TimeOfDay = 1; // noon, golden hour, dusk, midnight
		int Weather = 0;   // as WeatherCondition
		std::vector<SceneObject> Objects;
	};

	constexpr int SceneBrushCount = 8;
	constexpr int SceneHeroCount = 6;
	constexpr int MaxSceneObjects = 300;
	constexpr int MaxSceneVariant = 63;
	/** Longer files are not read. */
	constexpr int MaxScenarioFileBytes = 1 << 20;

	struct ScenarioData
	{
		std::string Name = "Fictional Highway Testbed";
		HighwayLayout Layout = HighwayLayout::Straightaway;
		EnvironmentalConditions Environment;
		std::vector<PlacedVehicle> Vehicles;
		std::vector<PlacedProp> Props;
		/** Files from before scenes were saved have none. */
		bool bHasScene = false;
		SavedScene Scene;
	};

	VDS_CORE_API const char* HighwayLayoutName(HighwayLayout Layout);
	VDS_CORE_API const char* WeatherConditionName(WeatherCondition Weather);
	VDS_CORE_API const char* PropTypeName(PropType Type);

	VDS_CORE_API std::string SerializeScenarioToJson(const ScenarioData& Scenario);
	VDS_CORE_API bool DeserializeScenarioFromJson(const std::string& Json, ScenarioData& OutScenario, std::string* OutError = nullptr);

	/** The first value of a scene that is outside its limits, or nothing if it may be loaded. */
	VDS_CORE_API std::string CheckScene(const SavedScene& Scene);

	// Convenience helper building a fictional multi-lane test highway scenario with N vehicles.
	VDS_CORE_API ScenarioData CreateDefaultHighwayScenario(uint32_t VehicleCount);

	class VDS_CORE_API ScenarioState
	{
	public:
		void SetScenario(const ScenarioData& Data);
		const ScenarioData& GetScenario() const { return Current; }
		ScenarioData& GetMutableScenario() { return Current; }

		void CaptureResetSnapshot();
		void RestoreResetSnapshot();
		bool HasSnapshot() const { return bHasSnapshot; }

		void AddVehicle(const PlacedVehicle& Vehicle);
		bool RepositionVehicle(uint32_t Id, const Vec3& NewPos, float NewYawDegrees);
		bool RemoveVehicle(uint32_t Id);
		void AddProp(const PlacedProp& Prop);

	private:
		ScenarioData Current;
		ScenarioData Snapshot;
		bool bHasSnapshot = false;
	};
}
