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

	/** The shape of the land: zero up to the inner edge, rising to a rolling crest. */
	VDS_CORE_API float HillHeightCm(float X, float Y);
	/** The height of the surface as drawn, flat between the corners of its triangles. */
	VDS_CORE_API float HillSurfaceCm(float X, float Y);
}
