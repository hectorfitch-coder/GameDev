// Drives the player's car through road tests on a flat plane, with the old and the new handling.
#include "Core/CarHandling.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>

using namespace VDS;

namespace
{
	constexpr float Deg = 57.29578f;
	int Failures = 0;

	void Check(bool bOk, const char* What)
	{
		if (!bOk) { ++Failures; std::printf("FAIL: %s\n", What); }
	}

	struct Sim
	{
		CarHandlingSpec Spec;
		CarHandlingState State;
		CarWheel Wheels[4];
		bool bOld = false;
		float Fps = 60.0f;
		bool bFixedPhysics = false; // physics at a fixed 60 a second, a step behind the game
		float X = 0, Y = 0, Heading = 0, Time = 0;
		float Wx = 0, Wy = 0, Yaw = 0; // world velocity
		float SeenWx = 0, SeenWy = 0, SeenYaw = 0, SeenHeading = 0, Owed = 0;

		explicit Sim(int Category = 0)
		{
			static const float Mass[] = { 1450, 2250, 2900, 12500, 22000 };
			static const float Len[] = { 450, 490, 560, 1200, 1650 };
			static const float Wid[] = { 185, 205, 210, 255, 255 };
			Spec.MassKg = Mass[Category];
			Spec.GripG = CarGripG(Category);
			Spec.DriveAccelCm = Category > 2 ? 820.0f : 1480.0f;
			Spec.WheelBaseCm = Len[Category] * 0.64f;
			Spec.YawInertia = Spec.MassKg * (Len[Category] * Len[Category] + Wid[Category] * Wid[Category]) / 12.0f;
			for (int i = 0; i < 4; ++i)
			{
				Wheels[i].bFront = i < 2;
				Wheels[i].X = (i < 2 ? 0.5f : -0.5f) * Spec.WheelBaseCm;
				Wheels[i].Y = (i % 2 ? 0.46f : -0.46f) * Wid[Category];
			}
		}
		void Go(float Kmh) { Wx = SeenWx = Kmh / 0.036f; }
		float Speed() const { return std::hypot(Wx, Wy); }
		float Drift() const { return Speed() > 200 ? Deg * std::remainder(std::atan2(Wy, Wx) - Heading, 6.2831853f) : 0.0f; }

		void Tick(const CarControls& In)
		{
			const float Dt = 1.0f / Fps;
			const float H = bFixedPhysics ? SeenHeading : Heading;
			const float C = std::cos(H), S = std::sin(H);
			const float Vx0 = bFixedPhysics ? SeenWx : Wx, Vy0 = bFixedPhysics ? SeenWy : Wy, R0 = bFixedPhysics ? SeenYaw : Yaw;
			CarMotion M{ Vx0 * C + Vy0 * S, Vy0 * C - Vx0 * S, R0 };
			CarForces F;
			if (bOld)
			{
				// As UpdateSuspensionAndDrive before CarHandling.
				const float Base = (In.bHandbrake ? 2.1f : 8.2f) * Spec.RoadFriction;
				for (int i = 0; i < 4; ++i)
				{
					const float Lat = M.Right + M.YawRate * Wheels[i].X;
					const float Slip = std::min(1.5f, std::fabs(Lat) / 420.0f + (In.bHandbrake && i >= 2 ? 0.85f : 0.0f));
					const float Fall = Slip > 0.55f ? 1.0f - 0.48f * std::min(1.0f, (Slip - 0.55f) / 0.85f) : 1.0f;
					F.Right[i] = -Lat * Spec.MassKg * 0.25f * Base * Fall;
					if (std::fabs(In.Throttle) > 0.02f) F.Forward[i] = In.Throttle * Spec.DriveAccelCm * Spec.MassKg * 0.25f * Spec.RoadFriction;
					else if (In.bHandbrake) F.Forward[i] = -M.Forward * Spec.MassKg * 0.25f * 3.5f;
				}
				if (std::fabs(M.Forward) > 40) F.YawTorque = In.Steer * (M.Forward < 0 ? -1.f : 1.f) * std::clamp(std::fabs(M.Forward) / 900.f, .25f, 1.f) * 2.9f * Spec.MassKg * 180000.f;
			}
			else
			{
				F = StepCarHandling(Spec, Wheels, M, In, State, Dt);
			}
			float Fx = 0, Fy = 0, T = F.YawTorque;
			for (int i = 0; i < 4; ++i)
			{
				Fx += F.Forward[i];
				Fy += F.Right[i];
				T += Wheels[i].X * F.Right[i] - Wheels[i].Y * F.Forward[i];
			}
			const float Ax = (Fx * C - Fy * S) / Spec.MassKg, Ay = (Fx * S + Fy * C) / Spec.MassKg;
			auto Move = [&](float Step)
			{
				Wx = (Wx + Ax * Step) * (1 - 0.08f * Step);
				Wy = (Wy + Ay * Step) * (1 - 0.08f * Step);
				Yaw = (Yaw + T / Spec.YawInertia * Step) * (1 - 0.55f * Step);
				X += Wx * Step; Y += Wy * Step; Heading += Yaw * Step;
			};
			if (bFixedPhysics)
			{
				Owed += Dt;
				while (Owed >= 1.0f / 60.0f)
				{
					SeenWx = Wx; SeenWy = Wy; SeenYaw = Yaw; SeenHeading = Heading;
					Move(1.0f / 60.0f);
					Owed -= 1.0f / 60.0f;
				}
			}
			else
			{
				const int N = static_cast<int>(std::ceil(Dt / 0.016667f - 0.001f));
				for (int i = 0; i < N; ++i) Move(Dt / N);
			}
			Time += Dt;
		}
	};

