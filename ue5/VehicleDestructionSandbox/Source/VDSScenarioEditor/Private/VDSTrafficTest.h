#pragma once

#include "CoreMinimal.h"

/**
 * State of -VDSTrafficTest=<layout>,<driver>,<seconds>[;...], which drives in free play on a motorway layout, each time
 * without and then with vds.HighwayTraffic, logs the frame times and exits. Layouts: pileup, gridlock. Drivers: stop
 * (stays where it starts), cruise (holds 100 km/h and its lane), crash (flat out, and lets go after the first crash).
 * -VDSTrafficTestShot also saves a picture every 15 seconds.
 */
struct FVDSTrafficTest
{
	enum class EDriver : uint8 { Stop, Cruise, Crash };
	struct FRun
	{
		int32 Layout = 0;
		EDriver Driver = EDriver::Stop;
		float Seconds = 60.0f;
		bool bFlow = false;
		FString Name;
	};

	/** False if the arguments make no sense. */
	static bool Parse(const FString& Args, TArray<FRun>& OutRuns);
	void Report() const;

	TArray<FRun> Runs;
	int32 Run = -1;
	float Elapsed = 0.0f;
	float LaneY = 0.0f;
	int32 Shots = 0;
	bool bCrashed = false;
	bool bLookingBack = false;
	bool bDone = false;
	double LastFrame = 0.0; // real seconds
	TArray<float> FrameMs;
	int32 MostVehicles = 0;
};
