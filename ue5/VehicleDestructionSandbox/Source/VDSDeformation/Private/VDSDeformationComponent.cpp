#include "VDSDeformationComponent.h"
#include "VDSScoringSubsystem.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "KismetProceduralMeshLibrary.h"
#include "ProceduralMeshComponent.h"

UVDSDeformationComponent::UVDSDeformationComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

VDS::VehicleCategory UVDSDeformationComponent::ToCoreCategory(EVDSVehicleCategory InCategory)
{
	return static_cast<VDS::VehicleCategory>(static_cast<uint8>(InCategory));
}

void UVDSDeformationComponent::BeginPlay()
{
	Super::BeginPlay();

	Lattice = MakeUnique<VDS::DeformationLattice>(
		ToCoreCategory(VehicleCategory), LatticeWidth, LatticeHeight, LatticeLength);

	if (AActor* Owner = GetOwner())
	{
		if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Owner->GetRootComponent()))
		{
			Prim->OnComponentHit.AddDynamic(this, &UVDSDeformationComponent::HandleOwnerHit);
		}
	}
}

bool UVDSDeformationComponent::CaptureProcMeshSection(
	UProceduralMeshComponent* MeshComp,
	int32 SectionIndex,
	FVDSBoundMeshSection& OutSection) const
{
	if (!MeshComp)
	{
		return false;
	}
	FProcMeshSection* Section = MeshComp->GetProcMeshSection(SectionIndex);
	if (!Section || Section->ProcVertexBuffer.Num() == 0)
	{
		return false;
	}

	OutSection.SectionIndex = SectionIndex;
	const int32 NumVerts = Section->ProcVertexBuffer.Num();
	OutSection.RestVerticesCm.SetNumUninitialized(NumVerts);
	OutSection.DeformedVerticesCm.SetNumUninitialized(NumVerts);
	OutSection.CachedUVs.SetNumUninitialized(NumVerts);
	OutSection.RestNormals.SetNumUninitialized(NumVerts);
	OutSection.RestTangents.SetNumUninitialized(NumVerts);
	OutSection.RestColors.SetNumUninitialized(NumVerts);
	for (int32 i = 0; i < NumVerts; ++i)
	{
		const FProcMeshVertex& V = Section->ProcVertexBuffer[i];
		OutSection.RestVerticesCm[i] = V.Position;
		OutSection.DeformedVerticesCm[i] = V.Position;
		OutSection.CachedUVs[i] = V.UV0;
		OutSection.RestNormals[i] = V.Normal;
		OutSection.RestTangents[i] = V.Tangent;
		OutSection.RestColors[i] = FLinearColor(V.Color);
	}
	const int32 NumIdx = Section->ProcIndexBuffer.Num();
	OutSection.CachedTriangles.SetNumUninitialized(NumIdx);
	for (int32 i = 0; i < NumIdx; ++i)
	{
		OutSection.CachedTriangles[i] = static_cast<int32>(Section->ProcIndexBuffer[i]);
	}
	return true;
}

void UVDSDeformationComponent::BindDeformableProceduralMesh(UProceduralMeshComponent* MeshComp, int32 SectionIndex)
{
	BoundProcMesh = MeshComp;
	BoundSections.Reset();

	FVDSBoundMeshSection Captured;
	if (CaptureProcMeshSection(MeshComp, SectionIndex, Captured))
	{
		BoundSections.Add(MoveTemp(Captured));
	}
}

void UVDSDeformationComponent::BindAllDeformableProceduralMeshSections(UProceduralMeshComponent* MeshComp)
{
	BoundProcMesh = MeshComp;
	BoundSections.Reset();
	if (!MeshComp)
	{
		return;
	}

	const int32 NumSections = MeshComp->GetNumSections();
	for (int32 SecIdx = 0; SecIdx < NumSections; ++SecIdx)
	{
		FVDSBoundMeshSection Captured;
		if (CaptureProcMeshSection(MeshComp, SecIdx, Captured))
		{
			BoundSections.Add(MoveTemp(Captured));
		}
	}
}

