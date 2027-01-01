#include "VDSModeBot.h"
#include "VDSSandboxPlayerController.h"
#include "VDSChallengeSubsystem.h"
#include "VDSDestructibleVehicle.h"
#include "VDSHighwayArena.h"
#include "Core/TrafficLayout.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
	const TCHAR* const BotMedalNames[] = { TEXT("none"), TEXT("bronze"), TEXT("silver"), TEXT("gold"), TEXT("platinum") };
	const TCHAR* const BotEndNames[] = { TEXT("none"), TEXT("no_crash"), TEXT("settled"), TEXT("cap"), TEXT("time_up"), TEXT("escapes"), TEXT("no_traffic") };

	// A fixed set of 10 credits, parked beyond the layout's traffic. False if any of it is refused.
	bool PlaceSetPiece(AVDSHighwayArena& Arena)
	{
		const float X = Arena.GetTrafficFrontX() + 800.0f;
		return Arena.PlaceAt(EVDSStagingBrush::Van, X, -180.0f, 90.0f)
			&& Arena.PlaceAt(EVDSStagingBrush::HazardDrumCluster, X + 600.0f, 180.0f, 0.0f)
			&& Arena.PlaceAt(EVDSStagingBrush::Lorry, X + 1400.0f, 0.0f, 90.0f);
	}

	struct FBotAim
	{
		float Yaw;          // to steer for
		bool bEase = false; // off the throttle: it would get there far too early
		bool bBrake = false;
	};

	bool IsJunctionLayout(int32 Layout)
	{
		return Layout == VDS::Layouts::TBone || Layout == VDS::Layouts::SlipRoad;
	}

	/**
	 * At a junction: the distance along the road in to the marked vehicle's lane, and the seconds until that vehicle
	 * is there, below zero once it has passed. False when there is no telling.
	 */
	bool GetCrossing(const AVDSDestructibleVehicle& Own, const AVDSDestructibleVehicle& Marked, float StartYaw,
		double& OutToLane, double& OutTheirs)
	{
		const FVector From = Own.GetActorLocation();
		const FVector At = Marked.GetActorLocation();
		const FVector Velocity = Marked.ChassisBox->GetPhysicsLinearVelocity();
		const FVector Forward = FRotator(0.0f, StartYaw, 0.0f).Vector();
		OutToLane = Forward.Y > 0.01 ? (At.Y - From.Y) / Forward.Y : 0.0;
		if (OutToLane <= 0.0 || FMath::Abs(Velocity.X) <= 100.0) return false;
		OutTheirs = (From.X + Forward.X * OutToLane - At.X) / Velocity.X;
		return true;
	}

	/** How to meet the marked vehicle, for a driver who set off from Own's road heading StartYaw. */
	FBotAim AimAt(const AVDSDestructibleVehicle& Own, const AVDSDestructibleVehicle& Marked, float StartYaw, int32 Layout)
	{
		constexpr double LeastCmPerSec = 1200.0; // what a car still getting away is reckoned to make
		constexpr float MostTurnDeg = 25.0f;
		FBotAim Out{ StartYaw };
		const FVector From = Own.GetActorLocation();
		const FVector At = Marked.GetActorLocation();
		const FVector Velocity = Marked.ChassisBox->GetPhysicsLinearVelocity();
		const FVector Forward = FRotator(0.0f, StartYaw, 0.0f).Vector();
		const double Speed = Own.ChassisBox->GetPhysicsLinearVelocity().Size2D();
		const double Reckoned = FMath::Max(Speed, LeastCmPerSec);

		if (IsJunctionLayout(Layout))
		{
			// The road in cannot be left, so hold its line and time the arrival at the marked vehicle's lane.
			double ToLane = 0.0;
			double Theirs = 0.0;
			if (GetCrossing(Own, Marked, StartYaw, ToLane, Theirs))
			{
				const double Early = Theirs - ToLane / Reckoned;
				// Only once under way, so that a timed start is not undone, and not for one that is a long way off.
				Out.bEase = Speed > 800.0 && Theirs < 12.0 && Early > 1.0;
				Out.bBrake = Out.bEase && Early > 1.5;
			}
			return Out;
		}

		// Aim where it will be when the car gets there.
		double Seconds = FVector::Dist2D(At, From) / Reckoned;
		for (int32 i = 0; i < 8; ++i)
		{
			Seconds = 0.5 * (Seconds + FVector::Dist2D(At + Velocity * Seconds, From) / Reckoned);
		}
		const FVector Way = At + Velocity * Seconds - From;
		// Once it is behind, there is no turning back for it.
		if (FVector::DotProduct(Way, Forward) > 0.0)
		{
			const float Turn = FMath::FindDeltaAngleDegrees(StartYaw, static_cast<float>(Way.Rotation().Yaw));
			Out.Yaw += FMath::Clamp(Turn, -MostTurnDeg, MostTurnDeg);
		}
		return Out;
	}
}

