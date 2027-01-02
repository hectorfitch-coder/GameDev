// Keeps traffic coming at the player, in Rush Hour on the junction layouts and in free play on the motorway. See docs/highways.md section 4.
#pragma once

#include "TrafficLayout.h"
#include <cstdint>
#include <vector>

namespace VDS
{
	constexpr int FeedOnTheWay = 6;             // vehicles wanted between the place they come in and the player
	constexpr int FeedExtraVehicles = 12;       // added to the layout's own before wrecks are replaced
	constexpr int FeedLastVehicles = 12;        // and these only when no wreck can go, all being in view round the player
	constexpr float FeedIntervalSec = 2.0f;     // one vehicle at most in this time
	constexpr float FeedDistanceCm = 22000.0f;  // from the player, where they come in
	constexpr float FeedMinDistanceCm = 12000.0f; // the nearest, when further off there is no room or an old wreck in the way
	constexpr float FeedFarthestCm = 40000.0f;  // and the furthest, tried last: from beyond a long pile
	constexpr float FeedStepCm = 2000.0f;       // between the distances tried
	constexpr float FeedCameraCm = 5000.0f;     // none comes in this near the camera, which may be flying about
	constexpr float FeedClearCm = 3500.0f;      // kept clear along the lane, middle to middle
	constexpr float FeedPileCm = 3000.0f;       // what stands this near the player is the crash they are in, not in the way
	constexpr float FeedPassedCm = 15000.0f;    // a vehicle this far past the player can be used again
	constexpr float FeedWreckUnseenCm = 1200.0f; // a wreck out of view goes only when at least this far off
	constexpr float FeedWreckFarCm = 20000.0f;  // and one in view when this far,
	constexpr float FeedWreckLastCm = 1500.0f;  // or this far when there is no other way to send more

	constexpr float FeedClosingMps = 8.0f;      // how fast one sent nears the player
	constexpr float FeedArrivingMps = 4.0f;     // one nearing more slowly than this is not on its way
	constexpr float FeedHalfWidthCm = 140.0f;   // room for the widest vehicle sent, and a little over

	struct FeedVehicle
	{
		float X = 0.0f;
		float Y = 0.0f;
		float SpeedMps = 0.0f;  // what it drives at if it is cruising, else its speed now
		bool bCruising = false; // undamaged traffic under way along the road; anything else is in the way or wrecked
		bool bInView = false;
		float HalfAcrossCm = 100.0f; // half of what it covers across the road, as it lies now
		bool bFixed = false; // a prop, a vehicle the player placed or a runaway lorry: never moved or taken away
		bool bQueued = false; // undamaged traffic that is standing because it must: it will move on, so it is no wreck
		float StandingSec = 0.0f; // for how long
	};

	/** How the motorway differs from Rush Hour, whose values these are. */
	struct FeedRules
	{
		int OnTheWay = FeedOnTheWay;
		int LastVehicles = FeedLastVehicles;
		float BehindCm = FeedDistanceCm;             // where they come in when they come up from behind,
		float AheadCm = FeedDistanceCm;              // and when they come from ahead
		float SlowestShare = 0.5f;                   // of the usual speed, for one from ahead
		float ClearUnseenCm = FeedPileCm;            // a wreck in the way and out of view goes when this far off
		float IdleUnseenCm = FeedWreckUnseenCm;      // one out of view that keeps its distance can be used again when this far off
		float WreckUnseenCm = FeedWreckUnseenCm;     // a wreck out of view can be replaced when this far off,
		float WreckLastUnseenCm = FeedWreckUnseenCm; // or this far when there is no other way to send more
		float WreckLastSeenCm = FeedWreckLastCm;     // and one in view this far
		bool bBrakes = false;                        // traffic brakes and queues (TrafficFlow), so it needs room to
		float PassedUnseenCm = FeedPassedCm;         // one this far past the player can be used again when out of view,
		float PassedSeenCm = FeedDistanceCm;         // and this far past even in view
		float QueuedShare = 0.0f;                    // how much one that queues counts towards OnTheWay
		bool bReusesStuck = false;                   // one out of view that has stood for long can be used again
	};

	/**
	 * For a one-way layout with this many vehicles of its own. OutMaxVehicles is for PlanTrafficFeed.
	 * ViewDistance is the graphics level, 0 for Low: on a slow PC fewer come, as each in view costs.
	 */
	VDS_CORE_API FeedRules GetHighwayFeedRules(int LayoutVehicles, int& OutMaxVehicles, int ViewDistance = 3);
	constexpr float FeedStuckSec = 10.0f;     // standing for this long is stuck,
	constexpr float FeedStuckCm = 2500.0f;    // and can be used again this far from the player
	constexpr float FeedLookAwaySec = 2.0f;   // out of view for this long before it counts as that
	constexpr float HighwayFeedIntervalSec = 1.25f;
	constexpr int HighwayMostVehicles = 40;      // that may drive at once without costing too much, unless the layout has more

	struct FeedStep
	{
		/**
		 * Clear: an old wreck is taken away, as all four lanes are blocked, and nothing is sent for it.
		 * Pace: one already on that side of the player changes speed where it is.
		 */
		enum class Kind : uint8_t { None, Clear, Pace, Move, Add, Replace };
		Kind What = Kind::None;
		int Index = -1;      // the vehicle to take away, pace or move
		float X = 0.0f;
		float LaneY = 0.0f;
		float SpeedMps = 0.0f;
	};

	/**
	 * The next vehicle to send, all traffic driving towards +X. Vehicles leaves out the player's.
	 * It comes up behind the player, or from ahead when the player is about as fast or faster, at a speed that differs
	 * from the player's. Ask often, to have the way cleared; one is sent only with bMaySend. Turn goes up by one for each sent.
	 */
	VDS_CORE_API FeedStep PlanTrafficFeed(const std::vector<FeedVehicle>& Vehicles, float PlayerX, float PlayerSpeedXMps,
		float TrafficSpeedMps, int MaxVehicles, int Turn, float CameraX, bool bMaySend = true,
		const FeedRules& Rules = FeedRules());

	struct FeedSpot
	{
		float X = 0.0f;
		float LaneY = 0.0f;
	};
	constexpr int FreshTrafficVehicles = 8; // wanted on the way to the junction when the player gets a fresh car
	constexpr float FreshMeetSec = 3.5f;    // about how long the player takes from the start to the traffic

	/**
	 * The player has a fresh car at the start, which the traffic sent after the last one has left behind: the next vehicle to
	 * put back where the layout has its traffic when it starts. Spots holds those places, in any order. Ask every frame
	 * until it gives none: the change of car hides it only for a moment. MeetX is where the player gets to the traffic.
	 */
	VDS_CORE_API FeedStep PlanFreshTraffic(const std::vector<FeedVehicle>& Vehicles, const std::vector<FeedSpot>& Spots,
		float MeetX, float TrafficSpeedMps, int MaxVehicles);
	/** For Rush Hour until the fresh car is on the main road: more come from nearer, so that there are still some for a player who waits. */
	VDS_CORE_API FeedRules GetFreshFeedRules();
}
