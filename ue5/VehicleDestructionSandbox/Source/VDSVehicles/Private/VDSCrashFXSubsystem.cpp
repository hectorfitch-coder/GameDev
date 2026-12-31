#include "VDSCrashFXSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "Sound/SoundBase.h"

namespace
{
	UMaterialInterface* LoadFXMat(const TCHAR* PrimaryPath, const TCHAR* FallbackPath)
	{
		if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, PrimaryPath))
		{
			return Mat;
		}
		return LoadObject<UMaterialInterface>(nullptr, FallbackPath);
	}
}

AVDSCrashFXActor::AVDSCrashFXActor()
{
	PrimaryActorTick.bCanEverTick = true;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	SparksMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SparksMesh"));
	SparksMesh->SetupAttachment(Root);
	SparksMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SparksMesh->SetCastShadow(false);
	SparksMesh->bUseAsyncCooking = false;

	SmokeMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SmokeMesh"));
	SmokeMesh->SetupAttachment(Root);
	SmokeMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SmokeMesh->SetCastShadow(false);
	SmokeMesh->bUseAsyncCooking = false;

	SkidMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SkidMesh"));
	SkidMesh->SetupAttachment(Root);
	SkidMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SkidMesh->SetCastShadow(false);
	SkidMesh->bUseAsyncCooking = false;

	PuddleMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("PuddleMesh"));
	PuddleMesh->SetupAttachment(Root);
	PuddleMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PuddleMesh->SetCastShadow(false);
	PuddleMesh->bUseAsyncCooking = false;

	FireMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("FireMesh"));
	FireMesh->SetupAttachment(Root);
	FireMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FireMesh->SetCastShadow(false);
	FireMesh->bUseAsyncCooking = false;

	BloodMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("BloodMesh"));
	BloodMesh->SetupAttachment(Root);
	BloodMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BloodMesh->SetCastShadow(false);
	BloodMesh->bUseAsyncCooking = false;
}

void AVDSCrashFXActor::BeginPlay()
{
	Super::BeginPlay();
	ApplyMaterials();
}

void AVDSCrashFXActor::ApplyMaterials()
{
	if (bMaterialsApplied)
	{
		return;
	}
	bMaterialsApplied = true;
	const TCHAR* Fallback = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	SparkMat  = LoadFXMat(TEXT("/Game/Materials/M_VDS_Spark.M_VDS_Spark"), Fallback);
	SmokeMat  = LoadFXMat(TEXT("/Game/Materials/M_VDS_Smoke.M_VDS_Smoke"), Fallback);
	SkidMat   = LoadFXMat(TEXT("/Game/Materials/M_VDS_SkidMark.M_VDS_SkidMark"), Fallback);
	PuddleMat = LoadFXMat(TEXT("/Game/Materials/M_VDS_FluidPuddle.M_VDS_FluidPuddle"), Fallback);
	FireMat   = LoadFXMat(TEXT("/Game/Materials/M_VDS_Fire.M_VDS_Fire"), Fallback);
	if (SparksMesh && SparkMat)  SparksMesh->SetMaterial(0, SparkMat);
	if (SmokeMesh && SmokeMat)   SmokeMesh->SetMaterial(0, SmokeMat);
	if (SkidMesh && SkidMat)     SkidMesh->SetMaterial(0, SkidMat);
	if (PuddleMesh && PuddleMat) PuddleMesh->SetMaterial(0, PuddleMat);
	if (FireMesh && FireMat)     FireMesh->SetMaterial(0, FireMat);
}

void AVDSCrashFXActor::AddSpark(const FVector& Pos, const FVector& Vel, const FLinearColor& Color, float Lifetime)
{
	ApplyMaterials();
	if (Sparks.Num() >= MaxSparks)
	{
		Sparks.RemoveAtSwap(0);
	}
	FSparkParticle P;
	P.Pos = Pos;
	P.Vel = Vel;
	P.Color = Color;
	P.Age = 0.0f;
	P.Lifetime = FMath::Max(0.08f, Lifetime);
	Sparks.Add(P);
}

void AVDSCrashFXActor::AddSmoke(const FVector& Pos, const FVector& Vel, const FLinearColor& Tint, float StartSizeCm, float EndSizeCm, float Lifetime)
{
	ApplyMaterials();
	if (Smoke.Num() >= MaxSmoke)
	{
		Smoke.RemoveAt(0);
	}
	FSmokeParticle P;
	P.Pos = Pos;
	P.Vel = Vel;
	P.Tint = Tint;
	P.StartSizeCm = StartSizeCm;
	P.EndSizeCm = EndSizeCm;
	P.Age = 0.0f;
	P.Lifetime = FMath::Max(0.25f, Lifetime);
	Smoke.Add(P);
}

