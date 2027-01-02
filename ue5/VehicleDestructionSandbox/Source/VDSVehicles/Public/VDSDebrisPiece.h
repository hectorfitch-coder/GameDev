#pragma once

#include "CoreMinimal.h"
#include "Core/CrashFeedback.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "VDSDebrisPiece.generated.h"

class UBoxComponent;
class UPhysicalMaterial;
class UProceduralMeshComponent;
struct FVDSCutSection;
class AVDSDebrisPiece;

/** Keeps the number of loose pieces being simulated down, without searching the world for them. */
UCLASS()
class VDSVEHICLES_API UVDSDebrisSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	void Register(AVDSDebrisPiece* Piece);
	void Unregister(AVDSDebrisPiece* Piece);

private:
	static constexpr int32 MaxSimulating = 150;

	/** Notes which pieces are moving and stops the ones over the limit. */
	void Sweep();

	TArray<TWeakObjectPtr<AVDSDebrisPiece>> Pieces;
	FTimerHandle SweepTimer;
	uint32 NextSequence = 0;
};

/**
 * Lightweight physics-simulated debris: a part broken off a vehicle (made from that vehicle's
 * own geometry), a glass or metal shard, a drum, or a roadside water barrel.
 */
UCLASS()
class VDSVEHICLES_API AVDSDebrisPiece : public AActor
{
	GENERATED_BODY()

public:
	AVDSDebrisPiece();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Debris")
	TObjectPtr<UBoxComponent> CollisionBox;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Debris")
	TObjectPtr<UProceduralMeshComponent> VisualMesh;

	enum class ESurface : uint8 { Vehicle, Debris };

	/** Shared physics surfaces for everything that crashes: almost no bounce, metal-like friction. */
	static UPhysicalMaterial* GetCrashMaterial(ESurface Surface);

	/** Overlapping bodies ease apart at this speed instead of being thrown apart. */
	static constexpr float MaxDepenetrationCmPerSec = 100.0f;

	/**
	 * Geometry in the vehicle's space. The actor must stand where Bounds' centre is, turned like the vehicle.
	 * bSheetMetal: single sheets, which need an inner side. Leave it off for closed shapes such as wheels.
	 */
	void InitialiseVehiclePart(
		const TArray<FVDSCutSection>& Sections,
		const FBox& Bounds,
		bool bSheetMetal,
		float MassKg,
		const FVector& InitialVelocityCmPerSec,
		const FVector& SpinDegPerSec);

	/** A small, thin, irregular splinter. */
	void InitialiseShard(
		float RadiusCm,
		const FLinearColor& Colour,
		float MassKg,
		const FVector& InitialVelocityCmPerSec,
		const FVector& SpinDegPerSec);

	/** Fixes the piece to a vehicle that moves it itself: no physics, and it is never tidied away. LetGo ends that. */
	void HoldOn(USceneComponent* To);
	void LetGo(const FVector& VelocityCmPerSec, const FVector& SpinDegPerSec);

	/** Lands on the road, but ignores vehicles, their wheels and the camera. */
	void PassThroughVehicles();

	UFUNCTION(BlueprintCallable, Category = "VDS|Debris")
	void InitialiseCylinderDebris(
		float RadiusCm,
		float WidthCm,
		const FLinearColor& PaintColour,
		float MassKg,
		const FVector& InitialVelocityCmPerSec,
		const FVector& AngularImpulseDegPerSec);

	void ApplyMaterialOverride(const TCHAR* AssetPath);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	friend class UVDSDebrisSubsystem;

	bool IsTouchingVehicle() const;
	/** Stops simulating: left lying if it is near the ground, removed if it is in the air. */
	void RetireFromPhysics();

	void SetUpBody(const FVector& HalfExtentsCm, float MassKg, const FVector& VelocityCmPerSec, const FVector& SpinDegPerSec);
	void CollideOnceClear();
	void WaitUntilClear();
	void BuildShardMesh(float RadiusCm, float HalfThicknessCm, const FLinearColor& Colour);
	void BuildCylinderMesh(float RadiusCm, float WidthCm, const FLinearColor& Colour, int32 Segments = 12);
	void ApplyDefaultMaterial();
	/** Reports hits for a while, so that a loose part can be heard landing. */
	void ListenForLanding(bool bInWheel, bool bInSheetMetal, bool bAtRest = false);
	void StartListenTimer();
	void StopListeningForLanding();

	UFUNCTION()
	void HandleLandingHit(
		UPrimitiveComponent* HitComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		FVector NormalImpulse,
		const FHitResult& Hit);

	VDS::ImpactGate LandingGate{ 0.8f };
	FTimerHandle ListenTimer;
	bool bLandsAsWheel = false;
	bool bSparksOnLanding = false;
	/** Set for a drum standing still, which may wait a long time to be hit. */
	bool bTimeFromFirstHit = false;
	bool bIsShard = false;
	/** Order of making, and when it last moved faster than 1 m/s, for UVDSDebrisSubsystem. */
	uint32 Sequence = 0;
	double LastFastSeconds = -1000.0;

	FTimerHandle ClearanceTimer;
	int32 ClearanceChecksLeft = 0;
};