void UVDSDeformationComponent::ApplyLatticeToProceduralMesh()
{
	if (!Lattice.IsValid() || !BoundProcMesh.IsValid() || BoundSections.Num() == 0)
	{
		return;
	}

	UProceduralMeshComponent* MeshComp = BoundProcMesh.Get();
	const FLinearColor ScratchedMetalCol(0.11f, 0.115f, 0.13f, 1.0f);
	for (FVDSBoundMeshSection& Sec : BoundSections)
	{
		const int32 NumVerts = Sec.RestVerticesCm.Num();
		if (NumVerts == 0)
		{
			continue;
		}
		TArray<FLinearColor> UpdatedColors;
		const bool bScrapePaint = (Sec.SectionIndex == 0 && Sec.RestColors.Num() == NumVerts);
		if (bScrapePaint)
		{
			UpdatedColors.SetNumUninitialized(NumVerts);
		}

		for (int32 i = 0; i < NumVerts; ++i)
		{
			Sec.DeformedVerticesCm[i] = Sec.RestVerticesCm[i] + EvaluateLocalDisplacementCm(Sec.RestVerticesCm[i]);
			if (bScrapePaint)
			{
				const float Strain = EvaluateLocalStrain(Sec.RestVerticesCm[i]);
				const float ScrapeT = FMath::SmoothStep(0.18f, 0.72f, Strain);
				UpdatedColors[i] = FMath::Lerp(Sec.RestColors[i], ScratchedMetalCol, ScrapeT);
			}
		}

		TArray<FVector> NewNormals;
		TArray<FProcMeshTangent> NewTangents;
		if (Sec.CachedTriangles.Num() >= 3)
		{
			UKismetProceduralMeshLibrary::CalculateTangentsForMesh(
				Sec.DeformedVerticesCm,
				Sec.CachedTriangles,
				Sec.CachedUVs,
				NewNormals,
				NewTangents);
		}

		MeshComp->UpdateMeshSection_LinearColor(
			Sec.SectionIndex,
			Sec.DeformedVerticesCm,
			NewNormals,
			TArray<FVector2D>(),
			UpdatedColors,
			NewTangents);
	}
	Lattice->ClearDirty();
}

void UVDSDeformationComponent::ResetDeformation()
{
	if (Lattice.IsValid())
	{
		Lattice->Reset();
		if (BoundProcMesh.IsValid())
		{
			UProceduralMeshComponent* MeshComp = BoundProcMesh.Get();
			for (const FVDSBoundMeshSection& Sec : BoundSections)
			{
				if (Sec.RestVerticesCm.Num() > 0)
				{
					MeshComp->UpdateMeshSection_LinearColor(
						Sec.SectionIndex,
						Sec.RestVerticesCm,
						Sec.RestNormals,
						TArray<FVector2D>(),
						Sec.RestColors,
						Sec.RestTangents);
				}
			}
		}
		OnDamageUpdated.Broadcast(0.0f, 0.0f);
	}
}

void UVDSDeformationComponent::HandleOwnerHit(UPrimitiveComponent* /*HitComponent*/, AActor* /*OtherActor*/, UPrimitiveComponent* /*OtherComp*/, FVector NormalImpulse, const FHitResult& Hit)
{
	ApplyWorldImpact(Hit.ImpactPoint, NormalImpulse, 0.85f);
}

void UVDSDeformationComponent::ApplyWorldImpact(const FVector& WorldPoint, const FVector& WorldNormalImpulse, float ContactRadiusMeters)
{
	if (!Lattice.IsValid() || !GetOwner())
	{
		return;
	}

	const FTransform OwnerTransform = GetOwner()->GetActorTransform();
	// UE uses centimetres; core lattice uses metres.
	const FVector LocalPointM = OwnerTransform.InverseTransformPosition(WorldPoint) * 0.01f;
	const FVector LocalImpulseDir = OwnerTransform.InverseTransformVectorNoScale(WorldNormalImpulse.GetSafeNormal());
	const float ImpulseNs = static_cast<float>(WorldNormalImpulse.Size() * 0.01); // kg*cm/s -> N*s

	VDS::ImpactEvent Event;
	Event.LocalPoint = { static_cast<float>(LocalPointM.Y), static_cast<float>(LocalPointM.Z), static_cast<float>(LocalPointM.X) };
	Event.LocalDirection = { static_cast<float>(LocalImpulseDir.Y), static_cast<float>(LocalImpulseDir.Z), static_cast<float>(LocalImpulseDir.X) };
	Event.ImpulseNs = ImpulseNs;
	Event.ContactRadius = ContactRadiusMeters;
	Event.TimeSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;

	const VDS::ImpactResult Result = Lattice->ApplyImpact(Event);

	for (const VDS::DetachedPartEvent& Part : Result.DetachedParts)
	{
		OnPanelDetached.Broadcast(
			FName(VDS::DetachablePartName(Part.Part)),
			FVector(Part.LocalReleasePos.z * 100.0f, Part.LocalReleasePos.x * 100.0f, Part.LocalReleasePos.y * 100.0f),
			FVector(Part.ImpulseVelocity.z * 100.0f, Part.ImpulseVelocity.x * 100.0f, Part.ImpulseVelocity.y * 100.0f));
	}

	for (const VDS::GlassShatterEvent& Pane : Result.ShatteredGlass)
	{
		OnGlassShattered.Broadcast(
			FName(VDS::GlassPaneName(Pane.Pane)),
			FVector(Pane.LocalCentre.z * 100.0f, Pane.LocalCentre.x * 100.0f, Pane.LocalCentre.y * 100.0f));
	}

	if (Lattice->IsDirty())
	{
		ApplyLatticeToProceduralMesh();
	}

	int32 DebrisPieces = 0;
	for (const VDS::DebrisSpawnEvent& D : Result.DebrisSpawns)
	{
		DebrisPieces += static_cast<int32>(D.PieceCount);
	}

	if (UWorld* World = GetWorld())
	{
		if (UVDSScoringSubsystem* Scoring = World->GetSubsystem<UVDSScoringSubsystem>())
		{
			Scoring->RecordCollisionDamage(
				static_cast<int32>(GetOwner()->GetUniqueID()),
				Lattice->GetSpec().BasePropertyValue,
				Result.AddedDamageRatio,
				static_cast<int32>(Result.DetachedParts.size()),
				static_cast<int32>(Result.ShatteredGlass.size()),
				DebrisPieces,
				Event.TimeSeconds);
		}
	}

	if (Result.AddedDamageRatio > 0.0f)
	{
		OnDamageUpdated.Broadcast(Result.TotalDamageRatio, Result.PeakDisplacementMeters);
	}
}