void AVDSCrashFXActor::AddSkid(const FVector& StartWorld, const FVector& EndWorld, float WidthCm, float Alpha)
{
	ApplyMaterials();
	if (FVector::DistSquared(StartWorld, EndWorld) < 64.0f)
	{
		return;
	}
	FSkidSegment Seg;
	Seg.Start = FVector(StartWorld.X, StartWorld.Y, 2.0f);
	Seg.End = FVector(EndWorld.X, EndWorld.Y, 2.0f);
	Seg.WidthCm = WidthCm;
	Seg.Alpha = FMath::Clamp(Alpha, 0.05f, 1.0f);

	if (Skids.Num() < MaxSkids)
	{
		Skids.Add(Seg);
	}
	else
	{
		Skids[SkidWriteIndex] = Seg;
		SkidWriteIndex = (SkidWriteIndex + 1) % MaxSkids;
	}
	bSkidsDirty = true;
}

void AVDSCrashFXActor::AddFluidPuddle(const FVector& WorldPos, const FLinearColor& Tint, float MaxRadiusCm)
{
	ApplyMaterials();
	FFluidPuddle P;
	P.Center = FVector(WorldPos.X, WorldPos.Y, 1.9f);
	P.Tint = Tint;
	P.CurrentRadiusCm = 28.0f;
	P.MaxRadiusCm = FMath::Max(45.0f, MaxRadiusCm);

	if (Puddles.Num() < MaxPuddles)
	{
		Puddles.Add(P);
	}
	else
	{
		Puddles[PuddleWriteIndex] = P;
		PuddleWriteIndex = (PuddleWriteIndex + 1) % MaxPuddles;
	}
	bPuddlesDirty = true;
}

void AVDSCrashFXActor::AddFire(const FVector& Pos, const FVector& Vel, float StartSizeCm, float EndSizeCm, float Lifetime)
{
	ApplyMaterials();
	if (Fire.Num() >= MaxFire)
	{
		Fire.RemoveAtSwap(0);
	}
	FFireParticle F;
	F.Pos = Pos;
	F.Vel = Vel;
	F.StartSizeCm = StartSizeCm;
	F.EndSizeCm = EndSizeCm;
	F.Age = 0.0f;
	F.Lifetime = FMath::Max(0.18f, Lifetime);
	Fire.Add(F);
}

void AVDSCrashFXActor::AddBloodMark(const FVector& Start, const FVector& End, float RadiusCm)
{
	ApplyMaterials();
	const FVector2D Delta(End.X - Start.X, End.Y - Start.Y);
	const bool bPool = Delta.IsNearlyZero();
	FBloodMark Mark;
	Mark.Center = (Start + End) * 0.5f + FVector(0.0f, 0.0f, bPool ? 1.6f : 1.4f);
	if (!bPool)
	{
		Mark.Along = Delta.GetSafeNormal();
		Mark.HalfLengthExtraCm = static_cast<float>(Delta.Size()) * 0.5f;
	}
	Mark.MaxRadiusCm = RadiusCm;
	Mark.CurrentRadiusCm = bPool ? FMath::Min(6.0f, RadiusCm) : RadiusCm;

	if (BloodMarks.Num() < MaxBloodMarks)
	{
		BloodMarks.Add(Mark);
	}
	else
	{
		BloodMarks[BloodWriteIndex] = Mark;
		BloodWriteIndex = (BloodWriteIndex + 1) % MaxBloodMarks;
	}
	bBloodDirty = true;
}

void AVDSCrashFXActor::ClearBlood()
{
	BloodMarks.Reset();
	BloodWriteIndex = 0;
	bBloodDirty = false;
	if (BloodMesh) BloodMesh->ClearAllMeshSections();
}

bool AVDSCrashFXActor::IsPointOnPuddle(const FVector& WorldPos) const
{
	for (const FFluidPuddle& P : Puddles)
	{
		if (FVector::DistSquared2D(WorldPos, P.Center) <= (P.CurrentRadiusCm * P.CurrentRadiusCm))
		{
			return true;
		}
	}
	return false;
}

