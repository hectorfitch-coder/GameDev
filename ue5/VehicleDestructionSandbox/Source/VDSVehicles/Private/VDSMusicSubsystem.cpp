#include "VDSMusicSubsystem.h"
#include "VDSCrashFXSubsystem.h"
#include "VDSDestructibleVehicle.h"
#include "VDSInjurySubsystem.h"
#include "VDSRagdollComponent.h"
#include "VDSVolume.h"
#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Containers/Ticker.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Sound/SoundWave.h"

namespace
{
	/** In the order of EVDSMusicScreen. */
	const TCHAR* const VDSMusicListNames[] = { TEXT("Menu"), TEXT("Drive"), TEXT("Results") };
	constexpr int32 VDSMusicListSizes[] = { 4, 6, 2 };

	constexpr float VDSImpactCheckSeconds = 0.05f;
	/** What is lighter than this is swept aside. */
	constexpr float VDSImpactMinMassKg = 60.0f;

	/** A box as the prediction takes it, in metres from Origin. */
	VDS::ImpactBody ToImpactBody(const FTransform& Xform, const FVector& HalfCm, const FVector& Origin, const FVector& VelocityCm, float YawRateDeg)
	{
		const FVector Centre = (Xform.GetLocation() - Origin) * 0.01;
		const FVector Axes[3] = { Xform.GetUnitAxis(EAxis::X), Xform.GetUnitAxis(EAxis::Y), Xform.GetUnitAxis(EAxis::Z) };
		// Whichever side is up gives the height, so that a fallen post is long and low.
		int32 Up = 2;
		for (int32 i = 0; i < 2; ++i)
		{
			Up = FMath::Abs(Axes[i].Z) > FMath::Abs(Axes[Up].Z) + 0.1 ? i : Up;
		}
		const int32 Ahead = Up == 0 ? 1 : 0;
		const int32 Across = Up == 2 ? 1 : 2;
		const FVector& Forward = Axes[Ahead];
		const double Flat = FMath::Sqrt(Forward.X * Forward.X + Forward.Y * Forward.Y);
		VDS::ImpactBody Out;
		Out.Centre = VDS::Vec3(static_cast<float>(Centre.X), static_cast<float>(Centre.Y), static_cast<float>(Centre.Z));
		Out.Half = VDS::Vec3(static_cast<float>(HalfCm[Ahead]), static_cast<float>(HalfCm[Across]), static_cast<float>(HalfCm[Up])) * 0.01f;
		Out.Velocity = VDS::Vec3(static_cast<float>(VelocityCm.X), static_cast<float>(VelocityCm.Y), static_cast<float>(VelocityCm.Z)) * 0.01f;
		if (Flat > 0.1)
		{
			Out.ForwardX = static_cast<float>(Forward.X / Flat);
			Out.ForwardY = static_cast<float>(Forward.Y / Flat);
		}
		Out.YawRate = FMath::DegreesToRadians(YawRateDeg);
		return Out;
	}

	/** The command-line switches of AVDSHighwayArena::IsTestRun. */
	bool IsVDSMusicTestRun()
	{
		static const bool bTest = []
		{
			const TCHAR* Line = FCommandLine::Get();
			FString Value;
			return FParse::Param(Line, TEXT("VDSAutoShowcase")) || FParse::Param(Line, TEXT("VDSLayoutCheck"))
				|| FParse::Param(Line, TEXT("VDSSpeedTest")) || FParse::Value(Line, TEXT("VDSModeBot="), Value, false)
				|| FParse::Param(Line, TEXT("VDSPersonTest")) || FParse::Param(Line, TEXT("VDSHandlingTest"))
				|| FParse::Value(Line, TEXT("VDSTrafficTest="), Value, false)
				|| FParse::Value(Line, TEXT("VDSLayoutSpeed="), Value) || FParse::Value(Line, TEXT("VDSLayoutVehicles="), Value);
		}();
		return bTest;
	}

