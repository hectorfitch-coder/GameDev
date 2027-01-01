// Ideas and starting figures from two MIT-licensed projects (no code copied):
// - Jolt Physics, Jolt/Physics/Vehicle/WheeledVehicleController.cpp: grip that peaks at a small slip angle and keeps
//   about 83% of its peak in a full slide.
// - sergeymakeev/ArcadeCarPhysics, ArcadeCar.cs: a steering limit that falls with speed, downforce, and grip that comes
//   back gradually after the handbrake.
#include "Core/CarHandling.h"
#include <algorithm>
#include <cmath>

namespace VDS
{
	namespace
	{
		constexpr float G = 980.0f;
		constexpr float Rad = 3.14159265f / 180.0f;
		constexpr float PeakSlip = 6.0f * Rad;
		constexpr float FullSlideSlip = 20.0f * Rad;
		constexpr float SlideGrip = 0.83f;
		constexpr float LowSpeedLock = 33.0f * Rad;
		constexpr float SlipAllowance = 2.0f * Rad; // the front tyres' own slip on top of the corner's angle
		constexpr float SlowCm = 500.0f;            // below this, slip is measured as if at this speed, which keeps a slow car steady
		constexpr float RearGrip = 1.08f;           // the back holds on longer than the front, so the car runs wide and does not spin
		constexpr float BrakeGrip = 1.1f;
		constexpr float ReverseAccelCm = 700.0f;
		constexpr float ReverseTopCm = 1650.0f;
		constexpr float StepMax = 0.004f;

		float Sign(float V) { return V < 0.0f ? -1.0f : 1.0f; }

		float Approach(float From, float To, float Most)
		{
			return From + std::clamp(To - From, -Most, Most);
		}
	}

	float CarGripG(int Category)
	{
		// On the game's dry road (0.92): 1.0 g, 0.9, 0.8 and 0.6. Tested compact SUVs reach 0.79 to 0.85 g.
		static const float Grip[] = { 1.09f, 0.98f, 0.87f, 0.65f, 0.65f };
		return Grip[std::clamp(Category, 0, 4)];
	}

	float TyreCurve(float SlipRad)
	{
		const float S = std::fabs(SlipRad);
		if (S <= PeakSlip)
		{
			const float X = S / PeakSlip;
			return X * (1.5f - 0.5f * X * X);
		}
		return 1.0f + (SlideGrip - 1.0f) * std::min(1.0f, (S - PeakSlip) / (FullSlideSlip - PeakSlip));
	}

	float CornerAccel(float GripG, float RoadFriction, float SpeedCm)
	{
		const float Downforce = 1.0f + 0.2f * std::clamp((std::fabs(SpeedCm) - 2200.0f) / 3300.0f, 0.0f, 1.0f); // from 80 to 200 km/h
		return GripG * G * std::clamp(RoadFriction, 0.25f, 1.25f) * Downforce;
	}

	float MaxSteerRad(float GripG, float RoadFriction, float WheelBaseCm, float SpeedCm)
	{
		const float V2 = std::max(1.0f, SpeedCm * SpeedCm);
		const float Corner = std::atan(WheelBaseCm * 0.95f * CornerAccel(GripG, RoadFriction, SpeedCm) / V2);
		return std::min(LowSpeedLock, Corner + SlipAllowance);
	}