void AVDSCrashFXActor::ClearAll()
{
	Sparks.Reset();
	Smoke.Reset();
	Skids.Reset();
	Puddles.Reset();
	Fire.Reset();
	SkidWriteIndex = 0;
	PuddleWriteIndex = 0;
	bSkidsDirty = false;
	bPuddlesDirty = false;
	if (SparksMesh) SparksMesh->ClearAllMeshSections();
	if (SmokeMesh) SmokeMesh->ClearAllMeshSections();
	if (SkidMesh) SkidMesh->ClearAllMeshSections();
	if (PuddleMesh) PuddleMesh->ClearAllMeshSections();
	if (FireMesh) FireMesh->ClearAllMeshSections();
	ClearBlood();
}

namespace
{
	// Clearing marks the whole component for re-creation, so do it only when there is something to clear.
	void ClearIfUsed(UProceduralMeshComponent* Mesh)
	{
		const FProcMeshSection* Section = Mesh->GetProcMeshSection(0);
		if (Section && Section->ProcVertexBuffer.Num() > 0)
		{
			Mesh->ClearMeshSection(0);
		}
	}
}

void AVDSCrashFXActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Dt = FMath::Clamp(DeltaSeconds, 0.0f, 0.05f);

	// Update sparks with gravity & tarmac bounce.
	for (int32 i = Sparks.Num() - 1; i >= 0; --i)
	{
		FSparkParticle& P = Sparks[i];
		P.Age += Dt;
		if (P.Age >= P.Lifetime)
		{
			Sparks.RemoveAtSwap(i);
			continue;
		}
		P.Vel.Z -= 980.0f * Dt;
		P.Pos += P.Vel * Dt;
		if (P.Pos.Z < 3.0f)
		{
			P.Pos.Z = 3.0f;
			P.Vel.Z = FMath::Abs(P.Vel.Z) * 0.42f;
			P.Vel.X *= 0.78f;
			P.Vel.Y *= 0.78f;
		}
	}

	// Update smoke/steam puffs with gentle rise & drag.
	for (int32 i = Smoke.Num() - 1; i >= 0; --i)
	{
		FSmokeParticle& P = Smoke[i];
		P.Age += Dt;
		if (P.Age >= P.Lifetime)
		{
			Smoke.RemoveAtSwap(i);
			continue;
		}
		P.Vel *= (1.0f - FMath::Clamp(Dt * 1.6f, 0.0f, 0.4f));
		P.Vel.Z += 110.0f * Dt;
		P.Pos += P.Vel * Dt;
	}

	// Smoothly spread reflective oil/coolant puddles until settled.
	for (FFluidPuddle& P : Puddles)
	{
		if (P.CurrentRadiusCm < P.MaxRadiusCm)
		{
			P.CurrentRadiusCm = FMath::Min(P.MaxRadiusCm, P.CurrentRadiusCm + 42.0f * Dt);
			bPuddlesDirty = true;
		}
	}

	for (FBloodMark& Mark : BloodMarks)
	{
		if (Mark.CurrentRadiusCm < Mark.MaxRadiusCm)
		{
			Mark.CurrentRadiusCm = FMath::Min(Mark.MaxRadiusCm, Mark.CurrentRadiusCm + 6.0f * Dt);
			bBloodDirty = true;
		}
	}

	// Update rising additive engine-bay fire tongues.
	for (int32 i = Fire.Num() - 1; i >= 0; --i)
	{
		FFireParticle& F = Fire[i];
		F.Age += Dt;
		if (F.Age >= F.Lifetime)
		{
			Fire.RemoveAtSwap(i);
			continue;
		}
		F.Vel.Z += 180.0f * Dt;
		F.Pos += F.Vel * Dt;
	}

	RebuildSparksMesh();
	RebuildSmokeMesh();
	RebuildFireMesh();
	// Ground marks change slowly, and each rebuild re-creates the whole mesh.
	GroundFXAccum += DeltaSeconds;
	if (GroundFXAccum >= 0.07f)
	{
		GroundFXAccum = 0.0f;
		if (bSkidsDirty)
		{
			RebuildSkidsMesh();
			bSkidsDirty = false;
		}
		if (bPuddlesDirty)
		{
			RebuildPuddlesMesh();
			bPuddlesDirty = false;
		}
		if (bBloodDirty)
		{
			RebuildBloodMesh();
			bBloodDirty = false;
		}
	}
}

