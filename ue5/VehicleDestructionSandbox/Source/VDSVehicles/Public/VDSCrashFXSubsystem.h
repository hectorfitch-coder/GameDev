#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "VDSCrashFXSubsystem.generated.h"

class UMaterialInterface;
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

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UProceduralMeshComponent> PuddleMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UProceduralMeshComponent> FireMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UProceduralMeshComponent> BloodMesh;

	/** A pool when Start equals End, otherwise a smear between them. Kept apart from puddles so cars do not skid on it. */
	void AddBloodMark(const FVector& Start, const FVector& End, float RadiusCm);
	void ClearBlood();

	void AddSpark(const FVector& Pos, const FVector& Vel, const FLinearColor& Color, float Lifetime);
	void AddSmoke(const FVector& Pos, const FVector& Vel, const FLinearColor& Tint, float StartSizeCm, float EndSizeCm, float Lifetime);
	void AddSkid(const FVector& StartWorld, const FVector& EndWorld, float WidthCm, float Alpha);
	void AddFluidPuddle(const FVector& WorldPos, const FLinearColor& Tint, float MaxRadiusCm);
	void AddFire(const FVector& Pos, const FVector& Vel, float StartSizeCm, float EndSizeCm, float Lifetime);
	bool IsPointOnPuddle(const FVector& WorldPos) const;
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

	struct FFluidPuddle
	{
		FVector Center = FVector::ZeroVector;
		FLinearColor Tint = FLinearColor(0.015f, 0.015f, 0.02f, 0.88f);
		float CurrentRadiusCm = 28.0f;
		float MaxRadiusCm = 145.0f;
	};

	struct FBloodMark
	{
		FVector Center = FVector::ZeroVector;
		FVector2D Along = FVector2D(1.0f, 0.0f);
		float HalfLengthExtraCm = 0.0f;
		float CurrentRadiusCm = 6.0f;
		float MaxRadiusCm = 20.0f;
	};

	struct FFireParticle
	{
		FVector Pos = FVector::ZeroVector;
		FVector Vel = FVector::ZeroVector;
		float StartSizeCm = 34.0f;
		float EndSizeCm = 95.0f;
		float Age = 0.0f;
		float Lifetime = 0.55f;
	};

	void ApplyMaterials();
	void RebuildSparksMesh();
	void RebuildSmokeMesh();
	void RebuildSkidsMesh();
	void RebuildPuddlesMesh();
	void RebuildFireMesh();
	void RebuildBloodMesh();

	static constexpr int32 MaxBloodMarks = 120;

	static constexpr int32 MaxSparks = 220;
	static constexpr int32 MaxSmoke = 150;
	static constexpr int32 MaxSkids = 500;
	static constexpr int32 MaxPuddles = 180;
	static constexpr int32 MaxFire = 110;

	TArray<FSparkParticle> Sparks;
	TArray<FSmokeParticle> Smoke;
	TArray<FSkidSegment> Skids;
	TArray<FFluidPuddle> Puddles;
	TArray<FFireParticle> Fire;
	TArray<FBloodMark> BloodMarks;
	int32 BloodWriteIndex = 0;
	bool bBloodDirty = false;
	int32 SkidWriteIndex = 0;
	int32 PuddleWriteIndex = 0;
	bool bSkidsDirty = false;
	bool bPuddlesDirty = false;
	float GroundFXAccum = 0.0f;
	bool bMaterialsApplied = false;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> SparkMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> SmokeMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> SkidMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> PuddleMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> FireMat;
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

	UFUNCTION(BlueprintCallable, Category = "VDS|FX")
	void SpawnFluidPuddle(
		const FVector& WorldPos,
		const FLinearColor& Tint,
		float MaxRadiusCm = 145.0f);

	UFUNCTION(BlueprintCallable, Category = "VDS|FX")
	void SpawnFirePuff(
		const FVector& WorldPos,
		const FVector& InitialVel,
		float StartSizeCm = 34.0f,
		float EndSizeCm = 95.0f,
		float Lifetime = 0.55f);

	UFUNCTION(BlueprintPure, Category = "VDS|FX")
	bool IsPointOnFluidPuddle(const FVector& WorldPos) const;

	UFUNCTION(BlueprintCallable, Category = "VDS|Audio")
	void PlayCrashSound(const FVector& WorldPos, float ImpactDeltaVMps);

	UFUNCTION(BlueprintCallable, Category = "VDS|Audio")
	void PlayGlassShatterSound(const FVector& WorldPos);

	UFUNCTION(BlueprintCallable, Category = "VDS|Audio")
	void PlayShockwaveSound(const FVector& WorldPos);

	UFUNCTION(BlueprintCallable, Category = "VDS|Audio")
	void PlayTyreBlowoutSound(const FVector& WorldPos);

	void AddBloodMark(const FVector& Start, const FVector& End, float RadiusCm);
	void ClearBlood();

	UFUNCTION(BlueprintCallable, Category = "VDS|FX")
	void ClearAllFX();

	UFUNCTION(BlueprintCallable, Category = "VDS|FX")
	void PreloadAssets();

	UMaterialInterface* GetCrackedGlassMaterial() const { return CrackedGlassMat; }
	UMaterialInterface* GetAlloyMaterial() const { return AlloyMat; }
	UMaterialInterface* GetRubberMaterial() const { return RubberMat; }
	USoundBase* GetEngineLoopSound() const { return EngineLoopSound; }
	USoundBase* GetTyreScreechSound() const { return TyreScreechSound; }
	USoundBase* GetMetalScrapeSound() const { return MetalScrapeSound; }
	USoundBase* GetFireLoopSound() const { return FireLoopSound; }

protected:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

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

	UPROPERTY()
	TObjectPtr<USoundBase> TyreBlowoutSound;

	UPROPERTY()
	TObjectPtr<USoundBase> EngineLoopSound;

	UPROPERTY()
	TObjectPtr<USoundBase> TyreScreechSound;

	UPROPERTY()
	TObjectPtr<USoundBase> MetalScrapeSound;

	UPROPERTY()
	TObjectPtr<USoundBase> FireLoopSound;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> CrackedGlassMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> AlloyMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> RubberMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> VertexColorPBRMat;

	bool bAudioLoaded = false;
	bool bAssetsPreloaded = false;
	double LastCrashSoundTime = -10.0;
	double LastGlassSoundTime = -10.0;
};
