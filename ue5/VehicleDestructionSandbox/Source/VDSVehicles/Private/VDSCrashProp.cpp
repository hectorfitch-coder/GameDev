#include "VDSCrashProp.h"
#include "VDSSettledMeshComponent.h"
#include "VDSInjurySubsystem.h"
#include "VDSCrashFXSubsystem.h"
#include "VDSDebrisPiece.h"
#include "VDSDeformationComponent.h"
#include "VDSDestructibleVehicle.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "ProceduralMeshComponent.h"

FOnVDSDrumsSetOff AVDSCrashProp::OnDrumsSetOff;

AVDSCrashProp::AVDSCrashProp()
{
	PrimaryActorTick.bCanEverTick = false;

	CollisionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("CollisionBox"));
	CollisionBox->InitBoxExtent(FVector(100.0f, 100.0f, 60.0f));
	CollisionBox->SetCollisionProfileName(TEXT("BlockAll"));
	CollisionBox->SetSimulatePhysics(false);
	CollisionBox->SetMaxDepenetrationVelocity(NAME_None, AVDSDebrisPiece::MaxDepenetrationCmPerSec);
	SetRootComponent(CollisionBox);

	UVDSSettledMeshComponent* Settled = CreateDefaultSubobject<UVDSSettledMeshComponent>(TEXT("VisualMesh"));
	Settled->SetSettled(true); // it never changes shape once built
	VisualMesh = Settled;
	VisualMesh->SetupAttachment(CollisionBox);
	VisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	VisualMesh->bUseAsyncCooking = false;
}

void AVDSCrashProp::BeginPlay()
{
	Super::BeginPlay();
	CollisionBox->SetPhysMaterialOverride(AVDSDebrisPiece::GetCrashMaterial(AVDSDebrisPiece::ESurface::Debris));
	if (UVDSInjurySubsystem* Injury = GetWorld()->GetSubsystem<UVDSInjurySubsystem>())
	{
		Injury->RegisterMover(CollisionBox, nullptr);
	}
	CollisionBox->OnComponentHit.AddDynamic(this, &AVDSCrashProp::HandlePropHit);
	if (!bInitialised)
	{
		InitialiseProp(PropType);
	}
}

void AVDSCrashProp::ApplyDefaultMaterial()
{
	if (!VisualMesh)
	{
		return;
	}
	auto LoadMat = [](const TCHAR* Path) -> UMaterialInterface*
	{
		static TMap<FString, TWeakObjectPtr<UMaterialInterface>> MatCache;
		const FString Key(Path);
		if (TWeakObjectPtr<UMaterialInterface>* Found = MatCache.Find(Key))
		{
			if (Found->IsValid())
			{
				return Found->Get();
			}
		}
		UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, Path);
		if (!Mat)
		{
			Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
		}
		if (!Mat)
		{
			Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial"));
		}
		if (Mat)
		{
			MatCache.Add(Key, Mat);
		}
		return Mat;
	};

	if (bIsBreakablePole)
	{
		VisualMesh->SetMaterial(0, LoadMat(TEXT("/Game/Materials/M_VDS_Steel.M_VDS_Steel")));
		if (VisualMesh->GetNumSections() > 1)
		{
			VisualMesh->SetMaterial(1, LoadMat(TEXT("/Game/Materials/M_VDS_Emissive.M_VDS_Emissive")));
		}
	}
	else if (PropType == EVDSCrashPropType::LaunchRamp)
	{
		VisualMesh->SetMaterial(0, LoadMat(TEXT("/Game/Materials/M_VDS_Steel.M_VDS_Steel")));
		if (VisualMesh->GetNumSections() > 1)
		{
			VisualMesh->SetMaterial(1, LoadMat(TEXT("/Game/Materials/M_VDS_VertexColorPBR.M_VDS_VertexColorPBR")));
		}
	}
	else if (PropType == EVDSCrashPropType::ConcreteBlockade)
	{
		VisualMesh->SetMaterial(0, LoadMat(TEXT("/Game/Materials/M_VDS_Concrete.M_VDS_Concrete")));
		if (VisualMesh->GetNumSections() > 1)
		{
			VisualMesh->SetMaterial(1, LoadMat(TEXT("/Game/Materials/M_VDS_VertexColorPBR.M_VDS_VertexColorPBR")));
		}
	}
	else
	{
		VisualMesh->SetMaterial(0, LoadMat(TEXT("/Game/Materials/M_VDS_VertexColorPBR.M_VDS_VertexColorPBR")));
	}
}

