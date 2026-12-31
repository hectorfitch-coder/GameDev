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

void UVDSDeformationComponent::BindDeformableProceduralMesh(UProceduralMeshComponent* MeshComp, int32 SectionIndex)
{
	BoundProcMesh = MeshComp;
	BoundSectionIndex = SectionIndex;
	RestVerticesCm.Reset();
	DeformedVerticesCm.Reset();
	CachedTriangles.Reset();
	CachedUVs.Reset();
	RestNormals.Reset();
	RestTangents.Reset();

	if (!MeshComp)
	{
		return;
	}

	if (FProcMeshSection* Section = MeshComp->GetProcMeshSection(SectionIndex))
	{
		const int32 NumVerts = Section->ProcVertexBuffer.Num();
		RestVerticesCm.SetNumUninitialized(NumVerts);
		DeformedVerticesCm.SetNumUninitialized(NumVerts);
		CachedUVs.SetNumUninitialized(NumVerts);
		RestNormals.SetNumUninitialized(NumVerts);
		RestTangents.SetNumUninitialized(NumVerts);
		for (int32 i = 0; i < NumVerts; ++i)
		{
			const FProcMeshVertex& V = Section->ProcVertexBuffer[i];
			RestVerticesCm[i] = V.Position;
			DeformedVerticesCm[i] = V.Position;
			CachedUVs[i] = V.UV0;
			RestNormals[i] = V.Normal;
			RestTangents[i] = V.Tangent;
		}
		const int32 NumIdx = Section->ProcIndexBuffer.Num();
		CachedTriangles.SetNumUninitialized(NumIdx);
		for (int32 i = 0; i < NumIdx; ++i)
		{
			CachedTriangles[i] = static_cast<int32>(Section->ProcIndexBuffer[i]);
		}
	}
}

void UVDSDeformationComponent::ApplyLatticeToProceduralMesh()
{
	if (!Lattice.IsValid() || !BoundProcMesh.IsValid() || RestVerticesCm.Num() == 0)
	{
		return;
	}

	UProceduralMeshComponent* MeshComp = BoundProcMesh.Get();
	const int32 NumVerts = RestVerticesCm.Num();
	for (int32 i = 0; i < NumVerts; ++i)
	{
		DeformedVerticesCm[i] = RestVerticesCm[i] + EvaluateLocalDisplacementCm(RestVerticesCm[i]);
	}

	TArray<FVector> NewNormals;
	TArray<FProcMeshTangent> NewTangents;
	if (CachedTriangles.Num() >= 3)
	{
		UKismetProceduralMeshLibrary::CalculateTangentsForMesh(
			DeformedVerticesCm,
			CachedTriangles,
			CachedUVs,
			NewNormals,
			NewTangents);
	}

	MeshComp->UpdateMeshSection_LinearColor(
		BoundSectionIndex,
		DeformedVerticesCm,
		NewNormals,
		TArray<FVector2D>(),
		TArray<FLinearColor>(),
		NewTangents);
	Lattice->ClearDirty();
}

void UVDSDeformationComponent::ResetDeformation()
{
	if (Lattice.IsValid())
	{
		Lattice->Reset();
		if (BoundProcMesh.IsValid() && RestVerticesCm.Num() > 0)
		{
			BoundProcMesh->UpdateMeshSection_LinearColor(
				BoundSectionIndex,
				RestVerticesCm,
				RestNormals,
				TArray<FVector2D>(),
				TArray<FLinearColor>(),
				RestTangents);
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