	/** Puts the player's car 40 m behind the nearest other vehicle, closing on it at 25 m/s. */
	void DriveVDSIntoNearest(UWorld& World)
	{
		const APlayerController* PC = World.GetFirstPlayerController();
		AVDSDestructibleVehicle* Car = PC ? Cast<AVDSDestructibleVehicle>(PC->GetPawn()) : nullptr;
		const AVDSDestructibleVehicle* Nearest = nullptr;
		for (TActorIterator<AVDSDestructibleVehicle> It(&World); Car && It; ++It)
		{
			if (*It != Car && (!Nearest || FVector::DistSquared(It->GetActorLocation(), Car->GetActorLocation())
				< FVector::DistSquared(Nearest->GetActorLocation(), Car->GetActorLocation())))
			{
				Nearest = *It;
			}
		}
		if (!Nearest)
		{
			UE_LOG(LogTemp, Warning, TEXT("[VDSMusicTest] No car of the player's, or nothing to hit."));
			return;
		}
		const FRotator Yaw(0.0f, Nearest->GetActorRotation().Yaw, 0.0f);
		FVector At = Nearest->GetActorLocation() - Yaw.Vector() * 4000.0;
		At.Z = Car->GetActorLocation().Z;
		Car->SetStagingFrozen(false);
		// Traffic drives on, and the car has nobody on its throttle.
		const float AheadMps = FMath::Max(static_cast<float>(FVector::DotProduct(Nearest->GetVelocity(), Yaw.Vector())) * 0.01f, 0.0f);
		UE_LOG(LogTemp, Display, TEXT("[VDSMusicTest] Closing at 25 m/s on %s, which does %.0f m/s"), *Nearest->GetName(), AheadMps);
		Car->ResetVehicle(FTransform(Yaw, At), AheadMps + 25.0f, Car->VehicleCategory, false);
	}

	/** VDS.MusicTest [quit]: menu music for 10 s, driving for 10 s, a crash, 15 s of what follows it, then results for 15 s. */
	void RunVDSMusicTest(const TArray<FString>& Args, UWorld* World)
	{
		if (!World)
		{
			return;
		}
		static constexpr float Waits[] = { 10.0f, 10.0f, 15.0f, 15.0f };
		TSharedRef<int32> Step = MakeShared<int32>(0);
		TSharedRef<double> Next = MakeShared<double>(0.0);
		const TWeakObjectPtr<UWorld> Where = World;
		const bool bQuit = Args.Contains(TEXT("quit"));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Step, Next, Where, bQuit](float)
		{
			UWorld* Current = Where.Get();
			UVDSMusicSubsystem* Music = Current && !Current->bIsTearingDown ? Current->GetSubsystem<UVDSMusicSubsystem>() : nullptr;
			if (!Music)
			{
				return false;
			}
			const double Now = FPlatformTime::Seconds();
			if (Now < *Next)
			{
				return true;
			}
			const int32 At = (*Step)++;
			if (At >= static_cast<int32>(UE_ARRAY_COUNT(Waits)))
			{
				UE_LOG(LogTemp, Display, TEXT("[VDSMusicTest] Finished"));
				if (bQuit) FPlatformMisc::RequestExit(false);
				return false;
			}
			UE_LOG(LogTemp, Display, TEXT("[VDSMusicTest] Step %d"), At + 1);
			if (At == 2)
			{
				DriveVDSIntoNearest(*Current);
			}
			else
			{
				// The game starts on the staging screen, without a car to drive.
				APlayerController* PC = Current->GetFirstPlayerController();
				if (At == 1 && PC && !Cast<AVDSDestructibleVehicle>(PC->GetPawn())) PC->ConsoleCommand(TEXT("ke * LaunchDrivingMode"));
				Music->SetScreen(At == 0 ? EVDSMusicScreen::Menu : At == 1 ? EVDSMusicScreen::Driving : EVDSMusicScreen::Results);
			}
			*Next = Now + Waits[At];
			return true;
		}));
	}

	FAutoConsoleCommandWithWorldAndArgs GVDSMusicTestCommand(
		TEXT("VDS.MusicTest"),
		TEXT("VDS.MusicTest [quit] plays the menu, driving and results music in turn, with a crash between, and logs the hush."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunVDSMusicTest));
}

