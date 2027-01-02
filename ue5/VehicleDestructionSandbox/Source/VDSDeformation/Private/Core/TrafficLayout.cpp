#include "Core/TrafficLayout.h"

#include <algorithm>
#include <cmath>

namespace VDS
{
	namespace
	{
		constexpr float LayoutDegToRad = 3.14159265f / 180.0f;
		constexpr float LaneClearGapCm = 150.0f;
		// The jackknifed lorries leave the oncoming lane 3 to its traffic.
		constexpr float JackknifeMinY = -Road::HalfW + 10.0f;
		constexpr float JackknifeMaxY = 385.0f;
		constexpr float RoadEndClearCm = 2000.0f;
		constexpr float LoopMinXStandard = -8000.0f;
		constexpr float LoopMinEndX = 16000.0f; // past the junction and the Roadblock line

		bool IsJunction(int Layout)
		{
			return Layout == Layouts::TBone || Layout == Layouts::SlipRoad;
		}

		bool IsSideways(float YawDeg)
		{
			return std::fabs(std::sin(YawDeg * LayoutDegToRad)) > 0.7f;
		}

		/** Half size along world X and Y of the turned outline. */
		Size2 WorldHalf(float YawDeg, const Size2& Half)
		{
			const float C = std::fabs(std::cos(YawDeg * LayoutDegToRad));
			const float S = std::fabs(std::sin(YawDeg * LayoutDegToRad));
			return { Half.X * C + Half.Y * S, Half.X * S + Half.Y * C };
		}

		float AngleBetween(float A, float B)
		{
			const float Delta = std::fmod(std::fabs(A - B), 360.0f);
			return Delta > 180.0f ? 360.0f - Delta : Delta;
		}

		bool IsOncomingYaw(float YawDeg)
		{
			return std::cos(YawDeg * LayoutDegToRad) < 0.0f;
		}

		/** True when moving traffic would reach something at X, Y with this half width. */
		bool IsAhead(const LayoutVehicle& Mover, const Size2& MoverHalf, float X, float Y, float HalfY, float Margin)
		{
			if (std::fabs(Y - Mover.Y) >= MoverHalf.Y + HalfY + Margin) return false;
			return IsOncomingYaw(Mover.YawDeg) ? X < Mover.X : X > Mover.X;
		}
	}

	LayoutSettings GetStandardSettings(int Layout)
	{
		switch (Layout)
		{
		case Layouts::Pileup:   return { 70.0f, 14 };
		case Layouts::Gridlock: return { 45.0f, 29 };
		case Layouts::HeadOn:   return { 95.0f, 39 };
		case Layouts::Convoy:   return { 95.0f, 54 };
		case Layouts::Stress:   return { 90.0f, 99 };
		default:                return { 70.0f, 24 };
		}
	}

	LayoutSettings MergeChangedSettings(const LayoutSettings& Saved, const LayoutSettings& Before, const LayoutSettings& After)
	{
		LayoutSettings Out = Saved;
		if (After.SpeedKmh != Before.SpeedKmh) Out.SpeedKmh = After.SpeedKmh;
		if (After.Vehicles != Before.Vehicles) Out.Vehicles = After.Vehicles;
		return Out;
	}

	int ClampVehicleCount(int Count)
	{
		return std::clamp(Count, MinTrafficVehicles, MaxTrafficVehicles);
	}

	float ClampTrafficSpeed(float SpeedKmh)
	{
		return std::clamp(SpeedKmh, MinTrafficSpeedKmh, MaxTrafficSpeedKmh);
	}

	int StepVehicleCount(int Layout, int Count, int Direction)
	{
		const int Standard = GetStandardSettings(Layout).Vehicles;
		Count = ClampVehicleCount(Count);
		if (Direction > 0)
		{
			const int Next = (Count / 5 + 1) * 5;
			return ClampVehicleCount(Standard > Count && Standard < Next ? Standard : Next);
		}
		if (Direction < 0)
		{
			const int Next = (Count - 1) / 5 * 5;
			return ClampVehicleCount(Standard < Count && Standard > Next ? Standard : Next);
		}
		return Count;
	}

	float StepTrafficSpeed(float SpeedKmh, int Direction)
	{
		const float Steps = SpeedKmh / TrafficSpeedStepKmh;
		if (Direction > 0) return ClampTrafficSpeed((std::floor(Steps + 0.001f) + 1.0f) * TrafficSpeedStepKmh);
		if (Direction < 0) return ClampTrafficSpeed((std::ceil(Steps - 0.001f) - 1.0f) * TrafficSpeedStepKmh);
		return ClampTrafficSpeed(SpeedKmh);
	}

	LayoutSettings GetChosenSettings(int Layout, int Amount, int Speed)
	{
		static const float Amounts[4] = { 0.5f, 1.0f, 1.5f, 2.5f };
		static const float Speeds[3] = { 0.6f, 1.0f, 1.5f };
		const LayoutSettings Standard = GetStandardSettings(Layout);
		LayoutSettings Out;
		Out.Vehicles = ClampVehicleCount(static_cast<int>(std::lround(Standard.Vehicles * Amounts[std::clamp(Amount, 0, 3)])));
		Out.SpeedKmh = ClampTrafficSpeed(std::round(Standard.SpeedKmh * Speeds[std::clamp(Speed, 0, 2)] / TrafficSpeedStepKmh) * TrafficSpeedStepKmh);
		return Out;
	}

