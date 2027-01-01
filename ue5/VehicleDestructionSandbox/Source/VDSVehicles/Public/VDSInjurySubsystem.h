#pragma once

#include "CoreMinimal.h"
#include "Core/InjuryModel.h"
#include "Subsystems/WorldSubsystem.h"
#include "VDSInjurySubsystem.generated.h"

class AVDSDestructibleVehicle;
class AVDSSeveredLimb;
class UBoxComponent;
class UDecalComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPhysicsAsset;
class UStaticMesh;
class UVDSCrashFXSubsystem;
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
 * Console variable vds.Gore: 0 no blood, 1 blood (default), 2 more of it, and limbs come off.
 */
UCLASS()
class VDSVEHICLES_API UVDSInjurySubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Anything with a box collider that can strike a person. */
	void RegisterMover(UBoxComponent* Box, AVDSDestructibleVehicle* VehicleOrNull);
	void UnregisterMover(UBoxComponent* Box);
	int32 GetMoverCount() const { return Movers.Num(); }
	/** Null where the box has gone. OutVehicle is null for what is not a vehicle. */
	UBoxComponent* GetMover(int32 Index, AVDSDestructibleVehicle*& OutVehicle) const;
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
	/**
	 * Blood as a decal on a car, a wall or a person: one cell of the blood sheet. HalfCm is half its width, DepthCm
	 * how far it reaches either way. Returns null if no material is installed or gore is off.
	 */
	UDecalComponent* AddStain(USceneComponent* Parent, FName Bone, const FVector& Location, const FRotator& Rotation,
		float HalfCm, float DepthCm, int32 Cell);
	/** The burst at the contact and the blood on the car. Normal points from the vehicle to the person. */
	void BloodFromStrike(AVDSDestructibleVehicle* Vehicle, const FVector& Point, const FVector& Normal, const FVector& Velocity, float ClosingMps);
	void AddCarStain(AVDSDestructibleVehicle* Vehicle, const FVector& Point, const FVector& Normal, const FVector& Travel, float SpeedMps, int32 Cell = -1);
	/** On a wall, barrier or post. */
	void AddSurfaceSplat(USceneComponent* Surface, const FVector& Point, const FVector& Normal, float SpeedMps);
	/** True if this person may move about now: only a few do at once. */
	bool TryStartTwitch(UVDSRagdollComponent* Person);
	/** The nearest person still standing, or null. */
	UVDSRagdollComponent* FindStandingPerson(const FVector& Near) const;
	/**
	 * The first standing person a box of this size would meet going Travel, or null. OutAlong is the share of Travel
	 * gone by then, and OutNormal points from the box to them.
	 */
	UVDSRagdollComponent* FindStandingPersonInPath(const FTransform& Box, const FVector& HalfCm, const FVector& Travel,
		FVector& OutNormal, float& OutAlong) const;
	int32 GetDecalCount() const { return Decals.Num(); }
	void RegisterLimb(AVDSSeveredLimb* Limb);
	/** Removes loose limbs, marks and the summary. People are respawned by the arena. */
	void ResetAll();

	const FVDSInjurySummary& GetSummary() const { return Summary; }
	UPhysicalMaterial* GetBodyPhysicalMaterial();
	/** For the cut ends of limbs. Both are null until gore is first set to full. */
	UStaticMesh* GetWoundMesh() const { return WoundMesh; }
	UMaterialInterface* GetWoundMaterial() const;
	/** vds.Gore, held to 0..2. */
	static int32 GoreLevel();
	static bool IsGoreEnabled() { return GoreLevel() > 0; }
	static bool CanSever() { return GoreLevel() >= 2; }
	static void DescribeInjuries(const VDS::InjuryModel& Model, int32 MaxLines, TArray<FString>& OutLines, const UVDSRagdollComponent* Person = nullptr);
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
	void AddDriverBlood(AVDSDestructibleVehicle* Vehicle, UVDSDriverMeshComponent* Driver);
	/** Wheels that roll through a pool leave a fading print. */
	void UpdateTyrePrints(UVDSCrashFXSubsystem& FX, float Seconds);
	void RemoveLimbs();
	/** Makes the stains and loads what a cut needs, so that a hit makes no material and loads nothing. */
	void PrepareGore(int32 Level);
	int32 MaxStains() const;
	/** Hides a stain and keeps it for the next one. */
	void ReleaseStain(UDecalComponent* Decal);
	void ClearGore();
	void RebuildSummary();

	static constexpr int32 MaxActiveRagdolls = 8;
	static constexpr int32 MaxLooseLimbs = 6;
	static constexpr int32 MaxDecalsLow = 24;
	static constexpr int32 MaxDecalsFull = 56;
	static constexpr int32 MaxTwitching = 3;
	static constexpr int32 MaxTyreTrails = 4;

	struct FTyreTrail
	{
		TWeakObjectPtr<AVDSDestructibleVehicle> Vehicle;
		/** Where each wheel's last print ended, and how far it still prints. */
		FVector Last[4];
		float LeftCm[4] = {};
	};

	TArray<FMover> Movers;
	TArray<TWeakObjectPtr<UVDSRagdollComponent>> People;
	TArray<TWeakObjectPtr<UVDSRagdollComponent>> ActiveOrder; // oldest first
	TArray<TWeakObjectPtr<UVDSDriverMeshComponent>> HurtDrivers;
	TWeakObjectPtr<UVDSRagdollComponent> LastPerson;
	TWeakObjectPtr<UVDSDriverMeshComponent> PlayerDriver;
	FVDSInjurySummary Summary;
	bool bSummaryDirty = false;
	int32 GoreLevelSeen = 1;
	bool bHullsOn = false;
	TArray<TWeakObjectPtr<UVDSRagdollComponent>> Twitching;
	FTyreTrail TyreTrails[MaxTyreTrails];
	/** Kept between checks, so that none allocates. */
	TArray<FVector4> Pools;
	float TyreSeconds = 0.0f;

	UPROPERTY()
	TArray<TObjectPtr<AVDSSeveredLimb>> Limbs;

	/** Shown, oldest first. */
	UPROPERTY()
	TArray<TObjectPtr<UDecalComponent>> Decals;

	UPROPERTY()
	TArray<TObjectPtr<UDecalComponent>> SpareDecals;

	/** Owns every stain, so that one outlives the car or person it was on. */
	UPROPERTY()
	TObjectPtr<AActor> StainActor;

	UPROPERTY()
	TObjectPtr<UStaticMesh> WoundMesh;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> WoundMaterial;

	/** Held from the first person on, as a strike needs it at once. */
	UPROPERTY()
	TObjectPtr<UPhysicsAsset> MannequinPhysics;
	bool bMannequinPhysicsSought = false;

	UPROPERTY()
	TObjectPtr<UPhysicalMaterial> BodyPhysicalMaterial;
};
