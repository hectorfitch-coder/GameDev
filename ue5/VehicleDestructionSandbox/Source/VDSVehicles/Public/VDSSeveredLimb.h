#pragma once

#include "CoreMinimal.h"
#include "Components/PoseableMeshComponent.h"
#include "GameFramework/Actor.h"
#include "VDSSeveredLimb.generated.h"

class UCapsuleComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;
class UVDSCrashFXSubsystem;

/** Holds a fixed component-space pose, so one limb can be shown with every other bone collapsed. */
UCLASS()
class VDSVEHICLES_API UVDSLimbMeshComponent : public UPoseableMeshComponent
{
	GENERATED_BODY()

public:
	TArray<FTransform> Pose;

	virtual void RefreshBoneTransforms(FActorComponentTickFunction* TickFunction = nullptr) override;
};

/** A separated arm or leg: one rigid physics capsule carrying the limb's skin and clothing. */
UCLASS()
class VDSVEHICLES_API AVDSSeveredLimb : public AActor
{
	GENERATED_BODY()

public:
	AVDSSeveredLimb();

	static AVDSSeveredLimb* Spawn(
		UWorld* World, USkeletalMeshComponent* Body, USkeletalMeshComponent* ClothingA, USkeletalMeshComponent* ClothingB,
		FName CutBone, float MassKg, const FVector& Velocity, const FVector& AngularVelocityDeg);

	/** A flat dark-red disc over the end of a cut. */
	static UStaticMeshComponent* AddWoundCap(USceneComponent* Parent, FName Bone, const FVector& Location);

	/** Drops blood for a few seconds while it flies. Drops come down to GroundZ. */
	void StartBleeding(float InGroundZ);
	void Bleed(float DeltaTime, UVDSCrashFXSubsystem& FX);

private:
	UPROPERTY()
	TObjectPtr<UCapsuleComponent> Capsule;

	UPROPERTY()
	TObjectPtr<UVDSLimbMeshComponent> Limb;

	float BleedLeft = 0.0f;
	float BleedWait = 0.0f;
	float GroundZ = 0.0f;
};