void UVDSMusicSubsystem::SetScreen(EVDSMusicScreen InScreen)
{
	Screen = InScreen;
	if (!bScreenSet && GetWorld())
	{
		bScreenSet = true;
		LastRealSeconds = GetWorld()->GetRealTimeSeconds();
	}
}

void UVDSMusicSubsystem::ReportPlayerHit(float SpeedMps)
{
	// The hardest of the frame.
	HitSpeedMps = bHit ? FMath::Max(HitSpeedMps, SpeedMps) : SpeedMps;
	bHit = true;
}

bool UVDSMusicSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UVDSMusicSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVDSMusicSubsystem, STATGROUP_Tickables);
}

void UVDSMusicSubsystem::Deinitialize()
{
	StopTracks();
	Super::Deinitialize();
}

void UVDSMusicSubsystem::StopTracks()
{
	for (UAudioComponent* Comp : Comps)
	{
		if (Comp) Comp->Stop();
	}
	bTrackStarted = false;
}

void UVDSMusicSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	UWorld* World = GetWorld();
	const bool bStruck = bHit;
	bHit = false;
	if (!World || !bScreenSet)
	{
		return;
	}
	// Real time, which slow motion does not stretch and a pause does not stop.
	const double Now = World->GetRealTimeSeconds();
	const float Dt = FMath::Max(static_cast<float>(Now - LastRealSeconds), 0.0f);
	LastRealSeconds = Now;
	if (!World->GetAudioDeviceRaw() || IsVDSMusicTestRun() || UVDSCrashFXSubsystem::IsTestRunning())
	{
		StopTracks();
		LoopGain = 1.0f;
		return;
	}

	VDS::MusicInput In;
	In.RealSeconds = Dt;
	In.Screen = static_cast<VDS::MusicScreen>(Screen);
	In.bPaused = World->IsPaused();
	In.bHit = bStruck;
	// The scale of the camera shake's strength.
	In.HitStrength = FMath::Clamp(HitSpeedMps / 18.0f, 0.0f, 1.0f);

	CheckLeft -= Dt;
	if (Screen == EVDSMusicScreen::Driving && !In.bPaused && CheckLeft <= 0.0f)
	{
		CheckLeft = FMath::Max(CheckLeft + VDSImpactCheckSeconds, 0.0f);
		In.bNewCheck = true;
		const APlayerController* PC = World->GetFirstPlayerController();
		const AVDSDestructibleVehicle* Car = PC ? Cast<AVDSDestructibleVehicle>(PC->GetPawn()) : nullptr;
		if (!Car || !FindImpactAhead(*Car, In.SecondsToImpact, In.ClosingMps))
		{
			In.SecondsToImpact = -1.0f;
		}
	}

	const float GainBefore = LoopGain;
	const VDS::MusicOutput Out = Director.Update(In);
	LoopGain = Out.LoopGain;
	// How often the hush comes, and how long before the blow, can only be judged in play.
	if (In.bNewCheck && GainBefore >= 1.0f && LoopGain < 1.0f)
	{
		UE_LOG(LogTemp, Log, TEXT("VDS music: hush, impact expected in %.2f s at %.0f m/s."), In.SecondsToImpact, In.ClosingMps);
	}
	if (bStruck && GainBefore < 1.0f)
	{
		UE_LOG(LogTemp, Log, TEXT("VDS music: the blow came with the engine at %.2f."), GainBefore);
	}
	UpdateTrack(Out, Dt);
}

