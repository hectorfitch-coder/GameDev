#include "Core/BotAim.h"
#include "Core/CarHandling.h"
#include <algorithm>
#include <cmath>

namespace VDS
{
	namespace
	{
		constexpr float BotDegToRad = 3.14159265f / 180.0f;
		constexpr float BotAccelCm = 1480.0f;
		constexpr float BotDamping = 0.08f;
		constexpr float BotTurnLagSeconds = 0.2f;
		constexpr float StepSeconds = 0.05f;
		constexpr float HorizonSeconds = 6.0f;
		// A knock further ahead than this may well be steered clear of later.
		constexpr float WorrySeconds = 2.0f;
		constexpr float ClearanceCm = 15.0f; // kept round everything but the mark

		// For FollowRoad.
		constexpr float LaneLimitCm = 600.0f;       // the outer lanes' middles are at 540, the hard shoulders begin at 720
		constexpr float LookAheadCm = 15000.0f;
		constexpr float ChaseSpeedCm = 4500.0f;
		constexpr float WaitSpeedCm = 1200.0f;      // above the 6 m/s at which being run into counts as the player's crash
		constexpr float SharpTurnSpeedCm = 800.0f;
		constexpr float PassSpeedCm = 600.0f;       // between wrecks close together
		constexpr float RouteStepSeconds = 0.1f;
		constexpr float RouteSeconds = 4.0f;        // how far ahead routes round wrecks are tried
		constexpr float TurnOutY = -1000.0f;         // where it turns out of a side road, at this speed
		constexpr float TurnOutSpeedCm = 600.0f;
		constexpr float StuckSpeedCm = 60.0f;
		constexpr float StuckAfterSeconds = 0.6f;
		constexpr float BackForSeconds = 2.5f;
		constexpr float BackAtLeastCm = 800.0f;     // room to steer round what it stood against

		struct BotDrive
		{
			float Offset1 = 0.0f;
			float Throttle1 = 1.0f;
			float SwitchAt = 0.0f; // then Offset2 at full throttle
			float Offset2 = 0.0f;
			float Wait = 0.0f;     // standing before it starts
		};

		/** How fast the car turns at full steering. See CarHandling. */
		float FullTurnDeg(const BotCar& Car, float Friction)
		{
			const float Speed = std::fabs(Car.SpeedCm);
			const float Angle = Speed * std::tan(MaxSteerRad(Car.GripG, Friction, Car.WheelBaseCm, Speed)) / Car.WheelBaseCm;
			return std::min(Angle, CornerAccel(Car.GripG, Friction, Speed) / std::max(Speed, 1.0f)) / BotDegToRad;
		}

		float OffsetOf(const BotAimInput& In, float X, float Y)
		{
			return (Y - In.StartY) * std::cos(In.StartYawDeg * BotDegToRad) - (X - In.StartX) * std::sin(In.StartYawDeg * BotDegToRad);
		}

		float SteerFor(const BotAimInput& In, const BotCar& Car, float Offset)
		{
			const float Look = std::max(900.0f, Car.SpeedCm * 0.6f);
			const float Turn = std::clamp(std::atan2(Offset - OffsetOf(In, Car.X, Car.Y), Look) / BotDegToRad, -25.0f, 25.0f);
			const float Error = std::remainder(In.StartYawDeg + Turn - Car.YawDeg, 360.0f);
			// Close the error in about 0.4 s, less the turn already under way.
			const float Turning = Error * 2.5f - Car.YawRateDeg * 0.2f;
			return std::clamp(Turning / std::max(FullTurnDeg(Car, In.Friction), 15.0f), -1.0f, 1.0f);
		}

		bool BotMeets(const LayoutBox& Own, const BotObject& Object, float Time, float Gap)
		{
			LayoutBox Box = Object.Box;
			Box.X += Object.VelX * Time;
			Box.Y += Object.VelY * Time;
			const float Reach = Own.Half.X + Own.Half.Y + Box.Half.X + Box.Half.Y + Gap;
			if (std::fabs(Box.X - Own.X) > Reach || std::fabs(Box.Y - Own.Y) > Reach) return false;
			return BoxesTouch(Own, Box, Gap);
		}

