#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VDSUrbanPedestrian.generated.h"

class USceneComponent;
class USkeletalMeshComponent;
class UStaticMeshComponent;
class UVDSRagdollComponent;

/**
 * Lightweight animated urban pedestrian placed strictly on elevated sidewalks
 * and overhead pedestrian footbridges behind the concrete highway barriers.
 * Uses CitySampleCrowd clothed bodies + Helmet_LOD5 static hair + civilian
 * idle/phone/walk animations (no Groom hair, DX11 SM5 safe), faces from
 * VDSPeopleFaces.h if they have been made, with
 * AnimStarterPack SK_Mannequin fallback. No collision until struck, when
 * UVDSRagdollComponent makes the body an injured ragdoll.
 */
UCLASS()
class VDSSCENARIOEDITOR_API AVDSUrbanPedestrian : public AActor
{
	GENERATED_BODY()

public:
	AVDSUrbanPedestrian();

	/** Configures appearance variant, idle vs patrol walk mode, and safe sidewalk patrol bounds. */
	void InitialisePedestrian(
		int32 VariantSeed,
		bool bShouldWalk,
		const FVector& InPatrolStart,
		const FVector& InPatrolEnd,
		float InWalkSpeedCmPerSec = 128.0f);

	/** False once struck: the person is lying in the road, not where they were placed. */
	bool IsStandingPerson() const;

protected:
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY()
	TObjectPtr<USceneComponent> RootScene;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> BodyMeshComp;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> TopMeshComp;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> BottomMeshComp;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> ShoesMeshComp;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> FaceMeshComp;

	/** A plain head, used only without the faces. */
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> HeadMeshComp;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> HairHelmetComp;

	UPROPERTY()
	TObjectPtr<UVDSRagdollComponent> RagdollComp;

	bool bIsWalking = false;
	FVector PatrolStart = FVector::ZeroVector;
	FVector PatrolEnd = FVector::ZeroVector;
	float WalkSpeedCm = 128.0f;
	float PatrolAlpha = 0.0f;
	float PatrolDirection = 1.0f;
};