	struct Turn { float PeakDrift = 0, SteadyG = 0, YawDeg = 0, Radius = 0, Rise = 0, Change = 0; };

	/** Holds full steering, keeping the speed up, and reads the last second. */
	Turn HoldTurn(Sim S, float Kmh, float Steer = 1.0f, float Throttle = -2.0f)
	{
		S.Go(Kmh);
		Turn Out;
		float YawSum = 0, SpeedSum = 0, CourseWas = 0, CourseRate = 0; int N = 0;
		while (S.Time < 3.0f)
		{
			CarControls In;
			In.Steer = Steer;
			In.Throttle = Throttle > -1.5f ? Throttle : std::clamp((Kmh / 0.036f - S.Speed()) * 0.004f, 0.0f, 1.0f);
			CourseWas = std::atan2(S.Wy, S.Wx);
			S.Tick(In);
			const float Rate = std::remainder(std::atan2(S.Wy, S.Wx) - CourseWas, 6.2831853f) * S.Fps;
			Out.PeakDrift = std::max(Out.PeakDrift, std::fabs(S.Drift()));
			if (S.Time > 2.0f) { YawSum += S.Yaw; SpeedSum += S.Speed(); CourseRate += Rate; ++N; }
			if (S.Time < 1.0f) Out.Change = S.Y;
		}
		const float V = SpeedSum / N, R = CourseRate / N;
		Out.YawDeg = YawSum / N * Deg;
		Out.SteadyG = V * R / 980.0f;
		Out.Radius = V / std::max(0.01f, std::fabs(R)) / 100.0f;
		return Out;
	}

	float StopMetres(Sim S, float Kmh, bool bHandbrake, float Steer = 0)
	{
		S.Go(Kmh);
		CarControls In;
		In.Steer = Steer;
		if (bHandbrake) In.bHandbrake = true; else In.Throttle = -1.0f;
		while (S.Speed() > 60.0f && S.Time < 20.0f) S.Tick(In);
		return std::hypot(S.X, S.Y) / 100.0f;
	}

	/** Right for a moment, then left, then hands off: a lane change done with keys. */
	struct Swerve { float Across = 0, PeakDrift = 0, EndHeading = 0, EndYaw = 0, EndDrift = 0; };
	Swerve LaneChange(Sim S, float Kmh, float Hold)
	{
		S.Go(Kmh);
		Swerve Out;
		while (S.Time < 2.0f * Hold + 2.0f)
		{
			CarControls In;
			In.Throttle = 0.2f;
			In.Steer = S.Time + 0.5f / S.Fps < Hold ? 1.0f : (S.Time + 0.5f / S.Fps < 2.0f * Hold ? -1.0f : 0.0f);
			S.Tick(In);
			Out.PeakDrift = std::max(Out.PeakDrift, std::fabs(S.Drift()));
		}
		Out.Across = S.Y / 100.0f;
		Out.EndHeading = S.Heading * Deg;
		Out.EndYaw = S.Yaw * Deg;
		Out.EndDrift = S.Drift();
		return Out;
	}