void AVDSCrashProp::InitialiseProp(EVDSCrashPropType InType)
{
	PropType = InType;
	bInitialised = true;
	bDetonated = false;

	if (InType == EVDSCrashPropType::LaunchRamp)
	{
		// Solid wedge: a car body that meets loose triangles can catch on an edge and stop dead. The wheels are traces, so only
		// scraping bodywork feels the surface; keep that slippery so the nose slides up the slope.
		CollisionBox->SetSimulatePhysics(false);
		CollisionBox->SetNotifyRigidBodyCollision(false);
		CollisionBox->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		VisualMesh->bUseComplexAsSimpleCollision = false;
		VisualMesh->SetCollisionProfileName(TEXT("BlockAll"));
		VisualMesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		BuildLaunchRampMesh();
		UPhysicalMaterial* Slippery = NewObject<UPhysicalMaterial>(this);
		Slippery->Friction = 0.02f;
		Slippery->StaticFriction = 0.02f;
		Slippery->Restitution = 0.0f;
		Slippery->bOverrideFrictionCombineMode = true;
		Slippery->FrictionCombineMode = EFrictionCombineMode::Min;
		VisualMesh->SetPhysMaterialOverride(Slippery);
		VisualMesh->ComponentTags.AddUnique(TEXT("SUVNoCage")); // the soft SUV rides up it instead of crushing its nose on the slope
	}
	else if (InType == EVDSCrashPropType::ConcreteBlockade)
	{
		VisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		CollisionBox->SetBoxExtent(FVector(60.0f, 210.0f, 55.0f), true);
		CollisionBox->SetCollisionProfileName(TEXT("PhysicsActor"));
		CollisionBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		CollisionBox->SetSimulatePhysics(true);
		CollisionBox->SetEnableGravity(true);
		CollisionBox->SetNotifyRigidBodyCollision(false);
		CollisionBox->SetLinearDamping(0.35f);
		CollisionBox->SetAngularDamping(0.85f);
		CollisionBox->SetMassOverrideInKg(NAME_None, 3200.0f, true);
		BuildConcreteBlockadeMesh();
	}
	else // HazardDrumCluster
	{
		VisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		CollisionBox->SetBoxExtent(FVector(95.0f, 95.0f, 55.0f), true);
		CollisionBox->SetCollisionProfileName(TEXT("PhysicsActor"));
		CollisionBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		CollisionBox->SetSimulatePhysics(true);
		CollisionBox->SetEnableGravity(true);
		CollisionBox->SetNotifyRigidBodyCollision(true);
		CollisionBox->SetLinearDamping(0.25f);
		CollisionBox->SetAngularDamping(0.65f);
		CollisionBox->SetMassOverrideInKg(NAME_None, 460.0f, true);
		BuildHazardDrumClusterMesh();
	}

	ApplyDefaultMaterial();
}

void AVDSCrashProp::InitialiseBreakablePole()
{
	bIsBreakablePole = true;
	bPoleSnapped = false;
	bInitialised = true;
	bDetonated = false;

	VisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	CollisionBox->SetBoxExtent(FVector(16.0f, 16.0f, 360.0f), true);
	CollisionBox->SetCollisionProfileName(TEXT("BlockAll"));
	CollisionBox->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	CollisionBox->SetSimulatePhysics(false);
	CollisionBox->SetEnableGravity(true);
	CollisionBox->SetNotifyRigidBodyCollision(true);
	CollisionBox->SetLinearDamping(0.22f);
	CollisionBox->SetAngularDamping(0.45f);
	BuildBreakableLightPoleMesh();
	ApplyDefaultMaterial();
}

