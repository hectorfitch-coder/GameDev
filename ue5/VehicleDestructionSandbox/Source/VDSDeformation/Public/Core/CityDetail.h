// How far off the parts of the city towers are still worth drawing. Centimetres.
#pragma once

#include <algorithm>

namespace VDS
{
	/** A part this many radii away is about 3 pixels across at 1280 wide with a 90 degree view. */
	constexpr float CityDrawDistancePerRadius = 425.0f;
	constexpr float CityMinDrawDistanceCm = 15000.0f;
	constexpr float CityMaxDrawDistanceCm = 90000.0f;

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

	/** Where a tower's plain box takes over: a little before its walls stop, so that there is no hole. */
	constexpr float CityBoxStartCm(float WallDrawDistanceCm)
	{
		return WallDrawDistanceCm * 0.95f;
	}
}
