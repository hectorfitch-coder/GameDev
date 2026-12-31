#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ProceduralMeshComponent.h"
#include "VDSTypes.h"
#include "Core/DeformationLattice.h"
#include "VDSDeformationComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnVDSPanelDetached, FName, PartName, FVector, LocalReleasePos, FVector, ImpulseVel);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnVDSGlassShattered, FName, PaneName, FVector, LocalCentre);
DECLARE_DELEGATE(FOnVDSMeshNeeded);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnVDSDamageUpdated, float, TotalDamageRatio, float, PeakDisplacementMeters);

/** One material's worth of a part cut from the body, in the body mesh's space and its current crumpled shape. */
struct FVDSCutSection
{
	UMaterialInterface* Material = nullptr; // only held within one call, so not a UPROPERTY
	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FColor> Colors;
	TArray<FProcMeshTangent> Tangents;
};

/**
 * Unreal Engine 5.9 wrapper around the pure C++17 VDS::DeformationLattice.
 * Binds to owner primitive hit events, accumulates permanent plastic crumpling,
 * forwards fictional property damage to UVDSScoringSubsystem, and updates an optional
 * built-in UProceduralMeshComponent section (zero external plugin dependency, Wasm-safe).
 */
UCLASS(ClassGroup = (VDS), meta = (BlueprintSpawnableComponent))
class VDSDEFORMATION_API UVDSDeformationComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UVDSDeformationComponent();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Deformation")
	EVDSVehicleCategory VehicleCategory = EVDSVehicleCategory::Car;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Deformation", meta = (ClampMin = "2", ClampMax = "12"))
	int32 LatticeWidth = 7;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Deformation", meta = (ClampMin = "2", ClampMax = "8"))
	int32 LatticeHeight = 4;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Deformation", meta = (ClampMin = "2", ClampMax = "16"))
	int32 LatticeLength = 11;

	/** Real body size (length, width, height). Zero uses the category's standard size. */
	FVector BodyDimensionsCm = FVector::ZeroVector;

	UPROPERTY(BlueprintAssignable, Category = "VDS|Events")
	FOnVDSPanelDetached OnPanelDetached;

	UPROPERTY(BlueprintAssignable, Category = "VDS|Events")
	FOnVDSGlassShattered OnGlassShattered;

	UPROPERTY(BlueprintAssignable, Category = "VDS|Events")
	FOnVDSDamageUpdated OnDamageUpdated;

	/** Called just before the bound mesh is crumpled or cut, so that the owner can build and bind it only then. */
	FOnVDSMeshNeeded OnMeshNeeded;

	UFUNCTION(BlueprintCallable, Category = "VDS|Deformation")
	void BindDeformableProceduralMesh(UProceduralMeshComponent* MeshComp, int32 SectionIndex = 0);

	UFUNCTION(BlueprintCallable, Category = "VDS|Deformation")
	void BindAllDeformableProceduralMeshSections(UProceduralMeshComponent* MeshComp);

	UFUNCTION(BlueprintCallable, Category = "VDS|Deformation")
	void ApplyLatticeToProceduralMesh();

	/** Works out which triangle of the bound mesh belongs to which breakable part. Done once per body mesh, then remembered. */
	void AssignParts(float BodyHalfWidthCm);

	/** Moves the given parts' triangles out of the body mesh. Out has one entry per part; an entry is empty if the part has no triangles. */
	void CutParts(TConstArrayView<uint8> PartIds, TArray<TArray<FVDSCutSection>>& Out);

	UFUNCTION(BlueprintCallable, Category = "VDS|Deformation")
	void ResetDeformation();

	UFUNCTION(BlueprintCallable, Category = "VDS|Deformation")
	void ApplyWorldImpact(const FVector& WorldPoint, const FVector& WorldNormalImpulse, float ContactRadiusMeters = 0.85f);

	UFUNCTION(BlueprintPure, Category = "VDS|Deformation")
	float GetTotalDamageRatio() const;

	UFUNCTION(BlueprintPure, Category = "VDS|Deformation")
	FVector EvaluateLocalDisplacementCm(const FVector& RestLocalPosCm) const;

	UFUNCTION(BlueprintPure, Category = "VDS|Deformation")
	float EvaluateLocalStrain(const FVector& RestLocalPosCm) const;

	UFUNCTION(BlueprintPure, Category = "VDS|Deformation")
	float GetFrontDamageRatio() const;

	UFUNCTION(BlueprintPure, Category = "VDS|Deformation")
	float GetBonnetStressRatio() const;

	UFUNCTION(BlueprintPure, Category = "VDS|Deformation")
	void GetDeformedBoundsCm(FVector& OutMinCm, FVector& OutMaxCm) const;

	UFUNCTION(BlueprintPure, Category = "VDS|Deformation")
	float GetPartStressRatioByName(FName PartName) const;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

protected:
	virtual void BeginPlay() override;

private:
	UFUNCTION()
	void HandleOwnerHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	static VDS::VehicleCategory ToCoreCategory(EVDSVehicleCategory InCategory);

	struct FVDSBoundMeshSection
	{
		int32 SectionIndex = 0;
		TArray<FVector> RestVerticesCm;
		TArray<FVector> DeformedVerticesCm;
		TArray<int32> CachedTriangles;
		TArray<uint8> TriangleParts;     // DetachablePartId of each triangle in CachedTriangles
		TArray<int32> UncutTriangles;    // both lists as they were before the first cut; empty until then
		TArray<uint8> UncutTriangleParts;
		TArray<FVector2D> CachedUVs;
		TArray<FVector> RestNormals;
		TArray<FProcMeshTangent> RestTangents;
		TArray<FLinearColor> RestColors;
		TArray<FVector> RestFaceNormals; // un-normalised sum of the face normals at each vertex
		bool bPaint = false;
	};

	static void WriteTriangles(UProceduralMeshComponent* MeshComp, const FVDSBoundMeshSection& Section);
	bool CaptureProcMeshSection(UProceduralMeshComponent* MeshComp, int32 SectionIndex, FVDSBoundMeshSection& OutSection) const;

	TUniquePtr<VDS::DeformationLattice> Lattice;
	TWeakObjectPtr<UProceduralMeshComponent> BoundProcMesh;
	TArray<FVDSBoundMeshSection> BoundSections;
	double LastMeshUpdateSeconds = -1.0;
	uint64 LastMeshUpdateFrame = 0;
};
