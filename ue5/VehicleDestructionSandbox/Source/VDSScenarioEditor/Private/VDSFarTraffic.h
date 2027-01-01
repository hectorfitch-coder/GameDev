// Draws the passing traffic on the far carriageway; Core/FarTraffic.h moves it. See docs/highways.md section 7.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/FarTraffic.h"
#include "VDSFarTraffic.generated.h"

class AVDSHighwayArena;
class UBoxComponent;
class UInstancedStaticMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS()
class UVDSFarTraffic : public UActorComponent
{
	GENERATED_BODY()

public:
	UVDSFarTraffic();

	/** Takes the looks from the traffic just spawned and sets the far cars out afresh. */
	void RebuildForLayout();
	void ClearCars();
	/** Lights the lamps at dusk and midnight. */
	void UpdateLamps();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	/** One mesh of a look: the body, the glass or a wheel. */
	struct FPart
	{
		int32 Component = 0; // in PartMeshes
		int32 Look = 0;
		FTransform FromCar;
		FVector Axle = FVector::ZeroVector; // a wheel's middle, in the car's space
		double RadiusCm = 0.0; // 0 for a part that does not turn
	};

	bool Build(const AVDSHighwayArena& Arena);
	UInstancedStaticMeshComponent* MakeMeshes(UStaticMesh* Mesh);
	void GatherObstacles(const AVDSHighwayArena& Arena);
	void ChooseSolidCars(const AVDSHighwayArena& Arena);
	void MoveSolidBoxes(const AVDSHighwayArena& Arena);
	void DropSolidBoxes();
	/** Sets the instances' cull distance again when the view distance setting changes. */
	void UpdateCullDistances();
	/** Says whether a material can be drawn instanced, warning once for each that cannot. */
	bool CanInstance(const UStaticMeshComponent& Source);
	/** Puts the instances where the cars are. bStill: nothing is moving, so there is no motion to blur. */
	void Draw(bool bStill);
	FTransform CarTransform(const VDS::FarCar& Car) const;

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> PartMeshes;

	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> FrontLamps;

	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> RearLamps;

	UPROPERTY()
	TArray<TObjectPtr<UBoxComponent>> SolidBoxes;

	UPROPERTY()
	TObjectPtr<UStaticMesh> LampMesh;

	TArray<FPart> Parts;
	TArray<FBox> LookBounds; // in the car's own space, tyres and all
	TArray<float> LookGroundZ; // the car's height above the road when its tyres are on it
	TArray<int32> BoxCar; // the far car each box follows, or none
	VDS::FarTraffic Traffic;
	std::vector<VDS::FarObstacle> Obstacles;
	std::vector<VDS::FarCar> Drawn; // as last drawn, for the motion vectors
	TSet<FString> Refused; // materials already warned about
	float SinceLook = 0.0f;
	float CullScale = 1.0f; // the r.ViewDistanceScale the cull distances were divided by
	bool bMotionVectors = false;
	bool bDrawnMoving = false;
	bool bWarnedNoLampMaterial = false;
	bool bTryAgain = false;
};