void AVDSCrashProp::BuildBreakableLightPoleMesh()
{
	// Tall 720 cm steel highway lamp-post with horizontal overhead arm & glowing lamp head.
	TArray<FVector> V0, V1; TArray<int32> T0, T1; TArray<FVector> N0, N1;
	TArray<FVector2D> UV0, UV1; TArray<FLinearColor> C0, C1; TArray<FProcMeshTangent> Tan0, Tan1;

	auto AddBox = [&](bool bLamp, const FVector& Center, const FVector& Half, const FLinearColor& Col)
	{
		auto& Verts = bLamp ? V1 : V0; auto& Tris = bLamp ? T1 : T0; auto& Normals = bLamp ? N1 : N0;
		auto& UVs = bLamp ? UV1 : UV0; auto& Colors = bLamp ? C1 : C0; auto& Tangents = bLamp ? Tan1 : Tan0;
		auto AddQuad = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& N)
		{
			const int32 Base = Verts.Num();
			Verts.Add(Center + A); Verts.Add(Center + B); Verts.Add(Center + C); Verts.Add(Center + D);
			for (int32 i = 0; i < 4; ++i)
			{
				Normals.Add(N);
				Colors.Add(Col);
				UVs.Add(FVector2D((i == 1 || i == 2) ? 1.0f : 0.0f, (i >= 2) ? 1.0f : 0.0f));
				Tangents.Add(FProcMeshTangent(1, 0, 0));
			}
			Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
			Tris.Add(Base); Tris.Add(Base + 3); Tris.Add(Base + 2);
		};
		AddQuad({ Half.X,-Half.Y,-Half.Z }, { Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y, Half.Z }, { Half.X,-Half.Y, Half.Z }, { 1, 0, 0 });
		AddQuad({-Half.X, Half.Y,-Half.Z }, {-Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y, Half.Z }, {-Half.X, Half.Y, Half.Z }, {-1, 0, 0 });
		AddQuad({-Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y, Half.Z }, {-Half.X, Half.Y, Half.Z }, { 0, 1, 0 });
		AddQuad({ Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y, Half.Z }, { Half.X,-Half.Y, Half.Z }, { 0,-1, 0 });
		AddQuad({-Half.X,-Half.Y, Half.Z }, { Half.X,-Half.Y, Half.Z }, { Half.X, Half.Y, Half.Z }, {-Half.X, Half.Y, Half.Z }, { 0, 0, 1 });
		AddQuad({-Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y,-Half.Z }, { Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y,-Half.Z }, { 0, 0,-1 });
	};

	const FLinearColor SteelCol(0.45f, 0.48f, 0.52f);
	const FLinearColor LampCol(1.0f, 0.90f, 0.65f);
	// Vertical shaft + base flange + overhead cantilevered arm pointing along +Y (towards road centre).
	AddBox(false, FVector(0.0f, 0.0f, -345.0f), FVector(28.0f, 28.0f, 15.0f), SteelCol);
	AddBox(false, FVector(0.0f, 0.0f, 0.0f), FVector(12.0f, 12.0f, 360.0f), SteelCol);
	AddBox(false, FVector(0.0f, 95.0f, 350.0f), FVector(9.0f, 105.0f, 9.0f), SteelCol);
	AddBox(true,  FVector(0.0f, 185.0f, 336.0f), FVector(22.0f, 34.0f, 6.0f), LampCol);

	VisualMesh->ClearAllMeshSections();
	VisualMesh->CreateMeshSection_LinearColor(0, V0, T0, N0, UV0, C0, Tan0, false);
	VisualMesh->CreateMeshSection_LinearColor(1, V1, T1, N1, UV1, C1, Tan1, false);
}

