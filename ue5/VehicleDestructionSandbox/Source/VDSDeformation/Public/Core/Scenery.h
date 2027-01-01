// The country beside the road: hills, lamp columns and trees. Centimetres, with the road surface at Z = 0.
#pragma once

#include "TrafficLayout.h"
#include <vector>

namespace VDS
{
	// The banks that close in both sides of the road rise from their toes to flat tops.
	constexpr float EmbankmentToeY = 4500.0f;
	constexpr float EmbankmentTopMinY = 5600.0f;
	constexpr float EmbankmentTopMaxY = 6600.0f;
	constexpr float EmbankmentTopZ = 450.0f;

	// Low hills along both sides, mirrored about Y = 0, beginning beyond the towers.
	constexpr float HillInnerY = 24000.0f;
	constexpr float HillRiseCm = 16000.0f;  // from the inner edge to the crest
	constexpr float HillOuterY = 64000.0f;
	constexpr float HillCellCm = 4000.0f;   // the drawn mesh's squares
	constexpr float HillMinCrestCm = 1500.0f;
	constexpr float HillMaxCrestCm = 6000.0f;
	constexpr float HillPastEndCm = 24000.0f; // past each end of the road, as the grass goes

	// Plain motorway columns, instead of the ornate city lamps, away from the towers. Their lamps are about as high as
	// the lights that UpdateRoadLights moves from column to column, which share their places along the road.
	constexpr float ColumnLampZ = 820.0f;

	/** The ornate lamps stand only along the original stretch, where the city is. */
	VDS_CORE_API bool HasCityLamp(float X);
	/** Whether a plain column can stand at X: out of the city and clear of footbridges and gantries. */
	VDS_CORE_API bool HasMotorwayColumn(float X);

	constexpr int TreeKinds = 3;
	constexpr int TreeCount = 1200;
	/** The furthest a tree of any size is allowed for to reach from its trunk. */
	constexpr float TreeMaxReachCm = 900.0f;

	struct SceneryTree
	{
		float X = 0.0f;
		float Y = 0.0f;
		float Z = 0.0f; // of its base
		float YawDeg = 0.0f;
		float Scale = 1.0f;
		int Kind = 0;
	};

	/** Clumps of trees on the embankment tops and the lower slopes of the hills, the same every time. */
	VDS_CORE_API std::vector<SceneryTree> PlanTrees();

	/** The shape of the land: zero up to the inner edge, rising to a rolling crest. */
	VDS_CORE_API float HillHeightCm(float X, float Y);
	/** The height of the surface as drawn, flat between the corners of its triangles. */
	VDS_CORE_API float HillSurfaceCm(float X, float Y);
}
