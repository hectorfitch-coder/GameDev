#pragma once

#include "CoreMinimal.h"
#include "Core/CarHandling.h"
#include "Core/CrashFeedback.h"
#include "GameFramework/Pawn.h"
#include "Math/RandomStream.h"
#include "VDSTypes.h"
#include "VDSDestructibleVehicle.generated.h"

class UAudioComponent;
class UBoxComponent;
class UCameraComponent;
class UProceduralMeshComponent;
class USoundBase;
class USpotLightComponent;
class USpringArmComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UVDSDeformationComponent;
class UVDSSoftBodyComponent;
class AVDSDebrisPiece;
struct FVDSCutSection;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnVDSDebrisActorSpawned, AVDSDebrisPiece*, DebrisPiece);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnVDSPlayerHeavyImpact, float, ImpactDeltaVMps);

/**
 * Self-contained Milestone 1 drivable, AI-capable, permanently deformable vehicle.
 * Uses a Chaos physics chassis box, 4-corner raycast spring-damper suspension & tyre traction,
 * sculpted subdivided ProceduralMeshComponent body bound to UVDSDeformationComponent,
 * detachable panel/wheel/glass debris spawning, and 1P / 3P / Exterior cameras.
 * Designed so Fab City Sample Vehicles skeletal/modular meshes can replace BodyMesh later.
 */
UCLASS()
class VDSVEHICLES_API AVDSDestructibleVehicle : public APawn
{
	GENERATED_BODY()

	friend class UVDSSoftBodyComponent; // stands in for the lattice, meshes and collision of one player car

public:
	AVDSDestructibleVehicle();

	/** Safe height to spawn a vehicle's centre at, before its body is built. Call PlaceOnRoad() once it is configured. */
	static float GetRideHeightCm(EVDSVehicleCategory Category);

	/** Half length and half width of the body that this category and mesh variant really use. */
	static FVector2D GetBodyHalfSizeCm(EVDSVehicleCategory Category, int32 Variant = 0);

	/** The mesh variant that will really be built: Variant if its assets are installed, else the category's base mesh. */
	static int32 ResolveMeshVariant(EVDSVehicleCategory Category, int32 Variant);

	/** A weighted draw from the installed mesh variants for one traffic vehicle. */
	static int32 PickTrafficMeshVariant(EVDSVehicleCategory Category, const FRandomStream& Random);

	/** The mesh variant the player drives: the owner's own SUV for the SUV, else the base mesh. */
	static int32 GetPlayerMeshVariant(EVDSVehicleCategory Category);

	/** True for taxis and police cars, whose own paint work is kept instead of the body colour. */
	static bool HasFixedLivery(EVDSVehicleCategory Category, int32 Variant);

	/** Moves the category's default driver seat to suit this vehicle's mesh variant. */
	void AdjustDriverSeat(FVector& InOutSeat) const;

	/** Sets the vehicle at rest on its suspension, with the road surface at Z = 0. */
	void PlaceOnRoad();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Chassis")
	TObjectPtr<UBoxComponent> ChassisBox;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Visuals")
	TObjectPtr<UProceduralMeshComponent> BodyMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Visuals")
	TObjectPtr<UProceduralMeshComponent> BonnetMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Visuals")
	TObjectPtr<UProceduralMeshComponent> FrontBumperMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Visuals")
	TObjectPtr<UProceduralMeshComponent> RearBumperMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Visuals")
	TObjectPtr<UProceduralMeshComponent> LeftDoorMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Visuals")
	TObjectPtr<UProceduralMeshComponent> RightDoorMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Visuals")
	TArray<TObjectPtr<UProceduralMeshComponent>> WheelMeshes;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Audio")
	TObjectPtr<UAudioComponent> EngineAudioComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Audio")
	TObjectPtr<UAudioComponent> ScreechAudioComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Audio")
	TObjectPtr<UAudioComponent> ScrapeAudioComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Audio")
	TObjectPtr<UAudioComponent> FireAudioComp;