void AVDSCrashProp::BuildLaunchRampMesh()
{
	// 740 cm long x 440 cm wide x 165 cm high angled steel ramp.
	const float HX = 370.0f;
	const float HY = 220.0f;
	const float H = 165.0f;

	// Section 0: Steel frame/dark deck stripes. Section 1: Yellow hazard stripes & wedges.
	TArray<FVector> V0, V1; TArray<int32> T0, T1; TArray<FVector> N0, N1;
	TArray<FVector2D> UV0, UV1; TArray<FLinearColor> C0, C1; TArray<FProcMeshTangent> Tan0, Tan1;

	auto AddQuad = [&](bool bYellow, const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FLinearColor& Col)
	{
		auto& Verts = bYellow ? V1 : V0; auto& Tris = bYellow ? T1 : T0; auto& Normals = bYellow ? N1 : N0;
		auto& UVs = bYellow ? UV1 : UV0; auto& Colors = bYellow ? C1 : C0; auto& Tangents = bYellow ? Tan1 : Tan0;
		const FVector N = FVector::CrossProduct(C - A, B - A).GetSafeNormal();
		const int32 Base = Verts.Num();
		Verts.Add(A); Verts.Add(B); Verts.Add(C); Verts.Add(D);
		UVs.Add(FVector2D(0.0f, 0.0f));
		UVs.Add(FVector2D((B - A).Size() * 0.004f, 0.0f));
		UVs.Add(FVector2D((B - A).Size() * 0.004f, (D - A).Size() * 0.004f));
		UVs.Add(FVector2D(0.0f, (D - A).Size() * 0.004f));
		for (int32 i = 0; i < 4; ++i)
		{
			Normals.Add(N);
			Colors.Add(Col);
			Tangents.Add(FProcMeshTangent((B - A).GetSafeNormal(), false));
		}
		Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
		Tris.Add(Base); Tris.Add(Base + 3); Tris.Add(Base + 2);
	};

	auto AddTri = [&](bool bYellow, const FVector& A, const FVector& B, const FVector& C, const FLinearColor& Col)
	{
		auto& Verts = bYellow ? V1 : V0; auto& Tris = bYellow ? T1 : T0; auto& Normals = bYellow ? N1 : N0;
		auto& UVs = bYellow ? UV1 : UV0; auto& Colors = bYellow ? C1 : C0; auto& Tangents = bYellow ? Tan1 : Tan0;
		const FVector N = FVector::CrossProduct(C - A, B - A).GetSafeNormal();
		const int32 Base = Verts.Num();
		Verts.Add(A); Verts.Add(B); Verts.Add(C);
		UVs.Add(FVector2D(A.X * 0.004f, A.Z * 0.004f));
		UVs.Add(FVector2D(B.X * 0.004f, B.Z * 0.004f));
		UVs.Add(FVector2D(C.X * 0.004f, C.Z * 0.004f));
		for (int32 i = 0; i < 3; ++i)
		{
			Normals.Add(N);
			Colors.Add(Col);
			Tangents.Add(FProcMeshTangent(1, 0, 0));
		}
		Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
	};

	const FVector FL(-HX, -HY, 0.0f);
	const FVector FR(-HX,  HY, 0.0f);
	const FVector BL( HX, -HY, 0.0f);
	const FVector BR( HX,  HY, 0.0f);
	const FVector TL( HX, -HY, H);
	const FVector TR( HX,  HY, H);

	const FLinearColor MutedAmber(0.62f, 0.36f, 0.06f);
	const FLinearColor DarkCharcoal(0.08f, 0.085f, 0.095f);
	const FLinearColor WeatheredSteel(0.18f, 0.19f, 0.21f);
	const FLinearColor DeckDark(0.13f, 0.135f, 0.15f);

	// Continuous dark weathered industrial steel deck (no bright cartoon stripes).
	AddQuad(false, FL, TL, TR, FR, DeckDark);

	// Back wall, base, and dark weathered steel side wedges.
	AddQuad(false, BL, BR, TR, TL, DarkCharcoal);
	AddQuad(false, FL, FR, BR, BL, WeatheredSteel);
	AddTri(false, FL, BL, TL, WeatheredSteel);
	AddTri(false, FR, TR, BR, WeatheredSteel);

	// Subtle muted dark-amber / charcoal hazard edge trim along outer ramp borders & launch lip.
	const float EdgeW = 24.0f;
	const int32 HazardSegs = 6;
	for (int32 s = 0; s < HazardSegs; ++s)
	{
		const float T0f = static_cast<float>(s) / HazardSegs;
		const float T1f = static_cast<float>(s + 1) / HazardSegs;
		const FLinearColor TrimCol = (s % 2 == 0) ? MutedAmber : DarkCharcoal;

		const FVector LA = FMath::Lerp(FL, TL, T0f) + FVector(0.0f, 0.0f, 1.8f);
		const FVector LD = FMath::Lerp(FL, TL, T1f) + FVector(0.0f, 0.0f, 1.8f);
		AddQuad(true, LA, LD, LD + FVector(0.0f, EdgeW, 0.0f), LA + FVector(0.0f, EdgeW, 0.0f), TrimCol);

		const FVector RA = FMath::Lerp(FR, TR, T0f) + FVector(0.0f, 0.0f, 1.8f);
		const FVector RD = FMath::Lerp(FR, TR, T1f) + FVector(0.0f, 0.0f, 1.8f);
		AddQuad(true, RA + FVector(0.0f, -EdgeW, 0.0f), RD + FVector(0.0f, -EdgeW, 0.0f), RD, RA, TrimCol);
	}
	// Muted amber launch-lip warning strip across the top crest.
	const FVector LipL = FMath::Lerp(FL, TL, 0.94f) + FVector(0.0f, EdgeW, 2.0f);
	const FVector LipR = FMath::Lerp(FR, TR, 0.94f) + FVector(0.0f, -EdgeW, 2.0f);
	AddQuad(true, LipL, TL + FVector(0.0f, EdgeW, 2.0f), TR + FVector(0.0f, -EdgeW, 2.0f), LipR, MutedAmber);

	VisualMesh->ClearAllMeshSections();
	VisualMesh->SetCollisionConvexMeshes({ { FL, FR, BL, BR, TL, TR } });
	VisualMesh->CreateMeshSection_LinearColor(0, V0, T0, N0, UV0, C0, Tan0, false);
	VisualMesh->CreateMeshSection_LinearColor(1, V1, T1, N1, UV1, C1, Tan1, false);
}

