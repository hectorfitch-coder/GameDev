// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#include "VDSCarMeshComponent.h"
#include "LocalVertexFactory.h"
#include "Materials/MaterialInterface.h"
#include "PSOPrecache.h"
#include "RHIGlobals.h"

void UVDSCarMeshComponent::PreparePipelines(const TArray<UMaterialInterface*>& Materials)
{
	TGuardValue<const TArray<UMaterialInterface*>*> Preparing(MaterialsToPrepare, &Materials);
	PrecachePSOs(); // does nothing in DX11 or when run from the editor's exe
}

void UVDSCarMeshComponent::CollectPSOPrecacheData(const FPSOPrecacheParams& BasePrecachePSOParams, FMaterialInterfacePSOPrecacheParamsList& OutParams)
{
	// Without manual vertex fetch the factory type alone does not describe the vertices. DX12 on a desktop always has it.
	if (!MaterialsToPrepare || !FLocalVertexFactory::StaticType.SupportsManualVertexFetch(GMaxRHIFeatureLevel))
	{
		return;
	}
	for (UMaterialInterface* Material : *MaterialsToPrepare)
	{
		if (!Material)
		{
			continue;
		}
		FMaterialInterfacePSOPrecacheParams& Params = OutParams[OutParams.AddDefaulted()];
		Params.MaterialInterface = Material;
		Params.PSOPrecacheParams = BasePrecachePSOParams;
		Params.PSOPrecacheParams.bCastShadow = CastShadow;
		Params.VertexFactoryDataList.Add(FPSOPrecacheVertexFactoryData(&FLocalVertexFactory::StaticType));
	}
}
