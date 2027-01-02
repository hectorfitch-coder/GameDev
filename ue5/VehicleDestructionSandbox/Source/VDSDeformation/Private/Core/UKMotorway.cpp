#include "Core/UKMotorway.h"
#include "Core/FixedRandom.h"
#include "Core/Scenery.h"

#include <algorithm>
#include <cmath>

namespace VDS
{
namespace UK
{
	namespace
	{
		constexpr float MetresPerMile = 1609.344f;
		constexpr float GrassZ = -4.0f;

		struct JunctionExit
		{
			float Metres; // where its slip road leaves
			bool bNear;
			int Junction;
			const char* Road;
			const char* Place;
			const char* Ahead;
		};
		const JunctionExit Exits[] = {
			{ 3246.0f, true, 9, "A5183", "Redbourn", "The NORTH" },
			{ 6751.0f, true, 10, "A1081", "Luton (South)", "The NORTH" },
			{ 4339.0f, false, 9, "A5183", "St Albans (North)", "LONDON" },
		};

		/** The next exit's signs, if a gantry here is about as far from it as a sign would say. */
		Exit SignAt(float Metres, bool bNear)
		{
			const JunctionExit* Next = nullptr;
			float Left = 0.0f;
			for (const JunctionExit& Candidate : Exits)
			{
				const float Distance = (Candidate.Metres - Metres) * (bNear ? 1.0f : -1.0f);
				if (Candidate.bNear == bNear && Distance >= 0.0f && (!Next || Distance < Left))
				{
					Next = &Candidate;
					Left = Distance;
				}
			}
			if (!Next) return {};

			struct Step { float Miles; const char* Text; };
			const Step Steps[] = { { 0.0f, "" }, { 1.0f / 3.0f, "1/3 m" }, { 0.5f, "1/2 m" }, { 2.0f / 3.0f, "2/3 m" }, { 1.0f, "1 m" } };
			const Step* Nearest = &Steps[0];
			const float Miles = Left / MetresPerMile;
			for (const Step& Option : Steps)
			{
				if (std::fabs(Option.Miles - Miles) < std::fabs(Nearest->Miles - Miles)) Nearest = &Option;
			}
			if (std::fabs(Nearest->Miles - Miles) > 0.1f) return {};
			return { Next->Junction, Next->Road, Next->Place, Nearest->Text, Next->Ahead };
		}

		/** The first multiple of Spacing, plus Offset, from Min on. */
		float FirstFrom(float Min, float Spacing, float Offset)
		{
			return std::ceil((Min - Offset) / Spacing) * Spacing + Offset;
		}

		bool NearBridge(float X, float Clear)
		{
			for (const float Bridge : BridgeXs())
			{
				if (std::fabs(X - Bridge) < BridgeHalfWidth + Clear) return true;
			}
			return false;
		}
	}

	const std::vector<float>& BridgeXs()
	{
		static const std::vector<float> Xs = { RoadX(1220.0f), RoadX(1817.0f), RoadX(3020.0f), RoadX(4380.0f) };
		return Xs;
	}

	bool IsUnderBridge(float X, float Y, float Reach)
	{
		return std::fabs(Y) < EmbankmentTopMaxY + Reach && NearBridge(X, Reach);
	}

	const std::vector<Gantry>& Gantries()
	{
		static const std::vector<Gantry> All = []
		{
			std::vector<Gantry> Result;
			for (const float Metres : { 1573.0f, 2128.0f, 2662.0f, 3197.0f, 3428.0f, 4227.0f, 5076.0f, 5635.0f, 6135.0f, 6634.0f })
			{
				Result.push_back({ RoadX(Metres), true, SignAt(Metres, true) });
			}
			for (const float Metres : { 1493.0f, 2453.0f, 3062.0f, 3612.0f, 4126.0f, 4451.0f, 5301.0f, 6299.0f })
			{
				Result.push_back({ RoadX(Metres), false, SignAt(Metres, false) });
			}
			return Result;
		}();
		return All;
	}

	bool HasLamp(float X)
	{
		if (X < Road::MinX + 500.0f || X > Road::MaxX - 500.0f || NearBridge(X, 100.0f)) return false;
		for (const Gantry& Each : Gantries())
		{
			if (std::fabs(X - Each.X) < 150.0f) return false;
		}
		return true;
	}

	std::vector<float> LaneLineXs(float MinX, float MaxX)
	{
		std::vector<float> Result;
		for (float X = FirstFrom(MinX, LaneLineModule, 0.0f); X < MaxX; X += LaneLineModule)
		{
			Result.push_back(X);
		}
		return Result;
	}