void AVDSCrashProp::BuildConcreteBlockadeMesh()
{
	// 120 cm x 420 cm x 110 cm heavy concrete barrier with yellow/black hazard top cap.
	// Section 0: Concrete main block. Section 1: Yellow hazard top cap.
	TArray<FVector> V0, V1; TArray<int32> T0, T1; TArray<FVector> N0, N1;
	TArray<FVector2D> UV0, UV1; TArray<FLinearColor> C0, C1; TArray<FProcMeshTangent> Tan0, Tan1;

	auto AddBox = [&](bool bCap, const FVector& Center, const FVector& Half, const FLinearColor& Col)
	{
		auto& Verts = bCap ? V1 : V0; auto& Tris = bCap ? T1 : T0; auto& Normals = bCap ? N1 : N0;
		auto& UVs = bCap ? UV1 : UV0; auto& Colors = bCap ? C1 : C0; auto& Tangents = bCap ? Tan1 : Tan0;
		auto AddQuad = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& N)
		{
			const int32 Base = Verts.Num();
			Verts.Add(Center + A); Verts.Add(Center + B); Verts.Add(Center + C); Verts.Add(Center + D);
			for (int32 i = 0; i < 4; ++i)
			{
				const FVector P = Verts[Base + i];
				const FVector2D UV = (FMath::Abs(N.Z) > 0.5f)
					? FVector2D(P.X * 0.004f, P.Y * 0.004f)
					: (FMath::Abs(N.X) > 0.5f ? FVector2D(P.Y * 0.004f, P.Z * 0.004f) : FVector2D(P.X * 0.004f, P.Z * 0.004f));
				Normals.Add(N);
				Colors.Add(Col);
				UVs.Add(UV);
				Tangents.Add(FProcMeshTangent(1, 0, 0));
			}
			Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
			Tris.Add(Base); Tris.Add(Base + 3); Tris.Add(Base + 2);
		};
		AddQuad({ Half.X,-Half.Y,-Half.Z }, { Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y, Half.Z }, { Half.X,-Half.Y, Half.Z }, { 1, 0, 0 });
		AddQuad({-Half.X, Half.Y,-Half.Z }, {-Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y, Half.Z }, {-Half.X, Half.Y, Half.Z }, {-1, 0, 0 });
		AddQuad({-Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y, Half.Z }, {-Half.X, Half.Y, Half.Z }, { 0, 1, 0 });
		AddQuad({ Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y, Half.Z }, { Half.X,-Half.Y, Half.Z }, { 0,-1, 0 });
		AddQuad({-Half.X,-Half.Y, Half.Z }, { Half.X,-Half.Y, Half.Z }, { Half.X, Half.Y, Half.Z }, {-Half.X, Half.Y, Half.Z }, { 0, 0, 1 });
		AddQuad({-Half.X, Half.Y,-Half.Z }, { Half.X, Half.Y,-Half.Z }, { Half.X,-Half.Y,-Half.Z }, {-Half.X,-Half.Y,-Half.Z }, { 0, 0,-1 });
	};

	// Darker weathered urban concrete body with alternating muted dark-amber / charcoal hazard cap strips.
	AddBox(false, FVector(0.0f, 0.0f, -8.0f), FVector(60.0f, 210.0f, 47.0f), FLinearColor(0.36f, 0.37f, 0.36f));
	const int32 CapSegs = 6;
	const float SegLenY = 412.0f / CapSegs;
	for (int32 s = 0; s < CapSegs; ++s)
	{
		const float Cy = -206.0f + (s + 0.5f) * SegLenY;
		const FLinearColor CapCol = (s % 2 == 0)
			? FLinearColor(0.58f, 0.34f, 0.06f)
			: FLinearColor(0.08f, 0.085f, 0.095f);
		AddBox(true, FVector(0.0f, Cy, 47.0f), FVector(46.0f, SegLenY * 0.5f, 8.0f), CapCol);
	}

	VisualMesh->ClearAllMeshSections();
	VisualMesh->CreateMeshSection_LinearColor(0, V0, T0, N0, UV0, C0, Tan0, false);
	VisualMesh->CreateMeshSection_LinearColor(1, V1, T1, N1, UV1, C1, Tan1, false);
}

