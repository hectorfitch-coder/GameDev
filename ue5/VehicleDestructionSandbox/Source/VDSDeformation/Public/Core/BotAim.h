// How the test bot's `aim` driver meets the marked vehicle. See docs/game-modes.md.
#pragma once

#include "TrafficLayout.h"
#include <vector>

namespace VDS
{
	/**
	 * The player's car as the bot reckons it, fitted by eye to the vehicle's forces: full throttle is 1480 cm/s2 times
	 * the road's grip, less a little damping, so there is no top speed to speak of.
	 */
	struct BotCar
	{
		float X = 0.0f;
		float Y = 0.0f;
		float YawDeg = 0.0f;
		float YawRateDeg = 0.0f;
		float SpeedCm = 0.0f; // forwards, per second
		float GripG = 1.09f;  // as CarHandlingSpec
		float WheelBaseCm = 288.0f;
	};

	/** Steer and throttle are as the car takes them. It does not go into reverse. */
	VDS_CORE_API void StepBotCar(BotCar& Car, float Steer, float Throttle, float Friction, float Seconds);
	/** Flat out from a standstill, how long before the car catches what starts GapCm ahead at this speed along the road. */
	VDS_CORE_API float SecondsToCatch(float GapCm, float SpeedCm, float Friction);

	/** Anything that can be run into: a vehicle or a prop. */
	struct BotObject
	{
		LayoutBox Box;
		float VelX = 0.0f; // cm/s
		float VelY = 0.0f;
		bool bMark = false;
	};

	struct BotAimInput
	{
		BotCar Car;
		Size2 Half;
		// Where the run started and the way the car faced: the line that offsets are measured across.
		float StartX = 0.0f;
		float StartY = 0.0f;
		float StartYawDeg = 0.0f;
		int Layout = 0;
		float Friction = 0.92f;
		float DelaySeconds = 0.0f; // from deciding to set off to doing so
		bool bWaiting = false;     // still at a junction's start
	};

	struct BotAimCommand
	{
		float Offset = 0.0f;   // to the right of the start line, for AimSteer
		float Throttle = 1.0f; // below zero is the brake
		bool bSetOff = false;  // while waiting: leave after the delay
	};

	/**
	 * Tries a number of short drives against everything carrying on as it is, and takes the best: one that touches the
	 * mark first if there is one, else one that keeps clear and gets nearer. Off the junctions it changes lane through
	 * gaps and goes round what is in the way. At a junction it waits until setting off would meet the mark.
	 */
	VDS_CORE_API BotAimCommand PlanAim(const BotAimInput& In, const std::vector<BotObject>& Objects, const BotAimCommand& Last);
	/** The steering that brings the car on to the line Offset across from the start line. */
	VDS_CORE_API float AimSteer(const BotAimInput& In, float Offset);

	/** What FollowRoad carries over from frame to frame. Start afresh with each car. */
	struct BotRoadState
	{
		float StuckSeconds = 0.0f; // asking to move and not moving
		float BackSeconds = 0.0f;  // left of backing away; zero when driving forwards
		float BackedCm = 0.0f;
		float RouteWait = 0.0f;    // until routes round wrecks are tried again
		float RouteY = 0.0f;
		float RouteSpeedCm = 0.0f;
	};

	struct BotControls
	{
		float Steer = 0.0f;
		float Throttle = 0.0f;
	};

	/**
	 * Drives along the near carriageway: in the lanes, off the hard shoulders, and at the nearest marked object ahead if
	 * there is one, changing lane for what else is in the way. With no mark ahead it goes slowly, for traffic to catch up.
	 * Stuck against something, it backs away while turning its nose along the road. SpeedCm is below zero in reverse.
	 */
	VDS_CORE_API BotControls FollowRoad(const BotCar& Car, const Size2& Half, const std::vector<BotObject>& Objects, float Friction,
		float Seconds, BotRoadState& State);
	/**
	 * Out of a side road square to the road: flat out while that will meet something marked, and otherwise slowing to turn along
	 * the road, short of the barrier. bOutTurn: time for FollowRoad to take over.
	 */
	VDS_CORE_API BotControls LeaveSideRoad(const BotCar& Car, const Size2& Half, const std::vector<BotObject>& Objects, float Friction,
		float StartYawDeg, bool& bOutTurn);
	/** Whether the car has missed everything at a junction: it is past the middle of the far lanes, with only the barrier ahead. */
	VDS_CORE_API bool HasCrossedJunction(int Layout, float Y);
}
