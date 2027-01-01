#include "Core/TrafficFlow.h"

#include <algorithm>
#include <cmath>

namespace VDS
{
	bool IsOpenHighway(int Layout)
	{
		return Layout == Layouts::Pileup || Layout == Layouts::Gridlock;
	}

	void OpenLanesForFlow(TrafficPlan& Plan)
	{
		if (!IsOpenHighway(Plan.Layout)) return;
		int Blockades = 0;
		for (LayoutProp& Prop : Plan.Props)
		{
			if (Prop.Type == LayoutPropType::Ramp) continue;
			if (Plan.Layout == Layouts::Pileup)
			{
				Prop.Y = -Road::ShoulderDrumY;
				continue;
			}
			Prop.Y = Road::LaneY[0];
			if (Prop.Type == LayoutPropType::Blockade) Prop.X += 500.0f * static_cast<float>(Blockades++);
		}
	}

	float SafeSpeedMps(float RoomCm, float AheadMps, float BrakeMps2)
	{
		// From Gipps' car-following model: both brake equally hard, this one a reaction time later.
		const float Lag = BrakeMps2 * FlowReactionSec;
		const float Ahead = std::max(AheadMps, 0.0f);
		const float Under = Lag * Lag + Ahead * Ahead + 2.0f * BrakeMps2 * RoomCm * 0.01f;
		return Under <= 0.0f ? 0.0f : std::max(0.0f, std::sqrt(Under) - Lag);
	}

	float RoomNeededCm(float SpeedMps, float AheadMps)
	{
		const float Ahead = std::max(AheadMps, 0.0f);
		const float Braking = std::max(0.0f, SpeedMps * SpeedMps - Ahead * Ahead) / (2.0f * FlowBrakeMps2);
		return FlowObstacleGapCm + 100.0f * (Braking + SpeedMps * FlowReactionSec);
	}

	namespace
	{
		bool IsChanging(const FlowVehicle& V)
		{
			return std::fabs(V.Y - V.LaneY) > 60.0f;
		}

		/** What a vehicle covers across the road, now and until it is in its lane. */
		void GetBand(const FlowVehicle& V, float LaneY, float& OutMin, float& OutMax)
		{
			OutMin = std::min(V.Y, LaneY) - V.HalfAcrossCm;
			OutMax = std::max(V.Y, LaneY) + V.HalfAcrossCm;
		}

		bool IsInWay(const FlowVehicle& Me, float LaneY, const FlowVehicle& Other)
		{
			float MyMin, MyMax, ItsMin, ItsMax;
			GetBand(Me, LaneY, MyMin, MyMax);
			GetBand(Other, Other.bDrives ? Other.LaneY : Other.Y, ItsMin, ItsMax);
			return ItsMin < MyMax + FlowSideGapCm && ItsMax > MyMin - FlowSideGapCm;
		}

		/** The fastest the vehicle can go if it keeps to, or moves to, the lane at LaneY, or will have to LeadCm further on. OutGap is how far off what holds it up is. */
		float LaneSpeed(const std::vector<FlowVehicle>& Vehicles, size_t Index, float LaneY, float Brake, bool bMoving,
			float LeadCm = 0.0f, float* OutGap = nullptr)
		{
			const FlowVehicle& Me = Vehicles[Index];
			FlowVehicle InLane = Me;
			InLane.Y = LaneY;
			float Speed = Me.WantedMps;
			for (size_t i = 0; i < Vehicles.size(); ++i)
			{
				const FlowVehicle& Other = Vehicles[i];
				if (i == Index || Other.X <= Me.X || !IsInWay(Me, LaneY, Other)) continue;
				const float Gap = (Other.X - Other.HalfAlongCm) - (Me.X + Me.HalfAlongCm);
				// Already side by side and only brushing past: nothing ahead to stop for.
				if (Gap < 0.0f && Other.X - Me.X < 0.5f * Me.HalfAlongCm) continue;
				const bool bLeaving = bMoving && !IsInWay(InLane, LaneY, Other);
				const bool bStanding = Other.SpeedMps < FlowStandingMps;
				float Stop = Other.bObstacle || (Other.bPlayer && bStanding) ? FlowObstacleGapCm : FlowQueueGapCm;
				if (bLeaving) Stop = Me.SinceChangeSec > FlowStuckSec ? 0.5f * FlowPassingGapCm : FlowPassingGapCm;
				if (Me.bLate && !Other.bPlayer && !Other.bProp && (Other.bObstacle || bStanding)
					&& Gap > FlowLateShare * 100.0f * Me.SpeedMps * Me.SpeedMps / (2.0f * Brake)) continue;
				const float Safe = SafeSpeedMps(Gap - Stop - LeadCm, Other.SpeedMps, Brake);
				if (Safe >= Speed) continue;
				Speed = Safe;
				if (OutGap) *OutGap = Gap;
			}
			// The road's end, like something standing there.
			Speed = std::min(Speed, SafeSpeedMps(Road::MaxX - 500.0f - Me.X - Me.HalfAlongCm, 0.0f, Brake));
			return Speed;
		}

