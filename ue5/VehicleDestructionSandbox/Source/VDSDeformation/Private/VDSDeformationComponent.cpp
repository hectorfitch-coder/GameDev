#include "VDSDeformationComponent.h"
#include "Async/ParallelFor.h"
#include "Core/VehicleParts.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInterface.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "VDSScoringSubsystem.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "KismetProceduralMeshLibrary.h"
#include "ProceduralMeshComponent.h"
#include <atomic>

UVDSDeformationComponent::UVDSDeformationComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false; // switched on by an impact
	PrimaryComponentTick.bTickEvenWhenPaused = true; // finish pending rebuilds if the game is paused mid-crash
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
	const UMaterialInterface* Material = MeshComp->GetMaterial(SectionIndex);
	OutSection.bPaint = SectionIndex == 0 || (Material && Material->GetName().Contains(TEXT("CarPaint")));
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

void UVDSDeformationComponent::AssignParts(float BodyHalfWidthCm)
{
	if (BoundSections.Num() == 0)
	{
		return;
	}
	// Many cars share a few body meshes, and the section sizes tell those apart.
	static TMap<uint32, TArray<uint8>> PartsByMesh;
	uint32 Key = GetTypeHash(static_cast<uint8>(VehicleCategory));
	int32 TotalTris = 0;
	for (const FVDSBoundMeshSection& Sec : BoundSections)
	{
		Key = HashCombine(Key, HashCombine(GetTypeHash(Sec.RestVerticesCm.Num()), GetTypeHash(Sec.CachedTriangles.Num())));
		TotalTris += Sec.CachedTriangles.Num() / 3;
	}

	const TArray<uint8>* Parts = PartsByMesh.Find(Key);
	if (!Parts || Parts->Num() != TotalTris)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(VDS_ClassifyParts);
		std::vector<VDS::Vec3> Positions;
		std::vector<uint32_t> Indices;
		Indices.reserve(TotalTris * 3);
		for (const FVDSBoundMeshSection& Sec : BoundSections)
		{
			const uint32_t Base = static_cast<uint32_t>(Positions.size());
			for (const FVector& V : Sec.RestVerticesCm)
			{
				Positions.push_back({ static_cast<float>(V.Y * 0.01), static_cast<float>(V.Z * 0.01), static_cast<float>(V.X * 0.01) });
			}
			for (int32 i = 0; i < Sec.CachedTriangles.Num() / 3 * 3; ++i)
			{
				Indices.push_back(Base + static_cast<uint32_t>(Sec.CachedTriangles[i]));
			}
		}
		const std::vector<uint8_t> Result = VDS::ClassifyVehicleParts(ToCoreCategory(VehicleCategory), Positions, Indices, BodyHalfWidthCm * 0.01f);
		Parts = &PartsByMesh.Add(Key, TArray<uint8>(Result.data(), static_cast<int32>(Result.size())));
	}

	int32 Next = 0;
	for (FVDSBoundMeshSection& Sec : BoundSections)
	{
		const int32 NumTris = Sec.CachedTriangles.Num() / 3;
		Sec.TriangleParts = TArray<uint8>(Parts->GetData() + Next, NumTris);
		Next += NumTris;
	}
}

void UVDSDeformationComponent::WriteTriangles(UProceduralMeshComponent* MeshComp, const FVDSBoundMeshSection& Section)
{
	// The index buffer is only sent to the GPU when the scene proxy is made again. The caller marks the render state dirty.
	if (FProcMeshSection* Proc = MeshComp->GetProcMeshSection(Section.SectionIndex))
	{
		Proc->ProcIndexBuffer.SetNumUninitialized(Section.CachedTriangles.Num());
		for (int32 i = 0; i < Section.CachedTriangles.Num(); ++i)
		{
			Proc->ProcIndexBuffer[i] = static_cast<uint32>(Section.CachedTriangles[i]);
		}
	}
}

