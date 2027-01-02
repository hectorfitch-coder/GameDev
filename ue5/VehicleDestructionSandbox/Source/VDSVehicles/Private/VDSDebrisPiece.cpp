#include "VDSDebrisPiece.h"
#include "VDSSettledMeshComponent.h"
#include "VDSCrashFXSubsystem.h"
#include "VDSInjurySubsystem.h"
#include "Engine/World.h"
#include "Components/BoxComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "ProceduralMeshComponent.h"
#include "TimerManager.h"
#include "VDSDeformationComponent.h"
#include "VDSDestructibleVehicle.h"

AVDSDebrisPiece::AVDSDebrisPiece()
{
	PrimaryActorTick.bCanEverTick = false;

	CollisionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("CollisionBox"));
	CollisionBox->InitBoxExtent(FVector(25.0f, 25.0f, 12.0f));
	CollisionBox->SetCollisionProfileName(TEXT("PhysicsActor"));
	CollisionBox->SetGenerateOverlapEvents(false);
	CollisionBox->SetSimulatePhysics(true);
	CollisionBox->SetEnableGravity(true);
	CollisionBox->SetLinearDamping(0.1f);
	CollisionBox->SetAngularDamping(0.9f);
	CollisionBox->SetMaxDepenetrationVelocity(NAME_None, MaxDepenetrationCmPerSec);
	SetRootComponent(CollisionBox);

	UVDSSettledMeshComponent* Settled = CreateDefaultSubobject<UVDSSettledMeshComponent>(TEXT("VisualMesh"));
	Settled->SetSettled(true); // it never changes shape once built
	VisualMesh = Settled;
	VisualMesh->SetupAttachment(CollisionBox);
	VisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	VisualMesh->bUseAsyncCooking = false;
	VisualMesh->bVisibleInRayTracing = false;
	ApplyDefaultMaterial();
}

void AVDSDebrisPiece::BeginPlay()
{
	Super::BeginPlay();
	CollisionBox->SetPhysMaterialOverride(GetCrashMaterial(ESurface::Debris));
	if (UVDSInjurySubsystem* Injury = GetWorld()->GetSubsystem<UVDSInjurySubsystem>())
	{
		Injury->RegisterMover(CollisionBox, nullptr);
	}
	if (UVDSDebrisSubsystem* Debris = GetWorld()->GetSubsystem<UVDSDebrisSubsystem>())
	{
		Debris->Register(this);
	}
}

void AVDSDebrisPiece::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UVDSInjurySubsystem* Injury = GetWorld()->GetSubsystem<UVDSInjurySubsystem>())
	{
		Injury->UnregisterMover(CollisionBox);
	}
	if (UVDSDebrisSubsystem* Debris = GetWorld()->GetSubsystem<UVDSDebrisSubsystem>())
	{
		Debris->Unregister(this);
	}
	Super::EndPlay(EndPlayReason);
}

void AVDSDebrisPiece::ApplyDefaultMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> CachedMat;
	if (!CachedMat.IsValid())
	{
		CachedMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_VertexColorPBR.M_VDS_VertexColorPBR"));
		if (!CachedMat.IsValid())
		{
			CachedMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		}
		if (!CachedMat.IsValid())
		{
			CachedMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial"));
		}
	}
	if (CachedMat.IsValid() && VisualMesh)
	{
		VisualMesh->SetMaterial(0, CachedMat.Get());
	}
}

void AVDSDebrisPiece::ApplyMaterialOverride(const TCHAR* AssetPath)
{
	if (!VisualMesh || !AssetPath)
	{
		return;
	}
	static TMap<FString, TWeakObjectPtr<UMaterialInterface>> CachedOverrides;
	const FString Key(AssetPath);
	UMaterialInterface* Mat = nullptr;
	if (TWeakObjectPtr<UMaterialInterface>* Found = CachedOverrides.Find(Key))
	{
		if (Found->IsValid())
		{
			Mat = Found->Get();
		}
	}
	if (!Mat)
	{
		Mat = LoadObject<UMaterialInterface>(nullptr, AssetPath);
		if (Mat)
		{
			CachedOverrides.Add(Key, Mat);
		}
	}
	if (Mat)
	{
		VisualMesh->SetMaterial(0, Mat);
	}
}