	/** The player's engine is idle, low (EngineAudioComp) and high loops mixed by revs. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Audio")
	TObjectPtr<UAudioComponent> EngineIdleAudioComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Audio")
	TObjectPtr<UAudioComponent> EngineHighAudioComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Audio")
	TObjectPtr<UAudioComponent> RoadAudioComp;

	/** Wind past the player's car at speed, not placed in the world. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Audio")
	TObjectPtr<UAudioComponent> WindAudioComp;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Deformation")
	TObjectPtr<UVDSDeformationComponent> DeformationComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Camera")
	TObjectPtr<USpringArmComponent> ChaseSpringArm;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Camera")
	TObjectPtr<UCameraComponent> ChaseCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Camera")
	TObjectPtr<UCameraComponent> FirstPersonCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Camera")
	TObjectPtr<USpringArmComponent> ExteriorSpringArm;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Camera")
	TObjectPtr<UCameraComponent> ExteriorCamera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Lights")
	TObjectPtr<USpotLightComponent> LeftHeadlight;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|Lights")
	TObjectPtr<USpotLightComponent> RightHeadlight;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Config")
	EVDSVehicleCategory VehicleCategory = EVDSVehicleCategory::Car;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Config")
	int32 MeshVariant = 0;

	/** Builds the player's SUV as the soft-body car, if it is installed. Ignored for traffic and other categories. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Config")
	bool bDestructibleSUV = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Config")
	FLinearColor BodyPaintColour = FLinearColor(0.75f, 0.14f, 0.12f, 1.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|Config")
	float RoadFrictionMultiplier = 0.92f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|AI")
	bool bAIControlled = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|AI")
	float TargetCruiseSpeedMps = 18.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "VDS|AI")
	float LaneCenterYCm = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|AI")
	bool bYieldedToPhysics = false;

	/** Half the undamaged body box, in cm. */
	const FVector& GetRestHalfSizeCm() const { return RestChassisHalfCm; }

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Staging")
	bool bStagingFrozen = false;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|AI")
	float DesiredHeadingYawDeg = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|AI")
	FVector LaneOriginWorld = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Camera")
	EVDSCameraMode ActiveCameraMode = EVDSCameraMode::ThirdPerson;

	UPROPERTY(BlueprintAssignable, Category = "VDS|Debris")
	FOnVDSDebrisActorSpawned OnDebrisSpawned;

	UPROPERTY(BlueprintAssignable, Category = "VDS|Events")
	FOnVDSPlayerHeavyImpact OnHeavyImpact;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Mechanical")
	float EngineHealth = 1.0f;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Mechanical")
	bool bHasBentAxle = false;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Mechanical")
	bool bHasBlownTyre = false;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Mechanical")
	bool bFluidLeaking = false;

	UPROPERTY(BlueprintReadOnly, Category = "VDS|Mechanical")
	bool bEngineOnFire = false;

	// Live driving inputs (set by AVDSSandboxPlayerController or AI controller).
	float ThrottleInput = 0.0f;
	float SteerInput = 0.0f;
	bool bHandbrake = false;
	bool bBoost = false;

	UFUNCTION(BlueprintCallable, Category = "VDS|Vehicle")
	void ConfigureVehicle(
		EVDSVehicleCategory InCategory,
		const FLinearColor& InPaintColour,
		bool bInAIControlled,
		float InCruiseSpeedMps,
		float InLaneYCm,
		int32 InMeshVariant = 0);

	UFUNCTION(BlueprintCallable, Category = "VDS|Vehicle")
	void ResetVehicle(
		const FTransform& ResetTransform,
		float InitialSpeedMps,
		EVDSVehicleCategory InCategory,
		bool bInAIControlled);

	UFUNCTION(BlueprintCallable, Category = "VDS|Staging")
	void SetStagingFrozen(bool bFrozen);

	UFUNCTION(BlueprintCallable, Category = "VDS|AI")
	void SetDesiredHeading(float InYawDeg, const FVector& InLaneOrigin);

