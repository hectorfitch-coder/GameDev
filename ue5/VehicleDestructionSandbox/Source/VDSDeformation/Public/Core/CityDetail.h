// How far off the parts of the city towers are still worth drawing. Centimetres.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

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

	/** The same limit as the engine measures it for a whole component: to the near edge of its bounding sphere. */
	constexpr float CityWallComponentLimitCm(float CentreOffsetCm, float BoundsRadiusCm)
	{
		return std::max(CityWallDrawDistanceCm(CentreOffsetCm) - BoundsRadiusCm, 100.0f);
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

	/** The space one piece of a tower takes up. Y runs away from the road. */
	struct CityPiece
	{
		float MinX = 0.0f, MaxX = 0.0f;
		float MinY = 0.0f, MaxY = 0.0f;
		float MinZ = 0.0f, MaxZ = 0.0f;
		bool bSquare = true; // not turned from the line of the road
	};

	/**
	 * Which pieces make up a tower's back wall: nobody on the road can see those. A back wall piece is flat to the
	 * road and under 1 m deep, so no slanting wall or corner, has nothing of the kind behind it, and everywhere has another at least 4 m in front of it.
	 */
	inline std::vector<bool> FindCityBackWall(const std::vector<CityPiece>& Pieces)
	{
		static constexpr float CellCm = 200.0f;
		static constexpr float SameWallCm = 150.0f;
		static constexpr float DepthCm = 400.0f;
		struct Column { float Nearest; float Farthest; };
		std::unordered_map<std::int64_t, Column> Columns;

		const auto IsFlat = [](const CityPiece& P)
		{
			const float Deep = P.MaxY - P.MinY;
			return P.bSquare && Deep <= 100.0f && P.MaxX - P.MinX >= Deep * 2.0f && P.MaxZ - P.MinZ >= Deep / 1.5f;
		};
		// Calls Each for the columns a piece covers, until it returns false.
		const auto ForColumns = [](const CityPiece& P, auto&& Each)
		{
			const int X0 = static_cast<int>(std::floor(P.MinX / CellCm + 0.25f));
			const int X1 = std::max(X0, static_cast<int>(std::ceil(P.MaxX / CellCm - 0.25f)) - 1);
			const int Z0 = static_cast<int>(std::floor(P.MinZ / CellCm + 0.25f));
			const int Z1 = std::max(Z0, static_cast<int>(std::ceil(P.MaxZ / CellCm - 0.25f)) - 1);
			for (int X = X0; X <= X1; ++X)
			{
				for (int Z = Z0; Z <= Z1; ++Z)
				{
					if (!Each(static_cast<std::int64_t>(X) * 1000000 + Z)) return false;
				}
			}
			return true;
		};

		for (const CityPiece& P : Pieces)
		{
			if (!IsFlat(P)) continue;
			const float Y = (P.MinY + P.MaxY) * 0.5f;
			ForColumns(P, [&Columns, Y](std::int64_t Key)
			{
				const auto Found = Columns.emplace(Key, Column{ Y, Y }).first;
				Found->second.Nearest = std::min(Found->second.Nearest, Y);
				Found->second.Farthest = std::max(Found->second.Farthest, Y);
				return true;
			});
		}
		std::vector<bool> Out(Pieces.size(), false);
		for (std::size_t i = 0; i < Pieces.size(); ++i)
		{
			if (!IsFlat(Pieces[i])) continue;
			const float Y = (Pieces[i].MinY + Pieces[i].MaxY) * 0.5f;
			Out[i] = ForColumns(Pieces[i], [&Columns, Y](std::int64_t Key)
			{
				const Column& At = Columns.find(Key)->second;
				return Y >= At.Farthest - SameWallCm && At.Nearest <= Y - DepthCm;
			});
		}
		return Out;
	}

	/** Boxes to cast a tower's shadow: one for each of a few layers of its height, as wide and deep as the tower is there at its narrowest. */
	inline std::vector<CityPiece> MakeCityShadowBoxes(const std::vector<CityPiece>& Pieces)
	{
		static constexpr int Layers = 6;
		std::vector<CityPiece> Out;
		float Bottom = 0.0f;
		float Top = 0.0f;
		bool bAny = false;
		for (const CityPiece& P : Pieces)
		{
			if (P.MaxZ <= P.MinZ) continue;
			Bottom = bAny ? std::min(Bottom, P.MinZ) : P.MinZ;
			Top = bAny ? std::max(Top, P.MaxZ) : P.MaxZ;
			bAny = true;
		}
		const float Step = (Top - Bottom) / Layers;
		for (int Layer = 0; bAny && Layer < Layers; ++Layer)
		{
			CityPiece Box;
			Box.MinZ = Bottom + Step * Layer;
			Box.MaxZ = Box.MinZ + Step;
			// The narrowest of several heights, so that no box stands out round walls that step in, or for a cornice.
			bool bFound = false;
			for (const float At : { 0.1f, 0.3f, 0.5f, 0.7f, 0.9f })
			{
				const float Height = Box.MinZ + Step * At;
				CityPiece Slice;
				bool bHit = false;
				for (const CityPiece& P : Pieces)
				{
					if (P.MaxZ <= P.MinZ || P.MinZ > Height || P.MaxZ < Height) continue;
					Slice.MinX = bHit ? std::min(Slice.MinX, P.MinX) : P.MinX;
					Slice.MaxX = bHit ? std::max(Slice.MaxX, P.MaxX) : P.MaxX;
					Slice.MinY = bHit ? std::min(Slice.MinY, P.MinY) : P.MinY;
					Slice.MaxY = bHit ? std::max(Slice.MaxY, P.MaxY) : P.MaxY;
					bHit = true;
				}
				if (!bHit) continue;
				Box.MinX = bFound ? std::max(Box.MinX, Slice.MinX) : Slice.MinX;
				Box.MaxX = bFound ? std::min(Box.MaxX, Slice.MaxX) : Slice.MaxX;
				Box.MinY = bFound ? std::max(Box.MinY, Slice.MinY) : Slice.MinY;
				Box.MaxY = bFound ? std::min(Box.MaxY, Slice.MaxY) : Slice.MaxY;
				bFound = true;
			}
			if (bFound && Box.MaxX > Box.MinX && Box.MaxY > Box.MinY) Out.push_back(Box);
		}
		return Out;
	}
}
