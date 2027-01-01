// Keeps traffic coming at the player in Rush Hour on the junction layouts. See docs/highways.md section 4.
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
		bool bFixed = false; // a prop, or a vehicle the player placed: only in the way
	};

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
		float TrafficSpeedMps, int MaxVehicles, int Turn, float CameraX, bool bMaySend = true);
}
