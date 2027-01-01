#include "Core/TrafficFeed.h"

#include <algorithm>
#include <cmath>

namespace VDS
{
	FeedStep PlanTrafficFeed(const std::vector<FeedVehicle>& Vehicles, float PlayerX, float PlayerSpeedXMps,
		float TrafficSpeedMps, int MaxVehicles, int Turn, float CameraX, bool bMaySend)
	{
		FeedStep Step;
		// From ahead only if one at half the usual speed or more still nears the player fast enough.
		const bool bBehind = PlayerSpeedXMps < 0.5f * TrafficSpeedMps + FeedClosingMps;
		const float Side = bBehind ? -1.0f : 1.0f; // the side of the player that traffic comes from
		Step.SpeedMps = bBehind ? std::max(TrafficSpeedMps, PlayerSpeedXMps + FeedClosingMps)
			: std::clamp(PlayerSpeedXMps - FeedClosingMps, 0.5f * TrafficSpeedMps, TrafficSpeedMps);
		const auto IsArriving = [PlayerSpeedXMps, Side](const FeedVehicle& V)
		{
			return V.bCruising && !V.bFixed && (PlayerSpeedXMps - V.SpeedMps) * Side >= FeedArrivingMps;
		};

		const auto IsInLane = [](const FeedVehicle& V, float LaneY)
		{
			return std::fabs(V.Y - LaneY) < V.HalfAcrossCm + FeedHalfWidthCm;
		};
		const auto CanGo = [](const FeedVehicle& V, float Away, float UnseenCm, float SeenCm)
		{
			return !V.bCruising && !V.bFixed && V.SpeedMps < 0.5f && Away > (V.bInView ? SeenCm : UnseenCm);
		};

		// The place to come in: the furthest off with a lane that is open all the way to the player, or else simply the
		// furthest with room, or one further still. Of several lanes there, the emptiest, starting from a different one each time.
		bool bPlace = false;
		bool bOpenPlace = false;
		bool bOnRoad = false; // somewhere at all, whether or not there is room
		float PlaceX = 0.0f;
		float PlaceY = 0.0f;
		constexpr int Nearer = static_cast<int>((FeedDistanceCm - FeedMinDistanceCm) / FeedStepCm);
		constexpr int Further = static_cast<int>((FeedFarthestCm - FeedDistanceCm) / FeedStepCm);
		for (int Try = 0; Try <= Nearer + Further && !bOpenPlace; ++Try)
		{
			if (Try > Nearer && bPlace) break;
			const float Off = FeedDistanceCm + FeedStepCm * static_cast<float>(Try <= Nearer ? -Try : Try - Nearer);
			const float X = PlayerX + Side * Off;
			if (X < Road::MinX + 2000.0f || X > Road::MaxX - EndZoneCm - 2000.0f || std::fabs(X - CameraX) < FeedCameraCm) continue;
			bOnRoad = true;
			float BestRoom = FeedClearCm;
			const bool bHadPlace = bPlace;
			for (int i = 0; i < 4; ++i)
			{
				const float LaneY = Road::LaneY[(static_cast<unsigned>(Turn) * 3u + static_cast<unsigned>(i)) % 4u];
				float Room = 2.0f * FeedDistanceCm;
				bool bOpen = true;
				for (const FeedVehicle& V : Vehicles)
				{
					if (!IsInLane(V, LaneY)) continue;
					Room = std::min(Room, std::fabs(V.X - X));
					const float Away = (V.X - PlayerX) * Side;
					if (!V.bCruising && Away > FeedPileCm && Away < Off) bOpen = false;
				}
				if (Room <= FeedClearCm || (!bOpen && (bOpenPlace || bHadPlace))) continue;
				if (bOpen && !bOpenPlace) BestRoom = FeedClearCm;
				if (Room <= BestRoom) continue;
				BestRoom = Room;
				PlaceX = X;
				PlaceY = LaneY;
				bPlace = true;
				bOpenPlace = bOpen;
			}
		}

		// No way through: take old wrecks out of the lane with the fewest, if all those in it can go unnoticed.
		if (!bOpenPlace && bOnRoad)
		{
			int Fewest = static_cast<int>(Vehicles.size()) + 1;
			for (const float LaneY : Road::LaneY)
			{
				int Blocking = 0;
				int Index = -1;
				for (size_t i = 0; i < Vehicles.size(); ++i)
				{
					const FeedVehicle& V = Vehicles[i];
					const float Away = (V.X - PlayerX) * Side;
					if (V.bCruising || !IsInLane(V, LaneY) || Away <= FeedPileCm || Away >= FeedDistanceCm + FeedClearCm) continue;
					++Blocking;
					if (!CanGo(V, Away, FeedPileCm, FeedWreckFarCm))
					{
						Index = -1;
						break;
					}
					Index = static_cast<int>(i);
				}
				// A lane that is only full of traffic needs no clearing: there will be room in a moment, so wait for it.
				if (Blocking == 0)
				{
					bPlace = false;
					Step = { FeedStep::Kind::None, -1, 0.0f, 0.0f, Step.SpeedMps };
					break;
				}
				if (Index >= 0 && Blocking < Fewest)
				{
					Fewest = Blocking;
					Step.What = FeedStep::Kind::Clear;
					Step.Index = Index;
				}
			}
			if (Step.What != FeedStep::Kind::None) return Step;
		}
		if (!bMaySend) return Step;

		int OnTheWay = 0;
		for (const FeedVehicle& V : Vehicles)
		{
			const float Away = (V.X - PlayerX) * Side;
			if (IsArriving(V) && Away > 0.0f && Away <= FeedFarthestCm + FeedClearCm) ++OnTheWay;
		}
		if (OnTheWay >= FeedOnTheWay) return Step;

		// One in the right place that only keeps its distance: the nearest, so that it does not run into the next.
		float Nearest = FeedFarthestCm + FeedClearCm;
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

		if (!bPlace) return Step;
		Step.X = PlaceX;
		Step.LaneY = PlaceY;

		// A vehicle the player has no more use for, else a new one, else one in place of the furthest old wreck.
		float Furthest = 0.0f;
		for (size_t i = 0; i < Vehicles.size(); ++i)
		{
			const FeedVehicle& V = Vehicles[i];
			const float Away = (V.X - PlayerX) * Side;
			const bool bIdle = !IsArriving(V) && !V.bInView && std::fabs(Away) > FeedWreckUnseenCm; // keeping pace with the player
			const bool bUsed = (Away < -FeedPassedCm && !V.bInView) || Away < -FeedDistanceCm || Away > FeedFarthestCm + FeedClearCm || bIdle;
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
		// The furthest wreck that can go. If none can, a few more new ones, and then one in view after all.
		const bool bLast = Count >= MaxVehicles + FeedLastVehicles;
		for (const float SeenCm : { FeedWreckFarCm, FeedWreckLastCm })
		{
			if (SeenCm == FeedWreckLastCm && !bLast) break;
			for (size_t i = 0; i < Vehicles.size(); ++i)
			{
				const float Away = std::fabs(Vehicles[i].X - PlayerX);
				if (!CanGo(Vehicles[i], Away, FeedWreckUnseenCm, SeenCm) || Away <= Furthest) continue;
				Furthest = Away;
				Step.What = FeedStep::Kind::Replace;
				Step.Index = static_cast<int>(i);
			}
			if (Step.What != FeedStep::Kind::None) return Step;
		}
		if (!bLast) Step.What = FeedStep::Kind::Add;
		return Step;
	}
}