		/** What a drive is worth. OutMarkFirst says that the mark is the first thing it touches. */
		float TryDrive(const BotAimInput& In, const std::vector<const BotObject*>& Near, const BotObject& Mark, const BotDrive& Plan,
			bool& OutMarkFirst)
		{
			const bool bJunction = In.Layout == Layouts::TBone || In.Layout == Layouts::SlipRoad;
			BotCar Car = In.Car;
			float Closest = 1.0e9f;
			OutMarkFirst = false;
			for (float Time = StepSeconds; Time <= HorizonSeconds; Time += StepSeconds)
			{
				if (Time > Plan.Wait)
				{
					const bool bFirst = Time - Plan.Wait < Plan.SwitchAt;
					const float Throttle = bFirst ? Plan.Throttle1 : 1.0f;
					StepBotCar(Car, SteerFor(In, Car, bFirst ? Plan.Offset1 : Plan.Offset2), Throttle, In.Friction, StepSeconds);
				}
				const LayoutBox Own{ Car.X, Car.Y, Car.YawDeg, In.Half };
				if (BotMeets(Own, Mark, Time, 0.0f))
				{
					OutMarkFirst = true;
					return 10000.0f - Time * 100.0f;
				}
				bool bKnock = !bJunction && std::fabs(Car.Y) + In.Half.Y > Road::HalfW - ClearanceCm;
				for (const BotObject* Object : Near)
				{
					if (bKnock) break;
					bKnock = BotMeets(Own, *Object, Time, ClearanceCm);
				}
				const float Dx = Mark.Box.X + Mark.VelX * Time - Car.X;
				const float Dy = Mark.Box.Y + Mark.VelY * Time - Car.Y;
				if (bKnock)
				{
					if (Time < WorrySeconds) return -10000.0f + Time * 1000.0f;
					break;
				}
				// Only what is still in front can be closed on.
				if (Dx * std::cos(In.StartYawDeg * BotDegToRad) + Dy * std::sin(In.StartYawDeg * BotDegToRad) > 0.0f)
				{
					Closest = std::min(Closest, std::hypot(Dx, Dy * 3.0f));
				}
			}
			const float Nearness = Closest < 1.0e9f ? Closest / 100.0f : 0.0f;
			return -Nearness - (1.0f - Plan.Throttle1) * 5.0f;
		}

		float ThrottleFor(float SpeedCm, float TopSpeedCm)
		{
			const float Over = SpeedCm - TopSpeedCm;
			return Over > 300.0f ? -1.0f : std::clamp(-Over / 200.0f, 0.0f, 1.0f);
		}

		struct BotRoute
		{
			float FirstY = 0.0f;
			float SwitchAt = 0.0f; // then on to SecondY
			float SecondY = 0.0f;
			float SpeedCm = 0.0f;
		};

		/** How far along the road a route gets, in cm, and when it first knocks something. */
		float TryRoute(const BotAimInput& In, const std::vector<const BotObject*>& Near, const BotRoute& Route, float Gap, float& OutKnockAt)
		{
			BotCar Car = In.Car;
			OutKnockAt = RouteSeconds;
			for (float Time = RouteStepSeconds; Time <= RouteSeconds; Time += RouteStepSeconds)
			{
				StepBotCar(Car, SteerFor(In, Car, Time < Route.SwitchAt ? Route.FirstY : Route.SecondY), ThrottleFor(Car.SpeedCm, Route.SpeedCm), In.Friction, RouteStepSeconds);
				const LayoutBox Own{ Car.X, Car.Y, Car.YawDeg, In.Half };
				for (const BotObject* Object : Near)
				{
					if (!BotMeets(Own, *Object, Time, Gap)) continue;
					OutKnockAt = Time;
					return Car.X - In.Car.X;
				}
			}
			return Car.X - In.Car.X;
		}