bool UVDSMusicSubsystem::FindImpactAhead(const AVDSDestructibleVehicle& Car, float& OutSeconds, float& OutClosingMps) const
{
	const UWorld* World = GetWorld();
	UBoxComponent* Chassis = Car.ChassisBox;
	if (!World || !Chassis)
	{
		return false;
	}
	const FVector Velocity = Chassis->GetPhysicsLinearVelocity();
	if (Velocity.SizeSquared() <= FMath::Square(1200.0))
	{
		return false;
	}
	// The whole body, which for a soft car is more than its chassis box.
	FTransform BoxXform;
	FVector Half;
	Car.GetStrikeBox(BoxXform, Half);
	const float SpeedMps = static_cast<float>(Velocity.Size()) * 0.01f;
	const float YawRateDeg = static_cast<float>(Chassis->GetPhysicsAngularVelocityInDegrees().Z);
	const AWorldSettings* Settings = World->GetWorldSettings();
	const float Dilation = Settings ? FMath::Max(Settings->GetEffectiveTimeDilation(), 0.01f) : 1.0f;
	// Movement is in game time.
	const float Horizon = VDS::ImpactAheadSeconds * Dilation;
	const UVDSInjurySubsystem* Injury = World->GetSubsystem<UVDSInjurySubsystem>();

	bool bFound = false;
	// Of what is closing fast enough to hush for, the soonest.
	auto Consider = [&](float GameSeconds, float ClosingMps)
	{
		const float Seconds = GameSeconds / Dilation;
		if (ClosingMps >= VDS::HushClosingMps && (!bFound || Seconds < OutSeconds))
		{
			bFound = true;
			OutSeconds = Seconds;
			OutClosingMps = ClosingMps;
		}
	};

	// First what stands still: scenery by a sweep, and standing people, who have no collision to sweep into.
	// What can move is left to the prediction below, so none of it, litter included, gets in the sweep's way.
	FCollisionResponseParams Response(Chassis->GetCollisionResponseToChannels());
	Response.CollisionResponse.SetResponse(ECC_PhysicsBody, ECR_Ignore);
	Response.CollisionResponse.SetResponse(ECC_Vehicle, ECR_Ignore);
	Response.CollisionResponse.SetResponse(ECC_VDSPerson, ECR_Ignore);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VDSImpactAhead), false, &Car);
	// Raised so that it clears the road.
	FTransform SweepXform = BoxXform;
	SweepXform.AddToTranslation(FVector(0.0f, 0.0f, 15.0f));
	const FVector Start = SweepXform.GetLocation();

	// OutAlong is the share of Travel gone by then and OutNormal points to the car. OutOpen is the share that is open
	// to what lies beyond: it ends at a ramp, which throws the car over.
	auto MeetsStill = [&](const FVector& SweepHalf, const FVector& Travel, float& OutAlong, FVector& OutNormal, float& OutOpen)
	{
		bool bMeets = false;
		OutOpen = 1.0f;
		OutAlong = 1.0f;
		const FCollisionShape Box = FCollisionShape::MakeBox(SweepHalf);
		for (int32 Try = 0; Try < 6; ++Try)
		{
			FHitResult Hit;
			if (!World->SweepSingleByChannel(Hit, Start, Start + Travel, SweepXform.GetRotation(), Chassis->GetCollisionObjectType(),
				Box, Params, Response))
			{
				break;
			}
			UPrimitiveComponent* Other = Hit.GetComponent();
			if (!Other)
			{
				break;
			}
			const double Slope = FMath::Abs(Hit.ImpactNormal.Z);
			if (Slope <= 0.7)
			{
				// Along a barrier it only slides: what matters is further on.
				if (-FVector::DotProduct(Travel.GetSafeNormal(), Hit.ImpactNormal) * SpeedMps < VDS::HushClosingMps)
				{
					Params.AddIgnoredComponent(Other);
					continue;
				}
				bMeets = true;
				OutAlong = Hit.Time;
				OutNormal = Hit.ImpactNormal;
				break;
			}
			if (Slope < 0.99)
			{
				OutOpen = Hit.Time;
				break;
			}
			// The road.
			Params.AddIgnoredComponent(Other);
		}
		const float Clear = FMath::Min(OutAlong, OutOpen);
		FVector ToPerson;
		float Along = 0.0f;
		if (Injury && Injury->FindStandingPersonInPath(SweepXform, SweepHalf, Travel * Clear, ToPerson, Along))
		{
			bMeets = true;
			OutAlong = Along * Clear;
			OutNormal = -ToPerson;
		}
		return bMeets;
	};

	float Along = 1.0f;
	float Open = 1.0f;
	FVector Normal = FVector::ZeroVector;
	// 10 cm in from each side.
	if (MeetsStill(Half - FVector(10.0f), Velocity * Horizon, Along, Normal, Open))
	{
		const float GameSeconds = Along * Horizon;
		const float ClosingMps = static_cast<float>(-FVector::DotProduct(Velocity, Normal)) * 0.01f;
		if (ClosingMps >= VDS::HushClosingMps)
		{
			// As PredictImpact does for two bodies: it must be met turning too, and by more than could yet be steered clear of.
			const float Longer = GameSeconds + 0.3f;
			FVector Narrow = Half - FVector(10.0f);
			Narrow.Y = FMath::Max(Half.Y - VDS::ImpactAllowanceM(GameSeconds) * 100.0f, 10.0);
			// A path that turns by some angle ends half that angle to the side.
			const float TurnDeg = FMath::RadiansToDegrees(VDS::PathTurn(SpeedMps, FMath::DegreesToRadians(YawRateDeg), GameSeconds)) * 0.5f;
			float AlongTurning = 1.0f;
			float OpenTurning = 1.0f;
			FVector NormalTurning = FVector::ZeroVector;
			if (MeetsStill(Narrow, FRotator(0.0f, TurnDeg, 0.0f).RotateVector(Velocity) * Longer, AlongTurning, NormalTurning, OpenTurning))
			{
				Consider(GameSeconds, ClosingMps);
			}
		}
	}

	// Then vehicles, blocks, drums and heavy wreckage, each moving as it does.
	const VDS::ImpactBody Own = ToImpactBody(BoxXform, Half, BoxXform.GetLocation(), Velocity, YawRateDeg);
	// Nothing on the road goes faster than 60 m/s, and the longest vehicles are well under 20 m.
	const double FarthestCm = (SpeedMps + 60.0) * Horizon * 100.0 + 2000.0;
	for (int32 Index = 0, Count = Injury ? Injury->GetMoverCount() : 0; Index < Count; ++Index)
	{
		AVDSDestructibleVehicle* Vehicle = nullptr;
		UBoxComponent* Box = Injury->GetMover(Index, Vehicle);
		if (!Box || Box == Chassis || FVector::DistSquared(Box->GetComponentLocation(), BoxXform.GetLocation()) > FarthestCm * FarthestCm)
		{
			continue;
		}
		const bool bMoves = Box->IsSimulatingPhysics();
		// What is fixed in place was swept for, except a vehicle held still.
		if (!Vehicle && (!bMoves || Box->GetMass() < VDSImpactMinMassKg))
		{
			continue;
		}
		FTransform OtherXform = Box->GetComponentTransform();
		FVector OtherHalf = Box->GetScaledBoxExtent();
		if (Vehicle)
		{
			Vehicle->GetStrikeBox(OtherXform, OtherHalf);
		}
		const VDS::ImpactBody Other = ToImpactBody(OtherXform, OtherHalf, BoxXform.GetLocation(),
			bMoves ? Box->GetPhysicsLinearVelocity() : FVector::ZeroVector,
			bMoves ? static_cast<float>(Box->GetPhysicsAngularVelocityInDegrees().Z) : 0.0f);
		float GameSeconds = 0.0f;
		float ClosingMps = 0.0f;
		if (VDS::PredictImpact(Own, Other, Horizon, GameSeconds, ClosingMps) && GameSeconds <= Open * Horizon)
		{
			Consider(GameSeconds, ClosingMps);
		}
	}
	return bFound;
}

