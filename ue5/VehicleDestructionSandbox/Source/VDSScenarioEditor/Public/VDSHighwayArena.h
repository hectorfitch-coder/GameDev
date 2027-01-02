#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VDSTypes.h"
#include "Core/CityDetail.h"
#include "Core/TrafficLayout.h"
#include "Core/ScenarioModel.h"
#include "MaterialTypes.h"
#include "VDSHighwayArena.generated.h"

class ADirectionalLight;
class AExponentialHeightFog;
class APostProcessVolume;
class ASkyAtmosphere;
class ASkyLight;
class AVolumetricCloud;
class AVDSCrashProp;
class AVDSDebrisPiece;
class AVDSDestructibleVehicle;
class AVDSUrbanPedestrian;
class UBoxComponent;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UProceduralMeshComponent;
class UStaticMeshComponent;
class USpotLightComponent;
class UVDSFarTraffic;
class UTextRenderComponent;
class UVDSMotorwayDressing;
class UVDSWorldLook;

USTRUCT(BlueprintType)
struct FVDSStagedVehicleDef
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "PileupLab|Staging")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "PileupLab|Staging")
	float YawDeg = 0.0f;

	UPROPERTY(BlueprintReadWrite, Category = "PileupLab|Staging")
	EVDSVehicleCategory Category = EVDSVehicleCategory::Car;

	UPROPERTY(BlueprintReadWrite, Category = "PileupLab|Staging")
	int32 MeshVariant = 0;

	UPROPERTY(BlueprintReadWrite, Category = "PileupLab|Staging")
	float SpeedFactor = 1.0f;

	UPROPERTY(BlueprintReadWrite, Category = "PileupLab|Staging")
	bool bIsPlayer = false;

	/** Placed by the player rather than part of the layout. */
	UPROPERTY(BlueprintReadWrite, Category = "PileupLab|Staging")
	bool bPlaced = false;

	/** The vehicle last spawned from this entry. */
	TWeakObjectPtr<AActor> Actor;

	UPROPERTY(BlueprintReadWrite, Category = "PileupLab|Staging")
	FLinearColor PaintColour = FLinearColor(0.75f, 0.14f, 0.12f);

	/** Its place in PaintColourForIndex, looked up again at every spawn, because vds.Style changes the colours. Below zero: PaintColour as it is. */
	int32 PaintIndex = INDEX_NONE;
};

USTRUCT(BlueprintType)
struct FVDSStagedPropDef
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "PileupLab|Staging")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "PileupLab|Staging")
	float YawDeg = 0.0f;

	UPROPERTY(BlueprintReadWrite, Category = "PileupLab|Staging")
	EVDSCrashPropType PropType = EVDSCrashPropType::LaunchRamp;

	UPROPERTY(BlueprintReadWrite, Category = "PileupLab|Staging")
	bool bPlaced = false;

	TWeakObjectPtr<AActor> Actor;
};

/**
 * Procedurally constructs Pileup Lab's fictional 4-lane closed-course highway testbed
 * with peak UE 5.9 atmosphere (SkyAtmosphere, VolumetricCloud, VolumetricFog, real-time
 * SkyLight, ACES PostProcessVolume, MegaLights gantry spotlights), persistent Staging Time
 * layouts, 5 curated big-crash presets, runaway convoy waves, and pooled debris.
 */
UCLASS()
class VDSSCENARIOEDITOR_API AVDSHighwayArena : public AActor
{
	GENERATED_BODY()

public:
	/** Shows a changed setting of the look while the game is paused, when the arena's own check doesn't run. */
	void RefreshLook() { ApplyEnvironmentLighting(); }

	AVDSHighwayArena();

