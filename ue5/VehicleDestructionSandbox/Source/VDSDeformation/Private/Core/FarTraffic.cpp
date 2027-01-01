#include "Core/FarTraffic.h"

#include <algorithm>
#include <cmath>

namespace VDS
{
	namespace
	{
		// Distance along the direction of travel is -X, so that "ahead" is always the larger number.
		constexpr double FarPlanBrake = 500.0; // braking planned for, below the hardest
		constexpr float FarAccelCmS2 = 300.0f;
		constexpr double FarNone = 1.0e12;

		double FarClampCamera(float X)
		{
			return std::min(std::max(static_cast<double>(X), static_cast<double>(Road::MinX)), static_cast<double>(Road::MaxX));
		}

		void FarWindow(double Camera, double& OutRear, double& OutFront)
		{
			OutRear = -std::min(Camera + FarWindowCm, static_cast<double>(Road::MaxX));
			OutFront = -std::max(Camera - FarWindowCm, static_cast<double>(Road::MinX));
		}

		/** Where a car's tail and nose may reach, as distances along the direction of travel. */
		constexpr double FarRoadRear = -static_cast<double>(Road::MaxX) + FarEndSpareCm;
		constexpr double FarRoadFront = -static_cast<double>(Road::MinX) - FarEndSpareCm;

		double FarRandom(uint32_t& State) // 0 to 1
		{
			State ^= State << 13;
			State ^= State >> 17;
			State ^= State << 5;
			return static_cast<double>(State % 100000u) / 100000.0;
		}

		/** True when the obstacle is in the way of a car this wide in the lane. */
		bool FarInLane(const FarObstacle& Obstacle, int Lane, double HalfWidth)
		{
			const double Y = FarLaneY(Lane);
			return Obstacle.MaxY > Y - HalfWidth && Obstacle.MinY < Y + HalfWidth;
		}

		/** The near edge of the first thing ahead of a car's middle, or on it. */
		double FarBlockedAt(const std::vector<FarObstacle>& Obstacles, int Lane, double HalfWidth, double Middle)
		{
			double Nearest = FarNone;
			for (const FarObstacle& Obstacle : Obstacles)
			{
				const double Back = -static_cast<double>(Obstacle.MaxX);
				const double Front = -static_cast<double>(Obstacle.MinX);
				if (FarInLane(Obstacle, Lane, HalfWidth) && (Back + Front) * 0.5 >= Middle) Nearest = std::min(Nearest, Back);
			}
			return Nearest;
		}

		/** The near edge of the first thing wholly ahead of a car's nose. */
		double FarAheadOfNose(const std::vector<FarObstacle>& Obstacles, int Lane, double HalfWidth, double Nose)
		{
			double Nearest = FarNone;
			for (const FarObstacle& Obstacle : Obstacles)
			{
				const double Back = -static_cast<double>(Obstacle.MaxX);
				if (FarInLane(Obstacle, Lane, HalfWidth) && Back >= Nose - 1.0) Nearest = std::min(Nearest, Back);
			}
			return Nearest;
		}

		/** True when something in the lane overlaps the car's length, with this much added all round it. */
		bool FarAlongside(const std::vector<FarObstacle>& Obstacles, int Lane, double HalfWidth, double Tail, double Nose, double Added)
		{
			for (const FarObstacle& Obstacle : Obstacles)
			{
				if (FarInLane(Obstacle, Lane, HalfWidth + Added) && -Obstacle.MaxX < Nose + Added && -Obstacle.MinX > Tail - Added)
				{
					return true;
				}
			}
			return false;
		}

		/** The speed that stops short of something this far ahead. */
		double FarStopSpeed(double DistanceCm)
		{
			return DistanceCm > 0.0 ? std::sqrt(2.0 * FarPlanBrake * DistanceCm) : 0.0;
		}

		/** The speed that stays a headway behind a car with this much road between the two. */
		double FarFollowSpeed(double GapCm, double LeaderSpeed)
		{
			const double Lag = FarHeadwaySec * FarPlanBrake;
			const double Under = Lag * Lag + 2.0 * FarPlanBrake * (GapCm - FarMinGapCm) + LeaderSpeed * LeaderSpeed;
			return Under > 0.0 ? std::max(0.0, std::sqrt(Under) - Lag) : 0.0;
		}
	}