	std::vector<Stud> PlanStuds(int Layout, float MinX, float MaxX)
	{
		// Just outside the edge lines, and in the middle of the gaps between lane lines.
		constexpr float EdgeStudY = EdgeLineY + EdgeLineHalfWidth + 10.0f;
		constexpr float InGap = (LaneLineLength + LaneLineModule) * 0.5f;
		// The slip road's mouth, and the taper that follows it.
		const float MouthHalf = Road::SlipHalfW / std::sin(Road::SlipYawDeg * 3.14159265f / 180.0f);
		const float MouthMin = Road::MergeX - MouthHalf;
		const float MouthMax = Road::MergeX + MouthHalf + 2600.0f;

		std::vector<Stud> Result;
		for (float X = FirstFrom(MinX, StudSpacing, InGap); X < MaxX; X += StudSpacing)
		{
			for (const float Y : { -Road::LaneWidth, 0.0f, Road::LaneWidth })
			{
				Result.push_back({ X, Y, StudColour::White });
				Result.push_back({ X, Road::FarCentreY + Y, StudColour::White });
			}
			Result.push_back({ X, EdgeStudY, StudColour::Amber });
			Result.push_back({ X, Road::FarCentreY - EdgeStudY, StudColour::Amber });
			Result.push_back({ X, Road::FarCentreY + EdgeStudY, StudColour::Red });
			const bool bMouth = Layout == Layouts::SlipRoad && X > MouthMin && X < MouthMax;
			const bool bJunction = Layout == Layouts::TBone && std::fabs(X - Road::SideRoadCentreX) < Road::SideRoadGapHalfW;
			if (!bJunction) Result.push_back({ X, -EdgeStudY, bMouth ? StudColour::Green : StudColour::Red });
		}
		return Result;
	}

	float VergeHeight(float Y)
	{
		const float Out = std::fabs(Y);
		if (Out <= EmbankmentToeY) return GrassZ;
		return EmbankmentTopZ * std::min((Out - EmbankmentToeY) / (EmbankmentTopMinY - EmbankmentToeY), 1.0f);
	}

	std::vector<Plant> PlanVerge(int Layout, int Stretch)
	{
		struct Growth
		{
			PlantKind Kind;
			int PerClump;
			int Clumps;    // on each side of a stretch
			float Spread;  // of a clump along the road; a third of it across
			float InnerOut; // how far behind the barrier the clumps' middles lie
			float OuterOut;
			float MinScale;
			float MaxScale;
		};
		// Long grass crowds the back of the barrier, where mowers can't reach, and thins out over the verge.
		const Growth Growths[] = {
			{ PlantKind::Grass, 14, 260, 500.0f, 60.0f, 260.0f, 0.6f, 1.1f },
			{ PlantKind::Grass, 12, 145, 900.0f, 300.0f, 1300.0f, 0.5f, 1.0f },
			{ PlantKind::Weed, 5, 90, 350.0f, 60.0f, 900.0f, 0.6f, 1.2f },
			{ PlantKind::Nettle, 7, 40, 350.0f, 100.0f, 1300.0f, 0.7f, 1.2f },
			// Bushes on the banks, in runs like an overgrown hedge.
			{ PlantKind::Shrub, 9, 24, 1500.0f, -1.0f, -1.0f, 0.7f, 1.4f },
		};
		constexpr float ShrubMinY = EmbankmentToeY + 300.0f;
		constexpr float ShrubMaxY = EmbankmentTopMaxY - 300.0f;

		const float X0 = Road::MinX + static_cast<float>(Stretch) * Road::StretchLength;
		const float X1 = X0 + Road::StretchLength;
		FixedRandom Random{ 7919u * static_cast<uint32_t>(Stretch + 1) };
		std::vector<Plant> Result;
		for (const Growth& Each : Growths)
		{
			for (const bool bNear : { true, false })
			{
				const float Back = bNear ? Road::HalfW + 2.0f * Road::BarrierHalfW : Road::FarMaxY + 2.0f * Road::BarrierHalfW;
				const bool bShrub = Each.Kind == PlantKind::Shrub;
				const float MinOut = bShrub ? ShrubMinY : Back + PlantClearCm;
				const float MaxOut = bShrub ? ShrubMaxY : EmbankmentToeY;
				for (int Clump = 0; Clump < Each.Clumps; ++Clump)
				{
					const float CentreX = Random.Between(X0, X1);
					const float CentreOut = bShrub ? Random.Between(ShrubMinY, ShrubMaxY) : Back + Random.Between(Each.InnerOut, Each.OuterOut);
					for (int i = 0; i < Each.PerClump; ++i)
					{
						Plant New;
						New.Kind = Each.Kind;
						New.X = CentreX + Random.Between(-0.5f, 0.5f) * Each.Spread;
						const float Out = CentreOut + Random.Between(-0.5f, 0.5f) * Each.Spread / 3.0f;
						New.Y = bNear ? -Out : Out;
						New.Z = VergeHeight(New.Y);
						New.YawDeg = Random.Between(0.0f, 360.0f);
						New.Scale = Random.Between(Each.MinScale, Each.MaxScale);
						New.Rank = Random.Next();
						if (New.X < X0 || New.X >= X1 || Out < MinOut || Out > MaxOut || NearBridge(New.X, PlantClearCm)
							|| !IsClearOfOpenings(Layout, New.X, New.X, New.Y)) continue;
						Result.push_back(New);
					}
				}
			}
		}
		return Result;
	}
}
}
