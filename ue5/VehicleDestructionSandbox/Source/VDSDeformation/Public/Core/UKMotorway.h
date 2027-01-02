// A real British motorway laid onto the game's road: the M1 past Redbourn, between junctions 8 and 10.
// Bridge, gantry and junction places (c) OpenStreetMap contributors, Open Database License 1.0, taken 1 January 2027.
// See docs/uk-motorway.md. Centimetres, with the road surface at Z = 0.
#pragma once

#include "TrafficLayout.h"
#include <vector>

namespace VDS
{
namespace UK
{
	// Metres north along the M1 from 51.78658 N, 0.41074 W, at the start of the game's road.
	constexpr float StartMetres = 1000.0f;
	constexpr float RoadX(float Metres) { return Road::MinX + (Metres - StartMetres) * 100.0f; }

	// Overbridges carry lanes from one bank to the other.
	constexpr float BridgeHalfWidth = 450.0f;
	constexpr float BridgeDeckTopZ = 720.0f; // the height of the game's footbridges, which people walk on
	VDS_CORE_API const std::vector<float>& BridgeXs();
	/** Whether something reaching this far from X and Y would touch a bridge or the walls under its ends. */
	VDS_CORE_API bool IsUnderBridge(float X, float Y, float Reach);

	// A motorway has no footways, so pairs of people, as if broken down, wait on the near hard shoulder. Clear of what every
	// layout puts there.
	constexpr float WaitingX[7] = { 2700.0f, 5800.0f, 9000.0f, 12500.0f, 16500.0f, 21500.0f, 27000.0f };
	constexpr float WaitingY = -790.0f;
	constexpr float WaitingApart = 60.0f; // each from the middle of the two

	/** What a gantry's blue boards say. */
	struct Exit
	{
		int Junction = 0; // 0: no boards, only the lane signals
		const char* Road = "";
		const char* Place = "";
		const char* Distance = ""; // in miles, as on British signs. Empty at the exit itself.
		const char* Ahead = "";
	};

	/** A gantry stands over one carriageway: the near one, towards +X and the north, or the far one. */
	struct Gantry
	{
		float X = 0.0f;
		bool bNear = true;
		Exit Sign;
	};
	VDS_CORE_API const std::vector<Gantry>& Gantries();

	// Twin-armed columns stand in the central reserve, as on the real road. The map shows them 41 to 48 m apart;
	// here they keep the game's 44 m, which the moving lights share.
	constexpr float LampZ = 1200.0f;
	constexpr float LampReach = 300.0f; // from the central barrier out over each carriageway
	VDS_CORE_API bool HasLamp(float X);

	// Traffic Signs Manual chapter 5: lane lines 15 cm wide, 2 m long with 7 m gaps, and edge lines 20 cm wide.
	constexpr float LaneLineModule = 900.0f;
	constexpr float LaneLineLength = 200.0f;
	constexpr float LaneLineHalfWidth = 7.5f;
	constexpr float EdgeLineHalfWidth = 10.0f;
	constexpr float EdgeLineY = 725.0f; // from the middle of its carriageway
	constexpr float StudSpacing = 1800.0f;

	/** Where each lane line starts, for lines starting from MinX up to MaxX. */
	VDS_CORE_API std::vector<float> LaneLineXs(float MinX, float MaxX);

	enum class StudColour { White, Red, Amber, Green };
	struct Stud
	{
		float X = 0.0f;
		float Y = 0.0f;
		StudColour Colour = StudColour::White;
	};
	/** Reflecting studs: white between lanes, red along the hard shoulder, amber by the central reserve, green across a slip road. */
	VDS_CORE_API std::vector<Stud> PlanStuds(int Layout, float MinX, float MaxX);

	enum class PlantKind { Grass, Weed, Nettle, Shrub };
	constexpr int PlantKinds = 4;
	struct Plant
	{
		float X = 0.0f;
		float Y = 0.0f;
		float Z = 0.0f; // of its base
		float YawDeg = 0.0f;
		float Scale = 1.0f;
		PlantKind Kind = PlantKind::Grass;
		float Rank = 0.0f; // 0 to 1. A lower graphics setting keeps only those ranked below its share.
	};
	// Plants keep this far from barriers, roads and bridges.
	constexpr float PlantClearCm = 60.0f;
	/** The wild growth beside one stretch, the same every time. */
	VDS_CORE_API std::vector<Plant> PlanVerge(int Layout, int Stretch);
	/** The height of the grass at this distance from the middle of the near carriageway. */
	VDS_CORE_API float VergeHeight(float Y);
}
}
