// The country beside the road: hills, lamp columns and trees. Centimetres, with the road surface at Z = 0.
#pragma once

#include "TrafficLayout.h"

namespace VDS
{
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

	/** The shape of the land: zero up to the inner edge, rising to a rolling crest. */
	VDS_CORE_API float HillHeightCm(float X, float Y);
	/** The height of the surface as drawn, flat between the corners of its triangles. */
	VDS_CORE_API float HillSurfaceCm(float X, float Y);
}
