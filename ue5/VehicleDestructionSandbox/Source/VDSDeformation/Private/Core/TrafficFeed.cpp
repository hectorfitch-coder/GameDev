#include "Core/TrafficFeed.h"

#include <algorithm>
#include <cmath>

namespace VDS
{
	FeedStep PlanTrafficFeed(const std::vector<FeedVehicle>& Vehicles, float PlayerX, float PlayerSpeedXMps,
		float TrafficSpeedMps, int MaxVehicles, int Turn)
	{
		FeedStep Step;
		// Which side of the player traffic comes from. Near an end of the road there may be room on one side only.
		const float FirstX = std::max(PlayerX - FeedDistanceCm, Road::MinX + 2000.0f);
		const float LastX = std::min(PlayerX + FeedDistanceCm, Road::MaxX - EndZoneCm - 2000.0f);
		// From ahead only if one at half the usual speed or more still nears the player fast enough.
		const bool bBehind = PlayerSpeedXMps < 0.5f * TrafficSpeedMps + FeedClosingMps;
		const bool bFits = bBehind ? PlayerX - FirstX >= FeedMinDistanceCm : LastX - PlayerX >= FeedMinDistanceCm;
		if (!bFits) return Step;
		const float Side = bBehind ? -1.0f : 1.0f;
		Step.X = bBehind ? FirstX : LastX;
		Step.SpeedMps = bBehind ? std::max(TrafficSpeedMps, PlayerSpeedXMps + FeedClosingMps)
			: std::clamp(PlayerSpeedXMps - FeedClosingMps, 0.5f * TrafficSpeedMps, TrafficSpeedMps);
		const auto IsArriving = [PlayerSpeedXMps, Side](const FeedVehicle& V)
		{
			return V.bCruising && !V.bFixed && (PlayerSpeedXMps - V.SpeedMps) * Side >= FeedArrivingMps;
		};

		int OnTheWay = 0;
		for (const FeedVehicle& V : Vehicles)
		{
			const float Away = (V.X - PlayerX) * Side;
			if (IsArriving(V) && Away > 0.0f && Away <= FeedDistanceCm + FeedClearCm) ++OnTheWay;
		}
		if (OnTheWay >= FeedOnTheWay) return Step;

		// One in the right place that only keeps its distance: the nearest, so that it does not run into the next.
		float Nearest = FeedDistanceCm + FeedClearCm;
		for (size_t i = 0; i < Vehicles.size(); ++i)
		{
			const FeedVehicle& V = Vehicles[i];
			const float Away = (V.X - PlayerX) * Side;
			if (V.bCruising && !V.bFixed && !IsArriving(V) && Away >= FeedMinDistanceCm && Away < Nearest)
			{
				Nearest = Away;
				Step.What = FeedStep::Kind::Pace;
				Step.Index = static_cast<int>(i);
				Step.X = V.X;
				Step.LaneY = V.Y;
			}
		}
		if (Step.What != FeedStep::Kind::None) return Step;

		// The emptiest lane there, starting from a different one each time. Lanes with nothing standing between there and the
		// player come first.
		float BestRoom = FeedClearCm;
		bool bLane = false;
		bool bBestOpen = false;
		for (int i = 0; i < 4; ++i)
		{
			const float LaneY = Road::LaneY[(static_cast<unsigned>(Turn) * 3u + static_cast<unsigned>(i)) % 4u];
			float Room = 2.0f * FeedDistanceCm;
			bool bOpen = true;
			for (const FeedVehicle& V : Vehicles)
			{
				if (std::fabs(V.Y - LaneY) >= V.HalfAcrossCm + FeedHalfWidthCm) continue;
				Room = std::min(Room, std::fabs(V.X - Step.X));
				const float Away = (V.X - PlayerX) * Side;
				if (!V.bCruising && Away > FeedPileCm && Away < FeedDistanceCm) bOpen = false;
			}
			if (Room > FeedClearCm && (bOpen != bBestOpen ? bOpen : Room > BestRoom))
			{
				bBestOpen = bOpen;
				BestRoom = Room;
				Step.LaneY = LaneY;
				bLane = true;
			}
		}
		if (!bLane) return Step;

		// A vehicle the player has no more use for, else a new one, else one in place of the furthest old wreck.
		float Furthest = 0.0f;
		for (size_t i = 0; i < Vehicles.size(); ++i)
		{
			const FeedVehicle& V = Vehicles[i];
			const float Away = (V.X - PlayerX) * Side;
			const bool bIdle = !IsArriving(V) && !V.bInView && std::fabs(Away) > FeedWreckUnseenCm; // keeping pace with the player
			const bool bUsed = Away < -FeedPassedCm || Away > FeedDistanceCm + FeedClearCm || bIdle;
			if (V.bCruising && !V.bFixed && bUsed && std::fabs(Away) > Furthest)
			{
				Furthest = std::fabs(Away);
				Step.What = FeedStep::Kind::Move;
				Step.Index = static_cast<int>(i);
			}
		}
		if (Step.What != FeedStep::Kind::None) return Step;
		const auto Fixed = std::count_if(Vehicles.begin(), Vehicles.end(), [](const FeedVehicle& V) { return V.bFixed; });
		const int Count = static_cast<int>(Vehicles.size()) - static_cast<int>(Fixed);
		if (Count < MaxVehicles)
		{
			Step.What = FeedStep::Kind::Add;
			return Step;
		}
		for (size_t i = 0; i < Vehicles.size(); ++i)
		{
			const FeedVehicle& V = Vehicles[i];
			const float Away = std::fabs(V.X - PlayerX);
			if (!V.bCruising && !V.bFixed && V.SpeedMps < 0.5f && Away > (V.bInView ? FeedWreckFarCm : FeedWreckUnseenCm) && Away > Furthest)
			{
				Furthest = Away;
				Step.What = FeedStep::Kind::Replace;
				Step.Index = static_cast<int>(i);
			}
		}
		if (Step.What == FeedStep::Kind::None && Count < MaxVehicles + FeedLastVehicles) Step.What = FeedStep::Kind::Add;
		return Step;
	}
}