void AVDSCrashProp::BuildHazardDrumClusterMesh()
{
	// Cluster of 4 pressurised bright orange/amber industrial hazard drums.
	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;

	const FVector Offsets[4] = {
		FVector(-46.0f, -46.0f, 0.0f),
		FVector( 46.0f, -46.0f, 0.0f),
		FVector(-46.0f,  46.0f, 0.0f),
		FVector( 46.0f,  46.0f, 0.0f)
	};

	const int32 Segs = 12;
	const float R = 36.0f;
	const float HalfH = 52.0f;
	const FLinearColor DrumOrange(0.96f, 0.30f, 0.04f);
	const FLinearColor BandYellow(0.98f, 0.84f, 0.14f);

	for (int32 d = 0; d < 4; ++d)
	{
		const FVector C = Offsets[d];
		for (int32 i = 0; i < Segs; ++i)
		{
			const float A0 = (2.0f * PI * i) / Segs;
			const float A1 = (2.0f * PI * (i + 1)) / Segs;
			const float C0 = FMath::Cos(A0), S0 = FMath::Sin(A0);
			const float C1 = FMath::Cos(A1), S1 = FMath::Sin(A1);

			const FVector P0B = C + FVector(C0 * R, S0 * R, -HalfH);
			const FVector P1B = C + FVector(C1 * R, S1 * R, -HalfH);
			const FVector P1T = C + FVector(C1 * R, S1 * R,  HalfH);
			const FVector P0T = C + FVector(C0 * R, S0 * R,  HalfH);
			const FVector N((C0 + C1) * 0.5f, (S0 + S1) * 0.5f, 0.0f);
			const FLinearColor Col = (i % 3 == 0) ? BandYellow : DrumOrange;

			const int32 Base = Verts.Num();
			Verts.Add(P0B); Verts.Add(P1B); Verts.Add(P1T); Verts.Add(P0T);
			UVs.Add(FVector2D(static_cast<float>(i) / Segs, 0.0f));
			UVs.Add(FVector2D(static_cast<float>(i + 1) / Segs, 0.0f));
			UVs.Add(FVector2D(static_cast<float>(i + 1) / Segs, 1.0f));
			UVs.Add(FVector2D(static_cast<float>(i) / Segs, 1.0f));
			for (int32 k = 0; k < 4; ++k)
			{
				Normals.Add(N);
				Colors.Add(Col);
				Tangents.Add(FProcMeshTangent(0, 0, 1));
			}
			Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
			Tris.Add(Base); Tris.Add(Base + 3); Tris.Add(Base + 2);

			// Top cap
			const int32 Cap = Verts.Num();
			Verts.Add(C + FVector(0, 0, HalfH));
			Verts.Add(P0T);
			Verts.Add(P1T);
			for (int32 k = 0; k < 3; ++k)
			{
				Normals.Add(FVector::UpVector);
				Colors.Add(DrumOrange);
				UVs.Add(FVector2D(0.5f, 0.5f));
				Tangents.Add(FProcMeshTangent(1, 0, 0));
			}
			Tris.Add(Cap); Tris.Add(Cap + 2); Tris.Add(Cap + 1);
		}
	}

	VisualMesh->ClearAllMeshSections();
	VisualMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false);
}

