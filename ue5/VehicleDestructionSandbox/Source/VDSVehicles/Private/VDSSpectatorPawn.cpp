#include "VDSSpectatorPawn.h"
#include "GameFramework/FloatingPawnMovement.h"

AVDSSpectatorPawn::AVDSSpectatorPawn()
{
	if (UFloatingPawnMovement* Move = Cast<UFloatingPawnMovement>(GetMovementComponent()))
	{
		Move->MaxSpeed = NormalFlySpeed;
		Move->Acceleration = 6000.0f;
		Move->Deceleration = 6000.0f;
	}
}

void AVDSSpectatorPawn::SetBoostActive(bool bBoost)
{
	if (UFloatingPawnMovement* Move = Cast<UFloatingPawnMovement>(GetMovementComponent()))
	{
		Move->MaxSpeed = bBoost ? BoostFlySpeed : NormalFlySpeed;
	}
}
