#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/InjuryModel.h"
#include "VDSRagdollComponent.generated.h"

class AVDSDestructibleVehicle;
class USkeletalMeshComponent;
class UStaticMeshComponent;
class UVDSInjurySubsystem;

/** Object channel of ragdolls, loose limbs and the vehicles' person hulls (DefaultEngine.ini: VDSPerson). */
constexpr ECollisionChannel ECC_VDSPerson = ECC_GameTraceChannel1;

/** Gives a ragdoll body or loose limb the collision it needs: solid to the world, unseen by wheel traces and cameras. */
VDSVEHICLES_API void VDSSetPersonCollision(UPrimitiveComponent* Component);

/**
 * Turns a standing person into a force-injured ragdoll when struck. Costs nothing until then:
 * no physics bodies exist while the mesh has no collision, and the component never ticks itself.
 * States: standing, active (simulating), frozen (holds its last pose; reactivates if hit).
 */
UCLASS(ClassGroup = (VDS))
class VDSVEHICLES_API UVDSRagdollComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UVDSRagdollComponent();

	/** Clothing and face follow the body by leader pose. Any of the four may be null or empty. */
	void Setup(USkeletalMeshComponent* InBody, USkeletalMeshComponent* Top, USkeletalMeshComponent* Bottom, USkeletalMeshComponent* Shoes, USkeletalMeshComponent* InFace, bool bFemale, int32 Seed);

	/** Hit by the front, side or back of a vehicle. Normal points from the vehicle to the person. */
	void Strike(AVDSDestructibleVehicle* Vehicle, const FVector& Point, const FVector& Normal, const FVector& VehicleVelocity, float ClosingMps);
	/** Hit by debris or a prop. Below the knock-down impulse only the injury is recorded. */
	void StrikeByObject(const FVector& Point, const FVector& ImpulseNs, float ClosingMps, float ObjectMassKg, bool bKnockDown);
	void Blast(const FVector& Direction, float SpeedMps);
	/** Applies wheel loads to body parts under this vehicle's wheels. */
	void CheckWheels(const AVDSDestructibleVehicle& Vehicle, float DeltaTime);

	/** Driven by the injury subsystem. */
	void Update(float DeltaTime);
	void Freeze();
	void HideWoundCaps();

	bool IsStanding() const { return State == EState::Standing; }
	bool IsActive() const { return State == EState::Active; }
	/** Moving about after landing. */
	bool IsTwitching() const { return TwitchSeconds > 0.0f; }
	/** Come to rest: with gore off they would be frozen now, and they count as frozen to whatever hits them. */
	bool IsResting() const { return bAtRest && State == EState::Active; }
	/** False for a short time after being struck, so that one blow is not counted every frame. */
	bool CanBeStruck() const;
	FVector GetCentre() const;
	float GetMassKg() const { return Profile.MassKg; }
	int32 GetLimbsLost() const { return LimbsLost; }
	/** Whether this part has come off, at its own cut or one above it. */
	bool HasLostLimb(VDS::BodyRegion Region) const;
	const VDS::InjuryModel& GetInjuries() const { return Injuries; }

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	enum class EState : uint8 { Standing, Active, Frozen };

	UFUNCTION()
	void HandleBodyHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	bool ActivateRagdoll();
	bool RegionForBone(FName Bone, VDS::BodyRegion& Out) const;
	float RegionMassKg(VDS::BodyRegion Region) const;
	void SetUpBodies();
	/** Body speeds before the next physics step; HandleBodyHit cannot take more off a part than it had. */
	void RecordBodyVelocities();
	/** Terminating any one body unregisters the whole mesh from collision events; this registers it again. */
	void RenewHitEvents();
	void ApplyJointState();
	void ApplyInjuryChanges();
	void SeverLimb(VDS::LimbCut Cut);
	void UpdateBlood(float DeltaTime);
	/** The sound and the blood of what HandleBodyHit queued. */
	void UseContacts();
	/** Each lost limb's stump spurts a few times, weaker each time, also once the body lies frozen. */
	void PulseStumps(float DeltaTime);
	void UpdateTwitch(float DeltaTime);
	/** Freezes someone at rest, so that a new blow meets them as it does with gore off. */
	void EndRest();
	/** Notes the car that a body off the ground lies on or against, so that it falls if that car moves away. */
	void FindHolder();
	UVDSInjurySubsystem* GetInjurySubsystem() const;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Body;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> TopClothing;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> BottomClothing;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> ShoesClothing;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Face;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> WoundCaps;

	VDS::BodyProfile Profile;
	VDS::InjuryModel Injuries;
	EState State = EState::Standing;

	/** Bones tested against wheels, their regions, and which wheels are on each. */
	static constexpr int32 MaxProbes = 16;
	int32 ProbeBone[MaxProbes];
	FName ProbeName[MaxProbes];
	VDS::BodyRegion ProbeRegion[MaxProbes];
	int32 ProbeCount = 0;
	TWeakObjectPtr<const AVDSDestructibleVehicle> ProbeVehicle[MaxProbes];
	uint8 ProbeWheels[MaxProbes];
	TArray<FVector> BodyVelocity; // indexed as Body->Bodies

	/** A blow after the first, kept for Update: nothing may be made inside the physics callback. */
	struct FContact
	{
		FVector Point = FVector::ZeroVector;
		FVector Normal = FVector::UpVector;
		TWeakObjectPtr<UPrimitiveComponent> Other;
		float SpeedMps = 0.0f;
	};
	static constexpr int32 MaxContacts = 4;
	FContact Contacts[MaxContacts];
	int32 ContactCount = 0;

	struct FStump
	{
		/** The bone that is left, and the cut and the way out of it in that bone's space. */
		int32 Bone = INDEX_NONE;
		FVector Offset = FVector::ZeroVector;
		FVector Direction = FVector::UpVector;
		int32 PulsesLeft = 0;
		float Wait = 0.0f;
	};
	static constexpr int32 MaxStumps = 4;
	FStump Stumps[MaxStumps];
	int32 StumpCount = 0;

	double LastHitSoundTime = -100.0;
	double LastMarkTime = -100.0;
	FVector LastMarkPos = FVector::ZeroVector;
	float TwitchSeconds = 0.0f;
	float TwitchWait = 0.0f;
	int32 TwitchesLeft = 0;
	bool bAtRest = false;
	bool bTwitchDecided = false;
	bool bTwitchWeak = false;

	uint8 DecalAis[VDS::RegionCount];
	uint32 SeveredMask = 0; // bit per VDS::LimbCut
	int32 LimbsLost = 0;
	bool bHasSpine05 = false;
	bool bInjuryPending = false;
	bool bGivenUp = false;
	/** Pools under this body: another if it is moved on, up to MaxPools. */
	static constexpr int32 MaxPools = 3;
	int32 PoolCount = 0;
	/** What holds a frozen body up, where that was when the body froze, and for how long it has been frozen. */
	TWeakObjectPtr<const AVDSDestructibleVehicle> Holder;
	FVector HolderPos = FVector::ZeroVector;
	float FrozenSeconds = 0.0f;
	bool bHeld = false;
	int32 AirWakes = 0;
	FVector LastPoolPos = FVector::ZeroVector;
	float SlowSeconds = 0.0f;
	float ActiveSeconds = 0.0f;
	float StillSeconds = 0.0f;
	float ToneSeconds = 0.0f;
	float ToneRefreshSeconds = 0.0f;
	double LastStrikeTime = -100.0;
	float GroundZ = 0.0f;
	FVector LastSmearPos = FVector::ZeroVector;
	bool bHasSmearPos = false;
};
