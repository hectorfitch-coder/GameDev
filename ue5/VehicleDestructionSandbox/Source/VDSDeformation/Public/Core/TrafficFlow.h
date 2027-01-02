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
	constexpr float FlowObstacleGapCm = 1400.0f;  // and to a wreck or object, with room to pull out round it
	constexpr float FlowPassingGapCm = 200.0f;    // and to what is being pulled out round
	constexpr float FlowSideGapCm = 30.0f;
	constexpr float FlowLookCm = 15000.0f;        // how far ahead a reason to change lane is looked for
	constexpr float FlowLateShare = 0.33f;        // of its braking distance, when one that is late sees what it will hit
	constexpr float FlowStandingMps = 2.0f;
	constexpr float FlowChangeWaitSec = 3.0f;     // between two lane changes
	constexpr float FlowSidewaysMps = 1.8f;       // across the road, at most
	constexpr float FlowLongSidewaysMps = 1.2f;   // for a long vehicle
	constexpr float FlowMostTurnDeg = 30.0f;      // off the road's direction, when slow
	constexpr float FlowLongCm = 350.0f;          // half length from which a vehicle turns too slowly to pull out from a stand
	constexpr float FlowLongRoomCm = 4500.0f;     // and wants this much road to change lane in,
	constexpr float FlowLongMps = 8.0f;           // at this speed or more
	constexpr float FlowStuckSec = 4.0f;          // standing between lanes for this long, it looks for another way

	struct FlowVehicle
	{
		float X = 0.0f;
		float Y = 0.0f;
		float HalfAlongCm = 220.0f;  // half of what it covers along and across the road, as it lies now; for one that drives, as if straight
		float HalfAcrossCm = 95.0f;
		float SpeedMps = 0.0f;       // along the road, now
		float YawDeg = 0.0f;         // off the road's direction, now
		float WantedMps = 0.0f;      // what it drives at with nothing in its way
		float LaneY = 0.0f;          // the lane it is in or moving to
		float SinceChangeSec = 1000.0f;
		bool bDrives = false;        // traffic to plan for; anything else is only in the way
		bool bObstacle = false;      // a wreck or an object, which is not going to move on
		bool bProp = false;          // a barrier, ramp or drums, there from the start: late drivers see it too
		bool bPlayer = false;
		bool bLate = false;          // brakes too late for a wreck or the queue behind it
	};

	struct FlowOrder
	{
		float TargetMps = 0.0f;      // what to hand to the cruise control: 0 is brakes on
		float LaneY = 0.0f;
		float HeadingDeg = 0.0f;     // to ask for from where it is now: 0 is along the road. Further than wanted for a long vehicle, which answers slowly
		bool bChangesLane = false;   // from this step on
	};

	/** True when traffic on this layout can keep coming: a one-way road without a junction. */
	VDS_CORE_API bool IsOpenHighway(int Layout);

	/** Moves a layout's barriers and drums out of the way of traffic that keeps coming: into one closed lane, or to the roadside. Before SpaceLayout. */
	VDS_CORE_API void OpenLanesForFlow(TrafficPlan& Plan);

	/** The fastest it can go with this much road in front of where it has to stop, behind something at AheadMps. */
	VDS_CORE_API float SafeSpeedMps(float RoomCm, float AheadMps, float BrakeMps2);
	/** The gap one at SpeedMps needs behind another at AheadMps, so as not to have to brake hard. */
	VDS_CORE_API float RoomNeededCm(float SpeedMps, float AheadMps);

	/** One order for each vehicle, all traffic driving towards +X. Grip is the road's, 1 when dry. */
	VDS_CORE_API std::vector<FlowOrder> PlanTrafficFlow(const std::vector<FlowVehicle>& Vehicles, float Grip = 1.0f);
}
