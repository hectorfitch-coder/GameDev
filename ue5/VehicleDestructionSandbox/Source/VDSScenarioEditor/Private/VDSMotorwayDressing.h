// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "VDSMotorwayDressing.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInterface;
struct FRoadMeshBuilder;

/** Draws the road as a British motorway. What stands where is in Core/UKMotorway.h. See docs/uk-motorway.md. */
namespace VDSUKMotorway
{
	/** vds.UKMotorway, read when the road is built. */
	bool IsOn();

	const FLinearColor PaintWhite(0.78f, 0.79f, 0.78f);

	/** The range of X that a joining road takes from the strip between two distances on the near side. False: none. */
	using FNearGap = TFunctionRef<bool(float InnerY, float OuterY, float& OutMinX, float& OutMaxX)>;

	/** Lane lines, barriers, lamps, bridges, gantries and fences from X0 to X1. */
	void BuildStretch(FRoadMeshBuilder& Mesh, float X0, float X1, FNearGap NearGap);
	/** Small parts that are not drawn from far off: studs, posts and the gantries' fittings. */
	void BuildDetails(FRoadMeshBuilder& Mesh, float X0, float X1, int32 Layout, FNearGap NearGap);

	struct FSignText
	{
		FVector Place;
		float YawDeg;
		float Size;
		FString Text;
	};
	TArray<FSignText> SignTexts();

	/** The M1's own material for a section of the road mesh, if it is on and has been built. */
	UMaterialInterface* FindMaterial(int32 Section);
}

/** The plants beside the road, from meshes that tools/assets/uk_motorway imports. Without them none are shown. */
UCLASS()
class UVDSMotorwayDressing : public UActorComponent
{
	GENERATED_BODY()

public:
	/** Replaces the plants beside one stretch. */
	void BuildPlants(int32 Stretch, int32 Layout);
	void ClearPlants(int32 Stretch);

private:
	struct FPlantSet
	{
		int32 Stretch;
		TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
	};
	TArray<FPlantSet> Sets;
};
