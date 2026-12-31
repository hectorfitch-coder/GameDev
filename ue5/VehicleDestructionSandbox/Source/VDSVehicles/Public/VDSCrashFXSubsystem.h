#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "VDSCrashFXSubsystem.generated.h"

class UProceduralMeshComponent;
class USoundBase;

/**
 * Lightweight world actor owned by UVDSCrashFXSubsystem that renders pooled
 * velocity-stretched sparks, camera-facing smoke/steam/tyre-smoke puffs, and
 * persistent asphalt skid marks in 3 ProceduralMeshComponent sections.
 * Zero Niagara/external plugin dependency; fast on SM5 (-dx11), SM6, and WebGPU.
 */
UCLASS()
class VDSVEHICLES_API AVDSCrashFXActor : public AActor
{
	GENERATED_BODY()

public:
	AVDSCrashFXActor();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UProceduralMeshComponent> SparksMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UProceduralMeshComponent> SmokeMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UProceduralMeshComponent> SkidMesh;

	void AddSpark(const FVector& Pos, const FVector& Vel, const FLinearColor& Color, float Lifetime);
	void AddSmoke(const FVector& Pos, const FVector& Vel, const FLinearColor& Tint, float StartSizeCm, float EndSizeCm, float Lifetime);
	void AddSkid(const FVector& StartWorld, const FVector& EndWorld, float WidthCm, float Alpha);
	void ClearAll();

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	struct FSparkParticle
	{
		FVector Pos = FVector::ZeroVector;
		FVector Vel = FVector::ZeroVector;
		FLinearColor Color = FLinearColor(1.0f, 0.72f, 0.18f, 1.0f);
		float Age = 0.0f;
		float Lifetime = 0.4f;
	};

	struct FSmokeParticle
	{
		FVector Pos = FVector::ZeroVector;
		FVector Vel = FVector::ZeroVector;
		FLinearColor Tint = FLinearColor(0.8f, 0.8f, 0.8f, 0.6f);
		float StartSizeCm = 35.0f;
		float EndSizeCm = 180.0f;
		float Age = 0.0f;
		float Lifetime = 1.6f;
	};

	struct FSkidSegment
	{
		FVector Start = FVector::ZeroVector;
		FVector End = FVector::ZeroVector;
		float WidthCm = 26.0f;
		float Alpha = 0.75f;
	};

	void ApplyMaterials();
	void RebuildSparksMesh();
	void RebuildSmokeMesh();
	void RebuildSkidsMesh();

	static constexpr int32 MaxSparks = 220;
	static constexpr int32 MaxSmoke = 150;
	static constexpr int32 MaxSkids = 500;

	TArray<FSparkParticle> Sparks;
	TArray<FSmokeParticle> Smoke;
	TArray<FSkidSegment> Skids;
	int32 SkidWriteIndex = 0;
	bool bSkidsDirty = false;
	bool bMaterialsApplied = false;
};

/**
 * World subsystem coordinating pooled crash sparks, smoke/steam/tyre smoke,
 * persistent asphalt skid marks, and throttled 3D crash audio.
 */
UCLASS()
class VDSVEHICLES_API UVDSCrashFXSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "VDS|FX")
	void SpawnSparkBurst(
		const FVector& WorldPos,
		const FVector& ImpactNormal,
		const FVector& BaseVel,
		int32 Count = 24,
		float SpeedScale = 1.0f);

	UFUNCTION(BlueprintCallable, Category = "VDS|FX")
	void SpawnSmokePuff(
		const FVector& WorldPos,
		const FVector& InitialVel,
		const FLinearColor& Tint,
		float StartSizeCm = 38.0f,
		float EndSizeCm = 175.0f,
		float Lifetime = 1.4f);

	UFUNCTION(BlueprintCallable, Category = "VDS|FX")
	void AddSkidSegment(
		const FVector& StartWorld,
		const FVector& EndWorld,
		float WidthCm = 26.0f,
		float Alpha = 0.78f);

	UFUNCTION(BlueprintCallable, Category = "VDS|Audio")
	void PlayCrashSound(const FVector& WorldPos, float ImpactDeltaVMps);

	UFUNCTION(BlueprintCallable, Category = "VDS|Audio")
	void PlayGlassShatterSound(const FVector& WorldPos);

	UFUNCTION(BlueprintCallable, Category = "VDS|Audio")
	void PlayShockwaveSound(const FVector& WorldPos);

	UFUNCTION(BlueprintCallable, Category = "VDS|FX")
	void ClearAllFX();

private:
	AVDSCrashFXActor* GetOrCreateFXActor();
	void EnsureAudioLoaded();

	UPROPERTY()
	TWeakObjectPtr<AVDSCrashFXActor> FXActor;

	UPROPERTY()
	TObjectPtr<USoundBase> CrashLightSound;

	UPROPERTY()
	TObjectPtr<USoundBase> CrashMediumSound;

	UPROPERTY()
	TObjectPtr<USoundBase> CrashHeavySound;

	UPROPERTY()
	TObjectPtr<USoundBase> GlassShatterSound;

	UPROPERTY()
	TObjectPtr<USoundBase> ShockwaveBoomSound;

	bool bAudioLoaded = false;
	double LastCrashSoundTime = -10.0;
	double LastGlassSoundTime = -10.0;
};