void AVDSCrashFXActor::RebuildSparksMesh()
{
	if (!SparksMesh)
	{
		return;
	}
	if (Sparks.Num() == 0)
	{
		ClearIfUsed(SparksMesh);
		return;
	}

	FVector CamLoc = FVector::ZeroVector;
	if (UWorld* World = GetWorld())
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			FRotator CamRot;
			PC->GetPlayerViewPoint(CamLoc, CamRot);
		}
	}

	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;

	const int32 N = Sparks.Num();
	Verts.Reserve(N * 4);
	Tris.Reserve(N * 6);
	Normals.Reserve(N * 4);
	UVs.Reserve(N * 4);
	Colors.Reserve(N * 4);
	Tangents.Reserve(N * 4);

	for (const FSparkParticle& P : Sparks)
	{
		const float LifeFrac = 1.0f - (P.Age / P.Lifetime);
		const FVector VelDir = P.Vel.GetSafeNormal();
		const float TailLen = FMath::Clamp(static_cast<float>(P.Vel.Size()) * 0.045f, 12.0f, 75.0f);
		const FVector Head = P.Pos;
		const FVector Tail = P.Pos - (VelDir.IsNearlyZero() ? FVector::UpVector : VelDir) * TailLen;
		const FVector ToCam = (CamLoc - P.Pos).GetSafeNormal();
		FVector Side = FVector::CrossProduct(VelDir, ToCam).GetSafeNormal();
		if (Side.IsNearlyZero()) Side = FVector::RightVector;
		Side *= 2.4f;

		const FLinearColor Col(P.Color.R * LifeFrac, P.Color.G * LifeFrac, P.Color.B * LifeFrac, LifeFrac);
		const FLinearColor TailCol(P.Color.R * LifeFrac * 0.5f, P.Color.G * LifeFrac * 0.25f, 0.02f, 0.0f);

		const int32 Base = Verts.Num();
		Verts.Add(Head + Side);
		Verts.Add(Head - Side);
		Verts.Add(Tail - Side * 0.4f);
		Verts.Add(Tail + Side * 0.4f);
		for (int32 k = 0; k < 4; ++k)
		{
			Normals.Add(ToCam);
			Tangents.Add(FProcMeshTangent(1, 0, 0));
		}
		UVs.Add(FVector2D(0, 0)); UVs.Add(FVector2D(1, 0)); UVs.Add(FVector2D(1, 1)); UVs.Add(FVector2D(0, 1));
		Colors.Add(Col); Colors.Add(Col); Colors.Add(TailCol); Colors.Add(TailCol);
		Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
		Tris.Add(Base); Tris.Add(Base + 3); Tris.Add(Base + 2);
	}

	SparksMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false);
	if (SparkMat) SparksMesh->SetMaterial(0, SparkMat);
}

void AVDSCrashFXActor::RebuildSmokeMesh()
{
	if (!SmokeMesh)
	{
		return;
	}
	if (Smoke.Num() == 0)
	{
		ClearIfUsed(SmokeMesh);
		return;
	}

	FVector CamLoc = FVector::ZeroVector;
	FRotator CamRot = FRotator::ZeroRotator;
	if (UWorld* World = GetWorld())
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			PC->GetPlayerViewPoint(CamLoc, CamRot);
		}
	}
	const FVector Right = FRotationMatrix(CamRot).GetUnitAxis(EAxis::Y);
	const FVector Up = FRotationMatrix(CamRot).GetUnitAxis(EAxis::Z);
	const FVector Facing = -FRotationMatrix(CamRot).GetUnitAxis(EAxis::X);

	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;

	const int32 N = Smoke.Num();
	Verts.Reserve(N * 4);
	Tris.Reserve(N * 6);
	Normals.Reserve(N * 4);
	UVs.Reserve(N * 4);
	Colors.Reserve(N * 4);
	Tangents.Reserve(N * 4);

	for (const FSmokeParticle& P : Smoke)
	{
		const float T = P.Age / P.Lifetime;
		const float HalfSize = FMath::Lerp(P.StartSizeCm, P.EndSizeCm, FMath::Sqrt(T)) * 0.5f;
		const float FadeIn = FMath::Clamp(T * 5.0f, 0.0f, 1.0f);
		const float FadeOut = FMath::Pow(1.0f - T, 1.4f);
		const float Alpha = P.Tint.A * FadeIn * FadeOut;
		const FLinearColor Col(P.Tint.R, P.Tint.G, P.Tint.B, Alpha);

		const int32 Base = Verts.Num();
		Verts.Add(P.Pos - Right * HalfSize - Up * HalfSize);
		Verts.Add(P.Pos + Right * HalfSize - Up * HalfSize);
		Verts.Add(P.Pos + Right * HalfSize + Up * HalfSize);
		Verts.Add(P.Pos - Right * HalfSize + Up * HalfSize);
		for (int32 k = 0; k < 4; ++k)
		{
			Normals.Add(Facing);
			Colors.Add(Col);
			Tangents.Add(FProcMeshTangent(Right, false));
		}
		UVs.Add(FVector2D(0, 0)); UVs.Add(FVector2D(1, 0)); UVs.Add(FVector2D(1, 1)); UVs.Add(FVector2D(0, 1));
		Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
		Tris.Add(Base); Tris.Add(Base + 3); Tris.Add(Base + 2);
	}

	SmokeMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false);
	if (SmokeMat) SmokeMesh->SetMaterial(0, SmokeMat);
}