	int NearestAmount(int Layout, int Vehicles)
	{
		int Best = 1;
		for (int i = 0; i < 4; ++i)
		{
			if (std::abs(GetChosenSettings(Layout, i, 1).Vehicles - Vehicles) < std::abs(GetChosenSettings(Layout, Best, 1).Vehicles - Vehicles)) Best = i;
		}
		return Best;
	}

	int NearestSpeed(int Layout, float SpeedKmh)
	{
		int Best = 1;
		for (int i = 0; i < 3; ++i)
		{
			if (std::fabs(GetChosenSettings(Layout, 1, i).SpeedKmh - SpeedKmh) < std::fabs(GetChosenSettings(Layout, 1, Best).SpeedKmh - SpeedKmh)) Best = i;
		}
		return Best;
	}

	float SpacingStretch(int Layout, float SpeedKmh)
	{
		return std::max(1.0f, SpeedKmh / GetStandardSettings(Layout).SpeedKmh);
	}

	int NearLaneIndex(float Y)
	{
		return std::clamp(static_cast<int>(std::floor((Y - Road::LaneY[0]) / Road::LaneWidth + 0.5f)), 0, 3);
	}

	float LaneHeadingDeg(int Layout, int Lane)
	{
		const bool bContraflow = Layout == Layouts::HeadOn || Layout == Layouts::Stress;
		if ((bContraflow && Lane >= 2) || (Layout == Layouts::Convoy && Lane == 3)) return 180.0f;
		return 0.0f;
	}

	float TrafficHeadingDeg(int Layout, float X, float Y)
	{
		(void)X; // the road is straight
		if (Y > Road::CentralBarrierY) return 180.0f;
		if (Y < -Road::HalfW && Layout == Layouts::TBone) return 90.0f;
		if (Y < -Road::HalfW && Layout == Layouts::SlipRoad) return Road::SlipYawDeg;
		return LaneHeadingDeg(Layout, NearLaneIndex(Y));
	}

	namespace
	{
		constexpr float EndStopCm = 500.0f;    // the first stops with its front this far short of the end
		constexpr float QueueGapCm = 200.0f;
		constexpr float ResumeRoomCm = 1000.0f;
		// A held vehicle brakes on all four wheels, losing speed at this many times its speed each second, whatever its weight.
		constexpr float BrakeRatePerSec = 3.5f;
		// One below this share of its speed is still pulling off or slowing, so those behind watch their gap to it.
		constexpr float SlowShare = 0.8f;
		constexpr float ClosingGapCm = 100.0f;
		constexpr float PullAwayMps2 = 3.0f; // about what the traffic manages

		/** How far a vehicle goes once held. */
		float StoppingCm(float SpeedMps)
		{
			return SpeedMps * 100.0f / BrakeRatePerSec;
		}

		/** Room to stop in, allowing for being looked at only four times a second. */
		float BrakingRoomCm(float SpeedMps)
		{
			return StoppingCm(SpeedMps) + SpeedMps * 100.0f * 0.25f;
		}

		/** As far from the end as one can be and still be slow on the end's account. */
		float SlowZoneCm(float CruiseMps)
		{
			return EndZoneCm + CruiseMps * CruiseMps / (2.0f * PullAwayMps2) * 100.0f;
		}
	}

	std::vector<bool> PlanEndQueue(const std::vector<EndQueueVehicle>& Lane)
	{
		std::vector<size_t> Order(Lane.size());
		for (size_t i = 0; i < Order.size(); ++i) Order[i] = i;
		std::sort(Order.begin(), Order.end(), [&Lane](size_t A, size_t B) { return Lane[A].ToEndCm < Lane[B].ToEndCm; });

		std::vector<bool> Hold(Lane.size(), false);
		float Clear = EndStopCm; // nothing may come to rest nearer the end than this
		const EndQueueVehicle* Ahead = nullptr;
		// A queue can stand further back than one vehicle takes to get up to speed: allow the length of the whole lane's.
		float QueueRoom = 0.0f;
		for (const EndQueueVehicle& V : Lane) QueueRoom += 2.0f * V.HalfLengthCm + QueueGapCm;
		for (const size_t i : Order)
		{
			const EndQueueVehicle& V = Lane[i];
			const float Room = V.ToEndCm - (Clear + V.HalfLengthCm);
			// One already held goes on again only once it has room to get up to speed and stop.
			Hold[i] = V.bHeld ? Room <= BrakingRoomCm(V.CruiseMps) + ResumeRoomCm : Room <= BrakingRoomCm(V.SpeedMps);
			// Near the end, also brake for one ahead that is slow, however much room the end leaves. Further off, traffic is
			// left to run into what has stopped.
			if (Ahead && Ahead->ToEndCm <= SlowZoneCm(Ahead->CruiseMps) + QueueRoom
				&& Ahead->SpeedMps < Ahead->CruiseMps * SlowShare && V.SpeedMps > Ahead->SpeedMps)
			{
				const float Gap = V.ToEndCm - V.HalfLengthCm - (Ahead->ToEndCm + Ahead->HalfLengthCm);
				Hold[i] = Hold[i] || Gap <= BrakingRoomCm(V.SpeedMps - Ahead->SpeedMps) + ClosingGapCm;
			}
			Ahead = &V;
			if (!Hold[i]) continue;
			Clear = std::max(Clear, V.ToEndCm - StoppingCm(V.SpeedMps) + V.HalfLengthCm + QueueGapCm);
		}
		return Hold;
	}

