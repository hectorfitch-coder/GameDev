#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "VDSTypes.h"
#include "VDSDestructibleVehicle.generated.h"

class UBoxComponent;
class UCameraComponent;
class UProceduralMeshComponent;
class USpotLightComponent;
class USpringArmComponent;
class UVDSDeformationComponent;
class AVDSDebrisPiece;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnVDSDebrisActorSpawned, AVDSDebrisPiece*, DebrisPiece);

/**
 * Self-contained Milestone 1 drivable, AI-capable, permanently deformable vehicle.
 * Uses a Chaos physics chassis box, 4-corner raycast spring-damper suspension & tyre traction,
 * sculpted subdivided ProceduralMeshComponent body bound to UVDSDeformationComponent,
 * detachable panel/wheel/glass debris spawning, and 1P / 3P / Exterior cameras.
 * Designed so Fab City Sample Vehicles skeletal/modular meshes can replace BodyMesh later.
 */
UCLASS()
class VDSVEHICLES_API AVDSDestructibleVehicle : public APawn
{
	GENERATED_BODY()

public:
	AVDSDestructibleVehicle();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Chassis")
	TObjectPtr<UBoxComponent> ChassisBox;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Visuals")
	TObjectPtr<UProceduralMeshComponent> BodyMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Visuals")
	TArray<TObjectPtr<UProceduralMeshComponent>> WheelMeshes;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Deformation")
	TObjectPtr<UVDSDeformationComponent> DeformationComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Camera")
	TObjectPtr<USpringArmComponent> ChaseSpringArm;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Camera")
	TObjectPtr<UCameraComponent> ChaseCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Camera")
	TObjectPtr<UCameraComponent> FirstPersonCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Camera")
	TObjectPtr<USpringArmComponent> ExteriorSpringArm;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Camera")
	TObjectPtr<UCameraComponent> ExteriorCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Lights")
	TObjectPtr<USpotLightComponent> LeftHeadlight;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Lights")
	TObjectPtr<USpotLightComponent> RightHeadlight;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Config")
	EVDSVehicleCategory VehicleCategory = EVDSVehicleCategory::Car;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Config")
	FLinearColor BodyPaintColour = FLinearColor(0.75f, 0.14f, 0.12f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Config")
	float RoadFrictionMultiplier = 0.92f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|AI")
	bool bAIControlled = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|AI")
	float TargetCruiseSpeedMps = 18.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|AI")
	float LaneCenterYCm = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|AI")
	bool bYieldedToPhysics = false;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Staging")
	bool bStagingFrozen = false;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|AI")
	float DesiredHeadingYawDeg = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|AI")
	FVector LaneOriginWorld = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Camera")
	EVDSCameraMode ActiveCameraMode = EVDSCameraMode::ThirdPerson;

	UPROPERTY(BlueprintAssignable, Category = "VDS|Debris")
	FOnVDSDebrisActorSpawned OnDebrisSpawned;

	// Live driving inputs (set by AVDSSandboxPlayerController or AI controller).
	float ThrottleInput = 0.0f;
	float SteerInput = 0.0f;
	bool bHandbrake = false;
	bool bBoost = false;

	UFUNCTION(BlueprintCallable, Category = "VDS|Vehicle")
	void ConfigureVehicle(
		EVDSVehicleCategory InCategory,
		const FLinearColor& InPaintColour,
		bool bInAIControlled,
		float InCruiseSpeedMps,
		float InLaneYCm);

	UFUNCTION(BlueprintCallable, Category = "VDS|Vehicle")
	void ResetVehicle(
		const FTransform& ResetTransform,
		float InitialSpeedMps,
		EVDSVehicleCategory InCategory,
		bool bInAIControlled);

	UFUNCTION(BlueprintCallable, Category = "VDS|Staging")
	void SetStagingFrozen(bool bFrozen);

	UFUNCTION(BlueprintCallable, Category = "VDS|AI")
	void SetDesiredHeading(float InYawDeg, const FVector& InLaneOrigin);

	UFUNCTION(BlueprintCallable, Category = "VDS|Lights")
	void SetHeadlightsEnabled(bool bEnabled, float Intensity = 24000.0f);

	UFUNCTION(BlueprintCallable, Category = "VDS|Camera")
	void SetCameraMode(EVDSCameraMode NewMode);

	UFUNCTION(BlueprintCallable, Category = "VDS|Camera")
	void CycleCameraMode();

	UFUNCTION(BlueprintCallable, Category = "VDS|Camera")
	void AddCameraOrbitInput(float YawDelta, float PitchDelta);

	UFUNCTION(BlueprintPure, Category = "VDS|Vehicle")
	float GetSpeedKmh() const;

	UFUNCTION(BlueprintPure, Category = "VDS|Vehicle")
	float GetDamagePercent() const;

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	UFUNCTION()
	void HandleChassisHit(
		UPrimitiveComponent* HitComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		FVector NormalImpulse,
		const FHitResult& Hit);

	UFUNCTION()
	void HandlePanelDetached(FName PartName, FVector LocalReleasePos, FVector ImpulseVel);

	UFUNCTION()
	void HandleGlassShattered(FName PaneName, FVector LocalCentre);

	void RebuildBodyAndWheelMeshes();
	void BuildSubdividedBoxSection(
		const FVector& DimensionsCm,
		TArray<FVector>& OutVerts,
		TArray<int32>& OutTris,
		TArray<FVector>& OutNormals,
		TArray<FVector2D>& OutUVs,
		TArray<FLinearColor>& OutColors,
		TArray<struct FProcMeshTangent>& OutTangents);
	void BuildWheelCylinder(UProceduralMeshComponent* WheelComp, float RadiusCm, float WidthCm);
	void UpdateSuspensionAndDrive(float DeltaSeconds);
	void UpdateAICruise();
	void ApplyBodyMaterial();

	FVector ChassisDimensionsCm = FVector(450.0f, 185.0f, 145.0f);
	float ChassisMassKg = 1450.0f;
	float WheelRadiusCm = 35.0f;
	float WheelWidthCm = 24.0f;
	float SuspensionRestLengthCm = 42.0f;
	float WheelSpinDegrees = 0.0f;
	FVector WheelLocalOffsets[4];
	bool bWheelAttached[4] = { true, true, true, true };
};