void AVDSCrashFXActor::RebuildSkidsMesh()
{
	if (!SkidMesh)
	{
		return;
	}
	if (Skids.Num() == 0)
	{
		ClearIfUsed(SkidMesh);
		return;
	}

	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;

	const int32 N = Skids.Num();
	Verts.Reserve(N * 4);
	Tris.Reserve(N * 6);
	Normals.Reserve(N * 4);
	UVs.Reserve(N * 4);
	Colors.Reserve(N * 4);
	Tangents.Reserve(N * 4);

	for (const FSkidSegment& Seg : Skids)
	{
		const FVector Dir = (Seg.End - Seg.Start).GetSafeNormal2D();
		if (Dir.IsNearlyZero()) continue;
		const FVector Side = FVector(-Dir.Y, Dir.X, 0.0f) * (Seg.WidthCm * 0.5f);
		const FLinearColor Col(0.015f, 0.015f, 0.018f, Seg.Alpha);

		const int32 Base = Verts.Num();
		Verts.Add(Seg.Start - Side);
		Verts.Add(Seg.Start + Side);
		Verts.Add(Seg.End + Side);
		Verts.Add(Seg.End - Side);
		for (int32 k = 0; k < 4; ++k)
		{
			Normals.Add(FVector::UpVector);
			Colors.Add(Col);
			Tangents.Add(FProcMeshTangent(Dir, false));
		}
		UVs.Add(FVector2D(0, 0)); UVs.Add(FVector2D(1, 0)); UVs.Add(FVector2D(1, 1)); UVs.Add(FVector2D(0, 1));
		Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
		Tris.Add(Base); Tris.Add(Base + 3); Tris.Add(Base + 2);
	}

	SkidMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false);
	if (SkidMat) SkidMesh->SetMaterial(0, SkidMat);
}

void AVDSCrashFXActor::RebuildPuddlesMesh()
{
	if (!PuddleMesh)
	{
		return;
	}
	if (Puddles.Num() == 0)
	{
		ClearIfUsed(PuddleMesh);
		return;
	}

	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;

	const int32 N = Puddles.Num();
	Verts.Reserve(N * 4);
	Tris.Reserve(N * 6);
	Normals.Reserve(N * 4);
	UVs.Reserve(N * 4);
	Colors.Reserve(N * 4);
	Tangents.Reserve(N * 4);

	for (const FFluidPuddle& P : Puddles)
	{
		const float R = P.CurrentRadiusCm;
		const int32 Base = Verts.Num();
		Verts.Add(P.Center + FVector(-R, -R, 0.0f));
		Verts.Add(P.Center + FVector( R, -R, 0.0f));
		Verts.Add(P.Center + FVector( R,  R, 0.0f));
		Verts.Add(P.Center + FVector(-R,  R, 0.0f));
		for (int32 k = 0; k < 4; ++k)
		{
			Normals.Add(FVector::UpVector);
			Colors.Add(P.Tint);
			Tangents.Add(FProcMeshTangent(1, 0, 0));
		}
		UVs.Add(FVector2D(0, 0)); UVs.Add(FVector2D(1, 0)); UVs.Add(FVector2D(1, 1)); UVs.Add(FVector2D(0, 1));
		Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
		Tris.Add(Base); Tris.Add(Base + 3); Tris.Add(Base + 2);
	}

	PuddleMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false);
	if (PuddleMat) PuddleMesh->SetMaterial(0, PuddleMat);
}