UPhysicalMaterial* AVDSDebrisPiece::GetCrashMaterial(ESurface Surface)
{
	static UPhysicalMaterial* Materials[2] = {};
	UPhysicalMaterial*& Material = Materials[static_cast<int32>(Surface)];
	if (!Material)
	{
		const bool bVehicle = Surface == ESurface::Vehicle;
		Material = NewObject<UPhysicalMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
		Material->AddToRoot();
		// The engine default bounces back 30% of the speed. Crumpling metal gives back next to nothing.
		Material->Restitution = bVehicle ? 0.0f : 0.05f;
		Material->bOverrideRestitutionCombineMode = true;
		Material->RestitutionCombineMode = EFrictionCombineMode::Min;
		// Sheet metal. Averaged with the road's 0.7; the launch ramp's own material still wins.
		Material->Friction = bVehicle ? 0.45f : 0.55f;
		Material->StaticFriction = Material->Friction + 0.05f;
		if (!bVehicle)
		{
			// Let light pieces go to sleep as soon as they have all but stopped.
			Material->SleepLinearVelocityThreshold = 6.0f;
			Material->SleepAngularVelocityThreshold = 0.25f;
		}
	}
	return Material;
}

void AVDSDebrisPiece::SetUpBody(const FVector& HalfExtentsCm, float MassKg, const FVector& VelocityCmPerSec, const FVector& SpinDegPerSec)
{
	CollisionBox->SetBoxExtent(HalfExtentsCm, true);
	CollisionBox->SetMassOverrideInKg(NAME_None, FMath::Max(0.5f, MassKg), true);
	CollisionBox->SetPhysicsLinearVelocity(VelocityCmPerSec);
	CollisionBox->SetPhysicsAngularVelocityInDegrees(SpinDegPerSec);
}

void AVDSDebrisPiece::PassThroughVehicles()
{
	CollisionBox->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Ignore);
	CollisionBox->SetCollisionResponseToChannel(ECC_Vehicle, ECR_Ignore); // the soft SUV
	CollisionBox->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore); // the wheels' traces
	CollisionBox->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
}

void AVDSDebrisPiece::InitialiseShard(
	float RadiusCm,
	const FLinearColor& Colour,
	float MassKg,
	const FVector& InitialVelocityCmPerSec,
	const FVector& SpinDegPerSec)
{
	bIsShard = true;
	BuildShardMesh(RadiusCm, 0.35f, Colour);
	VisualMesh->SetCastShadow(false);
	SetUpBody(FVector(RadiusCm * 0.6f, RadiusCm * 0.6f, 1.0f), MassKg, InitialVelocityCmPerSec, SpinDegPerSec);
}

void AVDSDebrisPiece::InitialiseVehiclePart(
	const TArray<FVDSCutSection>& Sections,
	const FBox& Bounds,
	bool bSheetMetal,
	float MassKg,
	const FVector& InitialVelocityCmPerSec,
	const FVector& SpinDegPerSec)
{
	constexpr double SheetThicknessCm = 1.0;
	const FVector Centre = Bounds.GetCenter();
	// Doors, bonnets and bumpers are big enough to be missed from reflections; wheels and scraps are not worth it.
	VisualMesh->bVisibleInRayTracing = bSheetMetal && Bounds.GetExtent().GetMax() >= 40.0;
	VisualMesh->ClearAllMeshSections();
	for (int32 SecIdx = 0; SecIdx < Sections.Num(); ++SecIdx)
	{
		const FVDSCutSection& Src = Sections[SecIdx];
		TArray<FVector> Verts = Src.Verts;
		for (FVector& V : Verts)
		{
			V -= Centre;
		}
		TArray<int32> Tris = Src.Tris;
		TArray<FVector> Normals = Src.Normals;
		TArray<FVector2D> UVs = Src.UVs;
		TArray<FColor> Colors = Src.Colors;
		TArray<FProcMeshTangent> Tangents = Src.Tangents;
		if (bSheetMetal && Src.Material && !Src.Material->IsTwoSided())
		{
			// Body panels are single sheets that vanish from behind, so add an inner skin.
			const int32 NumVerts = Verts.Num();
			for (int32 i = 0; i < NumVerts; ++i)
			{
				Verts.Add(FVector(Verts[i] - Normals[i] * SheetThicknessCm));
				Normals.Add(-Src.Normals[i]);
			}
			UVs.Append(Src.UVs);
			Colors.Append(Src.Colors);
			Tangents.Append(Src.Tangents);
			for (int32 t = 0; t + 2 < Src.Tris.Num(); t += 3)
			{
				Tris.Add(Src.Tris[t] + NumVerts);
				Tris.Add(Src.Tris[t + 2] + NumVerts);
				Tris.Add(Src.Tris[t + 1] + NumVerts);
			}
		}
		VisualMesh->CreateMeshSection(SecIdx, Verts, Tris, Normals, UVs, Colors, Tangents, false);
		VisualMesh->SetMaterial(SecIdx, Src.Material);
	}
	VisualMesh->SetCullDistance(15000.0f);

	// A panel is curved, so a box around all of it would hold it off the road: trim the thinnest side.
	// A wheel is round, so trim the other two, or the box's corners would start in the road.
	FVector Half = Bounds.GetExtent();
	const int32 Thin = (Half.X <= Half.Y && Half.X <= Half.Z) ? 0 : ((Half.Y <= Half.Z) ? 1 : 2);
	for (int32 Axis = 0; Axis < 3; ++Axis)
	{
		if (bSheetMetal == (Axis == Thin))
		{
			Half[Axis] *= bSheetMetal ? 0.6 : 0.85;
		}
	}
	SetUpBody(Half.ComponentMax(FVector(2.5)), MassKg, InitialVelocityCmPerSec, SpinDegPerSec);

	ListenForLanding(!bSheetMetal, bSheetMetal); // the parts that are not sheet metal are wheels

	// The part starts inside its own vehicle. Pass through vehicles until it is clear, or the overlap would throw both apart.
	WaitUntilClear();
}