void AVDSSandboxPlayerController::InitModeBot()
{
	FString Args;
	if (!FParse::Value(FCommandLine::Get(), TEXT("VDSModeBot="), Args, false)) return;

	static const TCHAR* const Modes[] = { TEXT("pileup"), TEXT("rushhour"), TEXT("roadblock"), TEXT("setpiece") };
	static const TCHAR* const Layouts[] = { TEXT("tbone"), TEXT("sliproad"), TEXT("pileup15"), TEXT("gridlock30"), TEXT("headon40"), TEXT("convoy55"), TEXT("stress100") };
	static const TCHAR* const Drivers[] = { TEXT("idle"), TEXT("flat"), TEXT("human"), TEXT("noblast"), TEXT("aim") };
	auto IndexOf = [](TConstArrayView<const TCHAR*> Names, const FString& Name)
	{
		for (int32 i = 0; i < Names.Num(); ++i)
		{
			if (Name.Equals(Names[i], ESearchCase::IgnoreCase)) return i;
		}
		return static_cast<int32>(INDEX_NONE);
	};

	// Every group is checked before anything is played.
	TArray<FString> Specs;
	Args.ParseIntoArray(Specs, TEXT(";"), true);
	TArray<FVDSModeBotGroup> Groups;
	for (const FString& Spec : Specs)
	{
		TArray<FString> Parts;
		Spec.ParseIntoArray(Parts, TEXT(","), false);
		const bool bCount = Parts.Num() == 5;
		const int32 Mode = bCount ? IndexOf(MakeArrayView(Modes), Parts[0]) : INDEX_NONE;
		const int32 Layout = bCount ? IndexOf(MakeArrayView(Layouts), Parts[1]) : INDEX_NONE;
		const int32 Driver = bCount ? IndexOf(MakeArrayView(Drivers), Parts[2]) : INDEX_NONE;
		const int32 Runs = bCount ? FCString::Atoi(*Parts[3]) : 0;
		const VDS::ChallengeMode ChosenMode = static_cast<VDS::ChallengeMode>(Mode + 1);
		if (Mode == INDEX_NONE || Layout == INDEX_NONE || Driver == INDEX_NONE || Runs <= 0 || !Parts[4].IsNumeric()
			|| !VDS::ModeSupportsLayout(ChosenMode, Layout))
		{
			Groups.Reset();
			break;
		}

		FVDSModeBotGroup& Group = Groups.AddDefaulted_GetRef();
		Group.Mode = ChosenMode;
		Group.Preset = PresetOrder()[Layout];
		Group.Driver = static_cast<FVDSModeBotGroup::EDriver>(Driver);
		Group.ModeName = Modes[Mode];
		Group.LayoutName = Layouts[Layout];
		Group.DriverName = Drivers[Driver];
		Group.Runs = Runs;
		Group.Seed = FCString::Atoi(*Parts[4]);
	}
	if (Groups.Num() == 0)
	{
		UE_LOG(LogTemp, Error, TEXT("[VDSModeBot] Bad arguments '%s'. Expected <mode>,<layout>,<driver>,<runs>,<seed>, several separated by ';', each with a layout its mode supports."), *Args);
		FPlatformMisc::RequestExitWithStatus(false, 1);
		return;
	}

	ModeBot = MakeShared<FVDSModeBot>();
	static_cast<FVDSModeBotGroup&>(*ModeBot) = Groups[0];
	Groups.RemoveAt(0);
	ModeBot->Waiting = MoveTemp(Groups);
}

