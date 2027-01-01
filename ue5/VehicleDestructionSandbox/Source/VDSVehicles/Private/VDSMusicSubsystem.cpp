#include "VDSMusicSubsystem.h"
#include "VDSCrashFXSubsystem.h"
#include "VDSDestructibleVehicle.h"
#include "VDSRagdollComponent.h"
#include "VDSVolume.h"
#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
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
	constexpr float VDSImpactAheadSeconds = 0.75f;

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
	// 10 cm in from each side, and raised so that it clears the road.
	const FVector Extent = Chassis->GetScaledBoxExtent() - FVector(10.0f);
	const FVector Start = Chassis->GetComponentLocation() + FVector(0.0f, 0.0f, 15.0f);
	const FVector End = Start + Velocity * VDSImpactAheadSeconds;
	const FCollisionShape Box = FCollisionShape::MakeBox(Extent);

	// What the car collides with, and people, whom its person hull meets for it.
	FCollisionResponseParams Response(Chassis->GetCollisionResponseToChannels());
	Response.CollisionResponse.SetResponse(ECC_VDSPerson, ECR_Block);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VDSImpactAhead), false, &Car);

	// A few goes, past the road and loose litter to what lies beyond.
	for (int32 Try = 0; Try < 4; ++Try)
	{
		FHitResult Hit;
		if (!World->SweepSingleByChannel(Hit, Start, End, Chassis->GetComponentQuat(), Chassis->GetCollisionObjectType(),
			Box, Params, Response))
		{
			return false;
		}
		UPrimitiveComponent* Other = Hit.GetComponent();
		if (!Other)
		{
			return false;
		}
		const bool bSimulating = Other->IsSimulatingPhysics(Hit.BoneName);
		if (FMath::Abs(Hit.ImpactNormal.Z) > 0.7f || (bSimulating && Other->GetMass() < 60.0f))
		{
			Params.AddIgnoredComponent(Other);
			continue;
		}
		const FVector OtherVelocity = bSimulating ? Other->GetPhysicsLinearVelocity(Hit.BoneName) : Other->GetComponentVelocity();
		OutSeconds = Hit.Time * VDSImpactAheadSeconds;
		OutClosingMps = static_cast<float>(FVector::DotProduct(OtherVelocity - Velocity, Hit.ImpactNormal)) * 0.01f;
		return true;
	}
	return false;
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
		if (GapLeft > 0.0f || !List.Handle.IsValid() || !List.Handle->HasLoadCompleted())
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
			return;
		}
		// Crash sounds may take its voice when there are none left. It then goes on unheard, and comes back.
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
		Comp->Play(Wave->Duration > 0.0f ? FMath::Fmod(List.Played, Wave->Duration) : 0.0f);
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