		/** The route that gets furthest without a knock, or failing that, furthest. WantY: where it goes with nothing in the way. */
		void PickRoute(const BotAimInput& In, const std::vector<const BotObject*>& Near, float WantY, float TopSpeedCm, BotRoadState& State)
		{
			const float Places[] = { WantY, -600.0f, -450.0f, -300.0f, -150.0f, 0.0f, 150.0f, 300.0f, 450.0f, 600.0f };
			const float Switches[] = { 0.0f, 0.7f, 1.5f, 2.5f };
			const float LastY = State.RouteY;
			bool bFound = false;
			float KnockAt = 0.0f;
			State.RouteY = WantY;
			State.RouteSpeedCm = TopSpeedCm;
			TryRoute(In, Near, { WantY, 0.0f, WantY, TopSpeedCm }, 50.0f, KnockAt);
			if (KnockAt >= RouteSeconds) return;
			for (const float Gap : { 50.0f, ClearanceCm })
			{
				float Best = -1.0e9f;
				for (const float Speed : { TopSpeedCm, PassSpeedCm })
				{
					for (const float SwitchAt : Switches)
					{
						for (const float FirstY : Places)
						{
							if (SwitchAt == 0.0f && FirstY != WantY) break;
							for (const float SecondY : Places)
							{
								float Score = TryRoute(In, Near, { FirstY, SwitchAt, SecondY, std::min(Speed, TopSpeedCm) }, Gap, KnockAt);
								const bool bClear = KnockAt >= RouteSeconds;
								if (bClear) Score += 100000.0f;
								bFound = bFound || bClear;
								const float NowY = SwitchAt > 0.0f ? FirstY : SecondY;
								Score -= std::fabs(SecondY - WantY) * 0.3f + std::fabs(NowY - LastY) * 0.1f;
								if (Score > Best)
								{
									Best = Score;
									State.RouteY = NowY;
									State.RouteSpeedCm = std::min(Speed, TopSpeedCm);
								}
								// Nothing that comes after the knock can help.
								if (KnockAt < SwitchAt) break;
							}
						}
					}
				}
				if (bFound) break;
			}
		}
	}

	void StepBotCar(BotCar& Car, float Steer, float Throttle, float Friction, float Seconds)
	{
		const float Accel = Throttle * BotAccelCm * Friction - Car.SpeedCm * BotDamping;
		Car.SpeedCm = std::max(0.0f, Car.SpeedCm + Accel * Seconds);
		const float Wanted = std::clamp(Steer, -1.0f, 1.0f) * FullTurnDeg(Car, Friction);
		Car.YawRateDeg += (Wanted - Car.YawRateDeg) * std::min(1.0f, Seconds / BotTurnLagSeconds);
		Car.YawDeg += Car.YawRateDeg * Seconds;
		Car.X += std::cos(Car.YawDeg * BotDegToRad) * Car.SpeedCm * Seconds;
		Car.Y += std::sin(Car.YawDeg * BotDegToRad) * Car.SpeedCm * Seconds;
	}

	float SecondsToCatch(float GapCm, float SpeedCm, float Friction)
	{
		const float Accel = BotAccelCm * Friction;
		return (SpeedCm + std::sqrt(SpeedCm * SpeedCm + 2.0f * Accel * std::max(0.0f, GapCm))) / Accel;
	}

	float AimSteer(const BotAimInput& In, float Offset)
	{
		return SteerFor(In, In.Car, Offset);
	}

	bool HasCrossedJunction(int Layout, float Y)
	{
		return (Layout == Layouts::TBone || Layout == Layouts::SlipRoad) && Y > 300.0f;
	}