void AVDSDebrisPiece::WaitUntilClear()
{
	PassThroughVehicles();
	ClearanceChecksLeft = 8;
	GetWorldTimerManager().SetTimer(ClearanceTimer, this, &AVDSDebrisPiece::CollideOnceClear, 0.5f, true);
}

void AVDSDebrisPiece::HoldOn(USceneComponent* To)
{
	GetWorldTimerManager().ClearTimer(ClearanceTimer);
	GetWorldTimerManager().ClearTimer(ListenTimer);
	if (UVDSDebrisSubsystem* Debris = GetWorld()->GetSubsystem<UVDSDebrisSubsystem>())
	{
		Debris->Unregister(this);
	}
	// The vehicle strikes people, not each of its doors.
	if (UVDSInjurySubsystem* Injury = GetWorld()->GetSubsystem<UVDSInjurySubsystem>())
	{
		Injury->UnregisterMover(CollisionBox);
	}
	CollisionBox->SetSimulatePhysics(false);
	CollisionBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	AttachToComponent(To, FAttachmentTransformRules::KeepWorldTransform);
}

void AVDSDebrisPiece::LetGo(const FVector& VelocityCmPerSec, const FVector& SpinDegPerSec)
{
	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	CollisionBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	CollisionBox->SetSimulatePhysics(true);
	CollisionBox->SetPhysicsLinearVelocity(VelocityCmPerSec);
	CollisionBox->SetPhysicsAngularVelocityInDegrees(SpinDegPerSec);
	if (UVDSInjurySubsystem* Injury = GetWorld()->GetSubsystem<UVDSInjurySubsystem>())
	{
		Injury->RegisterMover(CollisionBox, nullptr);
	}
	if (UVDSDebrisSubsystem* Debris = GetWorld()->GetSubsystem<UVDSDebrisSubsystem>())
	{
		Debris->Register(this);
	}
	CollisionBox->SetNotifyRigidBodyCollision(true);
	StartListenTimer();
	WaitUntilClear();
}

void AVDSDebrisPiece::CollideOnceClear()
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VDSDebrisClear), false, this);
	TArray<FOverlapResult> Overlaps;
	FCollisionObjectQueryParams VehicleTypes(ECC_PhysicsBody);
	VehicleTypes.AddObjectTypesToQuery(ECC_Vehicle); // the soft SUV
	GetWorld()->OverlapMultiByObjectType(
		Overlaps, CollisionBox->GetComponentLocation(), CollisionBox->GetComponentQuat(),
		VehicleTypes, CollisionBox->GetCollisionShape(10.0f), Params);
	// Only vehicles hold the part back: shards and other loose parts are physics bodies too and would never clear.
	const bool bClear = !Overlaps.ContainsByPredicate(
		[](const FOverlapResult& Overlap) { return Cast<AVDSDestructibleVehicle>(Overlap.GetActor()) != nullptr; });
	if (bClear)
	{
		CollisionBox->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
		CollisionBox->SetCollisionResponseToChannel(ECC_Vehicle, ECR_Block);
	}
	if (bClear || --ClearanceChecksLeft <= 0)
	{
		GetWorldTimerManager().ClearTimer(ClearanceTimer);
	}
}