	/** The original 600 m stretch of road. Pavement colliders and the spotlights hang from it. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PileupLab|Arena")
	TObjectPtr<UProceduralMeshComponent> RoadVisualMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PileupLab|Arena")
	TObjectPtr<UBoxComponent> RoadCollision;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PileupLab|Arena")
	TObjectPtr<UBoxComponent> LeftBarrierCollision;

	/** The central barrier. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PileupLab|Arena")
	TObjectPtr<UBoxComponent> RightBarrierCollision;

	/** Closes the far carriageway in a contraflow. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PileupLab|Arena")
	TObjectPtr<UBoxComponent> WorksBarrierCollision;

	/** The near barrier beyond the side road or slip road; unused when there is no gap. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PileupLab|Arena")
	TObjectPtr<UBoxComponent> LeftBarrierBeyondGapCollision;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PileupLab|Arena")
	TObjectPtr<UBoxComponent> LeftEmbankmentCollision;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "PileupLab|Arena")
	TObjectPtr<UBoxComponent> RightEmbankmentCollision;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Scenario")
	int32 ActiveVehicleCount = 15;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Scenario")
	int32 ActivePropCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Scenario")
	EVDSCrashPreset ActivePreset = EVDSCrashPreset::JunctionTBone;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Scenario")
	EVDSVehicleCategory HeroCategory = EVDSVehicleCategory::SUV;

	/** The player's SUV is the soft-body one. Only ever set while it is installed. */
	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Scenario")
	bool bHeroDestructible = false;

	/** The vehicle selector: the five categories in order, then the destructible SUV if it is installed. */
	static int32 GetHeroChoiceCount();
	static FString GetHeroChoiceName(int32 Choice);
	int32 GetHeroChoice() const;

	/** Takes effect at the next rebuild. */
	void SetHeroChoice(int32 Choice);

	/** Real speed of the layout's fastest traffic; slower rows keep their share of it. */
	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Staging")
	float StagedTrafficSpeedMps = 70.0f / 3.6f;

	/** Speed and number of vehicles chosen for a layout. */
	VDS::LayoutSettings GetLayoutSettings(EVDSCrashPreset Preset);
	/** A new speed takes effect at once; a new number at the next rebuild. bSave is ignored in a test run, which saves nothing. */
	void SetLayoutSettings(EVDSCrashPreset Preset, const VDS::LayoutSettings& Settings, bool bSave = true, bool bSaveBoth = false);

	/** Rebuilds once the traffic keys have been quiet for a moment. */
	void RebuildSoon();
	/** Does a rebuild that is still waiting now, before anything relies on the layout. */
	void ApplyWaitingRelayout();

	/** Set Piece: the traffic stands still until the player is involved, so that it cannot set off the chain. */
	void HoldTraffic();
	void ReleaseHeldTraffic();

	/** True when a rebuild would set the traffic out differently. */
	bool NeedsRelayout();
	bool IsVehicleCountPending();
	/** True at the layout's standard speed and number, the only settings that count for medals. */
	bool IsAtStandardSettings() const;

	/** A bot run, showcase or layout check, or settings given on the command line: nothing is loaded or saved. */
	static bool IsTestRun();

	/**
	 * Puts an object on the road under the aim, facing as its traffic does, then turned by TurnDeg.
	 * Refused, with OutMessage saying why, if the place is taken.
	 */
	bool PlaceStagedObject(EVDSStagingBrush Brush, const FVector& ViewLocation, const FVector& ViewDirection, float TurnDeg, FString& OutMessage);

	/** Puts an object of a staging brush's kind at this place on the road, unless the place is taken. */
	bool PlaceAt(EVDSStagingBrush Brush, float X, float Y, float YawDeg, int32 Variant = -1);
	/** The furthest any traffic reaches along the road, as staged. */
	float GetTrafficFrontX() const;
	/** True when the box comes within Gap of a drum, or of a prop the player placed. */
	bool TouchesSetPiece(const VDS::OrientedBox& Box, float GapCm) const;

