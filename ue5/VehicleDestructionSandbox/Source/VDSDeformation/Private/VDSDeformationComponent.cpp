#include "VDSDeformationComponent.h"
#include "VDSSettledMeshComponent.h"
#include "VDSCrashSkip.h"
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

bool UVDSDeformationComponent::CaptureProcMeshSection(
	UProceduralMeshComponent* MeshComp,
	int32 SectionIndex,
	FVDSBoundMeshSection& OutSection,
	TSharedPtr<FVDSRestSection>* Shared) const
{
	if (!MeshComp)
	{
		return false;
	}
	const FProcMeshSection* Section = MeshComp->GetProcMeshSection(SectionIndex);
	if (!Section || Section->ProcVertexBuffer.Num() == 0)
	{
		return false;
	}

	OutSection.SectionIndex = SectionIndex;
	const UMaterialInterface* Material = MeshComp->GetMaterial(SectionIndex);
	OutSection.bPaint = SectionIndex == 0 || (Material && Material->GetName().Contains(TEXT("CarPaint")));
	const TArray<FProcMeshVertex>& Source = Section->ProcVertexBuffer;
	const int32 NumVerts = Source.Num();
	OutSection.Colour = FLinearColor(Source[0].Color);
	if (!Shared && Source.ContainsByPredicate([&Source](const FProcMeshVertex& Vertex) { return Vertex.Color != Source[0].Color; }))
	{
		OutSection.Colours.SetNumUninitialized(NumVerts);
		for (int32 i = 0; i < NumVerts; ++i)
		{
			OutSection.Colours[i] = FLinearColor(Source[i].Color);
		}
	}

	if (Shared && Shared->IsValid() && (*Shared)->Vertices.Num() == NumVerts && (*Shared)->Triangles.Num() == Section->ProcIndexBuffer.Num())
	{
		OutSection.Rest = *Shared;
	}
	else
	{
		OutSection.Rest = MakeShared<FVDSRestSection>();
		FVDSRestSection& Rest = *OutSection.Rest;
		Rest.Vertices.SetNumUninitialized(NumVerts);
		Rest.Normals.SetNumUninitialized(NumVerts);
		Rest.Tangents.SetNumUninitialized(NumVerts);
		for (int32 i = 0; i < NumVerts; ++i)
		{
			Rest.Vertices[i] = Source[i].Position;
			Rest.Normals[i] = Source[i].Normal;
			Rest.Tangents[i] = Source[i].Tangent;
		}
		const int32 NumIdx = Section->ProcIndexBuffer.Num();
		Rest.Triangles.SetNumUninitialized(NumIdx);
		for (int32 i = 0; i < NumIdx; ++i)
		{
			Rest.Triangles[i] = static_cast<int32>(Section->ProcIndexBuffer[i]);
		}
		SumFaceNormals(Rest.Vertices, Rest.Triangles, Rest.FaceNormals);
		if (Shared)
		{
			*Shared = OutSection.Rest;
		}
	}
	OutSection.DeformedVerticesCm = OutSection.Rest->Vertices;
	return true;
}

void UVDSDeformationComponent::BindDeformableProceduralMesh(UProceduralMeshComponent* MeshComp, int32 SectionIndex)
{
	BoundProcMesh = MeshComp;
	BoundSections.Reset();
	bMeshDeformed = false;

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
	bMeshDeformed = false;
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

void UVDSDeformationComponent::BindSharedBody(UProceduralMeshComponent* MeshComp, TArray<TSharedPtr<FVDSRestSection>>& Shared)
{
	BoundProcMesh = MeshComp;
	BoundSections.Reset();
	bMeshDeformed = false;
	const int32 NumSections = MeshComp ? MeshComp->GetNumSections() : 0;
	Shared.SetNum(NumSections);
	for (int32 SecIdx = 0; SecIdx < NumSections; ++SecIdx)
	{
		FVDSBoundMeshSection Captured;
		if (CaptureProcMeshSection(MeshComp, SecIdx, Captured, &Shared[SecIdx]))
		{
			BoundSections.Add(MoveTemp(Captured));
		}
	}
}

void UVDSDeformationComponent::AssignParts(float BodyHalfWidthCm)
{
	// Nothing to do for a body that an earlier car of the same model has been through.
	if (!BoundSections.ContainsByPredicate([](const FVDSBoundMeshSection& Sec) { return Sec.Rest->TriangleParts.Num() != Sec.Rest->Triangles.Num() / 3; }))
	{
		return;
	}
	// Many cars share a few body meshes, and the section sizes tell those apart.
	static TMap<uint32, TArray<uint8>> PartsByMesh;
	uint32 Key = GetTypeHash(static_cast<uint8>(VehicleCategory));
	int32 TotalTris = 0;
	for (const FVDSBoundMeshSection& Sec : BoundSections)
	{
		Key = HashCombine(Key, HashCombine(GetTypeHash(Sec.Rest->Vertices.Num()), GetTypeHash(Sec.Rest->Triangles.Num())));
		TotalTris += Sec.Rest->Triangles.Num() / 3;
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
			for (const FVector& V : Sec.Rest->Vertices)
			{
				Positions.push_back({ static_cast<float>(V.Y * 0.01), static_cast<float>(V.Z * 0.01), static_cast<float>(V.X * 0.01) });
			}
			for (int32 i = 0; i < Sec.Rest->Triangles.Num() / 3 * 3; ++i)
			{
				Indices.push_back(Base + static_cast<uint32_t>(Sec.Rest->Triangles[i]));
			}
		}
		const std::vector<uint8_t> Result = VDS::ClassifyVehicleParts(ToCoreCategory(VehicleCategory), Positions, Indices, BodyHalfWidthCm * 0.01f);
		Parts = &PartsByMesh.Add(Key, TArray<uint8>(Result.data(), static_cast<int32>(Result.size())));
	}

	int32 Next = 0;
	for (FVDSBoundMeshSection& Sec : BoundSections)
	{
		const int32 NumTris = Sec.Rest->Triangles.Num() / 3;
		Sec.Rest->TriangleParts = TArray<uint8>(Parts->GetData() + Next, NumTris);
		Next += NumTris;
	}
}