	float FarLaneY(int Lane)
	{
		return Road::FarCentreY + Road::LaneY[std::min(std::max(Lane, 0), 3)];
	}

	float FarLaneSpeedKmh(int Lane)
	{
		const float Speeds[4] = { 118.0f, 110.0f, 100.0f, 88.0f };
		return Speeds[std::min(std::max(Lane, 0), 3)];
	}

	void FarTraffic::Reset(int Count, const std::vector<FarLook>& Kinds, uint32_t Seed, float CameraX,
		const std::vector<FarObstacle>& Obstacles)
	{
		Cars.clear();
		Random = Seed * 2654435761u + 1u;
		if (Random == 0) Random = 1;
		Camera = FarClampCamera(CameraX);
		const int Looks = static_cast<int>(Kinds.size());
		if (Looks == 0) return;

		Cars.resize(std::min(std::max(Count, 0), MaxFarCars));
		for (size_t i = 0; i < Cars.size(); ++i)
		{
			FarCar& Car = Cars[i];
			Car.Lane = static_cast<int>(i % 4);
			Car.Look = static_cast<int>(FarRandom(Random) * Looks) % Looks;
			// Every look gets used before any is drawn at random.
			if (i < Kinds.size()) Car.Look = static_cast<int>(i);
			Car.LengthCm = Kinds[Car.Look].LengthCm;
			Car.HalfWidthCm = Kinds[Car.Look].HalfWidthCm;
			const double Vary = 0.96 + 0.08 * FarRandom(Random);
			Car.CruiseCmS = static_cast<float>(FarLaneSpeedKmh(Car.Lane) / 0.036 * Vary);
		}
		Spread(Obstacles);
	}

	void FarTraffic::Spread(const std::vector<FarObstacle>& Obstacles)
	{
		double Rear = 0.0, Front = 0.0;
		FarWindow(Camera, Rear, Front);
		for (int Lane = 0; Lane < 4; ++Lane)
		{
			std::vector<FarCar*> InLane;
			for (FarCar& Car : Cars)
			{
				if (Car.Lane == Lane) InLane.push_back(&Car);
			}
			if (InLane.empty()) continue;

			const double Slot = (Front - Rear) / static_cast<double>(InLane.size());
			double LastFront = -FarNone;
			for (size_t i = 0; i < InLane.size(); ++i)
			{
				FarCar& Car = *InLane[i];
				const double Half = Car.LengthCm * 0.5;
				const double Room = std::max(0.0, Slot - Car.LengthCm - FarMinGapCm - FarHeadwaySec * Car.CruiseCmS);
				const double S = Rear + (static_cast<double>(i) + 0.5) * Slot + (FarRandom(Random) - 0.5) * Room;
				const double Clamped = std::min(std::max(S, FarRoadRear + Half), FarRoadFront - Half);
				Car.X = -Clamped;
				Car.bCrashStop = false;
				Car.SpeedCmS = Car.CruiseCmS;
				Car.bEnterAtMaxX = true;
				const double Blocked = FarBlockedAt(Obstacles, Lane, Car.HalfWidthCm, Clamped - Half);
				const double Needed = FarStopShortCm + Car.CruiseCmS * Car.CruiseCmS / (2.0 * FarPlanBrake);
				Car.bShown = Clamped - Half >= LastFront + FarMinGapCm && Clamped >= Rear && Clamped <= Front
					&& Blocked - (Clamped + Half) >= Needed;
				if (Car.bShown) LastFront = Clamped + Half;
			}
		}
	}

	void FarTraffic::Step(float Dt, float CameraX, const std::vector<FarObstacle>& Obstacles)
	{
		const double Now = FarClampCamera(CameraX);
		const bool bJumped = std::abs(Now - Camera) > FarWindowCm * 0.5;
		Camera = Now;
		if (bJumped)
		{
			Spread(Obstacles);
			HideChased(Obstacles);
			return;
		}
		if (!(Dt > 0.0f)) return;
		const float Delta = std::min(Dt, FarMaxStepSec);
		for (int Lane = 0; Lane < 4; ++Lane) Drive(Delta, Lane, Obstacles);

		double Rear = 0.0, Front = 0.0;
		FarWindow(Camera, Rear, Front);
		for (FarCar& Car : Cars)
		{
			const double S = -Car.X;
			const double Half = Car.LengthCm * 0.5;
			const bool bOffFront = S > Front || S + Half > FarRoadFront;
			if (Car.bShown && (bOffFront || S < Rear || S - Half < FarRoadRear))
			{
				// Off the front it comes back at the +X edge, where traffic drives in from, and off the back at the other.
				Car.bShown = false;
				Car.bEnterAtMaxX = bOffFront;
			}
			if (!Car.bShown) TryEnter(Car, Obstacles);
		}
		HideChased(Obstacles);
	}