		/** Nobody beside it or coming up in the lane who would have to brake hard. */
		bool HasRoomBehind(const std::vector<FlowVehicle>& Vehicles, size_t Index, float LaneY)
		{
			const FlowVehicle& Me = Vehicles[Index];
			FlowVehicle InLane = Me;
			InLane.Y = LaneY;
			for (size_t i = 0; i < Vehicles.size(); ++i)
			{
				const FlowVehicle& Other = Vehicles[i];
				if (i == Index || !IsInWay(InLane, LaneY, Other)) continue;
				const float Apart = std::fabs(Other.X - Me.X) - Other.HalfAlongCm - Me.HalfAlongCm;
				if (Other.bObstacle && Other.X < Me.X && Apart > 50.0f) continue; // it won't come any nearer
				if (Apart < 300.0f) return false;
				if (Other.X < Me.X && Other.SpeedMps > 0.5f
					&& Apart < RoomNeededCm(Other.SpeedMps, Me.SpeedMps) - FlowObstacleGapCm + FlowQueueGapCm) return false;
			}
			return true;
		}
	}

	std::vector<FlowOrder> PlanTrafficFlow(const std::vector<FlowVehicle>& InVehicles, float Grip)
	{
		std::vector<FlowVehicle> Vehicles = InVehicles; // lanes chosen here are seen by those planned after
		std::vector<FlowOrder> Orders(Vehicles.size());
		const float Brake = FlowBrakeMps2 * std::clamp(Grip, 0.3f, 1.0f);
		for (size_t i = 0; i < Vehicles.size(); ++i)
		{
			FlowVehicle& Me = Vehicles[i];
			FlowOrder& Order = Orders[i];
			Order = { Me.WantedMps, Me.LaneY, 0.0f, false };
			if (!Me.bDrives) continue;

			bool bChanging = IsChanging(Me);
			float Safe = LaneSpeed(Vehicles, i, Me.LaneY, Brake, bChanging);
			// A long vehicle looks for another lane sooner.
			const bool bLong = Me.HalfAlongCm > FlowLongCm;
			const float Lead = bLong ? FlowLongRoomCm : 0.0f;
			float Gap = 1.0e9f;
			const float Ahead = LaneSpeed(Vehicles, i, Me.LaneY, Brake, bChanging, Lead, &Gap);
			const bool bStuck = bChanging && Me.SpeedMps < 0.5f && Me.SinceChangeSec >= FlowStuckSec && Safe < 1.0f;
			const bool bHeldUp = !bChanging && Me.SinceChangeSec >= FlowChangeWaitSec && Ahead < 0.75f * Me.WantedMps && Gap < FlowLookCm
				&& (bLong ? Gap > FlowLongRoomCm && Me.SpeedMps >= FlowLongMps : Gap > 0.8f * FlowObstacleGapCm);
			if (bStuck || (bHeldUp && !Me.bLate))
			{
				const int Lane = NearLaneIndex(Me.LaneY);
				float Best = std::max(Ahead + 2.0f, 1.3f * Ahead);
				for (const int Next : { Lane + 1, Lane - 1 })
				{
					if (Next < 0 || Next > 3) continue;
					// As if already across, for what the lane offers; then whether it can get there.
					const float Y = Me.Y;
					Me.Y = Road::LaneY[Next];
					const float Offers = LaneSpeed(Vehicles, i, Road::LaneY[Next], Brake, false, Lead);
					Me.Y = Y;
					if (Offers <= Best || !HasRoomBehind(Vehicles, i, Road::LaneY[Next])) continue;
					if (LaneSpeed(Vehicles, i, Road::LaneY[Next], Brake, true) < std::min(FlowStandingMps + 0.5f, Me.SpeedMps)) continue;
					Best = Offers;
					Order.LaneY = Road::LaneY[Next];
					Order.bChangesLane = true;
				}
				if (Order.bChangesLane)
				{
					Me.LaneY = Order.LaneY;
					bChanging = true;
					Safe = LaneSpeed(Vehicles, i, Me.LaneY, Brake, true);
				}
			}

			// Across the road at a steady pace, easing off over the last of the way.
			const float Pace = (bLong ? 0.5f : 0.9f) * 0.01f * (Me.LaneY - Me.Y);
			const float Most = bLong ? FlowLongSidewaysMps : FlowSidewaysMps;
			const float Turn = std::clamp(57.29578f * std::asin(std::clamp(std::clamp(Pace, -Most, Most) / std::max(Me.SpeedMps, 1.0f), -1.0f, 1.0f)), -FlowMostTurnDeg, FlowMostTurnDeg);
			const float Push = std::clamp(Me.HalfAlongCm * Me.HalfAlongCm / (240.0f * 240.0f), 1.0f, 10.0f);
			Order.HeadingDeg = std::clamp(Me.YawDeg + Push * (Turn - Me.YawDeg), -60.0f, 60.0f);

			if (Safe >= Me.SpeedMps)
			{
				// One that stands waits until it has somewhere to go.
				Order.TargetMps = Me.SpeedMps < 0.5f && Safe < std::min(2.5f, 0.5f * Me.WantedMps) ? 0.0f : Safe;
			}
			else if (Me.SpeedMps < 3.0f)
			{
				Order.TargetMps = Safe < 1.0f ? 0.0f : Safe;
			}
			else
			{
				// The cruise control does nothing about the first 1.5 m/s too fast.
				Order.TargetMps = Me.SpeedMps - Safe > 0.3f ? std::max(0.2f, Safe - 1.6f) : Safe;
			}
		}
		return Orders;
	}
}
