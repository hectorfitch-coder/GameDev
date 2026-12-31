#include "VDSDebrisPiece.h"
#include "VDSInjurySubsystem.h"
#include "Engine/World.h"
#include "Components/BoxComponent.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

AVDSDebrisPiece::AVDSDebrisPiece()
{
	PrimaryActorTick.bCanEverTick = false;

	CollisionBox = CreateDefaultSubobject<UBoxComponent>(TEXT("CollisionBox"));
	CollisionBox->InitBoxExtent(FVector(25.0f, 25.0f, 12.0f));
	CollisionBox->SetCollisionProfileName(TEXT("PhysicsActor"));
	CollisionBox->SetGenerateOverlapEvents(false);
	CollisionBox->SetSimulatePhysics(true);
	CollisionBox->SetEnableGravity(true);
	CollisionBox->SetLinearDamping(0.25f);
	CollisionBox->SetAngularDamping(0.45f);
	SetRootComponent(CollisionBox);

	VisualMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("VisualMesh"));
	VisualMesh->SetupAttachment(CollisionBox);
	VisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	VisualMesh->bUseAsyncCooking = false;
	ApplyDefaultMaterial();
}

void AVDSDebrisPiece::BeginPlay()
{
	Super::BeginPlay();
	if (UVDSInjurySubsystem* Injury = GetWorld()->GetSubsystem<UVDSInjurySubsystem>())
	{
		Injury->RegisterMover(CollisionBox, nullptr);
	}
}

void AVDSDebrisPiece::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UVDSInjurySubsystem* Injury = GetWorld()->GetSubsystem<UVDSInjurySubsystem>())
	{
		Injury->UnregisterMover(CollisionBox);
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

void AVDSDebrisPiece::InitialiseDebris(
	const FVector& HalfExtentsCm,
	const FLinearColor& PaintColour,
	float MassKg,
	const FVector& InitialVelocityCmPerSec,
	const FVector& AngularImpulseDegPerSec)
{
	CollisionBox->SetBoxExtent(HalfExtentsCm, true);
	CollisionBox->SetMassOverrideInKg(NAME_None, FMath::Max(0.5f, MassKg), true);
	BuildBoxMesh(HalfExtentsCm, PaintColour);
	CollisionBox->SetPhysicsLinearVelocity(InitialVelocityCmPerSec);
	CollisionBox->SetPhysicsAngularVelocityInDegrees(AngularImpulseDegPerSec);
}

void AVDSDebrisPiece::InitialiseCylinderDebris(
	float RadiusCm,
	float WidthCm,
	const FLinearColor& PaintColour,
	float MassKg,
	const FVector& InitialVelocityCmPerSec,
	const FVector& AngularImpulseDegPerSec)
{
	CollisionBox->SetBoxExtent(FVector(RadiusCm, WidthCm * 0.5f, RadiusCm), true);
	CollisionBox->SetMassOverrideInKg(NAME_None, FMath::Max(1.0f, MassKg), true);
	BuildCylinderMesh(RadiusCm, WidthCm, PaintColour, 12);
	CollisionBox->SetPhysicsLinearVelocity(InitialVelocityCmPerSec);
	CollisionBox->SetPhysicsAngularVelocityInDegrees(AngularImpulseDegPerSec);
}

void AVDSDebrisPiece::BuildBoxMesh(const FVector& H, const FLinearColor& Colour)
{
	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;

	auto AddQuad = [&](const FVector& A, const FVector& B, const FVector& C, const FVector& D, const FVector& N)
	{
		const int32 Base = Verts.Num();
		Verts.Add(A); Verts.Add(B); Verts.Add(C); Verts.Add(D);
		for (int32 i = 0; i < 4; ++i)
		{
			Normals.Add(N);
			Colors.Add(Colour);
			Tangents.Add(FProcMeshTangent(1, 0, 0));
		}
		UVs.Add(FVector2D(0, 0)); UVs.Add(FVector2D(1, 0)); UVs.Add(FVector2D(1, 1)); UVs.Add(FVector2D(0, 1));
		Tris.Add(Base + 0); Tris.Add(Base + 1); Tris.Add(Base + 2);
		Tris.Add(Base + 0); Tris.Add(Base + 2); Tris.Add(Base + 3);
	};

	AddQuad({ H.X,-H.Y,-H.Z }, { H.X, H.Y,-H.Z }, { H.X, H.Y, H.Z }, { H.X,-H.Y, H.Z }, { 1, 0, 0 });
	AddQuad({-H.X, H.Y,-H.Z }, {-H.X,-H.Y,-H.Z }, {-H.X,-H.Y, H.Z }, {-H.X, H.Y, H.Z }, {-1, 0, 0 });
	AddQuad({-H.X, H.Y,-H.Z }, { H.X, H.Y,-H.Z }, { H.X, H.Y, H.Z }, {-H.X, H.Y, H.Z }, { 0, 1, 0 });
	AddQuad({ H.X,-H.Y,-H.Z }, {-H.X,-H.Y,-H.Z }, {-H.X,-H.Y, H.Z }, { H.X,-H.Y, H.Z }, { 0,-1, 0 });
	AddQuad({-H.X,-H.Y, H.Z }, { H.X,-H.Y, H.Z }, { H.X, H.Y, H.Z }, {-H.X, H.Y, H.Z }, { 0, 0, 1 });
	AddQuad({-H.X, H.Y,-H.Z }, { H.X, H.Y,-H.Z }, { H.X,-H.Y,-H.Z }, {-H.X,-H.Y,-H.Z }, { 0, 0,-1 });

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
