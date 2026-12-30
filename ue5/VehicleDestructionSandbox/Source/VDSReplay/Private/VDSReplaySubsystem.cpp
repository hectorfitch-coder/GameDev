#include "VDSReplaySubsystem.h"
#include "Engine/DemoNetDriver.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

void UVDSReplaySubsystem::StartRecording(const FString& ReplayName)
{
	if (UGameInstance* GI = GetGameInstance())
	{
		GI->StartRecordingReplay(ReplayName, ReplayName);
	}
}

void UVDSReplaySubsystem::StopRecording()
{
	if (UGameInstance* GI = GetGameInstance())
	{
		GI->StopRecordingReplay();
	}
}

void UVDSReplaySubsystem::PlayReplay(const FString& ReplayName)
{
	if (UGameInstance* GI = GetGameInstance())
	{
		GI->PlayReplay(ReplayName);
	}
}

void UVDSReplaySubsystem::ScrubToTimeSeconds(float TimeSeconds)
{
	if (UWorld* World = GetWorld())
	{
		if (UDemoNetDriver* DemoDriver = World->GetDemoNetDriver())
		{
			DemoDriver->GotoTimeInSeconds(FMath::Max(0.0f, TimeSeconds));
		}
	}
}

void UVDSReplaySubsystem::SetSlowMotionScale(float TimeDilation)
{
	if (UWorld* World = GetWorld())
	{
		UGameplayStatics::SetGlobalTimeDilation(World, FMath::Clamp(TimeDilation, 0.05f, 2.0f));
	}
}

void UVDSReplaySubsystem::SetPaused(bool bPaused)
{
	if (UWorld* World = GetWorld())
	{
		UGameplayStatics::SetGamePaused(World, bPaused);
	}
}

float UVDSReplaySubsystem::GetCurrentReplayTimeSeconds() const
{
	if (UWorld* World = GetWorld())
	{
		if (UDemoNetDriver* DemoDriver = World->GetDemoNetDriver())
		{
			return DemoDriver->GetDemoCurrentTime();
		}
	}
	return 0.0f;
}
