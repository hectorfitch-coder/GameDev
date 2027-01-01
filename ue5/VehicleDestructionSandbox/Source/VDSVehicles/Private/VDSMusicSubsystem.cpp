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
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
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

	/** The command-line switches of AVDSHighwayArena::IsTestRun. */
	bool IsVDSMusicTestRun()
	{
		static const bool bTest = []
		{
			const TCHAR* Line = FCommandLine::Get();
			FString Value;
			return FParse::Param(Line, TEXT("VDSAutoShowcase")) || FParse::Param(Line, TEXT("VDSLayoutCheck"))
				|| FParse::Param(Line, TEXT("VDSSpeedTest")) || FParse::Value(Line, TEXT("VDSModeBot="), Value, false)
				|| FParse::Value(Line, TEXT("VDSLayoutSpeed="), Value) || FParse::Value(Line, TEXT("VDSLayoutVehicles="), Value);
		}();
		return bTest;
	}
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

	const VDS::MusicOutput Out = Director.Update(In);
	LoopGain = Out.LoopGain;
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
	// 10 cm in from each side, and raised so that it clears the road.
	Half -= FVector(10.0f);
	BoxXform.AddToTranslation(FVector(0.0f, 0.0f, 15.0f));
	const float SpeedMps = static_cast<float>(Velocity.Size()) * 0.01f;
	const FVector Travel = Velocity.GetSafeNormal() * (VDS::ImpactSweepMetres(SpeedMps) * 100.0f);
	const FVector Start = BoxXform.GetLocation();
	const FCollisionShape Box = FCollisionShape::MakeBox(Half);
	const AWorldSettings* Settings = World->GetWorldSettings();
	const float Dilation = Settings ? Settings->GetEffectiveTimeDilation() : 1.0f;

	bool bFound = false;
	// Of what is closing fast enough to hush for, the soonest. Normal points from it to the car.
	auto Consider = [&](float Along, const FVector& Normal, const FVector& OtherVelocity)
	{
		const float GapM = Along * static_cast<float>(-FVector::DotProduct(Travel, Normal)) * 0.01f;
		const float ClosingMps = static_cast<float>(FVector::DotProduct(OtherVelocity - Velocity, Normal)) * 0.01f;
		const float Seconds = VDS::SecondsToImpact(GapM, ClosingMps, Dilation);
		if (Seconds >= 0.0f && ClosingMps >= VDS::HushClosingMps && (!bFound || Seconds < OutSeconds))
		{
			bFound = true;
			OutSeconds = Seconds;
			OutClosingMps = ClosingMps;
		}
	};

	// What the car collides with, and people, whom its person hull meets for it.
	FCollisionResponseParams Response(Chassis->GetCollisionResponseToChannels());
	Response.CollisionResponse.SetResponse(ECC_VDSPerson, ECR_Block);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VDSImpactAhead), false, &Car);

	// The first thing met need not be the first struck, as it may move off or another come on faster. So the
	// look goes on past what moves, the road and loose litter, and stops at what stands still.
	float Open = 1.0f;
	for (int32 Try = 0; Try < 6; ++Try)
	{
		FHitResult Hit;
		if (!World->SweepSingleByChannel(Hit, Start, Start + Travel, BoxXform.GetRotation(), Chassis->GetCollisionObjectType(),
			Box, Params, Response))
		{
			break;
		}
		UPrimitiveComponent* Other = Hit.GetComponent();
		if (!Other)
		{
			break;
		}
		const bool bSimulating = Other->IsSimulatingPhysics(Hit.BoneName);
		if (FMath::Abs(Hit.ImpactNormal.Z) <= 0.7f && !(bSimulating && Other->GetMass() < 60.0f))
		{
			const FVector OtherVelocity = bSimulating ? Other->GetPhysicsLinearVelocity(Hit.BoneName) : Other->GetComponentVelocity();
			Consider(Hit.Time, Hit.ImpactNormal, OtherVelocity);
			if (OtherVelocity.SizeSquared() < FMath::Square(100.0))
			{
				Open = Hit.Time;
				break;
			}
		}
		Params.AddIgnoredComponent(Other);
	}

	// Standing people have no collision to sweep into. Those behind what stands in the way are left out.
	if (const UVDSInjurySubsystem* Injury = World->GetSubsystem<UVDSInjurySubsystem>())
	{
		FVector Normal;
		float Along = 0.0f;
		if (Injury->FindStandingPersonInPath(BoxXform, Half, Travel * Open, Normal, Along))
		{
			Consider(Along * Open, -Normal, FVector::ZeroVector);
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