	UFUNCTION(BlueprintCallable, Category = "VDS|Lights")
	void SetHeadlightsEnabled(bool bEnabled, float Intensity = 24000.0f);

	UFUNCTION(BlueprintCallable, Category = "VDS|Camera")
	void SetCameraMode(EVDSCameraMode NewMode);

	UFUNCTION(BlueprintCallable, Category = "VDS|Camera")
	void CycleCameraMode();

	UFUNCTION(BlueprintCallable, Category = "VDS|Camera")
	void AddCameraOrbitInput(float YawDelta, float PitchDelta);

	/** For the test bot, which reckons ahead how the car will turn. */
	float GetHandlingGripG() const;
	float GetWheelBaseCm() const;

	UFUNCTION(BlueprintPure, Category = "VDS|Vehicle")
	float GetSpeedKmh() const;

	UFUNCTION(BlueprintPure, Category = "VDS|Vehicle")
	float GetDamagePercent() const;

	/** Where an attached wheel meets the road, its size and the weight on it at rest. */
	bool GetWheelPatch(int32 Index, FVector& OutWorld, float& OutHalfWidthCm, float& OutRadiusCm, float& OutLoadN) const;

	/** Boxes shaped like the body that only ragdolls feel. They carry the car's speed but cannot slow or damage it. */
	void SetPersonHullActive(bool bActive);

	bool HasSoftBody() const { return SoftBody != nullptr; }

	/** The box that strikes people: the chassis box, or the whole body of a soft car, whose chassis box is only its core. */
	void GetStrikeBox(FTransform& OutTransform, FVector& OutHalfCm) const;

	/** A person's push on the bodywork, kg cm/s. */
	void ApplyPersonImpact(const FVector& Point, const FVector& Impulse);

	/** Crumples the body in a blast. The caller pushes the car. */
	void ApplyBlastDamage(const FVector& Origin, float RadiusCm, const FVector& Impulse);

	/** Camera shake and gamepad rumble for the player's car, as strong as a hit of this change of speed. */
	void AddCameraShake(float DeltaVMps);

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void HandleChassisHit(
		UPrimitiveComponent* HitComponent,
		AActor* OtherActor,
		UPrimitiveComponent* OtherComp,
		FVector NormalImpulse,
		const FHitResult& Hit);

	UFUNCTION()
	void HandlePanelDetached(FName PartName, FVector LocalReleasePos, FVector ImpulseVel);

	UFUNCTION()
	void HandleGlassShattered(FName PaneName, FVector LocalCentre);

	/** Sparks, dust, sound and camera shake of one hit. */
	/** OtherVelocity is that of what was struck, in cm/s. */
	void PlayImpactEffects(const FVector& Point, const FVector& Normal, float DeltaVMps, const FVector& OtherVelocity, bool bScenery = false);

	/** Nitro Ram shove of another vehicle. */
	void TryNitroRam(AActor* OtherActor, const FVector& Point, const FVector& Impulse);

	/** One hit of the soft car: Impulse is what the other body received, along Push. */
	void HandleSoftContact(AActor* OtherActor, const FVector& Point, const FVector& Push, const FVector& Impulse);

	void ReleaseLooseParts();
	AVDSDebrisPiece* SpawnLoosePart(const TArray<FVDSCutSection>& Sections, const FTransform& MeshTransform, bool bSheetMetal, float MassKg, const FVector& LocalVelCm, FBox* OutBounds = nullptr);

	/** Queues the parts whose latch has just given, so that they are cut out and hung on a hinge. */
	void HangLoosenedParts();
	/** Hinges a part that has just been cut out at its closed place. Bounds are in the body's space. */
	void HangPart(uint8 Part, AVDSDebrisPiece* Piece, const FBox& Bounds);
	/** Swings the hanging parts: gravity, the car's own braking and turning, and the wind. */
	void SwingHungParts(float DeltaSeconds);
	/** Lets a hanging part go. False if it was not hanging. */
	bool DropHungPart(uint8 Part, const FVector& LocalVelCm);
	/** Removes every hanging part, for a repaired car or one that is going away. */
	void ClearHungParts();
	void RebuildBodyAndWheelMeshes();
	bool TryBuildBodyFromStaticMesh();