void AVDSCrashProp::HandlePropHit(
	UPrimitiveComponent* /*HitComponent*/,
	AActor* OtherActor,
	UPrimitiveComponent* /*OtherComp*/,
	FVector NormalImpulse,
	const FHitResult& Hit)
{
	const float ImpulseNs = static_cast<float>(NormalImpulse.Size() * 0.01);
	if (bIsBreakablePole && !bPoleSnapped && ImpulseNs > 600.0f)
	{
		bPoleSnapped = true;
		CollisionBox->SetCollisionProfileName(TEXT("PhysicsActor"));
		CollisionBox->SetSimulatePhysics(true);
		CollisionBox->SetMassOverrideInKg(NAME_None, 240.0f, true);
		const FVector KickDir = NormalImpulse.GetSafeNormal();
		CollisionBox->AddImpulseAtLocation(KickDir * 520.0f + FVector(0.0f, 0.0f, 180.0f), Hit.ImpactPoint);
		if (UWorld* World = GetWorld())
		{
			if (UVDSCrashFXSubsystem* FX = World->GetSubsystem<UVDSCrashFXSubsystem>())
			{
				FX->SpawnSparkBurst(Hit.ImpactPoint, Hit.ImpactNormal, KickDir * 400.0f, 18, 0.9f);
				FX->PlayCrashSound(Hit.ImpactPoint, 5.5f);
			}
		}
		return;
	}
	if (PropType == EVDSCrashPropType::HazardDrumCluster && !bDetonated && ImpulseNs > 950.0f)
	{
		OnDrumsSetOff.Broadcast(GetWorld(), OtherActor);
		TriggerHazardShockwave();
	}
}

void AVDSCrashProp::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UVDSInjurySubsystem* Injury = GetWorld()->GetSubsystem<UVDSInjurySubsystem>())
	{
		Injury->UnregisterMover(CollisionBox);
	}
	Super::EndPlay(EndPlayReason);
}

