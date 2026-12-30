#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "VDSReplaySubsystem.generated.h"

/**
 * Wraps the Unreal Replay System (DemoNetDriver) for collision recording, playback,
 * slow-motion time dilation, pause, and timeline scrubbing.
 */
UCLASS()
class VDSREPLAY_API UVDSReplaySubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "VDS|Replay")
	void StartRecording(const FString& ReplayName = TEXT("LastAttempt"));

	UFUNCTION(BlueprintCallable, Category = "VDS|Replay")
	void StopRecording();

	UFUNCTION(BlueprintCallable, Category = "VDS|Replay")
	void PlayReplay(const FString& ReplayName = TEXT("LastAttempt"));

	UFUNCTION(BlueprintCallable, Category = "VDS|Replay")
	void ScrubToTimeSeconds(float TimeSeconds);

	UFUNCTION(BlueprintCallable, Category = "VDS|Replay")
	void SetSlowMotionScale(float TimeDilation);

	UFUNCTION(BlueprintCallable, Category = "VDS|Replay")
	void SetPaused(bool bPaused);

	UFUNCTION(BlueprintPure, Category = "VDS|Replay")
	float GetCurrentReplayTimeSeconds() const;
};
