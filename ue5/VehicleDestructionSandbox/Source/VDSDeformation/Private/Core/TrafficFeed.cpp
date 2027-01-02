#include "Core/TrafficFeed.h"
#include "Core/TrafficFlow.h"

#include <algorithm>
#include <cmath>

namespace VDS
{
	FeedRules GetHighwayFeedRules(int LayoutVehicles, int& OutMaxVehicles, int ViewDistance)
	{
		FeedRules Rules;
		const int Level = std::clamp(ViewDistance, 0, 2); // Low, Medium, High and above
		OutMaxVehicles = std::max(LayoutVehicles, std::min(LayoutVehicles + 3 * Level, HighwayMostVehicles));
		Rules.OnTheWay = std::clamp(LayoutVehicles / 2, 2, 4 + 2 * Level);
		Rules.LastVehicles = std::clamp(HighwayMostVehicles - OutMaxVehicles, 0, Level == 2 ? FeedLastVehicles : 3 * Level);
		Rules.QueuedShare = 1.0f - 0.5f * static_cast<float>(Level);
		// Out of view they go early, as in other games with traffic round the player. In view, not before they are small.
		Rules.PassedUnseenCm = 5000.0f;
		Rules.PassedSeenCm = Level == 0 ? 15000.0f : FeedDistanceCm;
		Rules.bReusesStuck = true;
		Rules.BehindCm = FeedDistanceCm - 4000.0f * static_cast<float>(2 - Level); // nearer, so that as many pass with fewer on the road
		Rules.AheadCm = FeedFarthestCm;
		Rules.SlowestShare = 0.7f;
		Rules.ClearUnseenCm = FeedPassedCm;
		Rules.IdleUnseenCm = FeedPassedCm;
		Rules.WreckUnseenCm = 8000.0f;
		Rules.WreckLastUnseenCm = 3000.0f;
		Rules.WreckLastSeenCm = FeedWreckFarCm;
		Rules.bBrakes = true;
		return Rules;
	}

	FeedRules GetFreshFeedRules()
	{
		FeedRules Rules;
		Rules.OnTheWay = FeedOnTheWay + FreshTrafficVehicles;
		Rules.BehindCm = FeedMinDistanceCm;
		return Rules;
	}

	static bool IsInLane(const FeedVehicle& V, float LaneY)
	{
		return std::fabs(V.Y - LaneY) < V.HalfAcrossCm + FeedHalfWidthCm;
	}

	static bool CanGo(const FeedVehicle& V, float Away, float UnseenCm, float SeenCm)
	{
		return !V.bCruising && !V.bQueued && !V.bFixed && V.SpeedMps < 0.5f && Away > (V.bInView ? SeenCm : UnseenCm);
	}

	static int CountMovable(const std::vector<FeedVehicle>& Vehicles)
	{
		return static_cast<int>(std::count_if(Vehicles.begin(), Vehicles.end(), [](const FeedVehicle& V) { return !V.bFixed; }));
	}

	/** In place of the furthest wreck that can go. If none can, a few more new ones, and then one in view after all. */
	static void ReplaceWreck(const std::vector<FeedVehicle>& Vehicles, float PlayerX, int MaxVehicles, const FeedRules& Rules, FeedStep& Step)
	{
		const bool bLast = CountMovable(Vehicles) >= MaxVehicles + Rules.LastVehicles;
		float Furthest = 0.0f;
		for (const bool bLastResort : { false, true })
		{
			if (bLastResort && !bLast) break;
			const float SeenCm = bLastResort ? Rules.WreckLastSeenCm : FeedWreckFarCm;
			const float UnseenCm = bLastResort ? Rules.WreckLastUnseenCm : Rules.WreckUnseenCm;
			for (size_t i = 0; i < Vehicles.size(); ++i)
			{
				const float Away = std::fabs(Vehicles[i].X - PlayerX);
				if (!CanGo(Vehicles[i], Away, UnseenCm, SeenCm) || Away <= Furthest) continue;
				Furthest = Away;
				Step.What = FeedStep::Kind::Replace;
				Step.Index = static_cast<int>(i);
			}
			if (Step.What != FeedStep::Kind::None) return;
		}
		if (!bLast) Step.What = FeedStep::Kind::Add;
	}