	void FarTraffic::HideChased(const std::vector<FarObstacle>& Obstacles)
	{
		for (FarCar& Car : Cars)
		{
			if (!Car.bShown) continue;
			const double Middle = -Car.X;
			const double Half = Car.LengthCm * 0.5;
			for (const FarObstacle& Obstacle : Obstacles)
			{
				const double Back = -static_cast<double>(Obstacle.MaxX);
				const double Front = -static_cast<double>(Obstacle.MinX);
				if (!FarInLane(Obstacle, Car.Lane, Car.HalfWidthCm)) continue;
				const bool bFromBehind = Obstacle.ChaseCmS > Car.SpeedCmS && (Back + Front) * 0.5 < Middle
					&& Middle - Half - Front < FarChaseCm;
				const bool bOncoming = Obstacle.ChaseCmS < -FarOncomingCmS && (Back + Front) * 0.5 >= Middle
					&& Back - (Middle + Half) < FarChaseCm;
				if (bFromBehind || bOncoming)
				{
					// It comes back where the traffic drives in.
					Car.bShown = false;
					Car.bEnterAtMaxX = true;
					break;
				}
			}
		}
	}

	bool FarTraffic::Settle(const std::vector<FarObstacle>& Obstacles)
	{
		double Rear = 0.0, Front = 0.0;
		FarWindow(Camera, Rear, Front);
		bool bChanged = false;
		for (int Lane = 0; Lane < 4; ++Lane)
		{
			std::vector<FarCar*> InLane;
			for (FarCar& Car : Cars)
			{
				const double S = -Car.X;
				const double Half = Car.LengthCm * 0.5;
				const bool bInside = S >= Rear && S <= Front && S - Half >= FarRoadRear && S + Half <= FarRoadFront;
				if (Car.Lane == Lane && (Car.bShown || bInside)) InLane.push_back(&Car);
			}
			std::sort(InLane.begin(), InLane.end(), [](const FarCar* A, const FarCar* B) { return A->X < B->X; });

			const FarCar* Leader = nullptr;
			for (FarCar* Car : InLane)
			{
				const double Half = Car->LengthCm * 0.5;
				const double Middle = -Car->X;
				bool bClear = true;
				for (const FarObstacle& Obstacle : Obstacles)
				{
					// On it, or so close in front of it that it could not be stopped short.
					if (FarInLane(Obstacle, Lane, Car->HalfWidthCm) && -Obstacle.MaxX < Middle + Half + FarStopShortCm && -Obstacle.MinX > Middle - Half)
					{
						bClear = false;
					}
				}
				for (const FarCar* Other : InLane)
				{
					if (!Car->bShown && Other != Car && Other->bShown
						&& std::abs(Other->X - Car->X) < (Car->LengthCm + Other->LengthCm) * 0.5 + FarMinGapCm)
					{
						bClear = false;
					}
				}
				bChanged = bChanged || bClear != Car->bShown;
				Car->bCrashStop = false;
				Car->bShown = bClear;
				if (!bClear) continue;

				// The speed it will set off at, so that it can still stop behind what is ahead.
				double Speed = Car->CruiseCmS;
				const double Blocked = FarBlockedAt(Obstacles, Lane, Car->HalfWidthCm, Middle);
				if (Blocked < FarNone) Speed = std::min(Speed, FarStopSpeed(Blocked - FarStopShortCm - Middle - Half));
				if (Leader) Speed = std::min(Speed, FarFollowSpeed(-Leader->X - Leader->LengthCm * 0.5 - Middle - Half, Leader->SpeedCmS));
				Car->SpeedCmS = static_cast<float>(Speed);
				Leader = Car;
			}
		}
		return bChanged;
	}