void AVDSSandboxPlayerController::StartModeBotRun()
{
	FVDSModeBot& Bot = *ModeBot;
	const int32 RunSeed = Bot.Seed + Bot.Run;
	++Bot.Run;
	Bot.Driving.Initialize(RunSeed);
	Bot.Blasting.Initialize(RunSeed * 7919 + 1);
	Bot.StartDelay = Bot.Driver == FVDSModeBot::EDriver::Human || Bot.Driver == FVDSModeBot::EDriver::NoBlast
		? Bot.Driving.FRandRange(0.0f, 3.0f)
		: Bot.Driver == FVDSModeBot::EDriver::Aim ? Bot.Driving.FRandRange(0.0f, 0.6f) : 0.0f;
	Bot.bSetOff = false;
	if (UVDSChallengeSubsystem* Challenge = GetChallenge()) Challenge->SetAttempt(RunSeed);
	Bot.SteerError = 0.0f;
	Bot.SteerTarget = 0.0f;
	Bot.SteerWait = 0.0f;
	Bot.BlastAt = -1.0f;

	Bot.RestartStarted = FPlatformTime::Seconds();
	if (Bot.Run == 1)
	{
		ApplyMode(Bot.Mode, Bot.Preset);
		AVDSHighwayArena* Arena = GetArena();
		if (Arena && Bot.Mode == VDS::ChallengeMode::SetPiece && !PlaceSetPiece(*Arena))
		{
			UE_LOG(LogTemp, Error, TEXT("[VDSModeBot] The set piece could not be placed."));
			Bot.bDone = true;
			FPlatformMisc::RequestExitWithStatus(false, 1);
			return;
		}
	}
	else
	{
		ResetScenario();
	}
	if (bInStagingMode) LaunchDrivingMode();
	Bot.bAwaitingDrive = true;
}