	FeedStep PlanTrafficFeed(const std::vector<FeedVehicle>& Vehicles, float PlayerX, float PlayerSpeedXMps,
		float TrafficSpeedMps, int MaxVehicles, int Turn, float CameraX, bool bMaySend,
		const FeedRules& Rules)
	{
		FeedStep Step;
		// From ahead only if one at the slowest speed or more still nears the player fast enough.
		const bool bBehind = PlayerSpeedXMps < Rules.SlowestShare * TrafficSpeedMps + FeedClosingMps;
		const float Side = bBehind ? -1.0f : 1.0f; // the side of the player that traffic comes from
		Step.SpeedMps = bBehind ? std::max(TrafficSpeedMps, PlayerSpeedXMps + FeedClosingMps)
			: std::clamp(PlayerSpeedXMps - FeedClosingMps, Rules.SlowestShare * TrafficSpeedMps, TrafficSpeedMps);
		const float Distance = bBehind ? Rules.BehindCm : Rules.AheadCm;
		const auto IsArriving = [PlayerSpeedXMps, Side](const FeedVehicle& V)
		{
			return V.bCruising && !V.bFixed && (PlayerSpeedXMps - V.SpeedMps) * Side >= FeedArrivingMps;
		};

		// Room for one coming in at X not to run into what is ahead of it, nor be run into.
		const auto HasBrakingRoom = [&Rules, &Step](const FeedVehicle& V, float X)
		{
			if (!Rules.bBrakes) return true;
			const float Needed = V.X > X ? RoomNeededCm(Step.SpeedMps, V.bCruising ? V.SpeedMps : 0.0f)
				: V.bCruising ? RoomNeededCm(V.SpeedMps, Step.SpeedMps) : 0.0f;
			return std::fabs(V.X - X) > Needed + 1000.0f; // and two half lengths
		};

		// The place to come in: the furthest off with a lane that is open all the way to the player, or else simply the
		// furthest with room, or one further still. Of several lanes there, the emptiest, starting from a different one each time.
		bool bPlace = false;
		bool bOpenPlace = false;
		bool bOnRoad = false; // somewhere at all, whether or not there is room
		float PlaceX = 0.0f;
		float PlaceY = 0.0f;
		const int Nearer = static_cast<int>((Distance - FeedMinDistanceCm) / FeedStepCm);
		const int Further = static_cast<int>((FeedFarthestCm - Distance) / FeedStepCm);
		for (int Try = 0; Try <= Nearer + Further && !bOpenPlace; ++Try)
		{
			if (Try > Nearer && bPlace) break;
			const float Off = Distance + FeedStepCm * static_cast<float>(Try <= Nearer ? -Try : Try - Nearer);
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
					Room = HasBrakingRoom(V, X) ? std::min(Room, std::fabs(V.X - X)) : 0.0f;
					const float Away = (V.X - PlayerX) * Side;
					// Where traffic brakes, a lane that is closed just past the player would only fill up.
					const bool bPast = Rules.bBrakes && Away < -FeedPileCm && Away > -FeedPassedCm;
					if (!V.bCruising && !V.bQueued && ((Away > FeedPileCm && Away < Off) || bPast)) bOpen = false;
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
					if (V.bCruising || V.bQueued || !IsInLane(V, LaneY) || Away <= FeedPileCm || Away >= Distance + FeedClearCm) continue;
					++Blocking;
					if (!CanGo(V, Away, Rules.ClearUnseenCm, FeedWreckFarCm))
					{
						Index = -1;
						break;
					}
					Index = static_cast<int>(i);
				}
				// A lane that is only full of traffic needs no clearing: there will be room in a moment, so wait for it.
				if (Blocking == 0)
				{
					bPlace &= Rules.bBrakes; // it can wait behind the wreck in another lane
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

		float OnTheWay = 0.0f;
		for (const FeedVehicle& V : Vehicles)
		{
			const float Away = (V.X - PlayerX) * Side;
			if (Away <= 0.0f || Away > FeedFarthestCm + FeedClearCm || V.bFixed) continue;
			// One that is stuck out of view doesn't count, or a jam behind the player would stop the traffic for good.
			const bool bWaits = V.bQueued && (V.bInView || V.StandingSec < FeedStuckSec);
			OnTheWay += IsArriving(V) ? 1.0f : bWaits ? Rules.QueuedShare : 0.0f;
		}
		if (OnTheWay >= static_cast<float>(Rules.OnTheWay)) return Step;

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
			const bool bIdle = !IsArriving(V) && !V.bInView && std::fabs(Away) > Rules.IdleUnseenCm; // keeping pace with the player
			const bool bUsed = (Away < -Rules.PassedUnseenCm && !V.bInView) || Away < -Rules.PassedSeenCm || Away > FeedFarthestCm + FeedClearCm || bIdle;
			if ((V.bCruising || V.bQueued) && !V.bFixed && bUsed && std::fabs(Away) > Furthest)
			{
				Furthest = std::fabs(Away);
				Step.What = FeedStep::Kind::Move;
				Step.Index = static_cast<int>(i);
			}
		}
		if (Step.What != FeedStep::Kind::None) return Step;
		if (CountMovable(Vehicles) < MaxVehicles)
		{
			Step.What = FeedStep::Kind::Add;
			return Step;
		}
		// The furthest in a queue that gets nowhere, if nobody sees it.
		for (size_t i = 0; i < Vehicles.size() && Rules.bReusesStuck; ++i)
		{
			const FeedVehicle& V = Vehicles[i];
			const float Away = std::fabs(V.X - PlayerX);
			if (!V.bQueued || V.bFixed || V.bInView || V.StandingSec < FeedStuckSec || Away < FeedStuckCm || Away <= Furthest) continue;
			Furthest = Away;
			Step.What = FeedStep::Kind::Move;
			Step.Index = static_cast<int>(i);
		}
		if (Step.What != FeedStep::Kind::None) return Step;
		ReplaceWreck(Vehicles, PlayerX, MaxVehicles, Rules, Step);
		return Step;
	}