	BotControls LeaveSideRoad(const BotCar& Car, const Size2& Half, const std::vector<BotObject>& Objects, float Friction,
		float StartYawDeg, bool& bOutTurn)
	{
		const float Steer = std::clamp(std::remainder(StartYawDeg - Car.YawDeg, 360.0f) * 0.02f, -1.0f, 1.0f);
		bOutTurn = false;
		BotCar Ahead = Car;
		// A graze may turn out a miss.
		const Size2 Inner{ Half.X - 40.0f, Half.Y - 40.0f };
		bool bBarred = false; // by a wreck this side of the traffic
		for (float Time = StepSeconds; Time <= HorizonSeconds && Ahead.Y < Road::HalfW && !bBarred; Time += StepSeconds)
		{
			StepBotCar(Ahead, 0.0f, 1.0f, Friction, StepSeconds);
			for (const BotObject& Object : Objects)
			{
				if (!BotMeets({ Ahead.X, Ahead.Y, Ahead.YawDeg, Object.bMark ? Inner : Half }, Object, Time, 0.0f)) continue;
				if (Object.bMark) return { Steer, 1.0f };
				bBarred = true;
			}
		}
		bOutTurn = Car.Y > TurnOutY;
		// As fast as still lets it slow in time.
		const float TopSpeed = std::sqrt(TurnOutSpeedCm * TurnOutSpeedCm + BotAccelCm * Friction * std::max(0.0f, TurnOutY - Car.Y));
		return { Steer, ThrottleFor(Car.SpeedCm, TopSpeed) };
	}

	// The idea of a forward and a backing driver, which swap when a wall is too close, is from Thomas ten Cate's "Driver code":
	// https://frozenfractal.com/blog/2010/11/7/driver-code/ (no code used).
	BotControls FollowRoad(const BotCar& Car, const Size2& Half, const std::vector<BotObject>& Objects, float Friction, float Seconds,
		BotRoadState& State)
	{
		const float Yaw = std::remainder(Car.YawDeg, 360.0f);
		State.StuckSeconds = std::fabs(Car.SpeedCm) < StuckSpeedCm ? State.StuckSeconds + Seconds : 0.0f;
		if (State.StuckSeconds > StuckAfterSeconds)
		{
			// Stuck while backing as well: try forwards again.
			State.BackSeconds = State.BackSeconds > 0.0f ? 0.0f : BackForSeconds;
			State.BackedCm = 0.0f;
			State.StuckSeconds = 0.0f;
		}
		if (State.BackSeconds > 0.0f)
		{
			State.BackSeconds = std::max(0.0f, State.BackSeconds - Seconds);
			State.BackedCm += std::max(0.0f, -Car.SpeedCm) * Seconds;
			// Far enough back, or still well across the road with the tail nearly at a barrier.
			const float TailY = Car.Y - std::sin(Yaw * BotDegToRad) * Half.X;
			const bool bTailOut = TailY * std::sin(Yaw * BotDegToRad) < 0.0f && std::fabs(TailY) > Road::HalfW - 150.0f;
			if (Car.SpeedCm < -StuckSpeedCm && (std::fabs(Yaw) < 25.0f ? State.BackedCm > BackAtLeastCm : bTailOut)) State.BackSeconds = 0.0f;
			// Backwards the wheels turn the car the other way.
			return { std::clamp(Yaw / 20.0f, -1.0f, 1.0f), -1.0f };
		}

		float AimY = Road::LaneY[NearLaneIndex(Car.Y)];
		float TopSpeed = WaitSpeedCm;
		float Nearest = LookAheadCm;
		for (const BotObject& Object : Objects)
		{
			const float Ahead = Object.Box.X - Car.X;
			if (!Object.bMark || Ahead < Half.X || Ahead >= Nearest || std::fabs(Object.Box.Y) > Road::HalfW) continue;
			Nearest = Ahead;
			// Where it will be when the car gets there.
			const float Closing = std::max(500.0f, Car.SpeedCm - Object.VelX);
			AimY = Object.Box.Y + Object.VelY * std::min(2.0f, Ahead / Closing);
			TopSpeed = ChaseSpeedCm;
		}

		AimY = std::clamp(AimY, -LaneLimitCm, LaneLimitCm);

		BotAimInput Line; // along the middle of the carriageway
		Line.Car = Car;
		Line.Half = Half;
		Line.Friction = Friction;
		if (std::fabs(Yaw) > 40.0f) TopSpeed = SharpTurnSpeedCm;

		// Wrecks and props it could reach.
		std::vector<const BotObject*> Near;
		const float Reach = std::max(4000.0f, std::fabs(Car.SpeedCm) * RouteSeconds + 1000.0f);
		for (const BotObject& Object : Objects)
		{
			const float Ahead = Object.Box.X - Car.X;
			if (!Object.bMark && Ahead > -1500.0f && Ahead < Reach && std::fabs(Object.Box.Y) < Road::HalfW + 300.0f) Near.push_back(&Object);
		}
		if (Near.empty())
		{
			State.RouteWait = 0.0f;
		}
		else
		{
			State.RouteWait -= Seconds;
			if (State.RouteWait <= 0.0f)
			{
				State.RouteWait = 0.1f;
				PickRoute(Line, Near, AimY, TopSpeed, State);
			}
			AimY = State.RouteY;
			TopSpeed = State.RouteSpeedCm;
		}
		return { SteerFor(Line, Car, AimY), ThrottleFor(Car.SpeedCm, TopSpeed) };
	}