	bool IsClearOfOpenings(int Layout, float X0, float X1, float Y)
	{
		if (Y > 0.0f) return true;
		float Min = 0.0f;
		float Max = 0.0f;
		float Spare = Road::PersonOpeningSpareCm; // along the road
		if (Layout == Layouts::TBone)
		{
			Min = Road::SideRoadCentreX - Road::SideRoadGapHalfW;
			Max = Road::SideRoadCentreX + Road::SideRoadGapHalfW;
		}
		else if (Layout == Layouts::SlipRoad)
		{
			// The slip road comes in at a slant, so where it crosses depends on how far out this is.
			const float Angle = Road::SlipYawDeg * 3.14159265f / 180.0f;
			const float Centre = Road::MergeX - std::max(0.0f, -Y - Road::HalfW) / std::tan(Angle);
			Min = Centre - Road::SlipHalfW / std::sin(Angle);
			Max = Centre + Road::SlipHalfW / std::sin(Angle);
			Spare /= std::sin(Angle); // so that it is the full distance at right angles to the slip road
		}
		else
		{
			return true;
		}
		return std::max(X0, X1) < Min - Spare || std::min(X0, X1) > Max + Spare;
	}

	Size2 GetPropHalfSize(LayoutPropType Type)
	{
		return Type == LayoutPropType::Ramp ? Size2{ 370.0f, 220.0f }
			: Type == LayoutPropType::Blockade ? Size2{ 60.0f, 210.0f }
			: Size2{ 95.0f, 95.0f };
	}

	LayoutVehicle GetHeroStart(int Layout)
	{
		LayoutVehicle Hero;
		Hero.bPlayer = true;
		if (Layout == Layouts::TBone)
		{
			Hero.X = Road::TBoneHeroX;
			Hero.Y = Road::TBoneHeroY;
			Hero.YawDeg = 90.0f;
		}
		else if (Layout == Layouts::SlipRoad)
		{
			const float Angle = Road::SlipYawDeg * LayoutDegToRad;
			Hero.X = Road::MergeX - Road::SlipRunUp * std::cos(Angle);
			Hero.Y = -Road::HalfW - Road::SlipRunUp * std::sin(Angle);
			Hero.YawDeg = Road::SlipYawDeg;
		}
		else
		{
			Hero.Y = Road::LaneY[1];
		}
		return Hero;
	}

	OrientedBox MakeRoadBox(const LayoutBox& Box)
	{
		const float C = std::cos(Box.YawDeg * LayoutDegToRad);
		const float S = std::sin(Box.YawDeg * LayoutDegToRad);
		OrientedBox Out;
		Out.Centre = Vec3(Box.X, Box.Y, 0.0f);
		Out.Axis[0] = Vec3(C, S, 0.0f);
		Out.Axis[1] = Vec3(-S, C, 0.0f);
		Out.Axis[2] = Vec3(0.0f, 0.0f, 1.0f);
		Out.Half = Vec3(Box.Half.X, Box.Half.Y, 100.0f);
		return Out;
	}

	bool BoxesTouch(const LayoutBox& A, const LayoutBox& B, float Gap)
	{
		return BoxesWithin(MakeRoadBox(A), MakeRoadBox(B), Gap);
	}

	bool GetContraflowDivider(int Layout, float& OutY)
	{
		for (int Lane = 1; Lane < 4; ++Lane)
		{
			if (LaneHeadingDeg(Layout, Lane) != LaneHeadingDeg(Layout, 0))
			{
				OutY = Road::LaneY[Lane] - Road::LaneWidth * 0.5f;
				return true;
			}
		}
		return false;
	}

	void MoveOntoRoad(int Layout, LayoutBox& Box)
	{
		// Half extent of the box along a direction.
		auto Extent = [&Box](float AlongDeg)
		{
			const float Angle = (Box.YawDeg - AlongDeg) * LayoutDegToRad;
			return Box.Half.X * std::fabs(std::cos(Angle)) + Box.Half.Y * std::fabs(std::sin(Angle));
		};
		auto Fit = [](float Value, float Min, float Max)
		{
			return Min > Max ? (Min + Max) * 0.5f : std::clamp(Value, Min, Max);
		};

		float BestX = 0.0f, BestY = 0.0f, Best = -1.0f;
		auto Offer = [&](float X, float Y)
		{
			const float Moved = std::hypot(X - Box.X, Y - Box.Y);
			if (Best < 0.0f || Moved < Best)
			{
				Best = Moved;
				BestX = X;
				BestY = Y;
			}
		};

		const float EndExtent = Extent(0.0f);
		const float SideExtent = Extent(90.0f);
		const float EndDepth = 2.0f * Road::BarrierHalfW;
		const float RoadX = Fit(Box.X, Road::MinX + EndDepth + EndExtent, Road::MaxX - EndDepth - EndExtent);
		Offer(RoadX, Fit(Box.Y, -Road::HalfW + SideExtent, Road::HalfW - SideExtent));
		Offer(RoadX, Fit(Box.Y, Road::FarMinY + SideExtent, Road::FarMaxY - SideExtent));
		if (Layout == Layouts::TBone)
		{
			Offer(Fit(Box.X, Road::SideRoadCentreX - Road::SideRoadHalfW + EndExtent, Road::SideRoadCentreX + Road::SideRoadHalfW - EndExtent),
				Fit(Box.Y, Road::SideRoadEndY + SideExtent, -Road::HalfW));
		}
		else if (Layout == Layouts::SlipRoad)
		{
			// Along and across the slip road's centreline, measured from where it meets the highway.
			const float C = std::cos(Road::SlipYawDeg * LayoutDegToRad);
			const float S = std::sin(Road::SlipYawDeg * LayoutDegToRad);
			const float Length = (-Road::HalfW - Road::SideRoadEndY) / S;
			const float Along = Fit((Box.X - Road::MergeX) * C + (Box.Y + Road::HalfW) * S, -Length + Extent(Road::SlipYawDeg), 0.0f);
			const float Across = Fit((Box.Y + Road::HalfW) * C - (Box.X - Road::MergeX) * S,
				-Road::SlipHalfW + Extent(Road::SlipYawDeg + 90.0f), Road::SlipHalfW - Extent(Road::SlipYawDeg + 90.0f));
			Offer(Road::MergeX + Along * C - Across * S, -Road::HalfW + Along * S + Across * C);
		}
		Box.X = BestX;
		Box.Y = BestY;
	}