void UVDSDeformationComponent::WriteTriangles(UProceduralMeshComponent* MeshComp, const FVDSBoundMeshSection& Section)
{
	// The index buffer is only sent to the GPU when the scene proxy is made again. The caller marks the render state dirty.
	if (FProcMeshSection* Proc = MeshComp->GetProcMeshSection(Section.SectionIndex))
	{
		const TArray<int32>& Triangles = Section.Triangles();
		Proc->ProcIndexBuffer.SetNumUninitialized(Triangles.Num());
		for (int32 i = 0; i < Triangles.Num(); ++i)
		{
			Proc->ProcIndexBuffer[i] = static_cast<uint32>(Triangles[i]);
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
		return Sec.TriangleParts().ContainsByPredicate([&PartIds](uint8 Part) { return Part != VDS::NoPart && PartIds.Contains(Part); });
	});
	if (!bAnyToCut)
	{
		return;
	}
	TRACE_CPUPROFILER_EVENT_SCOPE(VDS_CutParts);

	// Marked first, so that the deformation below goes out with the new proxy instead of being uploaded twice.
	MeshComp->MarkRenderStateDirty();
	for (const FVDSBoundMeshSection& Sec : BoundSections) VDSCrashSkip::VerticesMade += Sec.Rest->Vertices.Num();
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
		if (!Proc || Proc->ProcVertexBuffer.Num() != Sec.Rest->Vertices.Num())
		{
			continue;
		}
		const TArray<int32>& Triangles = Sec.Triangles();
		const TArray<uint8>& TriangleParts = Sec.TriangleParts();
		for (int32 Slot = 0; Slot < PartIds.Num(); ++Slot)
		{
			FVDSCutSection* Cut = nullptr;
			for (int32 t = 0; t < TriangleParts.Num(); ++t)
			{
				if (TriangleParts[t] != PartIds[Slot])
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
					const int32 Src = Triangles[t * 3 + k];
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
		TArray<int32> KeptTriangles;
		TArray<uint8> KeptParts;
		KeptTriangles.Reserve(Triangles.Num());
		KeptParts.Reserve(TriangleParts.Num());
		for (int32 t = 0; t < TriangleParts.Num(); ++t)
		{
			if (TriangleParts[t] == VDS::NoPart || !PartIds.Contains(TriangleParts[t]))
			{
				KeptParts.Add(TriangleParts[t]);
				KeptTriangles.Append(&Triangles[t * 3], 3);
			}
		}
		if (KeptParts.Num() != TriangleParts.Num())
		{
			Sec.CutTriangles = MoveTemp(KeptTriangles);
			Sec.CutTriangleParts = MoveTemp(KeptParts);
			Sec.CutFaceNormals.Reset(); // they were summed over the old triangles
			Sec.bCut = true;
			WriteTriangles(MeshComp, Sec);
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
	if (VDSCrashSkip::Is(VDSCrashSkip::Crumple))
	{
		Lattice->ClearDirty();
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
		const FVDSRestSection& Rest = *Sec.Rest;
		const int32 NumVerts = Rest.Vertices.Num();
		std::atomic<bool> bAnyMoved{ false };
		ForVertexRanges(NumVerts, [this, &Sec, &Rest, &bAnyMoved](int32 First, int32 End)
		{
			bool bMoved = false;
			for (int32 i = First; i < End; ++i)
			{
				const FVector NewPos = Rest.Vertices[i] + EvaluateLocalDisplacementCm(Rest.Vertices[i]);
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
			ForVertexRanges(NumVerts, [this, &Sec, &Rest, &Res, &ScratchedMetalCol](int32 First, int32 End)
			{
				for (int32 i = First; i < End; ++i)
				{
					const float ScrapeT = FMath::SmoothStep(0.18f, 0.72f, EvaluateLocalStrain(Rest.Vertices[i]));
					Res.Colors[i] = FMath::Lerp(Sec.ColourAt(i), ScratchedMetalCol, ScrapeT);
				}
			});
		}

		// Turn each authored normal by as much as the faces around it turned. This keeps the model's own smooth and hard
		// edges, and is far cheaper than working out all normals and tangents again.
		if (Sec.bCut && Sec.CutFaceNormals.Num() != NumVerts)
		{
			SumFaceNormals(Rest.Vertices, Sec.CutTriangles, Sec.CutFaceNormals);
		}
		const TArray<FVector>& RestFaceNormals = Sec.bCut ? Sec.CutFaceNormals : Rest.FaceNormals;
		TArray<FVector> FaceNormals;
		SumFaceNormals(Sec.DeformedVerticesCm, Sec.Triangles(), FaceNormals);
		Res.Normals = Rest.Normals;
		Res.Tangents = Rest.Tangents;
		ForVertexRanges(NumVerts, [&Rest, &RestFaceNormals, &Res, &FaceNormals](int32 First, int32 End)
		{
			for (int32 i = First; i < End; ++i)
			{
				if (FaceNormals[i] == RestFaceNormals[i])
				{
					continue; // most of the car has not moved
				}
				const FVector From = RestFaceNormals[i].GetSafeNormal();
				const FVector To = FaceNormals[i].GetSafeNormal();
				if (From.IsZero() || To.IsZero() || FVector::DotProduct(From, To) > 0.99999)
				{
					continue;
				}
				const FQuat Turn = FQuat::FindBetweenNormals(From, To);
				Res.Normals[i] = Turn.RotateVector(Rest.Normals[i]);
				Res.Tangents[i].TangentX = Turn.RotateVector(Rest.Tangents[i].TangentX);
			}
		});
	});

	UProceduralMeshComponent* MeshComp = BoundProcMesh.Get();
	for (int32 SecIdx = 0; SecIdx < BoundSections.Num(); ++SecIdx)
	{
		const FSectionResult& Res = Results[SecIdx];
		if (Res.bChanged)
		{
			UVDSSettledMeshComponent::PrepareToChange(MeshComp);
			bMeshDeformed = true;
			if (!MeshComp->IsRenderStateDirty()) VDSCrashSkip::VerticesSent += BoundSections[SecIdx].DeformedVerticesCm.Num();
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
			UVDSSettledMeshComponent::PrepareToChange(MeshComp);
			for (FVDSBoundMeshSection& Sec : BoundSections)
			{
				if (Sec.bCut)
				{
					Sec.bCut = false;
					Sec.CutTriangles.Empty();
					Sec.CutTriangleParts.Empty();
					Sec.CutFaceNormals.Empty();
					WriteTriangles(MeshComp, Sec);
					MeshComp->MarkRenderStateDirty();
				}
				if (bMeshDeformed)
				{
					Sec.DeformedVerticesCm = Sec.Rest->Vertices;
					TArray<FLinearColor> Colours = Sec.Colours;
					if (Colours.Num() == 0)
					{
						Colours.Init(Sec.Colour, Sec.Rest->Vertices.Num());
					}
					MeshComp->UpdateMeshSection_LinearColor(
						Sec.SectionIndex,
						Sec.Rest->Vertices,
						Sec.Rest->Normals,
						TArray<FVector2D>(),
						Colours,
						Sec.Rest->Tangents);
				}
			}
			bMeshDeformed = false;
		}
		LoosenedParts.Reset();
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
	for (const VDS::DetachablePartId Part : Result.LoosenedParts)
	{
		LoosenedParts.Add(static_cast<uint8>(Part));
	}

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

double UVDSDeformationComponent::GetSecondsSinceMeshChange() const
{
	return Lattice.IsValid() && Lattice->IsDirty() ? 0.0 : FPlatformTime::Seconds() - LastMeshUpdateSeconds;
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

bool UVDSDeformationComponent::IsPartDetached(uint8 Part) const
{
	return Lattice.IsValid() && Part < static_cast<uint8>(VDS::DetachablePartId::Count)
		&& Lattice->IsPartDetached(static_cast<VDS::DetachablePartId>(Part));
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