void AVDSCrashFXActor::RebuildBloodMesh()
{
	if (!BloodMesh || BloodMarks.Num() == 0)
	{
		return;
	}

	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;

	const int32 N = BloodMarks.Num();
	Verts.Reserve(N * 4);
	Tris.Reserve(N * 6);
	Normals.Reserve(N * 4);
	UVs.Reserve(N * 4);
	Colors.Reserve(N * 4);
	Tangents.Reserve(N * 4);

	const FLinearColor Blood(0.09f, 0.002f, 0.002f, 0.92f);
	for (const FBloodMark& Mark : BloodMarks)
	{
		const float R = Mark.CurrentRadiusCm;
		const FVector X = FVector(Mark.Along.X, Mark.Along.Y, 0.0f) * (R + Mark.HalfLengthExtraCm);
		const FVector Y = FVector(-Mark.Along.Y, Mark.Along.X, 0.0f) * R;
		const int32 Base = Verts.Num();
		Verts.Add(Mark.Center - X - Y);
		Verts.Add(Mark.Center + X - Y);
		Verts.Add(Mark.Center + X + Y);
		Verts.Add(Mark.Center - X + Y);
		for (int32 k = 0; k < 4; ++k)
		{
			Normals.Add(FVector::UpVector);
			Colors.Add(Blood);
			Tangents.Add(FProcMeshTangent(1, 0, 0));
		}
		UVs.Add(FVector2D(0, 0)); UVs.Add(FVector2D(1, 0)); UVs.Add(FVector2D(1, 1)); UVs.Add(FVector2D(0, 1));
		Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
		Tris.Add(Base); Tris.Add(Base + 3); Tris.Add(Base + 2);
	}

	BloodMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false);
	if (PuddleMat) BloodMesh->SetMaterial(0, PuddleMat);
}

void AVDSCrashFXActor::RebuildFireMesh()
{
	if (!FireMesh)
	{
		return;
	}
	if (Fire.Num() == 0)
	{
		ClearIfUsed(FireMesh);
		return;
	}

	FVector CamLoc = FVector::ZeroVector;
	FRotator CamRot = FRotator::ZeroRotator;
	if (UWorld* World = GetWorld())
	{
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			PC->GetPlayerViewPoint(CamLoc, CamRot);
		}
	}
	const FVector Right = FRotationMatrix(CamRot).GetUnitAxis(EAxis::Y);
	const FVector Up = FRotationMatrix(CamRot).GetUnitAxis(EAxis::Z);
	const FVector Facing = -FRotationMatrix(CamRot).GetUnitAxis(EAxis::X);

	TArray<FVector> Verts;
	TArray<int32> Tris;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;

	const int32 N = Fire.Num();
	Verts.Reserve(N * 4);
	Tris.Reserve(N * 6);
	Normals.Reserve(N * 4);
	UVs.Reserve(N * 4);
	Colors.Reserve(N * 4);
	Tangents.Reserve(N * 4);

	for (const FFireParticle& F : Fire)
	{
		const float T = F.Age / F.Lifetime;
		const float HalfSize = FMath::Lerp(F.StartSizeCm, F.EndSizeCm, FMath::Sqrt(T)) * 0.5f;
		// Shift hot yellow-white -> vivid orange -> deep ember as flame climbs.
		const FLinearColor HotCol(1.0f, 0.92f, 0.35f, 1.0f);
		const FLinearColor MidCol(1.0f, 0.38f, 0.04f, 0.85f);
		const FLinearColor EmberCol(0.55f, 0.08f, 0.01f, 0.0f);
		const FLinearColor Col = (T < 0.4f)
			? FMath::Lerp(HotCol, MidCol, T / 0.4f)
			: FMath::Lerp(MidCol, EmberCol, (T - 0.4f) / 0.6f);

		const int32 Base = Verts.Num();
		Verts.Add(F.Pos - Right * HalfSize - Up * HalfSize);
		Verts.Add(F.Pos + Right * HalfSize - Up * HalfSize);
		Verts.Add(F.Pos + Right * HalfSize + Up * HalfSize);
		Verts.Add(F.Pos - Right * HalfSize + Up * HalfSize);
		for (int32 k = 0; k < 4; ++k)
		{
			Normals.Add(Facing);
			Colors.Add(Col);
			Tangents.Add(FProcMeshTangent(Right, false));
		}
		UVs.Add(FVector2D(0, 0)); UVs.Add(FVector2D(1, 0)); UVs.Add(FVector2D(1, 1)); UVs.Add(FVector2D(0, 1));
		Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
		Tris.Add(Base); Tris.Add(Base + 3); Tris.Add(Base + 2);
	}

	FireMesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, Tangents, false);
	if (FireMat) FireMesh->SetMaterial(0, FireMat);
}

AVDSCrashFXActor* UVDSCrashFXSubsystem::GetOrCreateFXActor()
{
	if (FXActor.IsValid())
	{
		return FXActor.Get();
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	FXActor = World->SpawnActor<AVDSCrashFXActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
	return FXActor.Get();
}

void UVDSCrashFXSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.IsGameWorld())
	{
		PreloadAssets();
		GetOrCreateFXActor();
	}
}