	void FitPlacement(int Layout, float TurnDeg, LayoutBox& Box)
	{
		const float AimX = Box.X;
		const float AimY = Box.Y;
		Box.YawDeg = TurnDeg;
		MoveOntoRoad(Layout, Box);
		auto HeadingHere = [&]() { return std::remainder(TrafficHeadingDeg(Layout, Box.X, Box.Y) + TurnDeg, 360.0f); };
		// The heading is that of the road the object ends up on; turning it changes how it fits, so fit it again.
		for (int Pass = 0; Pass < 2; ++Pass)
		{
			Box.YawDeg = HeadingHere();
			Box.X = AimX;
			Box.Y = AimY;
			MoveOntoRoad(Layout, Box);
		}
		// Fitting from the aim can still end on another road. Settle from the place reached.
		for (int Pass = 0; Pass < 4 && AngleBetween(Box.YawDeg, HeadingHere()) > 0.5f; ++Pass)
		{
			Box.YawDeg = HeadingHere();
			MoveOntoRoad(Layout, Box);
		}
	}

	void MoveClear(int Layout, LayoutBox& Box, const std::vector<LayoutBox>& Others)
	{
		auto IsClear = [&Others](const LayoutBox& At)
		{
			return std::none_of(Others.begin(), Others.end(), [&At](const LayoutBox& Other) { return BoxesTouch(At, Other, 10.0f); });
		};
		if (IsClear(Box)) return;

		const float C = std::cos(Box.YawDeg * LayoutDegToRad);
		const float S = std::sin(Box.YawDeg * LayoutDegToRad);
		for (int Step = 1; Step <= 120; ++Step)
		{
			// Backwards first.
			for (const float Way : { -25.0f, 25.0f })
			{
				LayoutBox At = Box;
				At.X += Way * Step * C;
				At.Y += Way * Step * S;
				LayoutBox OnRoad = At;
				MoveOntoRoad(Layout, OnRoad);
				if (std::fabs(OnRoad.X - At.X) < 1.0f && std::fabs(OnRoad.Y - At.Y) < 1.0f && IsClear(At))
				{
					Box = At;
					return;
				}
			}
		}
	}

