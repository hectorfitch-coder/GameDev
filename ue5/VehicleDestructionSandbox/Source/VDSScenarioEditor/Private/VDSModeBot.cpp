#include "VDSModeBot.h"
#include "VDSSandboxPlayerController.h"
#include "VDSChallengeSubsystem.h"
#include "VDSCrashProp.h"
#include "VDSDestructibleVehicle.h"
#include "VDSHighwayArena.h"
#include "Core/TrafficLayout.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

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

	/** Everything the driver could run into, as the arena has it now. Marked: one vehicle, or with bMarkTraffic all that still drive. */
	std::vector<VDS::BotObject> BotObjects(const AVDSHighwayArena& Arena, const AVDSDestructibleVehicle& Own,
		const AVDSDestructibleVehicle* Marked, bool bMarkTraffic = false)
	{
		std::vector<VDS::BotObject> Out;
		for (const AVDSDestructibleVehicle* Vehicle : Arena.GetVehicles())
		{
			if (!IsValid(Vehicle) || Vehicle == &Own || !Vehicle->ChassisBox) continue;
			FTransform Transform;
			FVector Half;
			Vehicle->GetStrikeBox(Transform, Half);
			const FVector Velocity = Vehicle->ChassisBox->GetPhysicsLinearVelocity();
			const bool bDriving = Vehicle->bAIControlled && !Vehicle->bYieldedToPhysics && Vehicle->TargetCruiseSpeedMps > 0.1f;
			Out.push_back({ { static_cast<float>(Transform.GetLocation().X), static_cast<float>(Transform.GetLocation().Y),
				static_cast<float>(Transform.Rotator().Yaw), { static_cast<float>(Half.X), static_cast<float>(Half.Y) } },
				static_cast<float>(Velocity.X), static_cast<float>(Velocity.Y), Vehicle == Marked || (bMarkTraffic && bDriving) });
		}
		for (const AVDSCrashProp* Prop : Arena.GetProps())
		{
			if (!IsValid(Prop)) continue;
			const FVector Location = Prop->GetActorLocation();
			Out.push_back({ { static_cast<float>(Location.X), static_cast<float>(Location.Y), static_cast<float>(Prop->GetActorRotation().Yaw),
				VDS::GetPropHalfSize(static_cast<VDS::LayoutPropType>(Prop->PropType)) }, 0.0f, 0.0f, false });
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
	static const TCHAR* const Drivers[] = { TEXT("idle"), TEXT("flat"), TEXT("human"), TEXT("noblast"), TEXT("aim"), TEXT("stop") };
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
	Bot.SetOffAt = -1.0f;
	Bot.PlanWait = 0.0f;
	Bot.Plan = VDS::BotAimCommand();
	Bot.bOnRoad = false;
	Bot.Road = VDS::BotRoadState();
	Bot.HeldSeconds = 0.0f;
	if (UVDSChallengeSubsystem* Challenge = GetChallenge()) Challenge->SetAttempt(RunSeed);
	Bot.SteerError = 0.0f;
	Bot.SteerTarget = 0.0f;
	Bot.SteerWait = 0.0f;
	Bot.BlastAt = -1.0f;
	Bot.CleanShots = 0;
	Bot.FreshAt = -1.0f;
	Bot.FreshSince = -1000.0f;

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
		Bot.StartX = static_cast<float>(Vehicle->GetActorLocation().X);
		Bot.StartY = static_cast<float>(Vehicle->GetActorLocation().Y);
	}

	if (const bool bScoring = Run.IsInvolved() && Run.IsChainLive(); Run.GetSpec().ChainSeconds > 0.0f && bScoring != Bot.bScoring)
	{
		Bot.bScoring = bScoring;
		UE_LOG(LogTemp, Display, TEXT("[VDSModeBot] Scoring %s at %.1f s, score %.0f, wrecks %d"),
			bScoring ? TEXT("on") : TEXT("off"), Run.GetElapsed(), Run.GetScore(), Run.GetWrecks());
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
	// Outside Rush Hour the driver gives up the car once the crash is under way.
	// The stop driver does so at the first wreck, in any mode, and stays there.
	const bool bStop = Run.GetState() == VDS::ChallengeState::Live && (Bot.Driver == FVDSModeBot::EDriver::Stop
		|| (Bot.Mode != VDS::ChallengeMode::RushHour && Run.GetLiveElapsed() >= 3.0f));

	// The aim driver goes after the marked vehicle, for as long as there is one to go after.
	VDS::BotAimInput AimIn;
	bool bUsePlan = false;
	if (Bot.Driver == FVDSModeBot::EDriver::Aim && !bStop && Vehicle->ChassisBox)
	{
		const int32 Layout = Run.GetSpec().Layout;
		const bool bJunction = Layout == VDS::Layouts::TBone || Layout == VDS::Layouts::SlipRoad;
		// At a junction it leaves when that will meet the mark, not after its delay.
		if (Bot.SetOffAt < 0.0f && !bJunction) Bot.SetOffAt = Bot.StartDelay;

		const AVDSHighwayArena& Arena = *GetArena();
		const AVDSDestructibleVehicle* Marked = Run.IsTargetWrecked() ? nullptr : Challenge->GetMarkedVehicle();
		FTransform Body;
		FVector Half;
		Vehicle->GetStrikeBox(Body, Half);
		AimIn.Car.X = static_cast<float>(Body.GetLocation().X);
		AimIn.Car.Y = static_cast<float>(Body.GetLocation().Y);
		AimIn.Car.YawDeg = static_cast<float>(Vehicle->GetActorRotation().Yaw);
		AimIn.Car.YawRateDeg = static_cast<float>(Vehicle->ChassisBox->GetPhysicsAngularVelocityInDegrees().Z);
		AimIn.Car.SpeedCm = static_cast<float>(FVector::DotProduct(Vehicle->ChassisBox->GetPhysicsLinearVelocity(), Vehicle->GetActorForwardVector()));
		AimIn.Car.GripG = Vehicle->GetHandlingGripG();
		AimIn.Car.WheelBaseCm = Vehicle->GetWheelBaseCm();
		AimIn.Half = { static_cast<float>(Half.X), static_cast<float>(Half.Y) };
		AimIn.StartX = Bot.StartX;
		AimIn.StartY = Bot.StartY;
		AimIn.StartYawDeg = Bot.StartYaw;
		AimIn.Layout = Layout;
		AimIn.Friction = Arena.ActiveRoadFriction;
		AimIn.DelaySeconds = Bot.StartDelay;
		AimIn.bWaiting = Bot.SetOffAt < 0.0f;

		const bool bDriving = !AimIn.bWaiting && Run.GetElapsed() >= Bot.SetOffAt;
		Bot.PlanWait -= DeltaTime;
		if ((AimIn.bWaiting || (bDriving && Marked)) && Bot.PlanWait <= 0.0f)
		{
			Bot.PlanWait = AimIn.bWaiting ? 0.0f : 0.09f;
			// With time running out there is nothing to wait for.
			bool bEnough = Run.GetElapsed() >= Run.GetSpec().CommitSeconds - 10.0f;
			if (Run.GetSpec().ChainSeconds > 0.0f)
			{
				// Rush Hour marks nothing, so wait for anything on the move that setting off would meet.
				bEnough = Run.GetElapsed() - FMath::Max(Bot.FreshSince, 0.0f) >= 4.0f;
				Bot.Plan.bSetOff = false;
				for (const AVDSDestructibleVehicle* Other : Arena.GetVehicles())
				{
					if (!IsValid(Other) || Other == Vehicle || !Other->bAIControlled || Other->bYieldedToPhysics || Other->TargetCruiseSpeedMps <= 0.1f
						|| FVector::DistSquared2D(Other->GetActorLocation(), Vehicle->GetActorLocation()) > FMath::Square(12000.0)) continue;
					if (VDS::PlanAim(AimIn, BotObjects(Arena, *Vehicle, Other), Bot.Plan).bSetOff)
					{
						Bot.Plan.bSetOff = true;
						break;
					}
				}
			}
			else
			{
				Bot.Plan = VDS::PlanAim(AimIn, BotObjects(Arena, *Vehicle, Marked), Bot.Plan);
			}
			if (AimIn.bWaiting && (Bot.Plan.bSetOff || bEnough))
			{
				Bot.SetOffAt = Run.GetElapsed() + Bot.StartDelay;
				Bot.PlanWait = 0.0f;
			}
		}
		bGo = Bot.SetOffAt >= 0.0f && Run.GetElapsed() >= Bot.SetOffAt;
		bUsePlan = bGo && bDriving && Marked != nullptr;
	}
	// All but those who do nothing, or stay where they crashed, go for another car.
	// One that blasts does that first, as the key does.
	if (!Run.CanTakeFreshCar() || (Run.GetBlastsHeld() > 0 && Bot.Driver != FVDSModeBot::EDriver::NoBlast && Bot.Driver != FVDSModeBot::EDriver::Flat)) Bot.FreshAt = -1.0f;
	else if (Bot.Driver != FVDSModeBot::EDriver::Idle && Bot.Driver != FVDSModeBot::EDriver::Stop)
	{
		if (Bot.FreshAt < 0.0f) Bot.FreshAt = Run.GetElapsed() + (bHuman ? Bot.Blasting.FRandRange(0.5f, 2.0f) : 0.5f);
		else if (Run.GetElapsed() >= Bot.FreshAt)
		{
			Bot.FreshAt = Run.GetElapsed() + 1.0f; // if the start is blocked
			if (TakeFreshCar())
			{
				Bot.FreshSince = Run.GetElapsed();
				Bot.SetOffAt = -1.0f;
				Bot.PlanWait = 0.0f;
				Bot.Plan = VDS::BotAimCommand();
				Bot.bOnRoad = false;
				Bot.Road = VDS::BotRoadState();
				Bot.HeldSeconds = 0.0f;
				if (const APawn* Fresh = GetPawn())
				{
					Bot.StartX = static_cast<float>(Fresh->GetActorLocation().X);
					Bot.StartY = static_cast<float>(Fresh->GetActorLocation().Y);
				}
				UE_LOG(LogTemp, Display, TEXT("[VDSModeBot] Fresh car %d at %.1f s"), Run.GetFreshCars(), Run.GetElapsed());
				return;
			}
		}
	}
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
		// Until the first wreck the driver aims to hold the starting heading.
		const float Yaw = static_cast<float>(Vehicle->GetActorRotation().Yaw);
		// So does a fresh car, for 3 s from setting off.
		const bool bJustFresh = Bot.FreshSince >= 0.0f && Run.GetElapsed() - FMath::Max(Bot.FreshSince, Bot.SetOffAt) < 3.0f;
		float Aim = Run.GetState() == VDS::ChallengeState::Ready || bJustFresh ? FMath::FindDeltaAngleDegrees(Yaw, Bot.StartYaw) * 0.02f : 0.0f;
		if (bUsePlan)
		{
			Aim = VDS::AimSteer(AimIn, Bot.Plan.Offset);
			// The brake would back the car up once it had stopped.
			Throttle = Bot.Plan.Throttle < 0.0f && AimIn.Car.SpeedCm < 300.0f ? 0.0f : Bot.Plan.Throttle;
		}
		// From the crash on in Rush Hour, when a junction was crossed without one, or once held up, it drives along the road.
		// Without this it ran flat out down the hard shoulder, or stood with its nose against the central barrier.
		const float ForwardCm = static_cast<float>(FVector::DotProduct(Vehicle->GetVelocity(), Vehicle->GetActorForwardVector()));
		Bot.HeldSeconds = Throttle > 0.0f && FMath::Abs(ForwardCm) < 60.0f ? Bot.HeldSeconds + DeltaTime : 0.0f;
		// A road in to a junction is left only by driving on.
		const float RoadY = static_cast<float>(Vehicle->GetActorLocation().Y);
		const bool bRushHour = Bot.Mode == VDS::ChallengeMode::RushHour;
		// In the other modes the car stays in its crash.
		const bool bMayFollow = !bStop && (bRushHour || Run.GetState() == VDS::ChallengeState::Ready);
		if (!Bot.bOnRoad && bMayFollow && FMath::Abs(RoadY) < VDS::Road::HalfW)
		{
			// This car's own crash: the run is under way before a fresh car has met anything.
			Bot.bOnRoad = (bRushHour && Vehicle->GetDamagePercent() > 0.0f)
				|| (!bUsePlan && (Bot.HeldSeconds > 1.0f || VDS::HasCrossedJunction(Run.GetSpec().Layout, RoadY)));
		}
		// Out of the side road it goes flat out only at traffic it will meet: fresh cars that met none ended against the barrier.
		const bool bSideRoad = bRushHour && !Bot.bOnRoad && Run.GetSpec().Layout == VDS::Layouts::TBone;
		if ((Bot.bOnRoad || bSideRoad) && bMayFollow && Vehicle->ChassisBox)
		{
			FTransform Body;
			FVector HalfBox;
			Vehicle->GetStrikeBox(Body, HalfBox);
			const VDS::Size2 Half{ static_cast<float>(HalfBox.X), static_cast<float>(HalfBox.Y) };
			VDS::BotCar Car;
			Car.X = static_cast<float>(Body.GetLocation().X);
			Car.Y = static_cast<float>(Body.GetLocation().Y);
			Car.YawDeg = Yaw;
			Car.YawRateDeg = static_cast<float>(Vehicle->ChassisBox->GetPhysicsAngularVelocityInDegrees().Z);
			Car.SpeedCm = ForwardCm;
			Car.GripG = Vehicle->GetHandlingGripG();
			Car.WheelBaseCm = Vehicle->GetWheelBaseCm();
			const std::vector<VDS::BotObject> Objects = BotObjects(*GetArena(), *Vehicle, nullptr, true);
			const float Friction = GetArena()->ActiveRoadFriction;
			VDS::BotControls Controls;
			if (bSideRoad) Controls = VDS::LeaveSideRoad(Car, Half, Objects, Friction, Bot.StartYaw, Bot.bOnRoad);
			if (Bot.bOnRoad) Controls = VDS::FollowRoad(Car, Half, Objects, Friction, DeltaTime, Bot.Road);
			Aim = Controls.Steer;
			Throttle = Controls.Throttle;
		}
		Steer = FMath::Clamp(Aim + Bot.SteerError, -1.0f, 1.0f);
	}
	Vehicle->ThrottleInput = Throttle;
	Vehicle->SteerInput = bStop ? 0.0f : Steer;
	Vehicle->bHandbrake = bStop;
	// The handbrake alone takes a long way to stop a fast car.
	const FVector Going = Vehicle->GetVelocity();
	if (bStop && FVector::DotProduct(Going, Vehicle->GetActorForwardVector()) > 300.0) Vehicle->ThrottleInput = -1.0f;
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

	// For the title picture: one a second from the start of the crash, without the driving display.
	static const bool bCleanShots = FParse::Param(FCommandLine::Get(), TEXT("VDSModeBotClean"));
	if (bCleanShots && Run.GetState() == VDS::ChallengeState::Live && Run.GetLiveElapsed() >= static_cast<float>(Bot.CleanShots))
	{
		const FString File = FPaths::ProjectSavedDir() / TEXT("TitleShots") / FString::Printf(TEXT("%s-%s-%02d-%02d.png"), *Bot.ModeName, *Bot.LayoutName, Bot.Run, ++Bot.CleanShots);
		FScreenshotRequest::RequestScreenshot(File, false, false);
	}
}