	void FarTraffic::Drive(float Dt, int Lane, const std::vector<FarObstacle>& Obstacles)
	{
		std::vector<FarCar*> InLane;
		for (FarCar& Car : Cars)
		{
			if (Car.Lane == Lane && Car.bShown) InLane.push_back(&Car);
		}
		std::sort(InLane.begin(), InLane.end(), [](const FarCar* A, const FarCar* B) { return A->X < B->X; }); // front first

		const FarCar* Leader = nullptr;
		for (FarCar* Car : InLane)
		{
			const double Half = Car->LengthCm * 0.5;
			const double Middle = -Car->X;
			const double Nose = Middle + Half;
			const double Tail = Middle - Half;
			// Something that has come in alongside is braked hard for, and waited for, not stopped at dead.
			if (FarAlongside(Obstacles, Lane, Car->HalfWidthCm, Tail, Nose, -1.0)) Car->bCrashStop = true;
			else if (!FarAlongside(Obstacles, Lane, Car->HalfWidthCm, Tail, Nose, FarHoldCm)) Car->bCrashStop = false;
			const double Blocked = FarAheadOfNose(Obstacles, Lane, Car->HalfWidthCm, Nose);
			double Target = Car->CruiseCmS;
			double Limit = Blocked - Nose; // as far as it can go at all
			if (Blocked < FarNone) Target = std::min(Target, FarStopSpeed(Blocked - FarStopShortCm - Nose));
			if (Car->bCrashStop) Target = 0.0;
			if (Leader)
			{
				const double LeaderTail = -Leader->X - Leader->LengthCm * 0.5;
				Target = std::min(Target, FarFollowSpeed(LeaderTail - Nose, Leader->SpeedCmS));
				Limit = std::min(Limit, LeaderTail - FarMinGapCm * 0.5 - Nose);
			}
			double Speed = std::min(std::max(Target, static_cast<double>(Car->SpeedCmS - (Car->bCrashStop ? FarCrashBrakeCmS2 : FarBrakeCmS2) * Dt)),
				static_cast<double>(Car->SpeedCmS + FarAccelCmS2 * Dt));
			Speed = std::max(Speed, 0.0);
			double Move = Speed * Dt;
			if (Move > Limit)
			{
				// Something appeared too close to brake for: it stops where it must, and never backs up.
				Move = std::max(Limit, 0.0);
				Speed = Move / Dt;
			}
			Car->X -= Move;
			Car->DrivenCm += Move;
			Car->SpeedCmS = static_cast<float>(Speed);
			Leader = Car;
		}
	}

	void FarTraffic::TryEnter(FarCar& Car, const std::vector<FarObstacle>& Obstacles)
	{
		double Rear = 0.0, Front = 0.0;
		FarWindow(Camera, Rear, Front);
		const double Room = std::max(FarClearCm, static_cast<double>(Car.LengthCm) + FarMinGapCm);
		const double Lowest = std::max(Rear, FarRoadRear);
		const double Highest = std::min(Front, FarRoadFront);
		const double From = Car.bEnterAtMaxX ? Lowest : Highest - Room;
		const double To = From + Room;
		for (const FarObstacle& Obstacle : Obstacles)
		{
			if (FarInLane(Obstacle, Car.Lane, Car.HalfWidthCm) && -Obstacle.MinX > From && -Obstacle.MaxX < To) return;
		}
		const FarCar* Leader = nullptr;
		for (const FarCar& Other : Cars)
		{
			if (!Other.bShown || Other.Lane != Car.Lane) continue;
			const double S = -Other.X;
			if (S + Other.LengthCm * 0.5 + FarMinGapCm > From && S - Other.LengthCm * 0.5 - FarMinGapCm < To) return;
			if (S > From && (!Leader || S < -Leader->X)) Leader = &Other;
		}

		const double Half = Car.LengthCm * 0.5;
		const double S = Car.bEnterAtMaxX ? Lowest + Half : Highest - Half;
		double Speed = Car.CruiseCmS;
		if (Leader) Speed = std::min(Speed, FarFollowSpeed(-Leader->X - Leader->LengthCm * 0.5 - (S + Half), Leader->SpeedCmS));
		const double Blocked = FarBlockedAt(Obstacles, Car.Lane, Car.HalfWidthCm, S);
		if (Blocked < FarNone) Speed = std::min(Speed, FarStopSpeed(Blocked - FarStopShortCm - (S + Half)));
		Car.X = -S;
		Car.SpeedCmS = static_cast<float>(Speed);
		Car.bCrashStop = false;
		Car.bShown = true;
	}
}
