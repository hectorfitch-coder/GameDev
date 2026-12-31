#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "VDSWorldManifest.generated.h"

class AActor;
class UAnimSequence;
class UMaterialInterface;
class USkeletalMesh;
class UStaticMesh;

/**
 * Lightweight cooking manifest saved under /Game/VDSWorld/DA_VDSWorldManifest.
 * Hard-references ONLY our curated lightweight CitySampleBuildings BPP_* classes,
 * street furniture meshes, lightweight CitySampleCrowd clothed bodies / Helmet_LOD5
 * hair / civilian anims, AnimStarterPack SK_Mannequin fallback, and fractured glass
 * material — so UE's cooker packages ~80 MB of curated Fab assets instead of 20+ GB!
 */
UCLASS(BlueprintType)
class VDSSCENARIOEDITOR_API UVDSWorldManifestDataAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Manifest")
	TArray<TSubclassOf<AActor>> BuildingClasses;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Manifest")
	TArray<TObjectPtr<UStaticMesh>> StaticMeshes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Manifest")
	TArray<TObjectPtr<USkeletalMesh>> SkeletalMeshes;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Manifest")
	TArray<TObjectPtr<UAnimSequence>> AnimSequences;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Manifest")
	TArray<TObjectPtr<UMaterialInterface>> Materials;
};