	FeedStep PlanFreshTraffic(const std::vector<FeedVehicle>& Vehicles, const std::vector<FeedSpot>& Spots,
		float MeetX, float TrafficSpeedMps, int MaxVehicles)
	{
		FeedStep Step;
		Step.SpeedMps = TrafficSpeedMps;
		const auto OnTheWay = std::count_if(Vehicles.begin(), Vehicles.end(), [MeetX](const FeedVehicle& V)
		{
			return V.bCruising && !V.bFixed && V.X < MeetX && V.X > MeetX - FeedDistanceCm;
		});
		if (OnTheWay >= FreshTrafficVehicles) return Step;

		// The place from which one gets there at about the same time as the player, of those with room and no old wreck on the way.
		const float BestX = MeetX - FreshMeetSec * 100.0f * TrafficSpeedMps;
		const FeedSpot* Best = nullptr;
		for (const FeedSpot& Spot : Spots)
		{
			if (Best && std::fabs(Spot.X - BestX) >= std::fabs(Best->X - BestX)) continue;
			const bool bTaken = std::any_of(Vehicles.begin(), Vehicles.end(), [&Spot, MeetX](const FeedVehicle& V)
			{
				return IsInLane(V, Spot.LaneY)
					&& (std::fabs(V.X - Spot.X) < FeedClearCm || (!V.bCruising && V.X > Spot.X && V.X < MeetX - FeedPileCm));
			});
			if (!bTaken) Best = &Spot;
		}
		if (!Best) return Step;
		Step.X = Best->X;
		Step.LaneY = Best->LaneY;

		// One that has gone past, seen or not, as the view changes now.
		float Furthest = 0.0f;
		for (size_t i = 0; i < Vehicles.size(); ++i)
		{
			const FeedVehicle& V = Vehicles[i];
			const float Away = V.X - MeetX;
			if (!V.bCruising || V.bFixed || (Away < FeedPassedCm && Away > -FeedDistanceCm) || std::fabs(Away) <= Furthest) continue;
			Furthest = std::fabs(Away);
			Step.What = FeedStep::Kind::Move;
			Step.Index = static_cast<int>(i);
		}
		if (Step.What != FeedStep::Kind::None) return Step;
		if (CountMovable(Vehicles) < MaxVehicles) Step.What = FeedStep::Kind::Add;
		else ReplaceWreck(Vehicles, MeetX, MaxVehicles, FeedRules(), Step);
		return Step;
	}
}