	struct Spin { float PeakDrift = 0, Turned = 0, Settle = 99; };
	Spin HandbrakeTurn(Sim S, float Kmh, float Hold)
	{
		S.Go(Kmh);
		Spin Out;
		while (S.Time < 5.0f)
		{
			CarControls In;
			In.bHandbrake = S.Time + 0.5f / S.Fps < Hold;
			In.Steer = S.Time + 0.5f / S.Fps < Hold ? 1.0f : 0.0f;
			In.Throttle = In.bHandbrake ? 0.0f : 0.5f;
			S.Tick(In);
			Out.PeakDrift = std::max(Out.PeakDrift, std::fabs(S.Drift()));
			if (S.Time > Hold && std::fabs(S.Drift()) > 3.0f) Out.Settle = S.Time - Hold;
		}
		Out.Turned = S.Heading * Deg;
		return Out;
	}
}

int main()
{
	std::printf("Full steering held, speed kept up (car, dry)\n  km/h  handling  car turns  path grip   radius  drift  sideways after 1 s\n");
	for (float Kmh : { 30.0f, 50.0f, 80.0f, 110.0f, 160.0f })
		for (bool bOld : { true, false })
		{
			Sim S; S.bOld = bOld;
			const Turn T = HoldTurn(S, Kmh);
			std::printf("  %4.0f  %-8s %6.0f d/s  %5.2f g  %6.1f m  %4.0f d  %5.1f m\n", Kmh, bOld ? "old" : "new", T.YawDeg, T.SteadyG, T.Radius, T.PeakDrift, T.Change / 100);
			if (!bOld) Check(T.PeakDrift < 8.0f, "drift angle under 8 degrees in a held turn");
			if (!bOld && Kmh >= 50) Check(T.SteadyG > 0.8f && T.SteadyG < 1.25f, "corner grip about 1 g");
		}

	const char* Names[] = { "car", "SUV", "van", "bus", "lorry" };
	std::printf("\nEach vehicle, new\n");
	for (int Cat = 0; Cat < 5; ++Cat)
		for (float Road : { 0.92f, 0.56f })
		{
			Sim S(Cat); S.Spec.RoadFriction = Road;
			const Turn T = HoldTurn(S, 80);
			const Turn P = HoldTurn(S, 80, 1.0f, 1.0f);
			Sim O = S; O.bOld = true;
			std::printf("  %-5s %s  80 km/h: %4.2f g, drift %2.0f d, full throttle drift %2.0f d | 100-0: %5.1f m (old %5.1f) | handbrake %5.1f m (old %4.1f)\n", Names[Cat],
				Road > 0.6f ? "dry " : "rain", T.SteadyG, T.PeakDrift, P.PeakDrift, StopMetres(S, 100, false), StopMetres(O, 100, false), StopMetres(S, 100, true), StopMetres(O, 100, true));
			Check(T.PeakDrift < 9.0f && P.PeakDrift < 9.0f, "no vehicle slides in a held turn, wet or dry");
		}

	std::printf("\nLane change with keys at 100 km/h\n");
	for (bool bOld : { true, false })
	{
		Sim S; S.bOld = bOld;
		const Swerve L = LaneChange(S, 100, bOld ? 0.2f : 0.6f);
		std::printf("  %-4s moved %4.1f m, drift %3.0f d, ends heading %5.1f d, turning %5.1f d/s\n", bOld ? "old" : "new", L.Across, L.PeakDrift, L.EndHeading, L.EndYaw);
		if (!bOld) Check(std::fabs(L.EndHeading) < 4.0f && L.PeakDrift < 8.0f && L.Across > 3.0f, "lane change is clean");
	}

	std::printf("\nHandbrake turn, then steering let go\n");
	for (float Kmh : { 50.0f, 80.0f, 120.0f })
		for (bool bOld : { true, false })
		{
			Sim S; S.bOld = bOld;
			const Spin H = HandbrakeTurn(S, Kmh, 0.8f);
			std::printf("  %3.0f %-4s drift %3.0f d, turned %4.0f d, straight again in %4.1f s\n", Kmh, bOld ? "old" : "new", H.PeakDrift, H.Turned, H.Settle);
			if (!bOld) Check(H.PeakDrift > 15.0f && H.PeakDrift < 75.0f && H.Settle < 2.5f, "handbrake slides on purpose and then recovers");
		}

	std::printf("\nSame car at other frame rates (80 km/h turn, lane change, 100-0)\n");
	float BaseG = 0, BaseAcross = 0, BaseStop = 0;
	for (bool bFixed : { false, true })
		for (float Fps : { 120.0f, 60.0f, 30.0f, 20.0f, 12.0f })
		{
			Sim S; S.Fps = Fps; S.bFixedPhysics = bFixed;
			const Turn T = HoldTurn(S, 80);
			const Turn Slow = HoldTurn(S, 15);
			const Swerve L = LaneChange(S, 100, 0.6f);
			const float Stop = StopMetres(S, 100, false);
			std::printf("  %3.0f fps %-6s %4.2f g, drift %3.1f d | slow turn drift %4.1f d | moved %4.1f m, heading %5.1f d | %4.1f m\n", Fps, bFixed ? "fixed" : "frame", T.SteadyG, T.PeakDrift, Slow.PeakDrift, L.Across, L.EndHeading, Stop);
			if (!BaseG) { BaseG = T.SteadyG; BaseAcross = L.Across; BaseStop = Stop; }
			if (Fps >= 30)
			{
				Check(std::fabs(T.SteadyG / BaseG - 1) < 0.05f, "corner grip within 5% from 30 to 120 fps");
				Check(std::fabs(Stop / BaseStop - 1) < 0.05f, "stopping distance within 5% from 30 to 120 fps");
				Check(std::fabs(L.Across - BaseAcross) < 0.7f, "lane change within 0.7 m from 30 to 120 fps");
			}
			Check(T.PeakDrift < 12 && std::fabs(L.EndHeading) < 8, "steady at every frame rate");
		}

	// Thrown sideways by a knock, hands off: it should gather itself up.
	for (float Spun : { 20.0f, 45.0f })
	{
		Sim S; S.Go(80); S.Heading = Spun / Deg; S.Yaw = 1.5f;
		float Last = 0;
		while (S.Time < 5) { CarControls In; S.Tick(In); if (std::fabs(S.Drift()) > 4) Last = S.Time; }
		std::printf("Knocked %2.0f d sideways at 80 km/h, hands off: straight after %.1f s\n", Spun, Last);
		Check(Last < 2.5f, "recovers from a knock");
	}
	// Damaged or oily wheels: it runs wide, and only loses its back end if the back has lost its grip.
	for (int Case = 0; Case < 3; ++Case)
	{
		static const char* What[] = { "every tyre blown", "one front tyre blown", "one back tyre blown" };
		Sim S;
		for (int i = 0; i < 4; ++i) if (Case == 0 || i == (Case == 1 ? 0 : 2)) S.Wheels[i].SurfaceScale = 0.45f;
		const Turn T = HoldTurn(S, 80);
		std::printf("80 km/h turn, %s: %.2f g, drift %.0f d\n", What[Case], T.SteadyG, T.PeakDrift);
		Check(T.PeakDrift < (Case == 2 ? 20.0f : 8.0f), "stability control allows for lost grip");
	}
	{
		// Parked, and crawling back and forth.
		Sim S;
		CarControls In; In.Steer = 1;
		for (int i = 0; i < 300; ++i) S.Tick(In);
		Check(S.Speed() < 1 && std::fabs(S.Yaw) < 0.01f, "stands still");
		In.Steer = 0; In.Throttle = -1;
		for (int i = 0; i < 300; ++i) S.Tick(In);
		std::printf("Reverse after 5 s: %.0f km/h, %.0f cm across, heading %.1f d\n", S.Speed() * 0.036f, S.Y, S.Heading * Deg);
		Check(S.Wx < -500 && S.Speed() < 1700 && std::fabs(S.Y) < 50, "reverses straight");
		In.Steer = 1; In.Throttle = 0;
		const float Was = S.Heading;
		for (int i = 0; i < 30; ++i) S.Tick(In);
		Check(S.Heading < Was, "reversing with the wheels right swings the nose left");
	}
	{
		Sim S, O; O.bOld = true;
		CarControls In; In.Throttle = 1;
		while (S.Speed() < 100 / 0.036f) S.Tick(In);
		while (O.Speed() < 100 / 0.036f) O.Tick(In);
		std::printf("0-100 km/h: old %.2f s, new %.2f s\n", O.Time, S.Time);
		Check(std::fabs(S.Time - O.Time) < 0.05f, "straight-line pace unchanged");
	}
	std::printf(Failures ? "%d FAILED\n" : "All handling tests passed\n", Failures);
	return Failures != 0;
}
