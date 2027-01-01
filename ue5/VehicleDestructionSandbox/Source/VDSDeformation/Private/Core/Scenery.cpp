#include "Core/Scenery.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace VDS
{
	namespace
	{
		constexpr uint32_t HillSeed = 2031u;

		/** 0 to 1, fixed for each corner of a grid. */
		float CornerNoise(int X, int Y, uint32_t Seed)
		{
			uint32_t Hash = static_cast<uint32_t>(X) * 374761393u + static_cast<uint32_t>(Y) * 668265263u + Seed * 2246822519u;
			Hash = (Hash ^ (Hash >> 13)) * 1274126177u;
			Hash ^= Hash >> 16;
			return static_cast<float>(Hash & 0xFFFFFFu) / 16777215.0f;
		}

		float Ease(float T)
		{
			return T * T * (3.0f - 2.0f * T);
		}

		/** A fixed sequence of numbers from 0 to 1. */
		struct FixedRandom
		{
			uint32_t State;
			float Next()
			{
				State = State * 1664525u + 1013904223u;
				return static_cast<float>(State >> 8) / 16777216.0f;
			}
			float Between(float Min, float Max) { return Min + (Max - Min) * Next(); }
		};

		float SmoothNoise(float X, float Y, uint32_t Seed)
		{
			const float FloorX = std::floor(X);
			const float FloorY = std::floor(Y);
			const int CellX = static_cast<int>(FloorX);
			const int CellY = static_cast<int>(FloorY);
			const float U = Ease(X - FloorX);
			const float V = Ease(Y - FloorY);
			const float Near = CornerNoise(CellX, CellY, Seed) * (1.0f - U) + CornerNoise(CellX + 1, CellY, Seed) * U;
			const float Far = CornerNoise(CellX, CellY + 1, Seed) * (1.0f - U) + CornerNoise(CellX + 1, CellY + 1, Seed) * U;
			return Near * (1.0f - V) + Far * V;
		}
	}

	bool HasCityLamp(float X)
	{
		return X >= Road::CentreMinX && X < Road::CentreMaxX;
	}

	bool HasMotorwayColumn(float X)
	{
		auto NearOne = [X](float Anchor, float Spacing, float Clear)
		{
			return std::fabs(std::remainder(X - Anchor, Spacing)) < Clear;
		};
		// A column would pass through a footbridge deck or a gantry beam.
		return !HasCityLamp(X) && !NearOne(Road::BridgeX, Road::BridgeSpacing, 400.0f) && !NearOne(Road::GantryX, Road::GantrySpacing, 150.0f);
	}

	float HillHeightCm(float X, float Y)
	{
		const float Out = std::fabs(Y) - HillInnerY;
		if (Out <= 0.0f) return 0.0f;
		// The two sides differ.
		const uint32_t Seed = Y < 0.0f ? HillSeed : HillSeed + 7u;
		const float Roll = 0.7f * SmoothNoise(X / 30000.0f, Y / 20000.0f, Seed) + 0.3f * SmoothNoise(X / 11000.0f, Y / 11000.0f, Seed + 1u);
		const float Crest = HillMinCrestCm + (HillMaxCrestCm - HillMinCrestCm) * Roll;
		return Ease(std::min(Out / HillRiseCm, 1.0f)) * Crest;
	}

	std::vector<SceneryTree> PlanTrees()
	{
		// Each band is cut into as many lengths as it has clumps, with one clump somewhere in each, which leaves gaps.
		struct Band
		{
			bool bOnHill;
			int Trees;  // on each side
			int Clumps; // on each side
			float HalfAlong;
		};
		constexpr Band Bands[] = { { false, 200, 30, 3000.0f }, { true, 400, 40, 3500.0f } };
		constexpr float SinkCm = 20.0f;
		const float Start = Road::MinX + 1000.0f;
		const float Length = Road::MaxX - Road::MinX - 2000.0f;

		std::vector<SceneryTree> Out;
		Out.reserve(TreeCount);
		FixedRandom Random{ 77031u };
		for (const Band& In : Bands)
		{
			for (const float Side : { -1.0f, 1.0f })
			{
				const float Cell = Length / static_cast<float>(In.Clumps);
				for (int Clump = 0; Clump < In.Clumps; ++Clump)
				{
					const float CentreX = Start + Cell * (static_cast<float>(Clump) + Random.Between(0.2f, 0.8f));
					const float CentreY = In.bOnHill ? HillInnerY + Random.Between(3000.0f, 8000.0f)
						: Random.Between(EmbankmentTopMinY + 300.0f, EmbankmentTopMaxY - 300.0f);
					const float HalfAcross = In.bOnHill ? 2500.0f : 200.0f;
					const int Main = static_cast<int>(Random.Next() * TreeKinds) % TreeKinds;
					const int InClump = In.Trees / In.Clumps + (Clump < In.Trees % In.Clumps ? 1 : 0);
					for (int i = 0; i < InClump; ++i)
					{
						SceneryTree Tree;
						Tree.X = std::clamp(CentreX + Random.Between(-In.HalfAlong, In.HalfAlong), Start, Start + Length);
						Tree.Y = Side * (CentreY + Random.Between(-HalfAcross, HalfAcross));
						Tree.Z = (In.bOnHill ? HillSurfaceCm(Tree.X, Tree.Y) : EmbankmentTopZ) - SinkCm;
						Tree.YawDeg = Random.Between(0.0f, 360.0f);
						Tree.Scale = Random.Between(0.8f, 1.25f);
						// Mostly one kind to a clump.
						Tree.Kind = Random.Next() < 0.75f ? Main : static_cast<int>(Random.Next() * TreeKinds) % TreeKinds;
						Out.push_back(Tree);
					}
				}
			}
		}
		return Out;
	}

	float HillSurfaceCm(float X, float Y)
	{
		// The grid runs from the near end of the road along X, and from the inner edge out on each side.
		const float GridX = (X - Road::MinX) / HillCellCm;
		const float GridY = (std::fabs(Y) - HillInnerY) / HillCellCm;
		if (GridY <= 0.0f) return 0.0f;
		const float Side = Y < 0.0f ? -1.0f : 1.0f;
		const float X0 = Road::MinX + std::floor(GridX) * HillCellCm;
		const float In = HillInnerY + std::floor(GridY) * HillCellCm;
		// Corners in order of rising X and Y, as the mesh has them.
		const float Y0 = Side > 0.0f ? In : -(In + HillCellCm);
		const float U = (X - X0) / HillCellCm;
		const float V = (Y - Y0) / HillCellCm;
		const float A = HillHeightCm(X0, Y0);
		const float B = HillHeightCm(X0 + HillCellCm, Y0);
		const float C = HillHeightCm(X0 + HillCellCm, Y0 + HillCellCm);
		const float D = HillHeightCm(X0, Y0 + HillCellCm);
		return U >= V ? A + U * (B - A) + V * (C - B) : A + V * (D - A) + U * (C - D);
	}
}