	CarForces StepCarHandling(const CarHandlingSpec& Spec, const CarWheel (&Wheels)[4], const CarMotion& Motion,
		const CarControls& Controls, CarHandlingState& State, float Seconds)
	{
		CarForces Out;
		const float Time = std::clamp(Seconds, 0.0005f, 0.1f);
		const int Steps = static_cast<int>(std::ceil(Time / StepMax));
		const float Dt = Time / static_cast<float>(Steps);
		const float Road = std::clamp(Spec.RoadFriction, 0.25f, 1.25f);

		float Vx = Motion.Forward;
		float Vy = Motion.Right;
		float Yaw = Motion.YawRate;
		int Grounded = 0;
		float Hold = 0.0f; // share of full grip left, with wheels in the air, on oil or without a tyre
		for (const CarWheel& W : Wheels)
		{
			if (!W.bGrounded) continue;
			++Grounded;
			Hold += std::clamp(W.LoadShare, 0.0f, 0.4f) * W.SurfaceScale;
		}
		Hold = std::min(1.0f, Hold);

		for (int Step = 0; Step < Steps; ++Step)
		{
			const float Speed = std::hypot(Vx, Vy);

			// Steering moves at a steady rate: slower into a turn at speed, quick to straighten.
			const float Wanted = std::clamp(Controls.Steer, -1.0f, 1.0f);
			const bool bTurningIn = Wanted * State.Steer >= 0.0f && std::fabs(Wanted) > std::fabs(State.Steer);
			const float Rate = bTurningIn ? 5.0f - 1.8f * std::min(1.0f, Speed / 2800.0f) : 8.0f;
			State.Steer = Approach(State.Steer, Wanted, Rate * Dt);
			State.HandbrakeSlide = Controls.bHandbrake ? 1.0f : std::max(0.0f, State.HandbrakeSlide - Dt / 0.4f);

			const float Steer = std::clamp(State.Steer + Controls.SteerBias, -1.0f, 1.0f);
			float Lock = MaxSteerRad(Spec.GripG, Spec.RoadFriction, Spec.WheelBaseCm, Speed);
			// Steering into a slide may turn the wheels as far as the way the car is going.
			const float Drift = (Vx > SlowCm) ? std::atan2(Vy, Vx) : 0.0f;
			if (Steer * Drift > 0.0f) Lock = std::min(LowSpeedLock, Lock + std::fabs(Drift));
			State.SteerRad = Steer * Lock;

			const float Corner = CornerAccel(Spec.GripG, Spec.RoadFriction, Speed);
			const bool bBraking = Controls.Throttle < -0.02f && Vx > 60.0f;
			const float Use = std::min(1.0f, std::fabs(Controls.Throttle));

			float SumX = 0.0f, SumY = 0.0f, SumTurn = 0.0f;
			for (int i = 0; i < 4; ++i)
			{
				const CarWheel& W = Wheels[i];
				if (!W.bGrounded) continue;

				const float Angle = W.bFront ? State.SteerRad : 0.0f;
				const float C = std::cos(Angle), S = std::sin(Angle);
				const float PointX = Vx - Yaw * W.Y;
				const float PointY = Vy + Yaw * W.X;
				const float Along = PointX * C + PointY * S;
				const float Across = PointY * C - PointX * S;
				const float Load = Spec.MassKg * std::clamp(W.LoadShare, 0.0f, 0.4f);
				const float Peak = Load * Corner * W.SurfaceScale * (W.bFront ? 1.0f : RearGrip);
				const float Slip = std::atan2(Across, std::max(std::fabs(Along), SlowCm));

				float Fx = 0.0f, Fy = 0.0f;
				if (W.bJammed)
				{
					// A wheel that cannot turn drags against the way it is going.
					const float Pace = std::max(std::hypot(Along, Across), 150.0f);
					Fx = -Along / Pace * Peak * SlideGrip;
					Fy = -Across / Pace * Peak * SlideGrip;
				}
				else
				{
					float Side = 1.0f;
					if (!W.bFront && Controls.bHandbrake)
					{
						Fx = -std::clamp(Along / 150.0f, -1.0f, 1.0f) * Peak * 0.7f;
					}
					else if (bBraking)
					{
						Fx = -std::clamp(Along / 60.0f, -1.0f, 1.0f) * Use * Peak * BrakeGrip;
						Side = 1.0f - 0.2f * Use;
					}
					else if (Controls.Throttle > 0.02f)
					{
						// Much stronger than a real car's, so it takes only a little of the cornering grip.
						Fx = Use * Spec.DriveAccelCm * Spec.MassKg * 0.25f * std::clamp(Spec.RoadFriction, 0.35f, 1.2f) * W.SurfaceScale;
						Side = 1.0f - 0.1f * Use;
					}
					else if (Controls.Throttle < -0.02f && Spec.DriveAccelCm > 0.0f)
					{
						const float Left = std::clamp(1.0f + Along / ReverseTopCm, 0.0f, 1.0f);
						Fx = -Use * std::min(ReverseAccelCm, Spec.DriveAccelCm) * Left * Spec.MassKg * 0.25f * std::min(1.0f, Road) * W.SurfaceScale;
					}
					if (!W.bFront) Side *= 1.0f - 0.70f * State.HandbrakeSlide;
					Fy = -Sign(Slip) * TyreCurve(Slip) * Peak * Side;
				}

				const float BodyX = Fx * C - Fy * S;
				const float BodyY = Fx * S + Fy * C;
				Out.Forward[i] += BodyX / static_cast<float>(Steps);
				Out.Right[i] += BodyY / static_cast<float>(Steps);
				Out.SlipRad[i] = std::fabs(Across) > 50.0f ? Slip : 0.0f;
				Out.bSliding[i] = W.bJammed || (!W.bFront && Controls.bHandbrake);
				SumX += BodyX;
				SumY += BodyY;
				SumTurn += W.X * BodyY - W.Y * BodyX;
			}

			// Stability control: helps the car turn at the rate the front wheels ask for, and no faster than the road allows.
			if (Grounded >= 3 && Speed > 300.0f)
			{
				const float Ask = Vx * std::tan(State.SteerRad) / Spec.WheelBaseCm;
				const float Most = Hold * Corner / std::max(Speed, 300.0f);
				float Error = std::clamp(Ask, -Most, Most) - Yaw;
				// In a handbrake turn it only stops the car from going right round.
				const float Angle = std::fabs(std::atan2(Vy, std::fabs(Vx)));
				const float Help = 1.0f - State.HandbrakeSlide * (1.0f - std::clamp((Angle - 25.0f * Rad) / (20.0f * Rad), 0.0f, 1.0f));
				const float Limit = Hold * 0.35f * Spec.MassKg * Corner * Spec.WheelBaseCm * 0.5f;
				const float Torque = std::clamp(Error * 7.0f * Spec.YawInertia, -Limit, Limit) * Help;
				Out.YawTorque += Torque / static_cast<float>(Steps);
				SumTurn += Torque;
			}

			// The car's own axes turn with it.
			const float Ax = SumX / Spec.MassKg + Vy * Yaw;
			const float Ay = SumY / Spec.MassKg - Vx * Yaw;
			Vx += Ax * Dt;
			Vy += Ay * Dt;
			Yaw += SumTurn / Spec.YawInertia * Dt;
		}
		return Out;
	}
}