	TrafficPlan DesignLayout(int Layout, int Vehicles, float SpeedKmh, VehicleCategory Hero)
	{
		using C = VehicleCategory;
		const C StandardCycle[8] = { C::Car, C::SUV, C::Car, C::Van, C::Car, C::Bus, C::SUV, C::Lorry };
		const C ConvoyCycle[8] = { C::Lorry, C::Bus, C::Lorry, C::SUV, C::Bus, C::Lorry, C::Van, C::Lorry };

		TrafficPlan Plan;
		Plan.Layout = Layout;
		const int Count = ClampVehicleCount(Vehicles);
		const float Stretch = SpacingStretch(Layout, SpeedKmh);

		LayoutVehicle Player = GetHeroStart(Layout);
		Player.Category = Hero;
		Plan.Vehicles.push_back(Player);

		auto AddVeh = [&Plan](float X, int Lane, C Category, float Share)
		{
			LayoutVehicle V;
			V.X = X;
			V.Y = Road::LaneY[Lane];
			V.YawDeg = LaneHeadingDeg(Plan.Layout, Lane);
			V.Category = Category;
			V.SpeedShare = Share;
			Plan.Vehicles.push_back(V);
		};
		auto AddProp = [&Plan](float X, float Y, LayoutPropType Type)
		{
			const float Yaw = Type == LayoutPropType::Ramp ? TrafficHeadingDeg(Plan.Layout, X, Y) : 0.0f;
			Plan.Props.push_back({ X, Y, Yaw, Type });
		};
		auto AddRamp = [&AddProp](float X, float Y) { AddProp(X, Y, LayoutPropType::Ramp); };
		auto AddBlockade = [&AddProp](float X, float Y) { AddProp(X, Y, LayoutPropType::Blockade); };
		auto AddDrums = [&AddProp](float X, float Y) { AddProp(X, Y, LayoutPropType::Drums); };

		if (IsJunction(Layout))
		{
			// Mostly cars, some SUVs and vans, the odd bus or lorry. All types hold the same speed, so spacing holds.
			const C Cats[16] = { C::Car, C::SUV, C::Car, C::Car, C::Van, C::Car, C::SUV, C::Car,
				C::Lorry, C::Car, C::Van, C::Car, C::SUV, C::Car, C::Bus, C::Car };
			const bool bTBone = Layout == Layouts::TBone;
			// T-Bone lanes are staggered by a quarter of the spacing, so some lane is always in the way at full throttle.
			// The empty stretch behind the last vehicle is the gap for a player who waits.
			const float Fronts[2][4] = { { 6510.0f, 6790.0f, 4680.0f, 4990.0f }, { 4570.0f, 4150.0f, 4300.0f, 5800.0f } };
			const float Spacings[2][4] = { { 2400.0f, 2400.0f, 2400.0f, 2400.0f }, { 1500.0f, 1500.0f, 3000.0f, 3000.0f } };
			const float* Front = Fronts[bTBone ? 0 : 1];
			const float* Spacing = Spacings[bTBone ? 0 : 1];
			// The order in which the lanes fill up.
			const int TBoneOrder[4] = { 0, 1, 2, 3 };
			const int SlipOrder[6] = { 0, 1, 2, 0, 1, 3 };
			int PerLane[4] = {};
			for (int i = 0; i < Count; ++i) ++PerLane[bTBone ? TBoneOrder[i % 4] : SlipOrder[i % 6]];

			float RearX = Front[0];
			float Span = 0.0f;
			for (int Lane = 0; Lane < 4; ++Lane)
			{
				RearX = std::min(RearX, Front[Lane] - (PerLane[Lane] - 1) * Spacing[Lane] * Stretch);
				Span = std::max(Span, PerLane[Lane] * Spacing[Lane] * Stretch);
			}
			// A line too long for the road behind starts further on.
			const float Shift = std::max(0.0f, Road::MinX + 3000.0f - RearX);
			int Index = 1;
			for (int Lane = 0; Lane < 4; ++Lane)
			{
				for (int n = 0; n < PerLane[Lane]; ++n, ++Index)
				{
					AddVeh(Front[Lane] + Shift - n * Spacing[Lane] * Stretch, Lane, Cats[Index % 16], 1.0f);
				}
			}
			const float Gap = bTBone ? 9600.0f : 12000.0f;
			Plan.LoopMinX = std::min(LoopMinXStandard, RearX + Shift - 680.0f);
			Plan.LoopLength = std::max(Span + Gap, LoopMinEndX - Plan.LoopMinX);
		}
		else if (Layout == Layouts::Pileup)
		{
			for (int i = 1; i <= Count; ++i)
			{
				const int Row = (i - 1) / 4;
				AddVeh(2800.0f + Row * 1250.0f * Stretch, i % 4, StandardCycle[i % 8], Row < 2 ? 0.35f / 0.72f : 1.0f);
			}
			AddRamp(1850.0f, Road::LaneY[1]);
			AddDrums(4600.0f, 0.0f);
		}
		else if (Layout == Layouts::Gridlock)
		{
			for (int i = 1; i <= Count; ++i)
			{
				const int Row = (i - 1) / 4;
				AddVeh(2400.0f + Row * 850.0f * Stretch, i % 4, StandardCycle[i % 8], Row < 3 ? 0.12f / 0.48f : 1.0f);
			}
			AddBlockade(2050.0f, Road::LaneY[0]);
			AddBlockade(2050.0f, Road::LaneY[3]);
			AddDrums(3800.0f, -180.0f);
			AddDrums(5800.0f, 180.0f);
		}
		else if (Layout == Layouts::HeadOn)
		{
			for (int i = 1; i <= Count; ++i)
			{
				const int Lane = i % 4;
				const int Row = (i - 1) / 4;
				const bool bOncoming = Lane >= 2;
				// The outer lane of the player's side comes up from behind, to run into a crash instead of driving away from it.
				const float X = bOncoming ? 6400.0f + Row * 1300.0f * Stretch
					: Lane == 0 ? -900.0f - Row * 1250.0f * Stretch : 2600.0f + Row * 1250.0f * Stretch;
				AddVeh(X, Lane, StandardCycle[i % 8], bOncoming ? 1.0f : 0.55f);
			}
			AddRamp(1900.0f, Road::LaneY[2]);
			AddDrums(4200.0f, -Road::ShoulderDrumY);
			AddDrums(7600.0f, Road::ShoulderDrumY);
		}
		else if (Layout == Layouts::Convoy)
		{
			// Two jackknifed sideways lorries forming an unmissable wall across the highway.
			Plan.Vehicles.push_back({ 4200.0f, -220.0f, 90.0f, C::Lorry, 0.0f, false });
			Plan.Vehicles.push_back({ 5100.0f, 260.0f, 90.0f, C::Lorry, 0.0f, false });
			for (int i = 3; i <= Count; ++i)
			{
				const int Lane = i % 4;
				const int Row = (i - 3) / 4;
				const bool bOncoming = Lane == 3;
				AddVeh((bOncoming ? 9200.0f : 6000.0f) + Row * 1400.0f * Stretch, Lane, ConvoyCycle[i % 8], bOncoming ? 1.0f : 0.45f);
			}
			AddRamp(1950.0f, Road::LaneY[1]);
			AddRamp(3100.0f, Road::LaneY[2]);
			AddDrums(4000.0f, -Road::ShoulderDrumY);
			AddDrums(4700.0f, Road::ShoulderDrumY);
			AddDrums(6900.0f, -Road::ShoulderDrumY);
			AddDrums(8600.0f, Road::ShoulderDrumY);
		}
		else // Stress
		{
			for (int i = 1; i <= Count; ++i)
			{
				const int Lane = i % 4;
				const int Row = (i - 1) / 4;
				const bool bOncoming = Lane >= 2;
				AddVeh((bOncoming ? 6400.0f : 2600.0f) + Row * 1100.0f * Stretch, Lane, StandardCycle[i % 8], bOncoming ? 1.0f : 0.55f / 0.95f);
			}
			AddRamp(1900.0f, Road::LaneY[1]);
			AddRamp(5200.0f, Road::LaneY[2]);
			AddDrums(4200.0f, -Road::ShoulderDrumY);
			AddDrums(6800.0f, Road::ShoulderDrumY);
			AddDrums(9600.0f, -Road::ShoulderDrumY);
			AddDrums(12200.0f, Road::ShoulderDrumY);
		}
		return Plan;
	}

