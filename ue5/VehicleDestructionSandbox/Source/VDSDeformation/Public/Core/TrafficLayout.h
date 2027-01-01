// Crash layouts, the road they stand on and the rules they must meet. See docs/highways.md.
#pragma once

#include "ChallengeRules.h"
#include "DeformationLattice.h"
#include <string>
#include <vector>

namespace VDS
{
	/** Road dimensions in cm. +X is the near carriageway's direction; -Y is the near side, where the side and slip roads join. */
	namespace Road
	{
		// The original 600 m stretch, and both ends of the whole road.
		constexpr float CentreMinX = -9000.0f;
		constexpr float CentreMaxX = 51000.0f;
		constexpr float MinX = -189000.0f;
		constexpr float MaxX = 411000.0f;
		// The road is drawn and collides in stretches; the original one is number CentreStretch.
		constexpr float StretchLength = 60000.0f;
		constexpr int StretchCount = 10;
		constexpr int CentreStretch = 3;

		constexpr float HalfW = 1000.0f; // the near carriageway, barrier face to barrier face
		// The older layouts were laid out on a 16 m road. Their vehicles, barrels and posts keep those positions.
		constexpr float LegacyHalfW = 800.0f;
		constexpr float LaneWidth = 360.0f;
		constexpr float LaneY[4] = { -540.0f, -180.0f, 180.0f, 540.0f };

		// The central barrier, the far carriageway for traffic towards -X, and its outer barrier.
		constexpr float CentralBarrierY = 1045.0f;
		constexpr float BarrierHalfW = 45.0f;
		constexpr float FarMinY = CentralBarrierY + BarrierHalfW;
		constexpr float FarMaxY = FarMinY + 2.0f * HalfW;
		constexpr float FarCentreY = FarMinY + HalfW;
		constexpr float OuterBarrierY = FarMaxY + BarrierHalfW;
		constexpr float SideRoadEndY = -4400.0f;

		// Junction T-Bone: the hero drives +Y in the left-hand lane of a two-lane side road.
		constexpr float TBoneHeroX = 8000.0f;
		constexpr float TBoneHeroY = -3200.0f;
		constexpr float SideRoadCentreX = TBoneHeroX - 250.0f;
		constexpr float SideRoadHalfW = 500.0f;
		constexpr float SideRoadGapHalfW = 600.0f; // the break in the barrier and footway

		// Slip-Road Merge: a single-lane on-ramp whose centreline crosses the highway edge at MergeX.
		constexpr float MergeX = 7000.0f;
		constexpr float SlipYawDeg = 15.0f;
		constexpr float SlipHalfW = 350.0f;
		constexpr float SlipRunUp = 2500.0f;

		// Breakable posts and barrels stand on the hard shoulders, against the barriers and clear of the edge lines.
		constexpr float RoadsidePoleY = 950.0f;
		constexpr float RoadsideBarrelY = 920.0f;
		// In a contraflow the drums stand on the hard shoulders too, out of every lane.
		constexpr float ShoulderDrumY = 870.0f;
		// People on the hard shoulders, on alternate sides starting on the near one.
		constexpr float ShoulderPeopleY = 740.0f;
		constexpr float ShoulderPeopleX[4] = { 1200.0f, 4200.0f, 7400.0f, 11800.0f };
		constexpr float ShoulderPersonHalf = 40.0f;
		constexpr float PersonOpeningSpareCm = 300.0f; // kept between people and the mouth of a joining road

		// Along the road: one of each is at the X given, and the rest repeat at the spacing.
		constexpr float GantryX = 4500.0f;
		constexpr float GantrySpacing = 60000.0f;
		constexpr float BridgeX = 17600.0f;
		constexpr float BridgeSpacing = 65000.0f;
		constexpr float LampX = -6000.0f;
		constexpr float LampSpacing = 4400.0f;
		constexpr float MarkerSpacing = 10000.0f;
		/** Where the works barrier closes the far carriageway in a contraflow. */
		constexpr float WorksBarrierX = 3000.0f;
		constexpr float WorksBarrierHalfLength = 25.0f;
	}

	/** Layouts are numbered in the order G steps through them, as for the game modes. */
	namespace Layouts
	{
		constexpr int TBone = 0;
		constexpr int SlipRoad = 1;
		constexpr int Pileup = 2;
		constexpr int Gridlock = 3;
		constexpr int HeadOn = 4;
		constexpr int Convoy = 5;
		constexpr int Stress = 6;
		constexpr int Count = 7;
	}

	constexpr int MinTrafficVehicles = 5;
	constexpr int MaxTrafficVehicles = 150;
	constexpr float MinTrafficSpeedKmh = 20.0f;
	constexpr float MaxTrafficSpeedKmh = 160.0f;
	constexpr float TrafficSpeedStepKmh = 5.0f;
	/** In the contraflow layouts drums stand at least this far from a ramp. */
	constexpr float DrumRampGapCm = 600.0f;

	/** Speed is that of the fastest traffic; vehicles do not count the player's. */
	struct LayoutSettings
	{
		float SpeedKmh = 70.0f;
		int Vehicles = 24;
	};

