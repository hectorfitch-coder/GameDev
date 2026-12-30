#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "VDSHighwayAIController.generated.h"

/**
 * Highway cruising AI controller for fictional closed-course traffic.
 * Drives along a lane heading at a target speed via ChaosWheeledVehicleMovementComponent,
 * and yields immediately to Chaos physics upon collision so pile-ups evolve naturally.
 */
UCLASS()
class VDSVEHICLES_API AVDSHighwayAIController : public AAIController
{
	GENERATED_BODY()

public:
	AVDSHighwayAIController();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|AI")
	float TargetCruiseSpeedMps = 22.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|AI")
	float LaneCenterYCm = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|AI")
	float SteeringGain = 0.0022f;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|AI")
	bool bYieldedToPhysics = false;

	UFUNCTION(BlueprintCallable, Category = "VDS|AI")
	void NotifyCollisionImpact();

	UFUNCTION(BlueprintCallable, Category = "VDS|AI")
	void ResetAIState(float NewLaneCenterYCm, float NewTargetSpeedMps);

protected:
	virtual void Tick(float DeltaSeconds) override;
};