	/** The first layout rule the staged layout breaks, or nothing. For layouts as built, with nothing placed. */
	FString ValidateStagedLayout() const;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Staging")
	bool bIsStagingFrozen = true;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Environment")
	EVDSWeatherCondition ActiveWeather = EVDSWeatherCondition::Clear;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Environment")
	EVDSTimeOfDay ActiveTimeOfDay = EVDSTimeOfDay::GoldenHour;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Environment")
	float ActiveRoadFriction = 0.92f;

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Scenario")
	AVDSDestructibleVehicle* BuildScenario(int32 VehicleCount = 15);

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Scenario")
	AVDSDestructibleVehicle* BuildPreset(EVDSCrashPreset Preset, bool bFreezeForStaging = true);

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Scenario")
	AVDSDestructibleVehicle* RebuildFromStagedLayout(bool bFreezeForStaging);

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Staging")
	void StartDrivingPhase();

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Staging")
	void FreezeAllForStaging();

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Staging")
	void CycleHeroVehicleCategory();

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Staging")
	void SpawnRunawayConvoyWave();

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Scenario")
	void ResetAllVehiclesAndDebris();

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Scenario")
	AVDSDestructibleVehicle* SpawnEditorVehicleAt(const FVector& WorldLoc, float YawDeg, EVDSVehicleCategory Category, int32 Variant = -1);

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Scenario")
	AVDSCrashProp* SpawnEditorPropAt(const FVector& WorldLoc, float YawDeg, EVDSCrashPropType PropType);

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Scenario")
	bool RemoveNearestVehicle(const FVector& WorldLoc, float MaxDistanceCm = 600.0f);

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Scenario")
	bool RemoveNearestStagedActor(const FVector& WorldLoc, float MaxDistanceCm = 900.0f, bool bPlacedOnly = false);

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Environment")
	void CycleWeather();

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Environment")
	void ApplyWeather(EVDSWeatherCondition Weather);

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Environment")
	void CycleTimeOfDay();

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Environment")
	void ApplyTimeOfDay(EVDSTimeOfDay TimeOfDay);

	/** The staged layout's settings and the objects the player has placed, for the mode given. */
	VDS::SavedScene CaptureScene(int32 Mode);
	/** Places a saved scene's objects on a freshly built layout, under the usual rules. Returns how many went in. */
	int32 PlaceSavedObjects(const std::vector<VDS::SceneObject>& Objects);

	UFUNCTION(BlueprintPure, Category = "PileupLab|Scenario")
	AVDSDestructibleVehicle* GetPlayerVehicle() const { return PlayerVehicle.Get(); }
	/** Whether there is room at the start of the run for a fresh car, and where. */
	bool FindFreshCarPlace(FVector& OutLocation) const;
	/** Takes the player's car away and puts a new one there. Unpossess the old one first. */
	AVDSDestructibleVehicle* ReplacePlayerVehicle(const FVector& Location);

	const TArray<TObjectPtr<AVDSDestructibleVehicle>>& GetVehicles() const { return SpawnedVehicles; }
	const TArray<TObjectPtr<AVDSCrashProp>>& GetProps() const { return SpawnedProps; }
	const TArray<TObjectPtr<AVDSDebrisPiece>>& GetDebris() const { return ActiveDebris; }

	/** Names a tower or stand-in box that reaches over the road or its banks; empty if there is none. */
	FString FindTowerOnRoad() const;

	/** True once the player has placed or deleted anything in this layout. */
	bool IsLayoutEdited() const { return bLayoutEdited; }

	/** Credits spent on the objects the player has placed. */
	int32 GetPlacedCost() const;

	/** World X of the Roadblock line, past the junction. Junction layouts only. */
	float GetRoadblockLineX() const;

	/** Where the staging camera starts: behind the hero's start position in the current layout. */
	void GetStagingView(FVector& OutLoc, FRotator& OutRot) const;

protected:
	virtual void BeginPlay() override;

private:
	UFUNCTION()
	void HandleDebrisSpawned(AVDSDebrisPiece* Piece);

	bool PlaceSavedObject(const VDS::SceneObject& Object);
	/** Rebuilds the road, barriers and street furniture if the preset needs a different junction. */
	void ApplyRoadLayout();