bool AVDSDebrisPiece::IsTouchingVehicle() const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	FCollisionQueryParams Params(SCENE_QUERY_STAT(VDSDebrisTouch), false, this);
	TArray<FOverlapResult> Overlaps;
	FCollisionObjectQueryParams VehicleTypes(ECC_PhysicsBody);
	VehicleTypes.AddObjectTypesToQuery(ECC_Vehicle); // the soft SUV
	World->OverlapMultiByObjectType(
		Overlaps, CollisionBox->GetComponentLocation(), CollisionBox->GetComponentQuat(),
		VehicleTypes, CollisionBox->GetCollisionShape(5.0f), Params);
	return Overlaps.ContainsByPredicate(
		[](const FOverlapResult& Overlap) { return Cast<AVDSDestructibleVehicle>(Overlap.GetActor()) != nullptr; });
}

void AVDSDebrisPiece::RetireFromPhysics()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const FVector From = CollisionBox->GetComponentLocation();
	const double Reach = CollisionBox->Bounds.BoxExtent.Z + 30.0;
	FHitResult Hit;
	if (!World->LineTraceSingleByObjectType(Hit, From + FVector(0.0, 0.0, 10.0), From - FVector(0.0, 0.0, Reach),
		FCollisionObjectQueryParams(ECC_WorldStatic)))
	{
		Destroy(); // in the air, where it cannot be left hanging
		return;
	}
	GetWorldTimerManager().ClearTimer(ClearanceTimer);
	GetWorldTimerManager().ClearTimer(ListenTimer);
	CollisionBox->SetNotifyRigidBodyCollision(false);
	CollisionBox->SetSimulatePhysics(false);
	// Nothing may run into it: it can no longer be pushed out of the way.
	CollisionBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (UVDSInjurySubsystem* Injury = World->GetSubsystem<UVDSInjurySubsystem>())
	{
		Injury->UnregisterMover(CollisionBox);
	}
}

void UVDSDebrisSubsystem::Register(AVDSDebrisPiece* Piece)
{
	UWorld* World = GetWorld();
	if (!World || !Piece)
	{
		return;
	}
	Piece->Sequence = ++NextSequence;
	Pieces.Add(Piece);
	if (!World->GetTimerManager().IsTimerActive(SweepTimer))
	{
		World->GetTimerManager().SetTimer(SweepTimer, this, &UVDSDebrisSubsystem::Sweep, 0.25f, true);
	}
}

void UVDSDebrisSubsystem::Unregister(AVDSDebrisPiece* Piece)
{
	Pieces.RemoveSingleSwap(TWeakObjectPtr<AVDSDebrisPiece>(Piece));
}

void UVDSDebrisSubsystem::Sweep()
{
	UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	TArray<AVDSDebrisPiece*> Live;
	TArray<VDS::DebrisCandidate> Candidates;
	int32 StandingDrums = 0;
	for (int32 i = Pieces.Num() - 1; i >= 0; --i)
	{
		AVDSDebrisPiece* Piece = Pieces[i].Get();
		if (!Piece || !Piece->CollisionBox)
		{
			Pieces.RemoveAtSwap(i);
			continue;
		}
		if (!Piece->CollisionBox->IsSimulatingPhysics())
		{
			continue;
		}
		if (Piece->CollisionBox->GetPhysicsLinearVelocity().SizeSquared() > FMath::Square(100.0))
		{
			Piece->LastFastSeconds = Now;
		}
		// A drum standing by the road that nothing has hit is scenery, and must stay solid.
		if (Piece->bTimeFromFirstHit)
		{
			++StandingDrums;
			continue;
		}
		VDS::DebrisCandidate Candidate;
		Candidate.Sequence = Piece->Sequence;
		Candidate.bSmall = Piece->bIsShard;
		Candidate.bProtected = Now - Piece->LastFastSeconds <= 1.0;
		Live.Add(Piece);
		Candidates.Add(Candidate);
	}
	if (Pieces.Num() == 0)
	{
		World->GetTimerManager().ClearTimer(SweepTimer);
	}

	const int32 Limit = FMath::Max(0, MaxSimulating - StandingDrums);
	if (Candidates.Num() <= Limit)
	{
		return;
	}
	TArray<int32> Chosen;
	Chosen.SetNumUninitialized(Candidates.Num());
	TArray<bool> bChecked;
	bChecked.SetNumZeroed(Candidates.Num());
	// Only the pieces about to be stopped are asked whether a vehicle touches them, and the choice made again if one does.
	int32 NumChosen = 0;
	bool bAgain = true;
	while (bAgain)
	{
		bAgain = false;
		NumChosen = VDS::ChooseDebrisToStop(Candidates.GetData(), Candidates.Num(), Limit, Chosen.GetData());
		for (int32 k = 0; k < NumChosen; ++k)
		{
			const int32 Index = Chosen[k];
			if (!bChecked[Index])
			{
				bChecked[Index] = true;
				if (!Candidates[Index].bProtected && Live[Index]->IsTouchingVehicle())
				{
					Candidates[Index].bProtected = true;
					bAgain = true;
				}
			}
		}
	}
	for (int32 k = 0; k < NumChosen; ++k)
	{
		Live[Chosen[k]]->RetireFromPhysics();
	}
}

