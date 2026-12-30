#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SpectatorPawn.h"
#include "VDSSpectatorPawn.generated.h"

/**
 * Free spectator camera pawn for observing highway pile-ups and replays from any angle.
 */
UCLASS()
class VDSVEHICLES_API AVDSSpectatorPawn : public ASpectatorPawn
{
	GENERATED_BODY()

public:
	AVDSSpectatorPawn();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Spectator")
	float NormalFlySpeed = 1600.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Spectator")
	float BoostFlySpeed = 4200.0f;

	UFUNCTION(BlueprintCallable, Category = "VDS|Spectator")
	void SetBoostActive(bool bBoost);
};