	void UpdateRoad();
	/** Junction presets only: sends traffic that has driven past back to the start of the stream. */
	void RecycleTraffic();
	/** True once Rush Hour's player is on the main road or in the crash: then traffic is sent after them instead. */
	bool IsFeedingTraffic();
	void FeedTraffic();
	/** Puts traffic back near the start for a fresh car: one vehicle a frame, so that making them doesn't hold up one frame. */
	void SendFreshTraffic();
	/** True in free play on a one-way road: traffic keeps coming past the player, and drives with an eye on what is ahead. */
	/** Whether this layout is one where traffic keeps coming, in the mode and with the settings as they are. */
	bool WantsFlowingTraffic(EVDSCrashPreset Preset) const;
	bool IsTrafficFlowing();
	/** Tells each vehicle how fast to go and where across the road. */
	void FlowTraffic();
	/** What a vehicle drives at with nothing in its way, even while it is held up. */
	void SetCruiseSpeed(AVDSDestructibleVehicle* Vehicle, float CruiseMps);
	/** Spawns a vehicle of the layout, at rest height and at its cruising speed unless frozen. */
	AVDSDestructibleVehicle* SpawnStagedVehicle(const FVDSStagedVehicleDef& Def, const FVector& Location, bool bFrozen, int32 DriverSeed);
	/** Undamaged traffic reaching an end of the road goes back to the start of its lane, or stops. */
	void WrapTrafficAtRoadEnds();
	/** Moves the spotlights to the lamp columns nearest the camera, with shadows from the two closest. */
	void UpdateRoadLights();
	/** A listed parameter of a window material, with the value it came with. */
	struct FWindowGlowValue
	{
		TWeakObjectPtr<UMaterialInstanceDynamic> Material;
		FMaterialParameterInfo Info;
		int32 Setting = 0; // which of the listed ones
		float Original = 0.0f;
	};

	/** Swaps the window materials on a tower's part for shared ones that can be dimmed. */
	void DimWindows(UStaticMeshComponent& Mesh);
	/** The shared instance for a window material, or none if it has no listed parameter. Logs what it has. */
	UMaterialInstanceDynamic* MakeWindowMaterial(UMaterialInterface& Source);
	/** Sets the windows' and boxes' glow for the time of day and vds.WindowGlow. */
	void ApplyWindowGlow();

	/** A part of a city tower, and how far off it and its component are drawn. */
	struct FTowerPart
	{
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		float PartCm = 0.0f;
		float ComponentCm = 0.0f;
	};

	/** Sets the towers' draw distances again when the view distance setting changes. */
	void UpdateSkylineDrawDistances();
	void ApplyTowerDrawDistance(const FTowerPart& Part) const;
	/** Takes away the pieces of a tower that only someone behind it could see. Pieces are as MeasureTower gives them. */
	void RemoveBackWall(AActor& Tower, const std::vector<VDS::CityPiece>& Pieces);
#if !UE_BUILD_SHIPPING
	/** What vds.SceneryReport and vds.HideScenery ask for. */
	void ReportScenery() const;
#endif
	void ApplyBoxDrawDistance(int32 Index) const;

	/** The first call builds the whole road; later ones only what a layout changes. */
	void BuildHighwayGeometry();
	/** Changes between the M1 and the road as it was before (vds.UKMotorway). */
	void SwitchRoadDressing();
	/** Moves what people walk on to match what is drawn. */
	void PlaceFootwayColliders();
	void BuildRoadStretch(int32 Stretch);
	/** The hills beside one stretch. They are the same for every layout. */
	void BuildHills(int32 Stretch);
	/** Trees from /Game/Scenery, if any have been imported. */
	void BuildTrees();
	/** Spawns the runaway wave a vehicle at a time, a few frames apart. */
	void SpawnNextWaveVehicle();
	void CancelRunawayWave();
	/** The contraflow's yellow line and works barrier. */
	void BuildContraflow();
	void BuildUrbanSkyline();
	/** Names and distances on the gantry signs. */
	void BuildSignText();
	void BuildStreetFurniture();
	void SpawnUrbanPedestrians();
	/** Puts struck pedestrians back where they started; those still standing are left alone. */
	void RespawnStruckPedestrians();
	AVDSUrbanPedestrian* SpawnPedestrian(int32 SpawnIndex);
	void BuildRoadsideBarrels();
	void EnsureLightingActors();
	void ApplyEnvironmentLighting();
	void UpdateVehicleHeadlights();
	void ClearVehicles();
	void ClearProps();
	void ClearDebris();
	void SpawnFleetFromSubsystem();
	/** Sets the traffic out afresh. bKeepPlaced keeps the objects the player placed. */
	void PopulatePresetLayout(EVDSCrashPreset Preset, bool bKeepPlaced);

