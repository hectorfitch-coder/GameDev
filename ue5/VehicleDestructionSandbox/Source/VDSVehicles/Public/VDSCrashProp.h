#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VDSTypes.h"
#include "VDSCrashProp.generated.h"

class AVDSDebrisPiece;
class UBoxComponent;
class UProceduralMeshComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnVDSCrashPropDebris, AVDSDebrisPiece*, DebrisPiece);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnVDSDrumsSetOff, const UWorld*, const AActor*);

/**
 * Interactive crash prop for Pileup Lab Staging Time & bigger emergent chain reactions:
 *  - LaunchRamp: sloped steel wedge with complex collision for airborne highway slams.
 *  - ConcreteBlockade: heavy 3,200 kg moveable concrete highway barricade.
 *  - HazardDrumCluster: pressurised industrial drum cluster triggering a pure physics
 *    kinetic shockwave (no human injury modelling) that launches and crumples nearby vehicles.
 */
UCLASS()
class VDSVEHICLES_API AVDSCrashProp : public AActor
{
	GENERATED_BODY()

public:
	AVDSCrashProp();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Prop")
	TObjectPtr<UBoxComponent> CollisionBox;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Prop")
	TObjectPtr<UProceduralMeshComponent> VisualMesh;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Prop")
	EVDSCrashPropType PropType = EVDSCrashPropType::LaunchRamp;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Prop")
	bool bDetonated = false;

	UPROPERTY(BlueprintAssignable, Category = "VDS|Prop")
	FOnVDSCrashPropDebris OnDebrisSpawned;

	UFUNCTION(BlueprintCallable, Category = "VDS|Prop")
	void InitialiseProp(EVDSCrashPropType InType);

	UFUNCTION(BlueprintCallable, Category = "VDS|Prop")
	void InitialiseBreakablePole();

	/** The drums' blast: effects, and a shove with damage to nearby vehicles and debris. Exclude is left untouched. */
	static void ApplyShockwave(UWorld* World, const FVector& Origin, const AActor* Exclude = nullptr);

	/** A hit is about to set off drums: which world, and what hit them. */
	static FOnVDSDrumsSetOff OnDrumsSetOff;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Prop")
	bool bIsBreakablePole = false;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Prop")
	bool bPoleSnapped = false;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void HandlePropHit(
		UPrimitiveComponent* HitComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		FVector NormalImpulse,
		const FHitResult& Hit);

	void TriggerHazardShockwave();
	void BuildLaunchRampMesh();
	void BuildConcreteBlockadeMesh();
	void BuildHazardDrumClusterMesh();
	void BuildBreakableLightPoleMesh();
	void ApplyDefaultMaterial();

	bool bInitialised = false;
};