void UVDSDeformationComponent::CutParts(TConstArrayView<uint8> PartIds, TArray<TArray<FVDSCutSection>>& Out)
{
	Out.Reset();
	Out.SetNum(PartIds.Num());
	OnMeshNeeded.ExecuteIfBound();
	UProceduralMeshComponent* MeshComp = BoundProcMesh.Get();
	const bool bAnyToCut = MeshComp && BoundSections.ContainsByPredicate([&PartIds](const FVDSBoundMeshSection& Sec)
	{
		return Sec.TriangleParts.ContainsByPredicate([&PartIds](uint8 Part) { return Part != VDS::NoPart && PartIds.Contains(Part); });
	});
	if (!bAnyToCut)
	{
		return;
	}
	TRACE_CPUPROFILER_EVENT_SCOPE(VDS_CutParts);

	// Marked first, so that the deformation below goes out with the new proxy instead of being uploaded twice.
	MeshComp->MarkRenderStateDirty();
	if (Lattice.IsValid() && Lattice->IsDirty())
	{
		LastMeshUpdateFrame = GFrameCounter;
		LastMeshUpdateSeconds = FPlatformTime::Seconds();
		ApplyLatticeToProceduralMesh();
	}

	TArray<int32> Remap;
	for (FVDSBoundMeshSection& Sec : BoundSections)
	{
		const FProcMeshSection* Proc = MeshComp->GetProcMeshSection(Sec.SectionIndex);
		if (!Proc || Proc->ProcVertexBuffer.Num() != Sec.RestVerticesCm.Num())
		{
			continue;
		}
		for (int32 Slot = 0; Slot < PartIds.Num(); ++Slot)
		{
			FVDSCutSection* Cut = nullptr;
			for (int32 t = 0; t < Sec.TriangleParts.Num(); ++t)
			{
				if (Sec.TriangleParts[t] != PartIds[Slot])
				{
					continue;
				}
				if (!Cut)
				{
					Cut = &Out[Slot].AddDefaulted_GetRef();
					Cut->Material = MeshComp->GetMaterial(Sec.SectionIndex);
					Remap.Init(INDEX_NONE, Proc->ProcVertexBuffer.Num());
				}
				for (int32 k = 0; k < 3; ++k)
				{
					const int32 Src = Sec.CachedTriangles[t * 3 + k];
					if (Remap[Src] == INDEX_NONE)
					{
						const FProcMeshVertex& V = Proc->ProcVertexBuffer[Src];
						Remap[Src] = Cut->Verts.Add(V.Position);
						Cut->Normals.Add(V.Normal);
						Cut->UVs.Add(V.UV0);
						Cut->Colors.Add(V.Color);
						Cut->Tangents.Add(V.Tangent);
					}
					Cut->Tris.Add(Remap[Src]);
				}
			}
		}

		// Drop the triangles that were taken. The vertices stay, so later crumpling needs no other change.
		int32 Kept = 0;
		const int32 NumTris = Sec.TriangleParts.Num();
		for (int32 t = 0; t < NumTris; ++t)
		{
			const uint8 Part = Sec.TriangleParts[t];
			if (Part != VDS::NoPart && PartIds.Contains(Part))
			{
				if (Sec.UncutTriangles.Num() == 0)
				{
					Sec.UncutTriangles = Sec.CachedTriangles;
					Sec.UncutTriangleParts = Sec.TriangleParts;
				}
				continue;
			}
			Sec.TriangleParts[Kept] = Part;
			for (int32 k = 0; k < 3; ++k)
			{
				Sec.CachedTriangles[Kept * 3 + k] = Sec.CachedTriangles[t * 3 + k];
			}
			++Kept;
		}
		if (Kept != NumTris)
		{
			Sec.TriangleParts.SetNum(Kept);
			Sec.CachedTriangles.SetNum(Kept * 3);
			Sec.RestFaceNormals.Reset(); // they were summed over the old triangles
			WriteTriangles(MeshComp, Sec);
		}
	}
}

namespace
{
	/** Runs Body(First, End) over all vertices, spread over the worker threads: one body section holds most of a car. */
	template <typename BodyType>
	void ForVertexRanges(int32 NumVerts, const BodyType& Body)
	{
		constexpr int32 RangeSize = 4096;
		ParallelFor(FMath::DivideAndRoundUp(NumVerts, RangeSize), [NumVerts, &Body](int32 Range)
		{
			Body(Range * RangeSize, FMath::Min((Range + 1) * RangeSize, NumVerts));
		});
	}

	void SumFaceNormals(const TArray<FVector>& Verts, const TArray<int32>& Tris, TArray<FVector>& Out)
	{
		Out.Init(FVector::ZeroVector, Verts.Num());
		for (int32 t = 0; t + 2 < Tris.Num(); t += 3)
		{
			const int32 A = Tris[t], B = Tris[t + 1], C = Tris[t + 2];
			const FVector N = FVector::CrossProduct(Verts[C] - Verts[A], Verts[B] - Verts[A]);
			Out[A] += N;
			Out[B] += N;
			Out[C] += N;
		}
	}
}

void UVDSDeformationComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!Lattice.IsValid() || !Lattice->IsDirty())
	{
		SetComponentTickEnabled(false);
		return;
	}

	// A pile-up reports many hits per frame. Rebuild each car at most 20 times a second and few cars per frame,
	// so the cost is spread out. A waiting car stays dirty and is rebuilt on a later frame.
	constexpr double MinIntervalSeconds = 0.05;
	constexpr int32 MaxCarsPerFrame = 3;
	static uint64 BudgetFrame = 0;
	static int32 CarsThisFrame = 0;
	static int32 DirtyThisFrame = 0;
	static int32 DirtyLastFrame = 0;
	if (BudgetFrame != GFrameCounter)
	{
		DirtyLastFrame = (BudgetFrame + 1 == GFrameCounter) ? DirtyThisFrame : 0;
		BudgetFrame = GFrameCounter;
		CarsThisFrame = 0;
		DirtyThisFrame = 0;
	}
	const double Now = FPlatformTime::Seconds();
	const bool bTooSoon = Now - LastMeshUpdateSeconds < MinIntervalSeconds;
	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (Pawn && Pawn->IsPlayerControlled())
	{
		if (bTooSoon)
		{
			return;
		}
	}
	else
	{
		++DirtyThisFrame;
		// A rebuilt car waits until every other dirty car has had a turn.
		const uint64 TurnFrames = static_cast<uint64>(FMath::DivideAndRoundUp<int32>(DirtyLastFrame, MaxCarsPerFrame));
		if (bTooSoon || CarsThisFrame >= MaxCarsPerFrame || GFrameCounter - LastMeshUpdateFrame < TurnFrames)
		{
			return;
		}
		++CarsThisFrame;
	}
	LastMeshUpdateFrame = GFrameCounter;
	LastMeshUpdateSeconds = Now;
	ApplyLatticeToProceduralMesh();
}

void UVDSDeformationComponent::ApplyLatticeToProceduralMesh()
{
	OnMeshNeeded.ExecuteIfBound();
	if (!Lattice.IsValid() || !BoundProcMesh.IsValid() || BoundSections.Num() == 0)
	{
		return;
	}
	TRACE_CPUPROFILER_EVENT_SCOPE(VDS_ApplyLatticeToMesh);

	struct FSectionResult
	{
		TArray<FVector> Normals;
		TArray<FProcMeshTangent> Tangents;
		TArray<FLinearColor> Colors;
		bool bChanged = false;
	};
	TArray<FSectionResult> Results;
	Results.SetNum(BoundSections.Num());

	// The lattice is only read here, and each section writes only its own arrays.
	ParallelFor(BoundSections.Num(), [this, &Results](int32 SecIdx)
	{
		const FLinearColor ScratchedMetalCol(0.11f, 0.115f, 0.13f, 1.0f);
		FVDSBoundMeshSection& Sec = BoundSections[SecIdx];
		FSectionResult& Res = Results[SecIdx];
		const int32 NumVerts = Sec.RestVerticesCm.Num();
		std::atomic<bool> bAnyMoved{ false };
		ForVertexRanges(NumVerts, [this, &Sec, &bAnyMoved](int32 First, int32 End)
		{
			bool bMoved = false;
			for (int32 i = First; i < End; ++i)
			{
				const FVector NewPos = Sec.RestVerticesCm[i] + EvaluateLocalDisplacementCm(Sec.RestVerticesCm[i]);
				if (!NewPos.Equals(Sec.DeformedVerticesCm[i], 0.05))
				{
					Sec.DeformedVerticesCm[i] = NewPos;
					bMoved = true;
				}
			}
			if (bMoved)
			{
				bAnyMoved = true;
			}
		});
		Res.bChanged = bAnyMoved;
		if (!Res.bChanged)
		{
			return;
		}

		if (Sec.bPaint)
		{
			Res.Colors.SetNumUninitialized(NumVerts);
			ForVertexRanges(NumVerts, [this, &Sec, &Res, &ScratchedMetalCol](int32 First, int32 End)
			{
				for (int32 i = First; i < End; ++i)
				{
					const float ScrapeT = FMath::SmoothStep(0.18f, 0.72f, EvaluateLocalStrain(Sec.RestVerticesCm[i]));
					Res.Colors[i] = FMath::Lerp(Sec.RestColors[i], ScratchedMetalCol, ScrapeT);
				}
			});
		}

		// Turn each authored normal by as much as the faces around it turned. This keeps the model's own smooth and hard
		// edges, and is far cheaper than working out all normals and tangents again.
		if (Sec.RestFaceNormals.Num() != NumVerts)
		{
			SumFaceNormals(Sec.RestVerticesCm, Sec.CachedTriangles, Sec.RestFaceNormals);
		}
		TArray<FVector> FaceNormals;
		SumFaceNormals(Sec.DeformedVerticesCm, Sec.CachedTriangles, FaceNormals);
		Res.Normals = Sec.RestNormals;
		Res.Tangents = Sec.RestTangents;
		ForVertexRanges(NumVerts, [&Sec, &Res, &FaceNormals](int32 First, int32 End)
		{
			for (int32 i = First; i < End; ++i)
			{
				if (FaceNormals[i] == Sec.RestFaceNormals[i])
				{
					continue; // most of the car has not moved
				}
				const FVector From = Sec.RestFaceNormals[i].GetSafeNormal();
				const FVector To = FaceNormals[i].GetSafeNormal();
				if (From.IsZero() || To.IsZero() || FVector::DotProduct(From, To) > 0.99999)
				{
					continue;
				}
				const FQuat Turn = FQuat::FindBetweenNormals(From, To);
				Res.Normals[i] = Turn.RotateVector(Sec.RestNormals[i]);
				Res.Tangents[i].TangentX = Turn.RotateVector(Sec.RestTangents[i].TangentX);
			}
		});
	});

	UProceduralMeshComponent* MeshComp = BoundProcMesh.Get();
	for (int32 SecIdx = 0; SecIdx < BoundSections.Num(); ++SecIdx)
	{
		const FSectionResult& Res = Results[SecIdx];
		if (Res.bChanged)
		{
			MeshComp->UpdateMeshSection_LinearColor(
				BoundSections[SecIdx].SectionIndex,
				BoundSections[SecIdx].DeformedVerticesCm,
				Res.Normals,
				TArray<FVector2D>(),
				Res.Colors,
				Res.Tangents);
		}
	}
	Lattice->ClearDirty();
}

