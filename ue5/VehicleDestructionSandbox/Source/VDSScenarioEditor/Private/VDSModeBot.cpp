#include "VDSModeBot.h"
#include "VDSSandboxPlayerController.h"
#include "VDSChallengeSubsystem.h"
#include "VDSDestructibleVehicle.h"
#include "VDSHighwayArena.h"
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
}

void AVDSSandboxPlayerController::InitModeBot()
{
	FString Args;
	if (!FParse::Value(FCommandLine::Get(), TEXT("VDSModeBot="), Args, false)) return;

	static const TCHAR* const Modes[] = { TEXT("pileup"), TEXT("rushhour"), TEXT("roadblock"), TEXT("setpiece") };
	static const TCHAR* const Layouts[] = { TEXT("tbone"), TEXT("sliproad"), TEXT("pileup15"), TEXT("gridlock30"), TEXT("headon40"), TEXT("convoy55"), TEXT("stress100") };
	static const TCHAR* const Drivers[] = { TEXT("idle"), TEXT("flat"), TEXT("human"), TEXT("noblast") };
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
		? Bot.Driving.FRandRange(0.0f, 3.0f) : 0.0f;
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
		UE_LOG(LogTemp, Display, TEXT("[VDSModeBot] mode,layout,driver,run,seed,score,medal,wrecks,escapes,blasts,duration,end_reason,restart_seconds"));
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
		UE_LOG(LogTemp, Display, TEXT("[VDSModeBot] %s,%s,%s,%d,%d,%.0f,%s,%d,%d,%d,%.2f,%s,%.3f"),
			*Bot.ModeName, *Bot.LayoutName, *Bot.DriverName, Bot.Run, Bot.Seed + Bot.Run - 1, Run.GetScore(),
			BotMedalNames[Challenge->IsStandardSettings() ? static_cast<int32>(Run.GetMedal()) : 0], Run.GetWrecks(), Run.GetEscapes(), Run.GetBlastsUsed(),
			Run.GetElapsed(), BotEndNames[static_cast<int32>(Run.GetEndReason())], Bot.RestartSeconds);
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

	const bool bHuman = Bot.Driver == FVDSModeBot::EDriver::Human || Bot.Driver == FVDSModeBot::EDriver::NoBlast;
	const bool bGo = Bot.Driver != FVDSModeBot::EDriver::Idle && Run.GetElapsed() >= Bot.StartDelay;
	float Steer = 0.0f;
	if (bHuman && bGo)
	{
		Bot.SteerWait -= DeltaTime;
		if (Bot.SteerWait <= 0.0f)
		{
			Bot.SteerTarget = Bot.Driving.FRandRange(-0.2f, 0.2f);
			Bot.SteerWait = Bot.Driving.FRandRange(0.5f, 1.5f);
		}
		Bot.SteerError = FMath::FInterpTo(Bot.SteerError, Bot.SteerTarget, DeltaTime, 2.0f);
		// Until the first wreck the driver aims to hold the starting heading.
		const float Aim = Run.GetState() == VDS::ChallengeState::Ready
			? FMath::FindDeltaAngleDegrees(static_cast<float>(Vehicle->GetActorRotation().Yaw), Bot.StartYaw) * 0.02f : 0.0f;
		Steer = FMath::Clamp(Aim + Bot.SteerError, -1.0f, 1.0f);
	}
	// Outside Rush Hour the driver gives up the car once the crash is under way.
	const bool bStop = Bot.Mode != VDS::ChallengeMode::RushHour
		&& Run.GetState() == VDS::ChallengeState::Live && Run.GetLiveElapsed() >= 3.0f;
	Vehicle->ThrottleInput = bGo && !bStop ? 1.0f : 0.0f;
	Vehicle->SteerInput = bStop ? 0.0f : Steer;
	Vehicle->bHandbrake = bStop;
	Vehicle->bBoost = false;

	if (Bot.Driver == FVDSModeBot::EDriver::Human && Run.GetBlastsHeld() > 0)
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