void AVDSDebrisPiece::InitialiseCylinderDebris(
	float RadiusCm,
	float WidthCm,
	const FLinearColor& PaintColour,
	float MassKg,
	const FVector& InitialVelocityCmPerSec,
	const FVector& AngularImpulseDegPerSec)
{
	BuildCylinderMesh(RadiusCm, WidthCm, PaintColour, 12);
	SetUpBody(FVector(RadiusCm, WidthCm * 0.5f, RadiusCm), MassKg, InitialVelocityCmPerSec, AngularImpulseDegPerSec);
	ListenForLanding(false, false, InitialVelocityCmPerSec.IsNearlyZero(1.0));
}

void AVDSDebrisPiece::ListenForLanding(bool bInWheel, bool bInSheetMetal, bool bAtRest)
{
	bLandsAsWheel = bInWheel;
	bSparksOnLanding = bInSheetMetal;
	LandingGate.Reset();
	CollisionBox->OnComponentHit.AddUniqueDynamic(this, &AVDSDebrisPiece::HandleLandingHit);
	CollisionBox->SetNotifyRigidBodyCollision(true);
	bTimeFromFirstHit = bAtRest;
	if (!bTimeFromFirstHit)
	{
		StartListenTimer();
	}
}

void AVDSDebrisPiece::StartListenTimer()
{
	// A pile of wreckage goes on touching for ever, and nobody hears that.
	GetWorldTimerManager().SetTimer(ListenTimer, this, &AVDSDebrisPiece::StopListeningForLanding, 12.0f, false);
}

void AVDSDebrisPiece::StopListeningForLanding()
{
	CollisionBox->SetNotifyRigidBodyCollision(false);
}

void AVDSDebrisPiece::HandleLandingHit(
	UPrimitiveComponent* /*HitComponent*/,
	AActor* /*OtherActor*/,
	UPrimitiveComponent* /*OtherComp*/,
	FVector NormalImpulse,
	const FHitResult& Hit)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	// kg cm/s over kg is cm/s.
	const float DeltaVMps = static_cast<float>(NormalImpulse.Size()) / FMath::Max(CollisionBox->GetMass(), 0.5f) * 0.01f;
	if (DeltaVMps <= 0.8f || !LandingGate.Accept(World->GetTimeSeconds(), DeltaVMps))
	{
		return;
	}
	if (bTimeFromFirstHit)
	{
		bTimeFromFirstHit = false;
		StartListenTimer();
	}
	if (UVDSCrashFXSubsystem* FX = World->GetSubsystem<UVDSCrashFXSubsystem>())
	{
		FX->PlayPartLanding(Hit.ImpactPoint, DeltaVMps, bLandsAsWheel);
		// Steel sparks by rubbing, at about 10 mph or more.
		const FVector Velocity = CollisionBox->GetPhysicsLinearVelocity();
		if (bSparksOnLanding && DeltaVMps > 3.0f && FVector::VectorPlaneProject(Velocity, Hit.ImpactNormal).Size() > 450.0)
		{
			FX->SpawnSparkBurst(Hit.ImpactPoint, Hit.ImpactNormal, Velocity, 3, 0.6f);
		}
	}
}