	/** Fills BodyMesh with this car's own copy of the shared body, which can then crumple and lose parts. */
	bool BuildDeformableBody();
	/** Compiles in the background what this model needs to be drawn as the car's own copy, before the first hit needs it. */
	void PreparePipelines(std::initializer_list<const UStaticMesh*> Meshes);
	/** The same for every car of one model. */
	int32 GetBodyPatternKey() const;
	void BindBodyToDeformation();

	/** Shows the shared body and glass on an undamaged car. The car has no copy of its own until ShowDeformableBody. */
	void ShowIntactBody();

	/** Swaps the shared body for the car's own copy. Called before the first damage is drawn. */
	void ShowDeformableBody();
	bool BuildAndBindDeformableBody();

	/** Builds the car's own copy, still hidden, when the player is about to reach it. */
	void PrepareForCrash();
	bool IsPlayerAboutToReach() const;
	/** Draws the car's own body as cheaply as a shared one once it has stopped changing shape. */
	void SettleBody();

	/** Shows the shared wheel. Wheels do not bend, so only one that loses its tyre or comes off needs its own copy. */
	bool ShowIntactWheel(int32 WheelIndex);
	void ShowDeformableWheel(int32 WheelIndex);
	void HideIntactMeshes();

	/** Nobody looks through a traffic car's cameras or hears its own sounds, so these leave the scene. */
	void SetPlayerPartsActive(bool bActive);

	/** The separate bonnet, bumpers and doors of the built-in body, which an imported body does without. */
	void SetOverlayPanelsActive(bool bActive);

	bool TryBuildWheelFromStaticMesh(int32 WheelIndex, UProceduralMeshComponent* WheelComp);
	void BuildSubdividedBoxSections(const FVector& DimensionsCm);
	void BuildHingedBonnetAndBumpers(const FVector& DimensionsCm);
	void BuildWheelCylinder(UProceduralMeshComponent* WheelComp, float RadiusCm, float WidthCm);
	void UpdateSuspensionAndDrive(float DeltaSeconds);
	void DriveOnTyres(VDS::CarWheel (&Tyres)[4], float DriveAccelCm, float DeltaSeconds);
	void UpdateMechanicalAndFX(float DeltaSeconds);
	/** Sparks, and the scraping they go with, where the bare metal or a rim meets the ground. */
	void UpdateScrapeSparks(float DeltaSeconds, class UVDSCrashFXSubsystem& FX);
	/** The scorch mark that grows under the engine bay of a car burning where it stands. */
	void UpdateFireScorch(float DeltaSeconds, class UVDSCrashFXSubsystem& FX);
	/** Pale steam or dark smoke from the engine bay, which calms down in time. */
	void UpdateWreckSmoke(float DeltaSeconds, class UVDSCrashFXSubsystem& FX);
	void UpdateCameraEffects(float DeltaSeconds);
	void UpdateAICruise();
	void ApplyBodyMaterial();
	void ApplyWheelMaterial(UProceduralMeshComponent* WheelComp);
	void InitPlayerAudioComponents();
	void UpdateAudioLoops(float DeltaSeconds, float SpeedKmh, float MaxSlipRatio, bool bScraping);
	/** Hissing steam, cooling metal and a stuck horn, all on the effects actor's lent voices. */
	void UpdateAftermathSounds(float DeltaSeconds, float SpeedKmh);
	void ResetAftermathSounds();

	/** Measures the car's own change of speed in the moment after a heavy hit, for its driver. */
	void UpdateDriverCrash(float DeltaSeconds);

	UPROPERTY()
	TArray<TObjectPtr<UBoxComponent>> PersonHullBoxes;

	/** Set only while this is the soft-body SUV. */
	UPROPERTY()
	TObjectPtr<UVDSSoftBodyComponent> SoftBody;