void AVDSCrashProp::ApplyShockwave(UWorld* World, const FVector& MyLoc, const AActor* Exclude)
{
	if (!World) return;
	constexpr float ShockRadiusCm = 1600.0f;

	if (UVDSCrashFXSubsystem* FX = World->GetSubsystem<UVDSCrashFXSubsystem>())
	{
		FX->PlayShockwaveSound(MyLoc);
		FX->SpawnSparkBurst(MyLoc + FVector(0.0f, 0.0f, 40.0f), FVector::UpVector, FVector::ZeroVector, 40, 1.45f);
		for (int32 p = 0; p < 10; ++p)
		{
			const FVector Jitter(FMath::FRandRange(-90.0f, 90.0f), FMath::FRandRange(-90.0f, 90.0f), FMath::FRandRange(20.0f, 95.0f));
			const FVector Vel(FMath::FRandRange(-280.0f, 280.0f), FMath::FRandRange(-280.0f, 280.0f), FMath::FRandRange(180.0f, 420.0f));
			const FLinearColor SmokeTint = (p % 3 == 0)
				? FLinearColor(0.95f, 0.48f, 0.14f, 0.78f)
				: FLinearColor(0.18f, 0.18f, 0.20f, 0.80f);
			FX->SpawnSmokePuff(MyLoc + Jitter, Vel, SmokeTint, 65.0f, 340.0f, FMath::FRandRange(1.6f, 2.8f));
		}
	}

	if (UVDSInjurySubsystem* Injury = World->GetSubsystem<UVDSInjurySubsystem>())
	{
		Injury->ApplyShockwave(MyLoc, ShockRadiusCm, 1350.0f);
	}

	// The blast shoves nearby vehicles outwards and crumples them. It lifts them about 30 cm at most, and heavy ones less.
	for (TActorIterator<AVDSDestructibleVehicle> It(World); It; ++It)
	{
		AVDSDestructibleVehicle* Veh = *It;
		if (!Veh || Veh == Exclude || !Veh->ChassisBox) continue;
		const FVector VehLoc = Veh->GetActorLocation();
		const float Dist = FVector::Dist(VehLoc, MyLoc);
		if (Dist < ShockRadiusCm)
		{
			const float Falloff = 1.0f - (Dist / ShockRadiusCm);
			const FVector RadialDir = ((VehLoc - MyLoc).GetSafeNormal() + FVector(0.0f, 0.0f, 0.18f)).GetSafeNormal();
			Veh->bYieldedToPhysics = true;
			if (!Veh->bStagingFrozen && Veh->ChassisBox->IsSimulatingPhysics())
			{
				const float MassScale = FMath::Clamp(FMath::Sqrt(1450.0f / FMath::Max(Veh->ChassisBox->GetMass(), 1.0f)), 0.3f, 1.0f);
				Veh->ChassisBox->AddImpulse(RadialDir * (1350.0f * Falloff * MassScale), NAME_None, true);
				Veh->ChassisBox->AddAngularImpulseInDegrees(
					FVector(FMath::FRandRange(-60.0f, 60.0f), FMath::FRandRange(-50.0f, 50.0f), FMath::FRandRange(-140.0f, 140.0f)) * (Falloff * MassScale),
					NAME_None,
					true);
			}
			Veh->ApplyBlastDamage(MyLoc, ShockRadiusCm, RadialDir * (420000.0f * Falloff));
		}
	}

	// Scatter nearby debris too.
	for (TActorIterator<AVDSDebrisPiece> It(World); It; ++It)
	{
		AVDSDebrisPiece* Piece = *It;
		if (!Piece || !Piece->CollisionBox || !Piece->CollisionBox->IsSimulatingPhysics()) continue;
		const float Dist = FVector::Dist(Piece->GetActorLocation(), MyLoc);
		if (Dist < ShockRadiusCm)
		{
			const float Falloff = 1.0f - (Dist / ShockRadiusCm);
			const FVector Dir = ((Piece->GetActorLocation() - MyLoc).GetSafeNormal() + FVector(0.0f, 0.0f, 0.3f)).GetSafeNormal();
			Piece->CollisionBox->AddImpulse(Dir * (1100.0f * Falloff), NAME_None, true);
		}
	}
}

void AVDSCrashProp::TriggerHazardShockwave()
{
	UWorld* World = GetWorld();
	if (!World) return;
	bDetonated = true;

	const FVector MyLoc = GetActorLocation();
	ApplyShockwave(World, MyLoc);

	// Spawn 8 tumbling drum/metal shards.
	for (int32 i = 0; i < 8; ++i)
	{
		const FVector Jitter(FMath::FRandRange(-80.0f, 80.0f), FMath::FRandRange(-80.0f, 80.0f), FMath::FRandRange(20.0f, 90.0f));
		const FVector Vel(FMath::FRandRange(-900.0f, 900.0f), FMath::FRandRange(-900.0f, 900.0f), FMath::FRandRange(200.0f, 600.0f));
		const FVector Ang(FMath::FRandRange(-420.0f, 420.0f), FMath::FRandRange(-420.0f, 420.0f), FMath::FRandRange(-420.0f, 420.0f));
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (AVDSDebrisPiece* Piece = World->SpawnActor<AVDSDebrisPiece>(MyLoc + Jitter, FRotator(FMath::FRandRange(0.0f, 180.0f), FMath::FRandRange(0.0f, 180.0f), 0.0f), Params))
		{
			if (i < 4)
			{
				Piece->InitialiseCylinderDebris(28.0f, 70.0f, FLinearColor(0.96f, 0.30f, 0.04f), 26.0f, Vel, Ang);
			}
			else
			{
				Piece->InitialiseShard(26.0f, FLinearColor(0.98f, 0.72f, 0.14f), 8.0f, Vel, Ang);
			}
			OnDebrisSpawned.Broadcast(Piece);
		}
	}

	Destroy();
}
