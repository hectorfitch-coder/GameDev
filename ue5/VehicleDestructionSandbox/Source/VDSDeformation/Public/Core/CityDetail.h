// How far off the parts of the city towers are still worth drawing. Centimetres.
#pragma once

#include <algorithm>

namespace VDS
{
	/** A part this many radii away is about 5 pixels across at 1280 wide with a 90 degree view. */
	constexpr float CityDrawDistancePerRadius = 255.0f;
	constexpr float CityMinDrawDistanceCm = 12000.0f;
	/** Where the walls stop, whatever the size of their parts. */
	constexpr float CityMaxDrawDistanceCm = 50000.0f;

	/** The distance past which a part is not drawn, from the radius of its bounding sphere as scaled. */
	constexpr float CityDrawDistanceCm(float RadiusCm)
	{
		return std::clamp(RadiusCm * CityDrawDistancePerRadius, CityMinDrawDistanceCm, CityMaxDrawDistanceCm);
	}

	/**
	 * The distance past which a whole component of parts is not looked at. It is measured from the middle of its
	 * bounds, so its nearest parts are closer than that by the radius.
	 */
	constexpr float CityComponentDrawDistanceCm(float PartDrawDistanceCm, float BoundsRadiusCm)
	{
		return PartDrawDistanceCm + BoundsRadiusCm;
	}

	/**
	 * What to give the engine so that it culls at CullCm: it multiplies maximum draw distances by r.ViewDistanceScale.
	 */
	constexpr float CityUnscaledCm(float CullCm, float ViewDistanceScale)
	{
		return CullCm / std::max(ViewDistanceScale, 0.05f);
	}

	/** Where a tower's plain box takes over: a little before its walls stop, so that there is no hole. */
	constexpr float CityBoxStartCm(float WallDrawDistanceCm)
	{
		return WallDrawDistanceCm * 0.95f;
	}
}