void UVDSMusicSubsystem::LoadList(int32 Index)
{
	FTrackList& List = Lists[Index];
	if (List.bAsked)
	{
		return;
	}
	List.bAsked = true;
	for (int32 Number = 1; Number <= VDSMusicListSizes[Index]; ++Number)
	{
		const FString Name = FString::Printf(TEXT("MUS_%s_%02d"), VDSMusicListNames[Index], Number);
		const FString Package = TEXT("/Game/Audio/Music/") + Name;
		if (FPackageName::DoesPackageExist(Package))
		{
			List.Paths.Emplace(Package + TEXT(".") + Name);
		}
	}
	if (List.Paths.Num() > 0)
	{
		List.Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(List.Paths);
	}
	if (List.Paths.Num() < VDSMusicListSizes[Index] && !bLoggedMissing)
	{
		bLoggedMissing = true;
		UE_LOG(LogTemp, Log, TEXT("VDS music: %d of %d %s tracks are installed."), List.Paths.Num(),
			VDSMusicListSizes[Index], VDSMusicListNames[Index]);
	}
}

void UVDSMusicSubsystem::UpdateTrack(const VDS::MusicOutput& Out, float Dt)
{
	const int32 Index = static_cast<int32>(Out.List);
	if (Index != PlayingList)
	{
		// The director has faded it out by now: this only takes off what is left.
		if (Comps[ActiveComp] && Comps[ActiveComp]->IsPlaying())
		{
			Comps[ActiveComp]->FadeOut(0.05f, 0.0f);
			ActiveComp ^= 1;
		}
		PlayingList = Index;
		bTrackStarted = false;
		bTrackLate = false;
		GapLeft = 0.0f;
		if (!Out.bResume)
		{
			Lists[Index].Track = INDEX_NONE;
		}
	}

	LoadList(Index);
	FTrackList& List = Lists[Index];
	TObjectPtr<UAudioComponent>& Comp = Comps[ActiveComp];
	const float Volume = FMath::Max(Out.MusicGain * VDSMusicVolume(), 0.001f);

	if (!bTrackStarted)
	{
		GapLeft -= Dt;
		if (GapLeft > 0.0f || !List.Handle.IsValid())
		{
			return;
		}
		if (!List.Handle->HasLoadCompleted())
		{
			bTrackLate = true;
			return;
		}
		if (List.Paths.Num() == 0)
		{
			return;
		}
		if (List.Track == INDEX_NONE)
		{
			// Any but the last one.
			const int32 Num = List.Paths.Num();
			const bool bAvoid = Num > 1 && List.LastTrack != INDEX_NONE;
			List.Track = FMath::RandRange(0, Num - (bAvoid ? 2 : 1));
			if (bAvoid && List.Track >= List.LastTrack) ++List.Track;
			List.LastTrack = List.Track;
			List.Played = 0.0f;
		}
		USoundWave* Wave = Cast<USoundWave>(List.Paths[List.Track].ResolveObject());
		if (!Wave)
		{
			UE_LOG(LogTemp, Warning, TEXT("VDS music: %s did not load."), *List.Paths[List.Track].ToString());
			List.Paths.RemoveAt(List.Track);
			List.Track = List.LastTrack = INDEX_NONE;
			return;
		}
		// When voices run out, crash sounds take this one first. This asks the engine to keep it and not stop it;
		// that it is heard again afterwards has not been tried.
		Wave->VirtualizationMode = EVirtualizationMode::PlayWhenSilent;
		if (!Comp)
		{
			Comp = NewObject<UAudioComponent>(this);
			Comp->bAutoActivate = false;
			Comp->bAutoDestroy = false;
			Comp->bAllowSpatialization = false;
			// Goes on while paused, at its own pitch in slow motion.
			Comp->bIsUISound = true;
			// The lowest, so that it never takes a voice from a crash.
			Comp->bOverridePriority = true;
			Comp->Priority = 0.0f;
			Comp->RegisterComponentWithWorld(GetWorld());
		}
		Comp->Stop();
		Comp->SetSound(Wave);
		Comp->SetVolumeMultiplier(Volume);
		const float From = Wave->Duration > 0.0f ? FMath::Fmod(List.Played, Wave->Duration) : 0.0f;
		if (bTrackLate)
		{
			// The director's fade is over or part way: without its own it would start at full level.
			bTrackLate = false;
			Comp->FadeIn(0.6f, 1.0f, From);
		}
		else
		{
			Comp->Play(From);
		}
		bTrackStarted = true;
		UE_LOG(LogTemp, Display, TEXT("VDS music: playing %s."), *Wave->GetName());
		return;
	}

	Comp->SetVolumeMultiplier(Volume);
	List.Played += Dt;
	// A driving track plays twice. The others loop for as long as their screen lasts.
	const USoundWave* Wave = Cast<USoundWave>(Comp->Sound);
	if (Out.List == VDS::MusicScreen::Driving && Wave && List.Played >= 2.0f * Wave->Duration)
	{
		Comp->Stop();
		List.Track = INDEX_NONE;
		bTrackStarted = false;
		GapLeft = 2.0f;
	}
}
