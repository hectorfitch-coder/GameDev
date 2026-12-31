#pragma once

#include "CoreMinimal.h"
#include "Core/InjuryModel.h"
#include "Subsystems/WorldSubsystem.h"
#include "VDSInjurySubsystem.generated.h"

class AVDSDestructibleVehicle;
class AVDSSeveredLimb;
class UBoxComponent;
class UDecalComponent;
class UMaterialInterface;
class UPhysicalMaterial;
class UVDSDriverMeshComponent;
class UVDSRagdollComponent;

/** What the HUD shows. Rebuilt only when somebody's injuries change. */
struct FVDSInjurySummary
{
	int32 Hurt = 0;
	int32 Unconscious = 0;
	int32 Dead = 0;
	int32 LimbsLost = 0;
	FString LastPersonLine;
	TArray<FString> LastInjuries;
	FString DriverLine;

	bool HasAny() const { return Hurt + Unconscious + Dead > 0; }
};

/**
 * Finds people struck by vehicles, debris, wheels and shockwaves, keeps the number of
 * active ragdolls, loose limbs and blood decals within limits, and totals the injuries.
 * Console variable vds.Gore (default 1) turns off blood and dismemberment.
 */
UCLASS()
class VDSVEHICLES_API UVDSInjurySubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Anything with a box collider that can strike a person. */
	void RegisterMover(UBoxComponent* Box, AVDSDestructibleVehicle* VehicleOrNull);
	void UnregisterMover(UBoxComponent* Box);
	void RegisterPerson(UVDSRagdollComponent* Person);
	void UnregisterPerson(UVDSRagdollComponent* Person);
	void ApplyShockwave(const FVector& Origin, float RadiusCm, float PeakSpeedCmPerSec);
	void ReportDriver(AVDSDestructibleVehicle* Vehicle, UVDSDriverMeshComponent* Driver);
	/** The driver was replaced by an unhurt one, so drop them from the totals. */
	void ForgetDriver(UVDSDriverMeshComponent* Driver);

	/** A person became an active ragdoll: freezes the oldest if there are too many. */
	void NotifyActivated(UVDSRagdollComponent* Person);
	void NotifyInjury(UVDSRagdollComponent* Person);

	void AddBlood(const FVector& Pos, float RadiusCm);
	void AddBloodSmear(const FVector& A, const FVector& B, float WidthCm);
	/** Returns null if the material is missing or gore is off. */
	UDecalComponent* AddBloodDecal(USceneComponent* Parent, FName Bone, const FVector& Location, const FRotator& Rotation, float SizeCm);
	void RegisterLimb(AVDSSeveredLimb* Limb);
	/** Removes loose limbs, marks and the summary. People are respawned by the arena. */
	void ResetAll();

	const FVDSInjurySummary& GetSummary() const { return Summary; }
	UPhysicalMaterial* GetBodyPhysicalMaterial();
	static bool IsGoreEnabled();
	static void DescribeInjuries(const VDS::InjuryModel& Model, int32 MaxLines, TArray<FString>& OutLines);
	static const TCHAR* StatusWord(VDS::Consciousness Status);

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	struct FMover
	{
		TWeakObjectPtr<UBoxComponent> Box;
		TWeakObjectPtr<AVDSDestructibleVehicle> Vehicle;
	};

	void DetectStrikes(float DeltaTime);
	void DetectRunOvers(float DeltaTime);
	void UpdatePersonHulls();
	void ClearGore();
	void RebuildSummary();

	static constexpr int32 MaxActiveRagdolls = 8;
	static constexpr int32 MaxLooseLimbs = 6;
	static constexpr int32 MaxDecals = 24;

	TArray<FMover> Movers;
	TArray<TWeakObjectPtr<UVDSRagdollComponent>> People;
	TArray<TWeakObjectPtr<UVDSRagdollComponent>> ActiveOrder; // oldest first
	TArray<TWeakObjectPtr<UVDSDriverMeshComponent>> HurtDrivers;
	TWeakObjectPtr<UVDSRagdollComponent> LastPerson;
	TWeakObjectPtr<UVDSDriverMeshComponent> PlayerDriver;
	FVDSInjurySummary Summary;
	bool bSummaryDirty = false;
	bool bGoreWasEnabled = true;
	bool bHullsOn = false;

	UPROPERTY()
	TArray<TObjectPtr<AVDSSeveredLimb>> Limbs;

	UPROPERTY()
	TArray<TObjectPtr<UDecalComponent>> Decals;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> DecalMaterial;

	UPROPERTY()
	TObjectPtr<UPhysicalMaterial> BodyPhysicalMaterial;

	bool bDecalMaterialTried = false;
};
