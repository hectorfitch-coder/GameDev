// How far off the parts of the city towers are still worth drawing. Centimetres.
#pragma once

#include <algorithm>
#include <cmath>

namespace VDS
{
	/** A part this many radii away is about 5 pixels across at 1280 wide with a 90 degree view. */
	constexpr float CityDrawDistancePerRadius = 255.0f;
	constexpr float CityMinDrawDistanceCm = 12000.0f;
	/** Where the walls stop, whatever the size of their parts. */
	constexpr float CityMaxDrawDistanceCm = 50000.0f;

	/** A tower of more pieces than this is left out of the cheap city. */
	constexpr int CityMaxTowerInstances = 6000;

	constexpr bool CityUsesTower(int Instances)
	{
		return Instances <= CityMaxTowerInstances;
	}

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

	/** A component holding more than this share of its tower's surface is taken to be wall. */
	constexpr float CityWallShare = 0.08f;

	/** The component with the most surface is wall too, so that every tower has one. */
	constexpr bool CityIsWall(float Surface, float LargestSurface, float TotalSurface)
	{
		return Surface > 0.0f && (Surface >= LargestSurface || Surface > TotalSurface * CityWallShare);
	}

	/**
	 * A wall component is dropped as a whole, this far from the middle of its bounds. CentreOffsetCm is how far that
	 * is from the middle of the box, so that the box, which starts by its own middle, is always there by then.
	 */
	constexpr float CityWallDrawDistanceCm(float CentreOffsetCm)
	{
		return CityMaxDrawDistanceCm + CentreOffsetCm;
	}

	/** Far enough that no one piece of a wall is dropped before its component is. */
	constexpr float CityWallPieceDrawDistanceCm(float CentreOffsetCm, float BoundsRadiusCm)
	{
		return CityWallDrawDistanceCm(CentreOffsetCm) + BoundsRadiusCm;
	}

	/** Where a tower's plain box takes over: a little before its walls stop, so that there is no hole. */
	constexpr float CityBoxStartCm(float WallDrawDistanceCm)
	{
		return WallDrawDistanceCm * 0.95f;
	}

	/**
	 * The minimum draw distance that starts a box StartCm from its middle. The engine measures to the far edge of the
	 * bounding sphere, and multiplies this limit too by r.ViewDistanceScale.
	 */
	constexpr float CityBoxMinDrawCm(float StartCm, float BoundsRadiusCm, float ViewDistanceScale)
	{
		return StartCm > 0.0f ? CityUnscaledCm(StartCm + BoundsRadiusCm, ViewDistanceScale) : 0.0f;
	}

	/**
	 * The tower windows' Exposure for lights this many times as bright. It is taken to be in photographic stops, where
	 * each one doubles the brightness, because the material's own default is below zero.
	 */
	inline float CityWindowExposure(float OriginalStops, float Brightness)
	{
		return OriginalStops + std::log2(std::max(Brightness, 0.0001f));
	}
}