	void SpaceLayout(TrafficPlan& Plan, const std::vector<Size2>& HalfSizes, const std::vector<LayoutBox>& Taken)
	{
		std::vector<LayoutVehicle>& Vehicles = Plan.Vehicles;
		if (HalfSizes.size() != Vehicles.size()) return;

		std::vector<size_t> Order;
		for (size_t i = 0; i < Vehicles.size(); ++i)
		{
			LayoutVehicle& V = Vehicles[i];
			Order.push_back(i);
			// The hero may start off the highway.
			if (V.bPlayer) continue;
			if (Plan.Layout == Layouts::Convoy && V.SpeedShare <= 0.0f)
			{
				// A lorry too long to stand square without reaching lane 3 or the barrier is angled instead.
				const float Room = (JackknifeMaxY - JackknifeMinY) * 0.5f;
				const Size2 Half = HalfSizes[i];
				if (Half.X > Room)
				{
					const float Diagonal = std::hypot(Half.X, Half.Y);
					V.YawDeg = (std::asin(Room / Diagonal) - std::atan2(Half.Y, Half.X)) / LayoutDegToRad;
				}
				const float HalfY = WorldHalf(V.YawDeg, Half).Y;
				V.Y = std::clamp(V.Y, JackknifeMinY + HalfY, std::max(JackknifeMinY + HalfY, JackknifeMaxY - HalfY));
				continue;
			}
			// Keep vehicles between the barriers.
			const float MaxY = std::max(0.0f, Road::LegacyHalfW - WorldHalf(V.YawDeg, HalfSizes[i]).Y - 10.0f);
			V.Y = std::clamp(V.Y, -MaxY, MaxY);
		}

		// The rows suit cars. Move longer vehicles apart so nothing starts inside anything else.
		std::stable_sort(Order.begin(), Order.end(), [&Vehicles](size_t L, size_t R) { return Vehicles[L].X < Vehicles[R].X; });
		for (size_t n = 0; n < Order.size(); ++n)
		{
			LayoutVehicle& V = Vehicles[Order[n]];
			const Size2 Half = WorldHalf(V.YawDeg, HalfSizes[Order[n]]);
			auto KeepClear = [&V, &Half](float X, float Y, const Size2& Other)
			{
				if (std::fabs(V.Y - Y) < Half.Y + Other.Y + 20.0f)
				{
					V.X = std::max(V.X, X + Half.X + Other.X + LaneClearGapCm);
				}
			};
			// A push past one thing can reach another, so go round until it stays put.
			for (bool bMoved = true; bMoved;)
			{
				const float Before = V.X;
				for (size_t m = 0; m < n; ++m)
				{
					const LayoutVehicle& Behind = Vehicles[Order[m]];
					// Angled lorries stand side by side without touching, though their outlines along the road overlap.
					if (Plan.Layout == Layouts::Convoy && !V.bPlayer && V.SpeedShare <= 0.0f && !Behind.bPlayer && Behind.SpeedShare <= 0.0f
						&& !BoxesTouch({ V.X, V.Y, V.YawDeg, HalfSizes[Order[n]] }, { Behind.X, Behind.Y, Behind.YawDeg, HalfSizes[Order[m]] }, 20.0f)) continue;
					KeepClear(Behind.X, Behind.Y, WorldHalf(Behind.YawDeg, HalfSizes[Order[m]]));
				}
				for (const LayoutBox& Box : Taken)
				{
					if (V.bPlayer) break;
					const Size2 Other = WorldHalf(Box.YawDeg, Box.Half);
					if (std::fabs(V.X - Box.X) < Half.X + Other.X + 10.0f && std::fabs(V.Y - Box.Y) < Half.Y + Other.Y + 10.0f)
					{
						KeepClear(Box.X, Box.Y, Other);
					}
				}
				bMoved = V.X > Before;
			}
		}

		// Put each prop in the free spot nearest its design position. Drums explode at the first touch.
		float DividerY = 0.0f;
		const bool bContraflow = GetContraflowDivider(Plan.Layout, DividerY);
		for (size_t p = 0; p < Plan.Props.size(); ++p)
		{
			LayoutProp& Prop = Plan.Props[p];
			const Size2 PropHalf = GetPropHalfSize(Prop.Type);
			const bool bDrums = Prop.Type == LayoutPropType::Drums;
			auto IsFree = [&](float X)
			{
				// Drums must not block the player's run-up to the ramp.
				if (bDrums && X < 2400.0f && std::fabs(Prop.Y - Road::LaneY[1]) < 260.0f) return false;
				// Traffic must not drive into anything by itself before the player gets there; oncoming traffic is meant to jump ramps.
				const bool bJump = Prop.Type == LayoutPropType::Ramp && TrafficHeadingDeg(Plan.Layout, X, Prop.Y) > 90.0f;
				for (size_t i = 0; i < Vehicles.size(); ++i)
				{
					const LayoutVehicle& V = Vehicles[i];
					if (V.bPlayer || V.SpeedShare <= 0.0f || bJump) continue;
					if (IsAhead(V, WorldHalf(V.YawDeg, HalfSizes[i]), X, Prop.Y, PropHalf.Y, bDrums ? 25.0f : 0.0f)) return false;
				}
				if (bDrums && bContraflow)
				{
					for (size_t q = 0; q < p; ++q)
					{
						const LayoutProp& Ramp = Plan.Props[q];
						if (Ramp.Type == LayoutPropType::Ramp && BoxesTouch({ X, Prop.Y, Prop.YawDeg, PropHalf },
							{ Ramp.X, Ramp.Y, Ramp.YawDeg, GetPropHalfSize(Ramp.Type) }, DrumRampGapCm)) return false;
					}
					for (int i = 0; i < 4; ++i)
					{
						const LayoutBox Person{ Road::ShoulderPeopleX[i], (i % 2 == 0 ? -1.0f : 1.0f) * Road::ShoulderPeopleY, 0.0f,
							{ Road::ShoulderPersonHalf, Road::ShoulderPersonHalf } };
						if (BoxesTouch({ X, Prop.Y, Prop.YawDeg, PropHalf }, Person, 0.0f)) return false;
					}
				}
				auto Overlaps = [&](float OtherX, float OtherY, const Size2& Half)
				{
					return std::fabs(X - OtherX) < Half.X + PropHalf.X + 60.0f && std::fabs(Prop.Y - OtherY) < Half.Y + PropHalf.Y + 10.0f;
				};
				for (size_t i = 0; i < Vehicles.size(); ++i)
				{
					if (Overlaps(Vehicles[i].X, Vehicles[i].Y, WorldHalf(Vehicles[i].YawDeg, HalfSizes[i]))) return false;
				}
				for (size_t q = 0; q < p; ++q)
				{
					if (Overlaps(Plan.Props[q].X, Plan.Props[q].Y, GetPropHalfSize(Plan.Props[q].Type))) return false;
				}
				for (const LayoutBox& Box : Taken)
				{
					if (Overlaps(Box.X, Box.Y, WorldHalf(Box.YawDeg, Box.Half))) return false;
				}
				return true;
			};

			const float StartX = Prop.X;
			const float TryYs[4] = { Prop.Y, Road::LaneY[3], Road::LaneY[2], Road::LaneY[0] };
			// Drums on a hard shoulder stay on it; the others may try another lane.
			const int Lanes = bDrums && !bContraflow ? 4 : 1;
			constexpr int SearchSteps = 1200;
			bool bPlaced = false;
			for (int Try = 0; Try < Lanes * SearchSteps && !bPlaced; ++Try)
			{
				Prop.Y = TryYs[Try / SearchSteps];
				const int Step = Try % SearchSteps;
				for (const float X : { StartX - 25.0f * Step, StartX + 25.0f * Step })
				{
					if (X > 500.0f && IsFree(X)) { Prop.X = X; bPlaced = true; break; }
				}
			}
			if (bPlaced) continue;

			// With no free spot, what the player placed there stands instead of the prop.
			Prop.Y = TryYs[0];
			const LayoutBox Design{ StartX, Prop.Y, Prop.YawDeg, PropHalf };
			if (std::any_of(Taken.begin(), Taken.end(), [&Design](const LayoutBox& Box) { return BoxesTouch(Design, Box, 0.0f); }))
			{
				Plan.Props.erase(Plan.Props.begin() + p);
				--p;
			}
		}
	}

