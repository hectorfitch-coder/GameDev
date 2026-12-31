#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "VDSTypes.h"
#include "Core/ChallengeRules.h"

/** State of -VDSModeBot=<mode>,<layout>,<driver>,<runs>,<seed>, which plays runs back to back and then exits. */
struct FVDSModeBot
{
	enum class EDriver : uint8 { Idle, Flat, Human, NoBlast };

	VDS::ChallengeMode Mode = VDS::ChallengeMode::PileUp;
	EVDSCrashPreset Preset = EVDSCrashPreset::JunctionTBone;
	EDriver Driver = EDriver::Idle;
	FString ModeName;
	FString LayoutName;
	FString DriverName;
	int32 Runs = 0;
	int32 Seed = 0;

	/** Runs started so far. */
	int32 Run = 0;
	bool bAwaitingDrive = false;
	bool bDone = false;
	double RestartStarted = 0.0;
	double RestartSeconds = 0.0;

	// The current run's driver. Blasts have their own stream, so human and noblast drive alike.
	FRandomStream Driving;
	FRandomStream Blasting;
	float StartDelay = 0.0f;
	float StartYaw = 0.0f;
	float SteerError = 0.0f;
	float SteerTarget = 0.0f;
	float SteerWait = 0.0f;
	float BlastAt = -1.0f;
};