	/** Old vehicles are only freed by a collection, so ask for one after enough of them. */
	void CountDestroyedVehicles(int32 Number);
	/** Where the player's vehicle starts, moved along if something stands there now. */
	VDS::LayoutBox ClearPlayerBox(const FVDSStagedVehicleDef& Player) const;

	static FLinearColor PaintColourForIndex(int32 Index);

	static constexpr int32 MaxPooledDebris = 300;

	/** The preset the road was last built for. */
	EVDSCrashPreset RoadLayoutPreset = EVDSCrashPreset::JunctionTBone;
	FTimerHandle TrafficRecycleTimer;
	FTimerHandle RelayoutTimer;
	int32 DestroyedSinceCollect = 0;
	bool bTrafficHeld = false;
	bool bFeeding = false;
	double FedAt = 0.0;  // world seconds
	int32 FedCount = 0;  // this run
	int32 FreshTrafficLeft = 0; // vehicles that may still be put back near the start for a fresh car
	bool bFreshWaits = false;   // the fresh car has not been on the main road yet
	/** Vehicles stopped at an end of the road, with the speed to go on at. */
	TMap<TWeakObjectPtr<AVDSDestructibleVehicle>, float> StoppedAtEnd;
	struct FFlowState
	{
		float WantedMps = 0.0f;
		float SinceChangeSec = 1000.0f;
		bool bLate = false;
		float StandingSec = 0.0f;
		double SeenAt = 0.0; // when it was last in view
		bool bPlans = true; // false for runaways, and for what the player placed against the traffic or across the barrier: those stop for nothing
	};
	bool bFlowing = false;
	int32 FlowDrivers = 0; // this run, to spread the late ones evenly
	int32 FlowTicks = 0;
	TMap<TWeakObjectPtr<AVDSDestructibleVehicle>, FFlowState> FlowStates;
	FFlowState& AddFlowState(AVDSDestructibleVehicle* Vehicle, float WantedMps);
	/** How one drives that looks where it is going, or null. */
	FFlowState* FindFlowState(AVDSDestructibleVehicle* Vehicle);
	TArray<TWeakObjectPtr<AVDSDebrisPiece>> RoadsideBarrels;

	TArray<FVDSStagedVehicleDef> StagedVehicles;
	TArray<FVDSStagedPropDef> StagedProps;
	bool bLayoutEdited = false;
	TMap<EVDSCrashPreset, VDS::LayoutSettings> LayoutChoices;
	/** The settings the staged layout was set out with. */
	VDS::LayoutSettings BuiltSettings;
	/** Junction traffic goes round from LoopMinX + LoopLength back to LoopMinX. */
	float LoopMinX = 0.0f;
	float LoopLength = 0.0f;
	bool bRoadBuilt = false;
	/** The vds.SkyFill the sky light was last set with. */
	float SkyFillApplied = 1.0f;

	/** One mesh for each stretch, so that those out of view are not drawn. */
	UPROPERTY()
	TArray<TObjectPtr<UProceduralMeshComponent>> RoadStretches;

	/** Small parts, several to a stretch, which stop drawing at a distance. */
	UPROPERTY()
	TArray<TObjectPtr<UProceduralMeshComponent>> RoadDetails;

	/** Lane paint of each stretch, apart from the meshes that cast shadows. */
	UPROPERTY()
	TArray<TObjectPtr<UProceduralMeshComponent>> RoadPaint;

	/** Low hills beside each stretch, behind the embankments and the city. */
	UPROPERTY()
	TArray<TObjectPtr<UProceduralMeshComponent>> Hills;

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> TreeISMs;

	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> ContraflowMesh;

	/** Passing traffic on the far carriageway: scenery, not among the vehicles. */
	UPROPERTY()
	TObjectPtr<UVDSFarTraffic> FarTraffic;

	struct FWaveVehicle
	{
		EVDSVehicleCategory Category = EVDSVehicleCategory::Car;
		FVector Location = FVector::ZeroVector;
		int32 Slot = 0; // its place in the wave, which picks paint and driver
	};
	TArray<FWaveVehicle> PendingWave;
	FTimerHandle WaveTimer;
	int32 WaveFramesLeft = 0;

