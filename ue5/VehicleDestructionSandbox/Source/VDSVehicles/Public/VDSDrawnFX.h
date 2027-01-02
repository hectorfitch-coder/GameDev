// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#pragma once

#include "CoreMinimal.h"
#include "Core/DrawnEffects.h"
#include "ProceduralMeshComponent.h"
#include "VDSDrawnFX.generated.h"

class AVDSDestructibleVehicle;
class UMaterialInterface;

/**
 * Draws crash effects as marker pen, spray paint, or chalk and tape, as vds.CrashStyle asks. AVDSCrashFXActor moves the
 * smoke, flames and sparks and hands them over. Everything is one mesh with one material, and costs nothing when realistic.
 */
UCLASS()
class VDSVEHICLES_API UVDSDrawnFX : public UProceduralMeshComponent
{
	GENERATED_BODY()

public:
	UVDSDrawnFX(const FObjectInitializer& ObjectInitializer);

	void LoadMaterial();
	UMaterialInterface* GetDrawnMaterial() const { return DrawnMaterial; }

	/** The player's choice, or Realistic while the material has not been imported. */
	VDS::CrashStyle GetStyle() const;
	/** Whether smoke, fire and explosions are drawn here in place of the realistic ones. */
	bool DrawsSmoke() const { return VDS::DrawnEffects::DrawsSmoke(GetStyle()); }

	void AddImpact(const FVector& Place, float DeltaVMps);
	void RaiseImpact(const FVector& Place, float DeltaVMps);
	void AddExplosion(const FVector& Place, float RadiusCm);
	void Clear();

	/** Puffs and sparks for this frame, filled by the owner. Puffs go far to near. */
	std::vector<VDS::DrawnPuff> Puffs;
	std::vector<VDS::DrawnSpark> Sparks;

	/** Call once a frame, after the camera has moved. */
	void Draw(float DeltaSeconds, const FVector& Eye, const FRotator& Turn, float FovDegrees);

private:
	/** Notes where each car was struck, and four times a second looks for wrecks that have come to rest. */
	void UpdateOutlines(float DeltaSeconds, const FVector& Eye);
	bool FindCorners(const AVDSDestructibleVehicle& Car, VDS::Vec3 (&Out)[4]) const;
	void Submit();

	struct FWreck
	{
		FVector StruckAt = FVector::ZeroVector;
		FVector MarkedAt = FVector::ZeroVector;
		/** The car's id, still needed to rub its outline out once the car is gone. */
		uint32 Id = 0;
		float MarkedYaw = 0.0f;
		float StillSeconds = 0.0f;
		bool bMarked = false;
	};

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> DrawnMaterial;

	VDS::DrawnEffects Effects;
	std::vector<VDS::DrawnQuad> Quads;
	TMap<TWeakObjectPtr<AVDSDestructibleVehicle>, FWreck> Wrecks;
	float OutlineWait = 0.0f;
	/** Quads that the mesh section was created with. */
	int32 Capacity = 0;

	// Kept between frames, so that none allocates.
	TArray<FVector> Places;
	TArray<FVector> Normals;
	TArray<FVector2D> UV0;
	TArray<FVector2D> UV1;
	TArray<FVector2D> UV2;
	TArray<FVector2D> UV3;
	TArray<FLinearColor> Colours;
	TArray<FProcMeshTangent> Tangents;
};
