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

/** One section of a body mesh before any damage. Cars of one model share these, so that a car's first hit has less to copy. */
struct FVDSRestSection
{
	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<FProcMeshTangent> Tangents;
	TArray<FVector> FaceNormals; // un-normalised sum of the face normals at each vertex
	TArray<int32> Triangles;
	TArray<uint8> TriangleParts; // DetachablePartId of each triangle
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

	/** The same, for a body whose sections are all one colour. Shared is filled by the first car of a model and used by the rest. */
	void BindSharedBody(UProceduralMeshComponent* MeshComp, TArray<TSharedPtr<FVDSRestSection>>& Shared);

	UFUNCTION(BlueprintCallable, Category = "VDS|Deformation")
	void ApplyLatticeToProceduralMesh();

	/** Works out which triangle of the bound mesh belongs to which breakable part. Done once per body mesh, then remembered. */
	void AssignParts(float BodyHalfWidthCm);

	/** Moves the given parts' triangles out of the body mesh. Out has one entry per part; an entry is empty if the part has no triangles. */
	void CutParts(TConstArrayView<uint8> PartIds, TArray<TArray<FVDSCutSection>>& Out);

	/** Parts (VDS::DetachablePartId) whose latch has given since the last reset and that the vehicle has not hung on a hinge yet. It empties this. */
	TArray<uint8> LoosenedParts;

	/** Part is a VDS::DetachablePartId. */
	bool IsPartDetached(uint8 Part) const;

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

	/** How long the mesh has kept its shape. A hit that has not reached the mesh yet counts as a change. */
	double GetSecondsSinceMeshChange() const;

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
		TSharedPtr<FVDSRestSection> Rest;
		TArray<FVector> DeformedVerticesCm;
		FLinearColor Colour = FLinearColor::White;
		TArray<FLinearColor> Colours; // only when the section has more than one
		bool bPaint = false;
		// What is left once parts have been cut out. Until then the section uses Rest's own.
		bool bCut = false;
		TArray<int32> CutTriangles;
		TArray<uint8> CutTriangleParts;
		TArray<FVector> CutFaceNormals; // as Rest's, over the triangles that are left; empty until needed

		const TArray<int32>& Triangles() const { return bCut ? CutTriangles : Rest->Triangles; }
		const TArray<uint8>& TriangleParts() const { return bCut ? CutTriangleParts : Rest->TriangleParts; }
		FLinearColor ColourAt(int32 Vertex) const { return Colours.Num() > 0 ? Colours[Vertex] : Colour; }
	};

	static void WriteTriangles(UProceduralMeshComponent* MeshComp, const FVDSBoundMeshSection& Section);
	/** Shared, if given, is used when it fits the section and filled when it does not. */
	bool CaptureProcMeshSection(UProceduralMeshComponent* MeshComp, int32 SectionIndex, FVDSBoundMeshSection& OutSection, TSharedPtr<FVDSRestSection>* Shared = nullptr) const;

	TUniquePtr<VDS::DeformationLattice> Lattice;
	TWeakObjectPtr<UProceduralMeshComponent> BoundProcMesh;
	TArray<FVDSBoundMeshSection> BoundSections;
	bool bMeshDeformed = false; // since the mesh was bound or last reset
	double LastMeshUpdateSeconds = -1.0;
	uint64 LastMeshUpdateFrame = 0;
};