	UPROPERTY()
	TArray<TObjectPtr<AVDSDestructibleVehicle>> SpawnedVehicles;

	UPROPERTY()
	TArray<TObjectPtr<AVDSCrashProp>> SpawnedProps;

	UPROPERTY()
	TArray<TObjectPtr<AVDSDebrisPiece>> ActiveDebris;

	UPROPERTY()
	TArray<TObjectPtr<AActor>> SkylineBuildings;

	/** One plain box for each tower in the cheap city, drawn only from far off. */
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> SkylineBoxes;
	/** How far off each of those starts to be drawn; 0 for always. */
	TArray<float> SkylineBoxStarts;
	/** One wall material for each box, when /Game/Scenery has the wall. */
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> FacadeMaterials;
	/** How brightly the boxes' windows are lit at the present time of day. */
	float FacadeGlow = 0.0f;
	/** The dimmable instance of each window material; none where there is nothing to dim. */
	UPROPERTY()
	TMap<TObjectPtr<UMaterialInterface>, TObjectPtr<UMaterialInstanceDynamic>> WindowMaterials;
	TArray<FWindowGlowValue> WindowGlowValues;
	/** The vds.WindowGlow last applied. */
	float WindowGlowApplied = 1.0f;
	TArray<FTowerPart> SkylineParts;
	/** The r.ViewDistanceScale that the parts' draw distances were last divided by. */
	float SkylineViewScale = 1.0f;
	/** The vds.CityDetail the city was built with. */
	int32 CityDetailBuilt = -1;
	int32 CityTrimBuilt = -1;
	int32 TrimmedPieces = 0;

	UPROPERTY()
	TArray<TObjectPtr<AVDSUrbanPedestrian>> UrbanPedestrians;

	struct FPedestrianSpawn
	{
		FVector Start = FVector::ZeroVector;
		FVector End = FVector::ZeroVector;
		float YawDeg = 0.0f;
		int32 Seed = 0;
		float WalkSpeedCm = 0.0f;
		bool bWalk = false;
	};
	TArray<FPedestrianSpawn> PedestrianSpawns; // same order as UrbanPedestrians
	int32 RoadPeopleSpawned = 0;

	/** Pavements, footbridge decks and parapets: solid to people only, so cars behave as before. */
	UPROPERTY()
	TArray<TObjectPtr<UBoxComponent>> PersonOnlyColliders;

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> StreetPropISMs;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> AsphaltMID;

	UPROPERTY()
	TArray<TObjectPtr<USpotLightComponent>> GantryLights;

	UPROPERTY()
	TWeakObjectPtr<AVDSDestructibleVehicle> PlayerVehicle;

	UPROPERTY()
	TWeakObjectPtr<ADirectionalLight> SunLight;

	UPROPERTY()
	TWeakObjectPtr<ASkyLight> SkyLight;

	UPROPERTY()
	TWeakObjectPtr<ASkyAtmosphere> SkyAtmosphere;

	UPROPERTY()
	TWeakObjectPtr<AVolumetricCloud> VolumetricCloud;

	UPROPERTY()
	TWeakObjectPtr<AExponentialHeightFog> HeightFog;

	UPROPERTY()
	TWeakObjectPtr<APostProcessVolume> PostProcessVolume;

	UPROPERTY()
	TObjectPtr<UVDSWorldLook> WorldLook;

	/** The plants beside the M1. */
	UPROPERTY()
	TObjectPtr<UVDSMotorwayDressing> MotorwayDressing;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextRenderComponent>> SignLabels;

	/** The road is dressed as the M1. */
	bool bUKBuilt = false;

	/** vds.ForceTime and vds.ForceWeather: shows another time or weather, and puts the player's own back afterwards. */
	void ApplyForcedConditions();
	int32 ForcedTime = -1;
	int32 ForcedWeather = -1;
	EVDSTimeOfDay TimeBeforeForced = EVDSTimeOfDay::GoldenHour;
	EVDSWeatherCondition WeatherBeforeForced = EVDSWeatherCondition::Clear;
};
