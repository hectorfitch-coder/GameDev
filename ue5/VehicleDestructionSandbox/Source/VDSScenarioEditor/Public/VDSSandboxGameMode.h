#pragma once

#include "CoreMinimal.h"
#include "VDSGameMode.h"
#include "VDSSandboxGameMode.generated.h"

class AVDSHighwayArena;

/**
 * Playable Milestone 1 GameMode for Pileup Lab.
 * Spawns the procedural fictional highway testbed and mixed AI fleet automatically
 * on BeginPlay — press Play (Alt+P) in any empty UE 5.9 level to start immediately.
 */
UCLASS()
class VDSSCENARIOEDITOR_API AVDSSandboxGameMode : public AVDSGameMode
{
	GENERATED_BODY()

public:
	AVDSSandboxGameMode();

	UFUNCTION(BlueprintPure, Category = "PileupLab")
	AVDSHighwayArena* GetArena() const { return HighwayArena.Get(); }

protected:
	virtual void BeginPlay() override;

private:
	UFUNCTION()
	void HandleResetRequested();

	UPROPERTY()
	TWeakObjectPtr<AVDSHighwayArena> HighwayArena;
};