void AVDSSandboxPlayerController::TickModeBot(float DeltaTime)
{
	UVDSChallengeSubsystem* Challenge = GetChallenge();
	if (StartupTicks < 2 || !GetArena() || !Challenge || ModeBot->bDone) return;
	FVDSModeBot& Bot = *ModeBot;

	if (!Bot.bStarted)
	{
		Bot.bStarted = true;
		Challenge->bSaveBestScores = false;
		UE_LOG(LogTemp, Display, TEXT("[VDSModeBot] mode,layout,driver,run,seed,score,medal,wrecks,escapes,blasts,duration,end_reason,restart_seconds,target"));
		StartModeBotRun();
		return;
	}

	AVDSDestructibleVehicle* Vehicle = Cast<AVDSDestructibleVehicle>(GetPawn());
	const VDS::ChallengeRun& Run = Challenge->GetRun();
	if (!Vehicle || Run.GetState() == VDS::ChallengeState::Idle)
	{
		UE_LOG(LogTemp, Error, TEXT("[VDSModeBot] Run %d did not start."), Bot.Run);
		Bot.bDone = true;
		FPlatformMisc::RequestExitWithStatus(false, 1);
		return;
	}
	if (Bot.bAwaitingDrive)
	{
		Bot.bAwaitingDrive = false;
		Bot.RestartSeconds = FPlatformTime::Seconds() - Bot.RestartStarted;
		Bot.StartYaw = static_cast<float>(Vehicle->GetActorRotation().Yaw);
	}

	if (Run.GetState() == VDS::ChallengeState::Finished)
	{
		UE_LOG(LogTemp, Display, TEXT("[VDSModeBot] %s,%s,%s,%d,%d,%.0f,%s,%d,%d,%d,%.2f,%s,%.3f,%d"),
			*Bot.ModeName, *Bot.LayoutName, *Bot.DriverName, Bot.Run, Bot.Seed + Bot.Run - 1, Run.GetScore(),
			BotMedalNames[Challenge->IsStandardSettings() ? static_cast<int32>(Run.GetMedal()) : 0], Run.GetWrecks(), Run.GetEscapes(), Run.GetBlastsUsed(),
			Run.GetElapsed(), BotEndNames[static_cast<int32>(Run.GetEndReason())], Bot.RestartSeconds,
			Run.IsTargetWrecked() ? 1 : 0);
		if (Bot.Run >= Bot.Runs && Bot.Waiting.Num() > 0)
		{
			// The first run of a group builds its mode and layout afresh.
			static_cast<FVDSModeBotGroup&>(Bot) = Bot.Waiting[0];
			Bot.Waiting.RemoveAt(0);
			Bot.Run = 0;
			StartModeBotRun();
		}
		else if (Bot.Run >= Bot.Runs)
		{
			Bot.bDone = true;
			FPlatformMisc::RequestExit(false);
		}
		else
		{
			StartModeBotRun();
		}
		return;
	}

	const bool bHuman = Bot.Driver == FVDSModeBot::EDriver::Human || Bot.Driver == FVDSModeBot::EDriver::NoBlast
		|| Bot.Driver == FVDSModeBot::EDriver::Aim;
	bool bGo = Bot.Driver != FVDSModeBot::EDriver::Idle && Run.GetElapsed() >= Bot.StartDelay;
	if (Bot.Driver == FVDSModeBot::EDriver::Aim && IsJunctionLayout(Run.GetSpec().Layout))
	{
		// Rather than after its delay, it sets off when that will bring it to the marked vehicle, which comes round again
		// if it has passed. The delay is how far out its timing is, either way.
		const AVDSDestructibleVehicle* Waited = Challenge->GetMarkedVehicle();
		if (!Bot.bSetOff)
		{
			double ToLane = 0.0;
			double Theirs = 0.0;
			const bool bKnown = Waited && Waited->ChassisBox && GetCrossing(*Vehicle, *Waited, Bot.StartYaw, ToLane, Theirs);
			const double Mine = VDS::PlayerSecondsTo(static_cast<float>(ToLane));
			// With no mark, or time running out, there is nothing to wait for.
			Bot.bSetOff = !Waited || Run.GetElapsed() >= Run.GetSpec().CommitSeconds - 10.0f
				|| (bKnown && Theirs >= Mine - 0.5 && Theirs <= Mine + 0.3 - Bot.StartDelay);
		}
		bGo = Bot.bSetOff;
	}
	// Outside Rush Hour the driver gives up the car once the crash is under way.
	const bool bStop = Bot.Mode != VDS::ChallengeMode::RushHour
		&& Run.GetState() == VDS::ChallengeState::Live && Run.GetLiveElapsed() >= 3.0f;
	const AVDSDestructibleVehicle* Marked = Bot.Driver == FVDSModeBot::EDriver::Aim && bGo && !bStop && !Run.IsTargetWrecked()
		? Challenge->GetMarkedVehicle() : nullptr;
	float Steer = 0.0f;
	float Throttle = bGo && !bStop ? 1.0f : 0.0f;
	if (bHuman && bGo)
	{
		Bot.SteerWait -= DeltaTime;
		if (Bot.SteerWait <= 0.0f)
		{
			Bot.SteerTarget = Bot.Driving.FRandRange(-0.2f, 0.2f);
			Bot.SteerWait = Bot.Driving.FRandRange(0.5f, 1.5f);
		}
		Bot.SteerError = FMath::FInterpTo(Bot.SteerError, Bot.SteerTarget, DeltaTime, 2.0f);
		// Until the first wreck the driver aims to hold the starting heading; the aim driver goes on after the marked vehicle.
		const float Yaw = static_cast<float>(Vehicle->GetActorRotation().Yaw);
		float Aim = Run.GetState() == VDS::ChallengeState::Ready ? FMath::FindDeltaAngleDegrees(Yaw, Bot.StartYaw) * 0.02f : 0.0f;
		if (Marked && Marked->ChassisBox && Vehicle->ChassisBox)
		{
			const FBotAim Meet = AimAt(*Vehicle, *Marked, Bot.StartYaw, Run.GetSpec().Layout);
			Aim = FMath::FindDeltaAngleDegrees(Yaw, Meet.Yaw) * 0.04f;
			if (Meet.bEase) Throttle = Meet.bBrake ? -0.6f : 0.0f;
		}
		Steer = FMath::Clamp(Aim + Bot.SteerError, -1.0f, 1.0f);
	}
	Vehicle->ThrottleInput = Throttle;
	Vehicle->SteerInput = bStop ? 0.0f : Steer;
	Vehicle->bHandbrake = bStop;
	Vehicle->bBoost = false;

	if ((Bot.Driver == FVDSModeBot::EDriver::Human || Bot.Driver == FVDSModeBot::EDriver::Aim) && Run.GetBlastsHeld() > 0)
	{
		if (Bot.BlastAt < 0.0f)
		{
			Bot.BlastAt = Run.GetElapsed() + Bot.Blasting.FRandRange(0.3f, 2.5f);
		}
		else if (Run.GetElapsed() >= Bot.BlastAt)
		{
			Bot.BlastAt = -1.0f;
			Challenge->TryBlast();
		}
	}
}