void UVDSDeformationComponent::ResetDeformation()
{
	if (Lattice.IsValid())
	{
		// Rebuild rather than Reset(): the category and body size may have changed since BeginPlay.
		VDS::VehicleSpec Spec = VDS::GetVehicleSpec(ToCoreCategory(VehicleCategory));
		if (!BodyDimensionsCm.IsNearlyZero())
		{
			Spec.DimensionsMeters = {
				static_cast<float>(BodyDimensionsCm.Y * 0.01),
				static_cast<float>(BodyDimensionsCm.Z * 0.01),
				static_cast<float>(BodyDimensionsCm.X * 0.01) };
		}
		Lattice = MakeUnique<VDS::DeformationLattice>(Spec, LatticeWidth, LatticeHeight, LatticeLength);
		if (BoundProcMesh.IsValid())
		{
			UProceduralMeshComponent* MeshComp = BoundProcMesh.Get();
			for (FVDSBoundMeshSection& Sec : BoundSections)
			{
				if (Sec.UncutTriangles.Num() > 0)
				{
					Sec.CachedTriangles = MoveTemp(Sec.UncutTriangles);
					Sec.TriangleParts = MoveTemp(Sec.UncutTriangleParts);
					Sec.UncutTriangles.Reset();
					Sec.UncutTriangleParts.Reset();
					Sec.RestFaceNormals.Reset();
					WriteTriangles(MeshComp, Sec);
					MeshComp->MarkRenderStateDirty();
				}
				if (Sec.RestVerticesCm.Num() > 0)
				{
					Sec.DeformedVerticesCm = Sec.RestVerticesCm;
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
		SetComponentTickEnabled(true); // the mesh is rebuilt in TickComponent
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
	using EPart = VDS::DetachablePartId;
	struct FNamedPart { FName Name; EPart Part; };
	static const FNamedPart Parts[] = {
		{ TEXT("FrontBumper"),    EPart::FrontBumper },
		{ TEXT("RearBumper"),     EPart::RearBumper },
		{ TEXT("Bonnet"),         EPart::Bonnet },
		{ TEXT("DoorFrontLeft"),  EPart::DoorFrontLeft },
		{ TEXT("DoorFrontRight"), EPart::DoorFrontRight } };
	for (const FNamedPart& Part : Parts)
	{
		if (Part.Name == PartName)
		{
			return Lattice->GetPartStressRatio(Part.Part);
		}
	}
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
