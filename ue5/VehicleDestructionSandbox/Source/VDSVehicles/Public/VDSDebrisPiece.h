#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VDSDebrisPiece.generated.h"

class UBoxComponent;
class UProceduralMeshComponent;

/**
 * Lightweight physics-simulated debris chunk (detached bumper/bonnet/door/wheel,
 * shattered glass shard, or roadside water barrel) built from vertex-coloured
 * ProceduralMeshComponent geometry so zero external asset dependencies are needed.
 */
UCLASS()
class VDSVEHICLES_API AVDSDebrisPiece : public AActor
{
	GENERATED_BODY()

public:
	AVDSDebrisPiece();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Debris")
	TObjectPtr<UBoxComponent> CollisionBox;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Debris")
	TObjectPtr<UProceduralMeshComponent> VisualMesh;

	UFUNCTION(BlueprintCallable, Category = "VDS|Debris")
	void InitialiseDebris(
		const FVector& HalfExtentsCm,
		const FLinearColor& PaintColour,
		float MassKg,
		const FVector& InitialVelocityCmPerSec,
		const FVector& AngularImpulseDegPerSec);

	UFUNCTION(BlueprintCallable, Category = "VDS|Debris")
	void InitialiseCylinderDebris(
		float RadiusCm,
		float WidthCm,
		const FLinearColor& PaintColour,
		float MassKg,
		const FVector& InitialVelocityCmPerSec,
		const FVector& AngularImpulseDegPerSec);

	void ApplyMaterialOverride(const TCHAR* AssetPath);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void BuildBoxMesh(const FVector& HalfExtentsCm, const FLinearColor& Colour);
	void BuildCylinderMesh(float RadiusCm, float WidthCm, const FLinearColor& Colour, int32 Segments = 12);
	void ApplyDefaultMaterial();
};
