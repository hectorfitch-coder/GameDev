#include "VDSHighwayAIController.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "WheeledVehiclePawn.h"

AVDSHighwayAIController::AVDSHighwayAIController()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AVDSHighwayAIController::NotifyCollisionImpact()
{
	bYieldedToPhysics = true;
	if (AWheeledVehiclePawn* Vehicle = Cast<AWheeledVehiclePawn>(GetPawn()))
	{
		if (UChaosWheeledVehicleMovementComponent* Move = Cast<UChaosWheeledVehicleMovementComponent>(Vehicle->GetVehicleMovementComponent()))
		{
			Move->SetThrottleInput(0.0f);
			Move->SetSteeringInput(0.0f);
			Move->SetBrakeInput(0.35f); // Light post-impact drag so wrecks settle cleanly.
		}
	}
}

void AVDSHighwayAIController::ResetAIState(float NewLaneCenterYCm, float NewTargetSpeedMps)
{
	LaneCenterYCm = NewLaneCenterYCm;
	TargetCruiseSpeedMps = NewTargetSpeedMps;
	bYieldedToPhysics = false;
}

void AVDSHighwayAIController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bYieldedToPhysics)
	{
		return;
	}

	AWheeledVehiclePawn* Vehicle = Cast<AWheeledVehiclePawn>(GetPawn());
	if (!Vehicle)
	{
		return;
	}

	UChaosWheeledVehicleMovementComponent* Move = Cast<UChaosWheeledVehicleMovementComponent>(Vehicle->GetVehicleMovementComponent());
	if (!Move)
	{
		return;
	}

	const float CurrentSpeedMps = FMath::Abs(Move->GetForwardSpeed()) * 0.01f;
	const float SpeedError = TargetCruiseSpeedMps - CurrentSpeedMps;
	if (SpeedError > 0.5f)
	{
		Move->SetThrottleInput(FMath::Clamp(SpeedError * 0.12f, 0.0f, 1.0f));
		Move->SetBrakeInput(0.0f);
	}
	else if (SpeedError < -1.5f)
	{
		Move->SetThrottleInput(0.0f);
		Move->SetBrakeInput(FMath::Clamp(-SpeedError * 0.1f, 0.0f, 0.8f));
	}
	else
	{
		Move->SetThrottleInput(0.22f);
		Move->SetBrakeInput(0.0f);
	}

	const float LateralErrorCm = LaneCenterYCm - static_cast<float>(Vehicle->GetActorLocation().Y);
	const float YawErrorDeg = -static_cast<float>(Vehicle->GetActorRotation().Yaw);
	const float Steer = FMath::Clamp(LateralErrorCm * SteeringGain + YawErrorDeg * 0.025f, -0.75f, 0.75f);
	Move->SetSteeringInput(Steer);
}
