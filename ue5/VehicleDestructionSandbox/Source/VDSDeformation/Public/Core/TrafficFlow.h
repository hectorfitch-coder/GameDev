// How motorway traffic drives: it keeps its distance, queues, changes lane, and now and then brakes too late.
// See docs/highways.md section 4.
#pragma once

#include "TrafficLayout.h"
#include <cstdint>
#include <vector>

namespace VDS
{
	constexpr float FlowStepSec = 0.25f;          // how often it is planned
	constexpr float FlowBrakeMps2 = 4.0f;         // braking planned for: less than a vehicle can do on a dry road
	constexpr float FlowReactionSec = 0.6f;
	constexpr float FlowQueueGapCm = 400.0f;      // left to a vehicle ahead when standing
	constexpr float FlowObstacleGapCm = 1000.0f;  // and to a wreck or object, with room to pull out round it
	constexpr float FlowPassingGapCm = 200.0f;    // and to what is being pulled out round
	constexpr float FlowSideGapCm = 30.0f;
	constexpr float FlowLookCm = 15000.0f;        // how far ahead a reason to change lane is looked for
	constexpr float FlowLateShare = 0.33f;        // of its braking distance, when one that is late sees what it will hit
	constexpr float FlowStandingMps = 2.0f;
	constexpr float FlowChangeWaitSec = 3.0f;     // between two lane changes
	constexpr float FlowSidewaysMps = 1.8f;       // across the road, at most

	struct FlowVehicle
	{
		float X = 0.0f;
		float Y = 0.0f;
		float HalfAlongCm = 220.0f;  // half of what it covers along and across the road, as it lies now
		float HalfAcrossCm = 95.0f;
		float SpeedMps = 0.0f;       // along the road, now
		float WantedMps = 0.0f;      // what it drives at with nothing in its way
		float LaneY = 0.0f;          // the lane it is in or moving to
		float TrackY = 0.0f;         // where across the road it is steering for now
		float SinceChangeSec = 1000.0f;
		bool bDrives = false;        // traffic to plan for; anything else is only in the way
		bool bObstacle = false;      // a wreck or an object, which is not going to move on
		bool bPlayer = false;
		bool bLate = false;          // brakes too late for a wreck or the queue behind it
	};

	struct FlowOrder
	{
		float TargetMps = 0.0f;      // what to hand to the cruise control: 0 is brakes on
		float LaneY = 0.0f;
		float TrackY = 0.0f;
		bool bChangesLane = false;   // from this step on
	};

	/** True when traffic on this layout can keep coming: a one-way road without a junction. */
	VDS_CORE_API bool IsOpenHighway(int Layout);

	/** The fastest it can go with this much road in front of where it has to stop, behind something at AheadMps. */
	VDS_CORE_API float SafeSpeedMps(float RoomCm, float AheadMps, float BrakeMps2);
	/** The gap one at SpeedMps needs behind another at AheadMps, so as not to have to brake hard. */
	VDS_CORE_API float RoomNeededCm(float SpeedMps, float AheadMps);

	/** One order for each vehicle, all traffic driving towards +X. Grip is the road's, 1 when dry. */
	VDS_CORE_API std::vector<FlowOrder> PlanTrafficFlow(const std::vector<FlowVehicle>& Vehicles, float Grip = 1.0f);
}
