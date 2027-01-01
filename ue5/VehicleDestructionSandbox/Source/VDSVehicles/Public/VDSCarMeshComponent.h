// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).
#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"
#include "VDSCarMeshComponent.generated.h"

/**
 * A procedural mesh whose DirectX 12 pipelines can be compiled ahead of time. Unreal does that for static meshes, but
 * a plain procedural mesh compiles them in the frame that first draws it, which for a car's own body is its first hit.
 */
UCLASS()
class VDSVEHICLES_API UVDSCarMeshComponent : public UProceduralMeshComponent
{
	GENERATED_BODY()

public:
	/** Compiles in the background what it takes to draw these materials on a mesh like this one. It may stay hidden. */
	void PreparePipelines(const TArray<UMaterialInterface*>& Materials);

	virtual void CollectPSOPrecacheData(const FPSOPrecacheParams& BasePrecachePSOParams, FMaterialInterfacePSOPrecacheParamsList& OutParams) override;

private:
	/** Set only inside PreparePipelines: SetMaterial also asks, once for every slot, and has nothing to add. */
	const TArray<UMaterialInterface*>* MaterialsToPrepare = nullptr;
};