void AVDSDebrisPiece::BuildShardMesh(float RadiusCm, float HalfThicknessCm, const FLinearColor& Colour)
{
	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;

	auto AddFace = [&](TConstArrayView<FVector> Loop)
	{
		const FVector Normal = FVector::CrossProduct(Loop[2] - Loop[0], Loop[1] - Loop[0]).GetSafeNormal();
		const int32 Base = Verts.Num();
		for (const FVector& P : Loop)
		{
			Verts.Add(P);
			Normals.Add(Normal);
			UVs.Add(FVector2D(P.X, P.Y) * 0.05);
			Colors.Add(Colour);
			Tangents.Add(FProcMeshTangent(1, 0, 0));
		}
		for (int32 i = 1; i + 1 < Loop.Num(); ++i)
		{
			Tris.Add(Base); Tris.Add(Base + i); Tris.Add(Base + i + 1);
		}
	};

	// A thin splinter with three to five uneven corners.
	const int32 Corners = FMath::RandRange(3, 5);
	TArray<FVector> Top, Bottom;
	for (int32 i = 0; i < Corners; ++i)
	{
		const float Angle = -2.0f * PI * (i + FMath::FRandRange(-0.3f, 0.3f)) / Corners;
		const float R = RadiusCm * FMath::FRandRange(0.55f, 1.0f);
		Top.Add(FVector(FMath::Cos(Angle) * R, FMath::Sin(Angle) * R, HalfThicknessCm));
		Bottom.Insert(Top.Last() - FVector(0.0f, 0.0f, 2.0f * HalfThicknessCm), 0);
	}
	AddFace(Top);
	AddFace(Bottom);
	for (int32 i = 0; i < Corners; ++i)
	{
		const FVector& A = Top[i];
		const FVector& B = Top[(i + 1) % Corners];
		const FVector Down(0.0f, 0.0f, 2.0f * HalfThicknessCm);
		const FVector Edge[4] = { B, A, A - Down, B - Down };
		AddFace(Edge);
	}

	VisualMesh->ClearAllMeshSections();
	VisualMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false);
	ApplyDefaultMaterial();
}

void AVDSDebrisPiece::BuildCylinderMesh(float RadiusCm, float WidthCm, const FLinearColor& Colour, int32 Segments)
{
	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;

	const float HalfW = WidthCm * 0.5f;
	for (int32 i = 0; i < Segments; ++i)
	{
		const float A0 = (2.0f * PI * i) / Segments;
		const float A1 = (2.0f * PI * (i + 1)) / Segments;
		const float C0 = FMath::Cos(A0), S0 = FMath::Sin(A0);
		const float C1 = FMath::Cos(A1), S1 = FMath::Sin(A1);

		const FVector P0L(C0 * RadiusCm, -HalfW, S0 * RadiusCm);
		const FVector P0R(C0 * RadiusCm,  HalfW, S0 * RadiusCm);
		const FVector P1R(C1 * RadiusCm,  HalfW, S1 * RadiusCm);
		const FVector P1L(C1 * RadiusCm, -HalfW, S1 * RadiusCm);
		const FVector OutN((C0 + C1) * 0.5f, 0.0f, (S0 + S1) * 0.5f);

		const int32 Base = Verts.Num();
		Verts.Add(P0L); Verts.Add(P0R); Verts.Add(P1R); Verts.Add(P1L);
		for (int32 k = 0; k < 4; ++k) { Normals.Add(OutN); Colors.Add(Colour); UVs.Add(FVector2D::ZeroVector); Tangents.Add(FProcMeshTangent(1, 0, 0)); }
		Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
		Tris.Add(Base); Tris.Add(Base + 3); Tris.Add(Base + 2);

		// Side caps
		const int32 CapL = Verts.Num();
		Verts.Add(FVector(0, -HalfW, 0)); Verts.Add(P1L); Verts.Add(P0L);
		for (int32 k = 0; k < 3; ++k) { Normals.Add(FVector(0, -1, 0)); Colors.Add(Colour * 0.7f); UVs.Add(FVector2D::ZeroVector); Tangents.Add(FProcMeshTangent(1, 0, 0)); }
		Tris.Add(CapL); Tris.Add(CapL + 1); Tris.Add(CapL + 2);

		const int32 CapR = Verts.Num();
		Verts.Add(FVector(0, HalfW, 0)); Verts.Add(P0R); Verts.Add(P1R);
		for (int32 k = 0; k < 3; ++k) { Normals.Add(FVector(0, 1, 0)); Colors.Add(Colour * 0.7f); UVs.Add(FVector2D::ZeroVector); Tangents.Add(FProcMeshTangent(1, 0, 0)); }
		Tris.Add(CapR); Tris.Add(CapR + 1); Tris.Add(CapR + 2);
	}

	VisualMesh->ClearAllMeshSections();
	VisualMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false);
	ApplyDefaultMaterial();
}