	std::string ValidateLayout(const TrafficPlan& Plan, const std::vector<Size2>& HalfSizes, int Vehicles)
	{
		const std::vector<LayoutVehicle>& All = Plan.Vehicles;
		if (HalfSizes.size() != All.size()) return "a vehicle has no size";

		auto Name = [](const char* What, size_t Index, float X, float Y)
		{
			return std::string(What) + " " + std::to_string(Index) + " at X " + std::to_string(static_cast<int>(X))
				+ ", Y " + std::to_string(static_cast<int>(Y));
		};

		// 1: the chosen number of vehicles, plus the player's.
		size_t Players = 0;
		for (const LayoutVehicle& V : All) Players += V.bPlayer ? 1 : 0;
		if (Players != 1 || All.size() != static_cast<size_t>(Vehicles) + 1)
		{
			return "wrong number of vehicles: " + std::to_string(All.size() - Players) + " instead of " + std::to_string(Vehicles);
		}

		// 2: every moving vehicle faces the way its lane drives.
		for (size_t i = 0; i < All.size(); ++i)
		{
			const LayoutVehicle& V = All[i];
			if (V.bPlayer) continue;
			if (V.SpeedShare <= 0.0f)
			{
				const bool bJackknifed = Plan.Layout == Layouts::Convoy && V.Category == VehicleCategory::Lorry;
				if (IsSideways(V.YawDeg) && !bJackknifed) return Name("vehicle", i, V.X, V.Y) + " stands across the road";
				continue;
			}
			for (size_t j = 0; j < i; ++j)
			{
				const LayoutVehicle& Other = All[j];
				if (!Other.bPlayer && Other.SpeedShare > 0.0f && NearLaneIndex(Other.Y) == NearLaneIndex(V.Y)
					&& AngleBetween(Other.YawDeg, V.YawDeg) > 90.0f)
				{
					return "lane " + std::to_string(NearLaneIndex(V.Y)) + " has traffic in both directions";
				}
			}
		}
		for (size_t i = 0; i < All.size(); ++i)
		{
			const LayoutVehicle& V = All[i];
			if (!V.bPlayer && V.SpeedShare > 0.0f && AngleBetween(V.YawDeg, TrafficHeadingDeg(Plan.Layout, V.X, V.Y)) > 1.0f)
			{
				return Name("vehicle", i, V.X, V.Y) + " faces against its lane";
			}
		}

		// 3: nothing overlaps, and everything is on the road and clear of its ends.
		std::vector<LayoutBox> Boxes;
		for (size_t i = 0; i < All.size(); ++i)
		{
			Boxes.push_back({ All[i].X, All[i].Y, All[i].YawDeg, HalfSizes[i] });
		}
		for (const LayoutProp& P : Plan.Props)
		{
			Boxes.push_back({ P.X, P.Y, P.YawDeg, GetPropHalfSize(P.Type) });
		}
		for (size_t i = 0; i < Boxes.size(); ++i)
		{
			const LayoutBox& Box = Boxes[i];
			const bool bProp = i >= All.size();
			const std::string What = bProp ? Name("prop", i - All.size(), Box.X, Box.Y) : Name("vehicle", i, Box.X, Box.Y);
			for (size_t j = 0; j < i; ++j)
			{
				if (BoxesTouch(Box, Boxes[j], 0.0f)) return What + " overlaps something";
			}
			LayoutBox Moved = Box;
			MoveOntoRoad(Plan.Layout, Moved);
			const float Along = WorldHalf(Box.YawDeg, Box.Half).X;
			if (std::fabs(Moved.X - Box.X) > 1.0f || std::fabs(Moved.Y - Box.Y) > 1.0f) return What + " is off the road";
			if (Box.X - Along < Road::MinX + RoadEndClearCm || Box.X + Along > Road::MaxX - RoadEndClearCm) return What + " is too near the end of the road";
		}

		// 4: the low end of every ramp faces the traffic that reaches it.
		for (size_t p = 0; p < Plan.Props.size(); ++p)
		{
			const LayoutProp& P = Plan.Props[p];
			if (P.Type == LayoutPropType::Ramp && AngleBetween(P.YawDeg, TrafficHeadingDeg(Plan.Layout, P.X, P.Y)) > 1.0f)
			{
				return Name("ramp", p, P.X, P.Y) + " faces the wrong way";
			}
		}

		// 5: no moving traffic starts behind an obstacle. Oncoming traffic is meant to jump ramps.
		for (size_t i = 0; i < All.size(); ++i)
		{
			const LayoutVehicle& V = All[i];
			if (V.bPlayer || V.SpeedShare <= 0.0f) continue;
			const Size2 Half = WorldHalf(V.YawDeg, HalfSizes[i]);
			for (const LayoutProp& P : Plan.Props)
			{
				if (P.Type == LayoutPropType::Ramp && TrafficHeadingDeg(Plan.Layout, P.X, P.Y) > 90.0f) continue;
				if (IsAhead(V, Half, P.X, P.Y, GetPropHalfSize(P.Type).Y, 0.0f))
				{
					return Name("vehicle", i, V.X, V.Y) + " would hit an obstacle by itself";
				}
			}
			for (size_t j = 0; j < All.size(); ++j)
			{
				const LayoutVehicle& Parked = All[j];
				if (Parked.bPlayer || Parked.SpeedShare > 0.0f) continue;
				if (IsAhead(V, Half, Parked.X, Parked.Y, WorldHalf(Parked.YawDeg, HalfSizes[j]).Y, 0.0f))
				{
					return Name("vehicle", i, V.X, V.Y) + " would hit a parked vehicle by itself";
				}
			}
		}

		// Contraflows: drums stand well away from the ramps.
		for (const LayoutProp& Drums : Plan.Props)
		{
			float DividerY = 0.0f;
			if (!GetContraflowDivider(Plan.Layout, DividerY) || Drums.Type != LayoutPropType::Drums) continue;
			for (const LayoutProp& Ramp : Plan.Props)
			{
				if (Ramp.Type == LayoutPropType::Ramp && BoxesTouch({ Drums.X, Drums.Y, Drums.YawDeg, GetPropHalfSize(Drums.Type) },
					{ Ramp.X, Ramp.Y, Ramp.YawDeg, GetPropHalfSize(Ramp.Type) }, DrumRampGapCm - 1.0f)) return "drums are too near a ramp";
			}
		}

		// 6: the player's own lane is clear from the start to the first ramp.
		const LayoutProp* First = nullptr;
		for (const LayoutProp& P : Plan.Props)
		{
			if (P.Type == LayoutPropType::Ramp && (!First || P.X < First->X)) First = &P;
		}
		for (size_t i = 0; First && i < All.size(); ++i)
		{
			const LayoutVehicle& Player = All[i];
			if (!Player.bPlayer) continue;
			const float RampStart = First->X - GetPropHalfSize(First->Type).X;
			auto Blocks = [&](float X, float Y, const Size2& Half)
			{
				return std::fabs(Y - Player.Y) < Half.Y + HalfSizes[i].Y && X > Player.X && X - Half.X < RampStart;
			};
			for (size_t j = 0; j < All.size(); ++j)
			{
				if (j != i && Blocks(All[j].X, All[j].Y, WorldHalf(All[j].YawDeg, HalfSizes[j]))) return "the player's lane is blocked before the first ramp";
			}
			for (const LayoutProp& P : Plan.Props)
			{
				if (P.Type != LayoutPropType::Ramp && Blocks(P.X, P.Y, GetPropHalfSize(P.Type))) return "the player's lane is blocked before the first ramp";
			}
		}
		return std::string();
	}
}