void UVDSCrashFXSubsystem::PreloadAssets()
{
	if (bAssetsPreloaded)
	{
		return;
	}
	bAssetsPreloaded = true;
	EnsureAudioLoaded();

	const TCHAR* Fallback = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	CrackedGlassMat   = LoadFXMat(TEXT("/Game/Materials/M_VDS_CrackedGlass.M_VDS_CrackedGlass"), Fallback);
	AlloyMat          = LoadFXMat(TEXT("/Game/Materials/M_VDS_Alloy.M_VDS_Alloy"), Fallback);
	RubberMat         = LoadFXMat(TEXT("/Game/Materials/M_VDS_Rubber.M_VDS_Rubber"), Fallback);
	VertexColorPBRMat = LoadFXMat(TEXT("/Game/Materials/M_VDS_VertexColorPBR.M_VDS_VertexColorPBR"), Fallback);
}

void UVDSCrashFXSubsystem::EnsureAudioLoaded()
{
	if (bAudioLoaded)
	{
		return;
	}
	bAudioLoaded = true;
	CrashLightSound    = LoadObject<USoundBase>(nullptr, TEXT("/Game/Audio/SFX_Crash_Light.SFX_Crash_Light"));
	CrashMediumSound   = LoadObject<USoundBase>(nullptr, TEXT("/Game/Audio/SFX_Crash_Medium.SFX_Crash_Medium"));
	CrashHeavySound    = LoadObject<USoundBase>(nullptr, TEXT("/Game/Audio/SFX_Crash_Heavy.SFX_Crash_Heavy"));
	GlassShatterSound  = LoadObject<USoundBase>(nullptr, TEXT("/Game/Audio/SFX_Glass_Shatter.SFX_Glass_Shatter"));
	ShockwaveBoomSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/Audio/SFX_Shockwave_Boom.SFX_Shockwave_Boom"));
	TyreBlowoutSound   = LoadObject<USoundBase>(nullptr, TEXT("/Game/Audio/SFX_Tyre_Blowout.SFX_Tyre_Blowout"));
	EngineLoopSound    = LoadObject<USoundBase>(nullptr, TEXT("/Game/Audio/SFX_Engine_Loop.SFX_Engine_Loop"));
	TyreScreechSound   = LoadObject<USoundBase>(nullptr, TEXT("/Game/Audio/SFX_Tyre_Screech.SFX_Tyre_Screech"));
	MetalScrapeSound   = LoadObject<USoundBase>(nullptr, TEXT("/Game/Audio/SFX_Metal_Scrape.SFX_Metal_Scrape"));
	FireLoopSound      = LoadObject<USoundBase>(nullptr, TEXT("/Game/Audio/SFX_Fire_Loop.SFX_Fire_Loop"));
}

void UVDSCrashFXSubsystem::SpawnSparkBurst(const FVector& WorldPos, const FVector& ImpactNormal, const FVector& BaseVel, int32 Count, float SpeedScale)
{
	AVDSCrashFXActor* Actor = GetOrCreateFXActor();
	if (!Actor) return;

	const FVector Norm = ImpactNormal.IsNearlyZero() ? FVector::UpVector : ImpactNormal.GetSafeNormal();
	for (int32 i = 0; i < Count; ++i)
	{
		const FVector RandDir = FMath::VRandCone(Norm + FVector(0.0f, 0.0f, 0.35f), FMath::DegreesToRadians(72.0f));
		const float Speed = FMath::FRandRange(380.0f, 1280.0f) * SpeedScale;
		const FVector Vel = BaseVel * 0.25f + RandDir * Speed;
		const FLinearColor Col = (i % 3 == 0)
			? FLinearColor(1.0f, 0.92f, 0.62f, 1.0f)
			: FLinearColor(1.0f, 0.56f, 0.14f, 1.0f);
		Actor->AddSpark(WorldPos + Norm * 6.0f, Vel, Col, FMath::FRandRange(0.22f, 0.62f));
	}
}

void UVDSCrashFXSubsystem::SpawnSmokePuff(const FVector& WorldPos, const FVector& InitialVel, const FLinearColor& Tint, float StartSizeCm, float EndSizeCm, float Lifetime)
{
	if (AVDSCrashFXActor* Actor = GetOrCreateFXActor())
	{
		Actor->AddSmoke(WorldPos, InitialVel, Tint, StartSizeCm, EndSizeCm, Lifetime);
	}
}