	VDS_CORE_API LayoutSettings GetStandardSettings(int Layout);
	/** What to keep saved: what was saved before, with only the values that have just changed. */
	VDS_CORE_API LayoutSettings MergeChangedSettings(const LayoutSettings& Saved, const LayoutSettings& Before, const LayoutSettings& After);
	VDS_CORE_API int ClampVehicleCount(int Count);
	VDS_CORE_API float ClampTrafficSpeed(float SpeedKmh);
	/** The next multiple of five or standard number above (Direction > 0) or below. */
	VDS_CORE_API int StepVehicleCount(int Layout, int Count, int Direction);
	VDS_CORE_API float StepTrafficSpeed(float SpeedKmh, int Direction);
	/** The menu's choices: amount 0 to 3 (quiet to packed) and speed 0 to 2 (slow to fast), rounded and limited. */
	VDS_CORE_API LayoutSettings GetChosenSettings(int Layout, int Amount, int Speed);
	/** The choice nearest to a number or speed, the standard one where two are as near. */
	VDS_CORE_API int NearestAmount(int Layout, int Vehicles);
	VDS_CORE_API int NearestSpeed(int Layout, float SpeedKmh);
	/** How far spacing is stretched: above the standard speed only. */
	VDS_CORE_API float SpacingStretch(int Layout, float SpeedKmh);

	/** Lane 0 to 3 of the near carriageway nearest to Y. */
	VDS_CORE_API int NearLaneIndex(float Y);
	/** The one rule for which way traffic drives, in degrees of yaw: 0 is +X. */
	VDS_CORE_API float LaneHeadingDeg(int Layout, int Lane);
	VDS_CORE_API float TrafficHeadingDeg(int Layout, float X, float Y);
	/** True when the layout has oncoming lanes, with OutY set to the line between the two directions. */
	VDS_CORE_API bool GetContraflowDivider(int Layout, float& OutY);

	enum class LayoutPropType : uint8_t { Ramp, Blockade, Drums };

	/** Half length and half width along the object's own heading. */
	struct Size2
	{
		float X = 0.0f;
		float Y = 0.0f;
	};

	struct LayoutBox
	{
		float X = 0.0f;
		float Y = 0.0f;
		float YawDeg = 0.0f;
		Size2 Half;
	};

	struct LayoutVehicle
	{
		float X = 0.0f;
		float Y = 0.0f;
		float YawDeg = 0.0f;
		VehicleCategory Category = VehicleCategory::Car;
		float SpeedShare = 0.0f; // of the layout's speed; 0 is parked
		bool bPlayer = false;
	};

	struct LayoutProp
	{
		float X = 0.0f;
		float Y = 0.0f;
		float YawDeg = 0.0f;
		LayoutPropType Type = LayoutPropType::Ramp;
	};

	struct TrafficPlan
	{
		int Layout = 0;
		std::vector<LayoutVehicle> Vehicles; // the player's first
		std::vector<LayoutProp> Props;
		// Junction layouts only: traffic goes round from LoopMinX + LoopLength back to LoopMinX.
		float LoopMinX = 0.0f;
		float LoopLength = 0.0f;
	};

	/** Traffic this near a road end is moved to the other end, when that can be done unseen. */
	constexpr float EndZoneCm = 5000.0f;

	/** One lane's traffic near a road end. */
	struct EndQueueVehicle
	{
		float ToEndCm = 0.0f;      // from its centre
		float HalfLengthCm = 0.0f;
		float SpeedMps = 0.0f;     // now
		float CruiseMps = 0.0f;    // what it drives at when not held
		bool bHeld = false;        // already braking or stopped for the end
	};

	/**
	 * For one lane's traffic, in any order: true for each that is to brake or stay stopped. The first stops short of
	 * the end, and each of the others a gap short of where the one in front that is stopped or stopping comes to rest.
	 */
	VDS_CORE_API std::vector<bool> PlanEndQueue(const std::vector<EndQueueVehicle>& Lane);

	/** True when somebody at road level on the near side, anywhere from X0 to X1 at Y, is well clear of a joining road. */
	VDS_CORE_API bool IsClearOfOpenings(int Layout, float X0, float X1, float Y);

	VDS_CORE_API Size2 GetPropHalfSize(LayoutPropType Type);
	VDS_CORE_API LayoutVehicle GetHeroStart(int Layout);
	/** The box on the road for something of this size and heading. */
	VDS_CORE_API OrientedBox MakeRoadBox(const LayoutBox& Box);
	/** True when the two come within Gap of each other. */
	VDS_CORE_API bool BoxesTouch(const LayoutBox& A, const LayoutBox& B, float Gap);
	/** Moves a place off the road to the nearest one where the object fits. */
	VDS_CORE_API void MoveOntoRoad(int Layout, LayoutBox& Box);

	/**
	 * Where an aimed object goes: Box holds its size and the place aimed at, and comes back on the road,
	 * facing as the traffic there does, then turned by TurnDeg.
	 */
	VDS_CORE_API void FitPlacement(int Layout, float TurnDeg, LayoutBox& Box);
	/** Slides a box along its heading to the nearest place on the road touching nothing in Others, if there is one. */
	VDS_CORE_API void MoveClear(int Layout, LayoutBox& Box, const std::vector<LayoutBox>& Others);

	/** Rows of traffic and props at their design positions, before real sizes are known. */
	VDS_CORE_API TrafficPlan DesignLayout(int Layout, int Vehicles, float SpeedKmh, VehicleCategory Hero);
	/**
	 * Moves things apart so that nothing overlaps and no traffic starts behind an obstacle.
	 * HalfSizes follows Plan.Vehicles. Nothing is put where something in Taken already stands.
	 */
	VDS_CORE_API void SpaceLayout(TrafficPlan& Plan, const std::vector<Size2>& HalfSizes, const std::vector<LayoutBox>& Taken);
	/** The first rule a layout breaks, or nothing if it meets them all. */
	VDS_CORE_API std::string ValidateLayout(const TrafficPlan& Plan, const std::vector<Size2>& HalfSizes, int Vehicles);
}