	/**
	 * The undamaged car: meshes shared by every car of this kind, which Unreal draws with Nanite and with one
	 * ray tracing structure between them. The deformable meshes above are a full copy for each car.
	 */
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> IntactBody;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> IntactGlass;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> IntactWheels;

	bool bIntactBodyShown = false;
	double BodyUnsettledSeconds = -10.0; // when it was last made ready for the player to hit
	bool bIntactWheelShown[4] = { false, false, false, false };
	bool bDeformableBodyBuilt = false;

	/** How the imported body is placed in the chassis box. */
	struct FBodyFit
	{
		FVector RawCentre = FVector::ZeroVector;
		float RawGroundZ = 0.0f;
		float GroundRestZ = 0.0f;
		bool bRotateYToX = false;
	};
	FBodyFit BodyFit;

	bool bHeavyImpactSent = false;
	bool bPersonHullActive = false;
	FVector LastTickVelocity = FVector::ZeroVector;
	FVector PreCrashVelocity = FVector::ZeroVector;
	float CrashWindowLeft = 0.0f;
	float PeakDeltaVCm = 0.0f;

	FVector ChassisDimensionsCm = FVector(450.0f, 185.0f, 145.0f);
	FVector RestChassisHalfCm = FVector(225.0f, 92.5f, 60.9f);
	float ChassisMassKg = 1450.0f;
	float WheelRadiusCm = 35.0f;
	float WheelWidthCm = 24.0f;
	float SuspensionRestLengthCm = 42.0f;
	float WheelSpinDegrees = 0.0f;
	FVector WheelLocalOffsets[4];
	bool bWheelAttached[4] = { true, true, true, true };
	float WheelDamage[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	float WheelCamberDeg[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	float WheelToeDeg[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	bool bWheelLocked[4] = { false, false, false, false };
	bool bTyreBlown[4] = { false, false, false, false };
	float HeadlightHealth[2] = { 1.0f, 1.0f };
	bool bLightsGloballyWanted = false;
	float DesiredHeadlightIntensity = 24000.0f;
	int32 PuddlesSpawned = 0;
	float FluidLeakAccum = 0.0f;
	float FireAccum = 0.0f;
	/** The mark now growing, or 0. */
	uint32 FireScorchId = 0;
	float FireScorchAge = 0.0f;
	/** How long the burning car has been at rest. */
	float FireRestSeconds = 0.0f;
	/** Marks left by this fire. */
	int32 FireScorchCount = 0;
	/** Where the engine bay was when a mark was last tried, if one was. */
	FVector FireScorchAt = FVector::ZeroVector;
	bool bFireScorchTried = false;
	bool bUsingImportedStaticMesh = false;
	float ImportedUniformScale = 1.0f;
	TArray<int32> GlassSectionIndices;
	TArray<int32> WheelTyreSections[4];
	bool bLeftDoorAttached = true;
	bool bRightDoorAttached = true;
	float LeftDoorSwingDeg = 0.0f;
	float RightDoorSwingDeg = 0.0f;
	float LeftDoorSwingVel = 0.0f;
	float RightDoorSwingVel = 0.0f;
	float LastYawDeg = 0.0f;
	FVector LastSkidPos[4];
	bool bHadLastSkid[4] = { false, false, false, false };
	float WheelWobblePhase = 0.0f;
	float SteeringBias = 0.0f;
	VDS::CarHandlingState Handling;
	/** Where the front wheels point, before damage. */
	float WheelSteerDeg = 0.0f;
	float TyreSlipDeg[4] = {};

	// Hinged panel & bumper states.
	bool bBonnetAttached = true;
	bool bFrontBumperAttached = true;
	bool bRearBumperAttached = true;
	float BonnetFlapAngleDeg = 0.0f;
	float BonnetFlapVelDeg = 0.0f;
	float LastForwardSpeedCm = 0.0f;
	bool bGlassCrackedMaterialApplied = false;

	/** Parts that have broken off but are not yet cut out of the body. */
	struct FLoosePart
	{
		uint8 Part = 0; // VDS::DetachablePartId
		FVector LocalVelCm = FVector::ZeroVector;
		bool bHang = false; // only its latch has given
	};
	TArray<FLoosePart> LooseParts;

	/** Parts that swing on a hinge: doors, the bonnet, the boot lid, or a bumper held at one end. */
	struct FHungPart
	{
		uint8 Part = 0;
		TWeakObjectPtr<AVDSDebrisPiece> Piece;
		// All in the chassis box's space.
		FTransform Shut;
		FVector Pivot = FVector::ZeroVector;
		FVector Free = FVector::ForwardVector; // from the hinge to the end that swings, when shut
		FVector Open = FVector::UpVector;      // the way that end moves as it opens
		FVector LastPivotVelCm = FVector::ZeroVector; // in the world
		float ReachCm = 50.0f;  // from the hinge to the part's middle
		float SailM2PerKg = 0.03f; // area the wind can catch, for its mass
		float AngleDeg = 0.0f;
		float SpeedDeg = 0.0f;
		float MinDeg = 0.0f;
		float MaxDeg = 65.0f;
		bool bNewSpeed = false; // the last speed is out of date
	};
	TArray<FHungPart> HungParts;
	double LastRammedSeconds = -10.0;

	// FX & camera punch accumulators.
	float SmokeAccum = 0.0f;
	float TyreSmokeAccum = 0.0f;
	float ScrapeSparkAccum = 0.0f;
	/** Ground was found under the dragging bodywork at the last spark interval. */
	bool bScrapeContact = false;
	/** The missing wheel's corner to look under next. */
	int32 ScrapeCorner = 0;
	/** The wheels on the ground this frame with their tyre gone, one bit each, and where. */
	uint8 RimContactMask = 0;
	FVector RimContacts[4];
	/** Since the engine bay began to smoke, or turned dark; negative before it has. */
	float SmokeAge = -1.0f;
	/** 0 none, 1 pale steam, 2 dark smoke. */
	int32 SmokeStage = 0;
	/** Until a sliding traffic car may smoke again. */
	float TrafficSmokeLeft = 0.0f;
	/** Seconds the scrape loop is still held after the last contact. */
	float ScrapeHold = 0.0f;
	float LastColliderShrinkRatio = 0.0f;
	VDS::ImpactGate ImpactFXGate;
	/** Since the last heavy blow to the player's car, which dips the engine and road loops. */
	float LoopDipAge = 100.0f;
	VDS::ShakeState Shake;
	/** Since the pale steam started, negative before it has. */
	float SteamAge = -1.0f;
	/** The stuck horn: no horn while StuckHorn.Seconds is 0. */
	VDS::HornBlast StuckHorn;
	float HornAge = 0.0f;
	VDS::MetalTicks CoolingTicks;
	/** The tick now sounding. The number rises with each, and is never reset. */
	uint32 TickShot = 0;
	float TickShotLeft = 0.0f;
	float TickShotVolume = 0.0f;
	float TickShotPitch = 1.0f;
	/** How far the player's engine (idle, low, high), road and wind have come up since they started, 0 to 1. */
	float LoopRamps[5] = {};
	VDS::EngineModel EngineSound{ 900.0f, 2600.0f, 5000.0f };
	bool bEngineLayered = false;
	bool bHeavyEngine = false;
	/** Where the first-person camera belongs, kept while it is being shaken. */
	FVector FirstPersonRestLocation = FVector::ZeroVector;
	FRotator FirstPersonRestRotation = FRotator::ZeroRotator;
	bool bFirstPersonShaken = false;
	float CameraFovKick = 0.0f;
	/** Degrees the view is wider for the speed. */
	float SpeedFov = 0.0f;
	float CurrentMaxSlip = 0.0f;
	bool bCurrentlyScraping = false;
	float RestTimer = 0.0f;
	bool bAudioInitialised = false;
	float BaseChaseArmLength = 780.0f;
	FVector BaseChaseOffset = FVector(0.0f, 0.0f, 220.0f);
};
