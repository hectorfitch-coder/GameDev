// The passing traffic on the far carriageway. It is scenery and drives towards -X. See docs/highways.md section 7.
#pragma once

#include "TrafficLayout.h"
#include <cstdint>
#include <vector>

namespace VDS
{
	constexpr int MaxFarCars = 60;
	/** Cars stay this far either side of the camera. */
	constexpr double FarWindowCm = 90000.0;
	/** Room needed at an edge of the window for a car to come back there. */
	constexpr double FarClearCm = 6000.0;
	/** A car stops this far short of something in its lane. */
	constexpr double FarStopShortCm = 800.0;
	constexpr double FarMinGapCm = 200.0; // bumper to bumper when queued
	constexpr float FarHeadwaySec = 1.5f;
	constexpr float FarBrakeCmS2 = 700.0f;
	constexpr float FarMaxStepSec = 0.1f;
	/** The crash stop, for something that has come in alongside a car. */
	constexpr float FarCrashBrakeCmS2 = 2800.0f;
	constexpr double FarHoldCm = 50.0; // a car that made one waits until the thing is this clear of it
	/** Cars are taken off, and come in, this far short of the road's ends. */
	constexpr double FarEndSpareCm = 500.0;
	/** Cars this close ahead of a faster or an oncoming vehicle are taken off the road, so that it does not drive through them. */
	constexpr double FarChaseCm = 2500.0;
	constexpr float FarOncomingCmS = 100.0f; // slower than this towards +X is taken as standing

	/** Lane 0 is nearest the central barrier, lane 3 nearest the verge. */
	VDS_CORE_API float FarLaneY(int Lane);
	VDS_CORE_API float FarLaneSpeedKmh(int Lane);

	/** Something on the road, as the box it covers. */
	struct FarObstacle
	{
		float MinX = 0.0f;
		float MaxX = 0.0f;
		float MinY = 0.0f;
		float MaxY = 0.0f;
		float ChaseCmS = 0.0f; // its speed towards -X (less than 0 is oncoming), for a vehicle that is cruising; otherwise 0
	};

	/** The size of one kind of far car. */
	struct FarLook
	{
		float LengthCm = 0.0f;
		float HalfWidthCm = 100.0f;
	};

	struct FarCar
	{
		int Lane = 0;
		int Look = 0;
		double X = 0.0; // of its middle
		float SpeedCmS = 0.0f;
		float CruiseCmS = 0.0f;
		float LengthCm = 0.0f;
		float HalfWidthCm = 100.0f;
		bool bShown = false; // false while it waits for room
		bool bEnterAtMaxX = true;
		bool bCrashStop = false; // braking hard for something alongside, or waiting beside it
		double DrivenCm = 0.0; // for the turning of the wheels
	};

	class VDS_CORE_API FarTraffic
	{
	public:
		/** Count cars spread round the camera, taking their looks in a shuffled order. */
		void Reset(int Count, const std::vector<FarLook>& Kinds, uint32_t Seed, float CameraX,
			const std::vector<FarObstacle>& Obstacles);
		void Step(float Dt, float CameraX, const std::vector<FarObstacle>& Obstacles);
		/** For staging, where nothing moves: hides cars that something is on, and shows them when it has gone. True if any did. */
		bool Settle(const std::vector<FarObstacle>& Obstacles);
		void Clear() { Cars.clear(); }
		const std::vector<FarCar>& GetCars() const { return Cars; }

	private:
		void Spread(const std::vector<FarObstacle>& Obstacles);
		void Drive(float Dt, int Lane, const std::vector<FarObstacle>& Obstacles);
		void TryEnter(FarCar& Car, const std::vector<FarObstacle>& Obstacles);
		void HideChased(const std::vector<FarObstacle>& Obstacles);

		std::vector<FarCar> Cars;
		double Camera = 0.0;
		uint32_t Random = 1;
	};
}