void UVDSCrashFXSubsystem::AddSkidSegment(const FVector& StartWorld, const FVector& EndWorld, float WidthCm, float Alpha)
{
	if (AVDSCrashFXActor* Actor = GetOrCreateFXActor())
	{
		Actor->AddSkid(StartWorld, EndWorld, WidthCm, Alpha);
	}
}

void UVDSCrashFXSubsystem::SpawnFluidPuddle(const FVector& WorldPos, const FLinearColor& Tint, float MaxRadiusCm)
{
	if (AVDSCrashFXActor* Actor = GetOrCreateFXActor())
	{
		Actor->AddFluidPuddle(WorldPos, Tint, MaxRadiusCm);
	}
}

void UVDSCrashFXSubsystem::AddBloodMark(const FVector& Start, const FVector& End, float RadiusCm)
{
	if (AVDSCrashFXActor* Actor = GetOrCreateFXActor())
	{
		Actor->AddBloodMark(Start, End, RadiusCm);
	}
}

void UVDSCrashFXSubsystem::ClearBlood()
{
	if (FXActor.IsValid())
	{
		FXActor->ClearBlood();
	}
}

void UVDSCrashFXSubsystem::SpawnFirePuff(const FVector& WorldPos, const FVector& InitialVel, float StartSizeCm, float EndSizeCm, float Lifetime)
{
	if (AVDSCrashFXActor* Actor = GetOrCreateFXActor())
	{
		Actor->AddFire(WorldPos, InitialVel, StartSizeCm, EndSizeCm, Lifetime);
	}
}

bool UVDSCrashFXSubsystem::IsPointOnFluidPuddle(const FVector& WorldPos) const
{
	return FXActor.IsValid() && FXActor->IsPointOnPuddle(WorldPos);
}

void UVDSCrashFXSubsystem::PlayTyreBlowoutSound(const FVector& WorldPos)
{
	UWorld* World = GetWorld();
	if (!World) return;
	EnsureAudioLoaded();
	if (TyreBlowoutSound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, TyreBlowoutSound, WorldPos, 1.05f, FMath::FRandRange(0.92f, 1.12f));
	}
}

void UVDSCrashFXSubsystem::PlayCrashSound(const FVector& WorldPos, float ImpactDeltaVMps)
{
	UWorld* World = GetWorld();
	if (!World) return;

	const double Now = World->GetRealTimeSeconds();
	if (Now - LastCrashSoundTime < 0.055)
	{
		return;
	}
	LastCrashSoundTime = Now;

	EnsureAudioLoaded();
	USoundBase* Sound = CrashLightSound;
	float Vol = 0.55f;
	if (ImpactDeltaVMps >= 12.0f)
	{
		Sound = CrashHeavySound;
		Vol = FMath::Clamp(0.80f + (ImpactDeltaVMps - 12.0f) * 0.02f, 0.80f, 1.15f);
	}
	else if (ImpactDeltaVMps >= 5.0f)
	{
		Sound = CrashMediumSound;
		Vol = FMath::Clamp(0.62f + (ImpactDeltaVMps - 5.0f) * 0.03f, 0.62f, 0.92f);
	}
	else
	{
		Vol = FMath::Clamp(0.25f + ImpactDeltaVMps * 0.08f, 0.25f, 0.60f);
	}

	if (Sound)
	{
		const float Pitch = FMath::FRandRange(0.88f, 1.12f);
		UGameplayStatics::PlaySoundAtLocation(World, Sound, WorldPos, Vol, Pitch);
	}
}

void UVDSCrashFXSubsystem::PlayGlassShatterSound(const FVector& WorldPos)
{
	UWorld* World = GetWorld();
	if (!World) return;

	const double Now = World->GetRealTimeSeconds();
	if (Now - LastGlassSoundTime < 0.09)
	{
		return;
	}
	LastGlassSoundTime = Now;

	EnsureAudioLoaded();
	if (GlassShatterSound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, GlassShatterSound, WorldPos, 0.85f, FMath::FRandRange(0.92f, 1.14f));
	}
}

void UVDSCrashFXSubsystem::PlayShockwaveSound(const FVector& WorldPos)
{
	UWorld* World = GetWorld();
	if (!World) return;
	EnsureAudioLoaded();
	if (ShockwaveBoomSound)
	{
		UGameplayStatics::PlaySoundAtLocation(World, ShockwaveBoomSound, WorldPos, 1.2f, FMath::FRandRange(0.92f, 1.06f));
	}
}

void UVDSCrashFXSubsystem::ClearAllFX()
{
	if (FXActor.IsValid())
	{
		FXActor->ClearAll();
	}
}
