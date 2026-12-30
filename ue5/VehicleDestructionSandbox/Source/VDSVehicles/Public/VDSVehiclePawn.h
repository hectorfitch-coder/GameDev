#pragma once

#include "CoreMinimal.h"
#include "WheeledVehiclePawn.h"
#include "VDSTypes.h"
#include "VDSVehiclePawn.generated.h"

class UCameraComponent;
class USpringArmComponent;
class UVDSDeformationComponent;

/**
 * Base drivable vehicle pawn using UE 5.9 Chaos Vehicles (extensible to Chaos Modular Vehicles).
 * Supports First-Person, Third-Person, Exterior Orbit, and Free Spectator camera switching.
 */
UCLASS()
class VDSVEHICLES_API AVDSVehiclePawn : public AWheeledVehiclePawn
{
	GENERATED_BODY()

public:
	AVDSVehiclePawn();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Camera")
	TObjectPtr<USpringArmComponent> ChaseSpringArm;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Camera")
	TObjectPtr<UCameraComponent> ChaseCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Camera")
	TObjectPtr<UCameraComponent> FirstPersonCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Camera")
	TObjectPtr<UCameraComponent> ExteriorCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Deformation")
	TObjectPtr<UVDSDeformationComponent> DeformationComponent;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Config")
	EVDSVehicleCategory VehicleCategory = EVDSVehicleCategory::Car;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Camera")
	EVDSCameraMode ActiveCameraMode = EVDSCameraMode::ThirdPerson;

	UFUNCTION(BlueprintCallable, Category = "VDS|Camera")
	void SetCameraMode(EVDSCameraMode NewMode);

	UFUNCTION(BlueprintCallable, Category = "VDS|Camera")
	void CycleCameraMode();

	UFUNCTION(BlueprintCallable, Category = "VDS|Vehicle")
	void ResetVehicleState(const FTransform& ResetTransform);
};
