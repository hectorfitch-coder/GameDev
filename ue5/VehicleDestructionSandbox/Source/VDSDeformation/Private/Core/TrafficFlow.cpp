#include "Core/TrafficFlow.h"

#include <algorithm>
#include <cmath>

namespace VDS
{
	bool IsOpenHighway(int Layout)
	{
		return Layout == Layouts::Pileup || Layout == Layouts::Gridlock;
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

		/** The fastest the vehicle can go if it keeps to, or moves to, the lane at LaneY. OutGap is how far off what holds it up is. */
		float LaneSpeed(const std::vector<FlowVehicle>& Vehicles, size_t Index, float LaneY, float Brake, bool bMoving, float* OutGap = nullptr)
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
				float Stop = Other.bObstacle ? FlowObstacleGapCm : FlowQueueGapCm;
				if (bLeaving) Stop = Me.SinceChangeSec > FlowStuckSec ? 0.5f * FlowPassingGapCm : FlowPassingGapCm;
				const bool bStanding = Other.SpeedMps < FlowStandingMps;
				if (Me.bLate && !Other.bPlayer && (Other.bObstacle || bStanding)
					&& Gap > FlowLateShare * 100.0f * Me.SpeedMps * Me.SpeedMps / (2.0f * Brake)) continue;
				const float Safe = SafeSpeedMps(Gap - Stop, Other.SpeedMps, Brake);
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
			Order = { Me.WantedMps, Me.LaneY, Me.LaneY, 0.0f, false };
			if (!Me.bDrives) continue;

			bool bChanging = IsChanging(Me);
			float Gap = 1.0e9f;
			float Safe = LaneSpeed(Vehicles, i, Me.LaneY, Brake, bChanging, &Gap);
			const bool bLong = Me.HalfAlongCm > FlowLongCm;
			const bool bStuck = bChanging && Me.SpeedMps < 0.5f && Me.SinceChangeSec >= FlowStuckSec && Safe < 1.0f;
			const bool bHeldUp = !bChanging && Me.SinceChangeSec >= FlowChangeWaitSec && Safe < 0.75f * Me.WantedMps && Gap < FlowLookCm
				&& (bLong ? Gap > FlowLongRoomCm && Me.SpeedMps >= FlowLongMps : Gap > 0.8f * FlowObstacleGapCm);
			if (bStuck || (bHeldUp && !Me.bLate))
			{
				const int Lane = NearLaneIndex(Me.LaneY);
				float Best = std::max(Safe + 2.0f, 1.3f * Safe);
				for (const int Next : { Lane + 1, Lane - 1 })
				{
					if (Next < 0 || Next > 3) continue;
					// As if already across, for what the lane offers; then whether it can get there.
					const float Y = Me.Y;
					Me.Y = Road::LaneY[Next];
					const float Offers = LaneSpeed(Vehicles, i, Road::LaneY[Next], Brake, false);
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

			// Across the road at a steady pace, straightening up over the last of the way.
			const float Across = Me.LaneY - Me.Y;
			const float Turn = std::min(FlowMostTurnDeg, std::asin(std::min(1.0f, FlowSidewaysMps / std::max(Me.SpeedMps, FlowSidewaysMps))) * 57.29578f);
			Order.HeadingDeg = bChanging || std::fabs(Across) > 30.0f ? Turn * std::clamp(Across / 120.0f, -1.0f, 1.0f) : 0.0f;
			Order.TrackY = Me.Y + std::clamp(Across, -60.0f, 60.0f);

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
