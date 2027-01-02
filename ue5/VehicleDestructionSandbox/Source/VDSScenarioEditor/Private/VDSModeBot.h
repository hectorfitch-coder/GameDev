#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "VDSTypes.h"
#include "Core/BotAim.h"
#include "Core/ChallengeRules.h"

/** One <mode>,<layout>,<driver>,<runs>,<seed> of -VDSModeBot. */
struct FVDSModeBotGroup
{
	enum class EDriver : uint8 { Idle, Flat, Human, NoBlast, Aim, Stop };

	VDS::ChallengeMode Mode = VDS::ChallengeMode::PileUp;
	EVDSCrashPreset Preset = EVDSCrashPreset::JunctionTBone;
	EDriver Driver = EDriver::Idle;
	FString ModeName;
	FString LayoutName;
	FString DriverName;
	int32 Runs = 0;
	int32 Seed = 0;
};

/**
 * State of -VDSModeBot=<group>[;<group>...], which plays each group's runs back to back and then exits.
 * The fields it inherits are those of the group being played.
 */
struct FVDSModeBot : FVDSModeBotGroup
{
	/** Groups still to play, in order. */
	TArray<FVDSModeBotGroup> Waiting;
	bool bStarted = false;

	/** Runs of this group started so far. */
	int32 Run = 0;
	bool bAwaitingDrive = false;
	bool bDone = false;
	double RestartStarted = 0.0;
	double RestartSeconds = 0.0;

	// The current run's driver. Blasts have their own stream, so human, noblast and aim drive alike.
	FRandomStream Driving;
	FRandomStream Blasting;
	float StartDelay = 0.0f;
	float FreshAt = -1.0f; // when to take a fresh car; below zero: not settled
	float FreshSince = -1000.0f;
	bool bScoring = false; // Rush Hour: whether crashes scored last time
	// The aim driver: when it leaves the start (below zero: still to be settled), and the drive it is on.
	float SetOffAt = -1.0f;
	float PlanWait = 0.0f;
	VDS::BotAimCommand Plan;
	float StartYaw = 0.0f;
	float StartX = 0.0f;
	float StartY = 0.0f;
	float SteerError = 0.0f;
	float SteerTarget = 0.0f;
	float SteerWait = 0.0f;
	float BlastAt = -1.0f;
	int32 CleanShots = 0; // pictures taken in this run for -VDSModeBotClean
	// Driving along the road, rather than straight on from the start. Ends with a fresh car.
	bool bOnRoad = false;
	VDS::BotRoadState Road;
	float HeldSeconds = 0.0f; // throttle on and not moving
};