float UVDSDeformationComponent::GetTotalDamageRatio() const
{
	return Lattice.IsValid() ? Lattice->GetTotalDamageRatio() : 0.0f;
}

FVector UVDSDeformationComponent::EvaluateLocalDisplacementCm(const FVector& RestLocalPosCm) const
{
	if (!Lattice.IsValid())
	{
		return FVector::ZeroVector;
	}
	const VDS::Vec3 CorePos = {
		static_cast<float>(RestLocalPosCm.Y * 0.01),
		static_cast<float>(RestLocalPosCm.Z * 0.01),
		static_cast<float>(RestLocalPosCm.X * 0.01)
	};
	const VDS::Vec3 DispM = Lattice->EvaluateVertexDisplacement(CorePos);
	return FVector(DispM.z * 100.0f, DispM.x * 100.0f, DispM.y * 100.0f);
}

float UVDSDeformationComponent::EvaluateLocalStrain(const FVector& RestLocalPosCm) const
{
	if (!Lattice.IsValid())
	{
		return 0.0f;
	}
	const VDS::Vec3 CorePos = {
		static_cast<float>(RestLocalPosCm.Y * 0.01),
		static_cast<float>(RestLocalPosCm.Z * 0.01),
		static_cast<float>(RestLocalPosCm.X * 0.01)
	};
	return Lattice->EvaluateVertexStrain(CorePos);
}

float UVDSDeformationComponent::GetFrontDamageRatio() const
{
	return Lattice.IsValid() ? Lattice->GetFrontDamageRatio() : 0.0f;
}

float UVDSDeformationComponent::GetBonnetStressRatio() const
{
	return Lattice.IsValid() ? Lattice->GetPartStressRatio(VDS::DetachablePartId::Bonnet) : 0.0f;
}

float UVDSDeformationComponent::GetPartStressRatioByName(FName PartName) const
{
	if (!Lattice.IsValid())
	{
		return 0.0f;
	}
	const FString NameStr = PartName.ToString();
	if (NameStr.Contains(TEXT("FrontBumper")))    return Lattice->GetPartStressRatio(VDS::DetachablePartId::FrontBumper);
	if (NameStr.Contains(TEXT("RearBumper")))     return Lattice->GetPartStressRatio(VDS::DetachablePartId::RearBumper);
	if (NameStr.Contains(TEXT("Bonnet")))         return Lattice->GetPartStressRatio(VDS::DetachablePartId::Bonnet);
	if (NameStr.Contains(TEXT("DoorFrontLeft")))  return Lattice->GetPartStressRatio(VDS::DetachablePartId::DoorFrontLeft);
	if (NameStr.Contains(TEXT("DoorFrontRight"))) return Lattice->GetPartStressRatio(VDS::DetachablePartId::DoorFrontRight);
	return 0.0f;
}

void UVDSDeformationComponent::GetDeformedBoundsCm(FVector& OutMinCm, FVector& OutMaxCm) const
{
	if (!Lattice.IsValid())
	{
		OutMinCm = FVector::ZeroVector;
		OutMaxCm = FVector::ZeroVector;
		return;
	}
	VDS::Vec3 MinM, MaxM;
	Lattice->ComputeDeformedBoundsMeters(MinM, MaxM);
	OutMinCm = FVector(MinM.z * 100.0f, MinM.x * 100.0f, MinM.y * 100.0f);
	OutMaxCm = FVector(MaxM.z * 100.0f, MaxM.x * 100.0f, MaxM.y * 100.0f);
}