	BotAimCommand PlanAim(const BotAimInput& In, const std::vector<BotObject>& Objects, const BotAimCommand& Last)
	{
		const bool bJunction = In.Layout == Layouts::TBone || In.Layout == Layouts::SlipRoad;
		BotAimCommand Out;
		const BotObject* Mark = nullptr;
		std::vector<const BotObject*> Near;
		for (const BotObject& Object : Objects)
		{
			if (Object.bMark) Mark = &Object;
			else if (std::fabs(Object.Box.X - In.Car.X) < 20000.0f) Near.push_back(&Object);
		}
		if (!Mark)
		{
			Out.bSetOff = true;
			return Out;
		}

		bool bHit = false;
		if (In.bWaiting)
		{
			// Only when leaving on time, or a little late, both meet it.
			BotDrive Plan;
			Plan.Wait = In.DelaySeconds;
			TryDrive(In, Near, *Mark, Plan, bHit);
			if (bHit)
			{
				Plan.Wait += 0.06f;
				TryDrive(In, Near, *Mark, Plan, bHit);
			}
			Out.bSetOff = bHit;
			Out.Throttle = 0.0f;
			return Out;
		}

		// Across the road: the lanes, between them and the hard shoulders. A road in to a junction cannot be left.
		const float Places[] = { -810.0f, -540.0f, -360.0f, -180.0f, 0.0f, 180.0f, 360.0f, 540.0f, 810.0f };
		std::vector<float> Offsets;
		if (bJunction) Offsets.push_back(0.0f);
		else for (const float Y : Places) Offsets.push_back(Y - In.StartY);
		const float MarkOffset = bJunction ? 0.0f : OffsetOf(In, Mark->Box.X, Mark->Box.Y);

		float Best = -1.0e9f;
		const float Throttles[] = { 1.0f, 0.0f, -1.0f };
		const float Switches[] = { 0.5f, 1.2f, 2.5f };
		for (const float Offset : Offsets)
		{
			for (const float Throttle : Throttles)
			{
				// Too slow to brake: the car would back up.
				if (Throttle < 0.0f && In.Car.SpeedCm < 500.0f) continue;
				for (const float SwitchAt : Switches)
				{
					// Hold the first line, or swing on to the mark's.
					for (int Swing = 0; Swing < (bJunction ? 1 : 2); ++Swing)
					{
						const BotDrive Plan{ Offset, Throttle, SwitchAt, Swing ? MarkOffset : Offset, 0.0f };
						float Score = TryDrive(In, Near, *Mark, Plan, bHit);
						// No dithering between drives that are as good as each other.
						if (Offset == Last.Offset && Throttle == Last.Throttle) Score += 2.0f;
						if (Score > Best)
						{
							Best = Score;
							Out.Offset = Offset;
							Out.Throttle = Throttle;
						}
					}
				}
			}
		}
		Out.bSetOff = true;
		return Out;
	}
}
