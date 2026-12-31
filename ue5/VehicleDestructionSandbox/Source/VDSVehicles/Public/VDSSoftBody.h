#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/HitResult.h"
#include "VDSSoftBody.generated.h"

class AVDSDestructibleVehicle;
class UPrimitiveComponent;
class USceneComponent;
class UStaticMeshComponent;

/**
 * Turns the player's SUV into the soft-body SUV of the optional SUVDamage plugin: real crush, tearing parts, glass, airbags and fire.
 * The vehicle keeps its input, drive model, cameras, driver and HUD. This component swaps its meshes and collision for the
 * plugin's, passes the plugin's contacts on to whatever was hit, and copies the damage back into the vehicle's own state.
 *
 * Always compiled. Without the plugin (VDS_WITH_SUV_DAMAGE=0) or its assets, IsAvailable() is false and nothing here runs.
 */
UCLASS()
class VDSVEHICLES_API UVDSSoftBodyComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UVDSSoftBodyComponent();

	/** True if the plugin was built in and the car's assets and cage file are installed. -VDSNoSoftSUV turns it off. */
	static bool IsAvailable();

	/** Loads everything the car needs without touching the vehicle. Null if anything is missing, and the ordinary SUV is built instead. */
	static UVDSSoftBodyComponent* TryCreate(AVDSDestructibleVehicle& InVehicle);

	/** Sets the vehicle's size, wheels, cameras and lights to this car's. */
	void FitVehicle();

	/** Builds the meshes and hands the chassis to the plugin. Last, because later changes of size or mass would undo its work. */
	void TakeOver();

	/** Gives the chassis back, so that the same actor can become another vehicle. */
	void GiveBack();

	void SetFrozen(bool bFrozen);

	/** Call after setting the car's speed by hand, or the airbags take it for a crash. */
	void ForgetMotion();

	/** Before the vehicle's own tick work: passes contacts on and reads the damage. */
	void PreDrive(float DeltaSeconds);

	/** After the suspension: places the wheels and airbags. */
	void PostDrive();

	/** Impulse in kg cm/s. The car loses the momentum through its bodywork. */
	void ApplyImpact(const FVector& Point, const FVector& Impulse, float RadiusCm);

	void ApplyBlast(const FVector& Origin, float RadiusCm);

	float GetDamageRatio() const { return DamageRatio; }

	/** Largest dent within RadiusCm of a point in the chassis' space, m. */
	float GetCrushNearM(const FVector& LocalPoint, float RadiusCm) const;

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	/** What one obstacle has received since the contact began. */
	struct FPendingContact
	{
		TWeakObjectPtr<UPrimitiveComponent> Component;
		FVector Impulse = FVector::ZeroVector;
		FVector WeightedPoint = FVector::ZeroVector;
		FVector OwnVelocity = FVector::ZeroVector; // of this car before the contact
		FVector StruckVelocity = FVector::ZeroVector; // of the vehicle it hit, if it is one
		double Weight = 0.0;
		float Age = 0.0f;
		bool bTouched = false;
	};

	UFUNCTION()
	void HandlePartDetached(FName PartName, AActor* DetachedActor);

	/** Hits that Chaos handled because the cage was asleep, such as the back of a launch ramp. */
	UFUNCTION()
	void HandleHullHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	/** Starts judging how hard this crash is for the driver, unless one is being judged already. */
	void StartCrashWindow(const FVector& VelocityBefore);

	void PassOnContacts(float DeltaSeconds);
	void ReadDamage(float DeltaSeconds);
	void ReportScore(float DeltaSeconds);
	void UpdateAirbags();

	/** The plugin moves the body itself each frame and needs physics to step with the frame. Only this world is changed. */
	void SetSynchronousPhysics(bool bSynchronous);

	UPROPERTY()
	TObjectPtr<AVDSDestructibleVehicle> Vehicle;

	/** USUVDamageComponent. Not named here, because the plugin may be absent. */
	UPROPERTY()
	TObjectPtr<UActorComponent> DamageComponent;

	/** The plugin's blueprint class, which holds the meshes. */
	UPROPERTY()
	TObjectPtr<UClass> SourceClass;

	UPROPERTY()
	TArray<TObjectPtr<USceneComponent>> BuiltComponents;

	/** Steer and camber turn the pivots; only the wheels under them roll. In the vehicle's wheel order. */
	UPROPERTY()
	TArray<TObjectPtr<USceneComponent>> WheelPivots;

	UPROPERTY()
	TArray<TObjectPtr<USceneComponent>> WheelSpinners;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Airbags;

	TArray<FPendingContact> PendingContacts;
	int32 CageWheel[4] = { INDEX_NONE, INDEX_NONE, INDEX_NONE, INDEX_NONE };
	FVector WheelAnchors[4];
	TArray<bool> PaneWasBroken;
	bool bSynchronousPhysics = false;
	bool bDamageChanging = true;
	float DamageRatio = 0.0f;
	float ScoredRatio = 0.0f;
	float ScoreWait = 0.0f;
	int32 NewParts = 0;
	int32 NewPanes = 0;
};
