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
	if (SparksMesh)
	{
		SparksMesh->SetMaterial(0, LoadFXMat(TEXT("/Game/Materials/M_VDS_Spark.M_VDS_Spark"), Fallback));
	}
	if (SmokeMesh)
	{
		SmokeMesh->SetMaterial(0, LoadFXMat(TEXT("/Game/Materials/M_VDS_Smoke.M_VDS_Smoke"), Fallback));
	}
	if (SkidMesh)
	{
		SkidMesh->SetMaterial(0, LoadFXMat(TEXT("/Game/Materials/M_VDS_SkidMark.M_VDS_SkidMark"), Fallback));
	}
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

void AVDSCrashFXActor::ClearAll()
{
	Sparks.Reset();
	Smoke.Reset();
	Skids.Reset();
	SkidWriteIndex = 0;
	bSkidsDirty = false;
	if (SparksMesh) SparksMesh->ClearAllMeshSections();
	if (SmokeMesh) SmokeMesh->ClearAllMeshSections();
	if (SkidMesh) SkidMesh->ClearAllMeshSections();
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

	RebuildSparksMesh();
	RebuildSmokeMesh();
	if (bSkidsDirty)
	{
		RebuildSkidsMesh();
		bSkidsDirty = false;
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
		SparksMesh->ClearMeshSection(0);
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
	SparksMesh->SetMaterial(0, LoadFXMat(TEXT("/Game/Materials/M_VDS_Spark.M_VDS_Spark"), TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")));
}

void AVDSCrashFXActor::RebuildSmokeMesh()
{
	if (!SmokeMesh)
	{
		return;
	}
	if (Smoke.Num() == 0)
	{
		SmokeMesh->ClearMeshSection(0);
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
	SmokeMesh->SetMaterial(0, LoadFXMat(TEXT("/Game/Materials/M_VDS_Smoke.M_VDS_Smoke"), TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")));
}

void AVDSCrashFXActor::RebuildSkidsMesh()
{
	if (!SkidMesh)
	{
		return;
	}
	if (Skids.Num() == 0)
	{
		SkidMesh->ClearMeshSection(0);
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
	SkidMesh->SetMaterial(0, LoadFXMat(TEXT("/Game/Materials/M_VDS_SkidMark.M_VDS_SkidMark"), TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")));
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
