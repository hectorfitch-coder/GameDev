#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "GameFramework/PlayerController.h"
#include "VDSTypes.h"
#include "Core/ChallengeRules.h"
#include "VDSSandboxPlayerController.generated.h"

class AVDSDestructibleVehicle;
class AVDSHighwayArena;
class AVDSSpectatorPawn;
class SVDSPauseMenu;
class UVDSChallengeSubsystem;
struct FVDSLayoutCheck;
struct FVDSModeBot;

/** What the pause menu asks for as it closes. */
enum class EVDSMenuExit : uint8 { Resume, Restart, Staging, Quit };

/** Game setup changes that need a rebuild, held until the menu closes. */
struct FVDSPendingSetup
{
	TOptional<EVDSCrashPreset> Preset;
	TOptional<int32> HeroChoice; // as AVDSHighwayArena::GetHeroChoice
	TOptional<int32> RoadPeople;
	TOptional<VDS::ChallengeMode> Mode;
	/** The active layout's traffic settings have changed enough to need a rebuild. */
	bool bRelayout = false;

	bool IsEmpty() const { return !Preset.IsSet() && !HeroChoice.IsSet() && !RoadPeople.IsSet() && !Mode.IsSet() && !bRelayout; }
};

/**
 * Ready-to-play keyboard, mouse, and gamepad controller for Pileup Lab.
 * Owns the two-stage gameplay loop:
 *   STAGING TIME (build/rotate vehicles & crash props, tune speed/hero/preset)
 *     -> Enter/Tab/F1 ->
 *   DRIVING TIME (high-speed Nitro Ram, Runaway Convoy waves, emergent pileups).
 */
UCLASS()
class VDSSCENARIOEDITOR_API AVDSSandboxPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	AVDSSandboxPlayerController();

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|State")
	bool bInSpectatorMode = false;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|State")
	bool bInStagingMode = true;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|State")
	bool bInEditorMode = true;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Staging")
	EVDSStagingBrush SelectedBrush = EVDSStagingBrush::Car;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Staging")
	EVDSVehicleCategory SelectedSpawnCategory = EVDSVehicleCategory::Car;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|Staging")
	float PlacementYawDeg = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "PileupLab|UI")
	FString StatusToast;

	UPROPERTY(BlueprintReadWrite, Category = "PileupLab|Cinematic")
	bool bAutoImpactSlowMo = true;

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Phase")
	void EnterStagingMode(bool bRebuildStaged = false);

	UFUNCTION(BlueprintCallable, Category = "PileupLab|Phase")
	void LaunchDrivingMode();

	virtual void PlayerTick(float DeltaTime) override;

	bool IsPauseMenuOpen() const { return PauseMenu.IsValid(); }

	/** The order G and the menu step through the crash layouts. */
	static TConstArrayView<EVDSCrashPreset> PresetOrder();

protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	friend class SVDSPauseMenu;

	AVDSHighwayArena* GetArena() const;
	UVDSChallengeSubsystem* GetChallenge() const;
	VDS::ChallengeMode GetChallengeMode() const;
	/** Rebuilds the layout for the mode: into staging for free play and Set Piece, else straight into the car. */
	void ApplyMode(VDS::ChallengeMode Mode, EVDSCrashPreset Preset);
	void CycleMode();
	void Blast();
	/** In Rush Hour, once the crash has stopped scoring: a new car at the start. */
	bool TakeFreshCar();
	void InitModeBot();
	void StartModeBotRun();
	void TickModeBot(float DeltaTime);
	void OpenPauseMenu();
	void ClosePauseMenu(EVDSMenuExit Action);
	void RemovePauseMenuWidget();
	/** SetGamePaused that also works during replay playback. */
	void SetMenuPaused(bool bPause);
	void RunMenuExit(EVDSMenuExit Action);
	/** Common end of a rebuild: camera, possession, impact slow-mo and toast. */
	void FinishRebuild(AVDSDestructibleVehicle* PlayerVeh, const FString& Toast);
	void SetPreferredCamera(EVDSCameraMode Mode);
	void SaveGameplayChoices(int32 RoadPeople);

	void TickAutoShowcase(float RealDt);
	void SetToast(const FString& Msg);
	void ToggleSpectator();
	void ToggleDLSS();
	void ToggleNeuralRendering();
	void ToggleStagingOrDrive();
	void CycleCamera();
	void CycleTrafficCount();
	void CycleWeather();
	void CycleTimeOfDay();
	void CycleHeroVehicle();
	void IncreaseTrafficSpeed() { StepTraffic(1, 0); }
	void DecreaseTrafficSpeed() { StepTraffic(-1, 0); }
	void MoreVehicles() { StepTraffic(0, 1); }
	void FewerVehicles() { StepTraffic(0, -1); }
	/** Steps the active layout's speed or, in staging, its number of vehicles. */
	void StepTraffic(int32 SpeedSteps, int32 VehicleSteps);
	void TriggerRunawayWave();
	void RotatePlacementCW();
	void RotatePlacementCCW();
	void CycleSlowMo();
	void ToggleAutoSlowMo();
	void BindPlayerImpactDelegate(class AVDSDestructibleVehicle* Veh);

	UFUNCTION()
	void HandlePlayerHeavyImpact(float ImpactDeltaVMps);

	void ResetScenario();
	void SaveScenario();
	void LoadScenario();
	void ToggleReplayRecord();
	void PlayLastReplay();
	void EditorPlaceVehicle();
	void EditorDeleteVehicle();

	void SelectBrush(EVDSStagingBrush Brush);
	void SelectCar() { SelectBrush(EVDSStagingBrush::Car); }
	void SelectSUV() { SelectBrush(EVDSStagingBrush::SUV); }
	void SelectVan() { SelectBrush(EVDSStagingBrush::Van); }
	void SelectBus() { SelectBrush(EVDSStagingBrush::Bus); }
	void SelectLorry() { SelectBrush(EVDSStagingBrush::Lorry); }
	void SelectLaunchRamp() { SelectBrush(EVDSStagingBrush::LaunchRamp); }
	void SelectConcreteBlockade() { SelectBrush(EVDSStagingBrush::ConcreteBlockade); }
	void SelectHazardDrumCluster() { SelectBrush(EVDSStagingBrush::HazardDrumCluster); }

	void HandleSpectatorMove(float DeltaTime);
	void EnsureOverviewCamera();

	UPROPERTY()
	TWeakObjectPtr<AVDSSpectatorPawn> FreeSpectatorPawn;

	int32 SlowMoIndex = 0;
	int32 PresetIndex = 0;
	bool bRecordingReplay = false;

	TSharedPtr<SVDSPauseMenu> PauseMenu;
	/** Set only when the game was launched with -VDSModeBot. */
	TSharedPtr<FVDSModeBot> ModeBot;
	/** Set only when the game was launched with -VDSLayoutCheck. */
	TSharedPtr<FVDSLayoutCheck> LayoutCheck;
	FVDSPendingSetup PendingSetup;
	bool bMenuWasPaused = false;
	bool bMenuSavedCursor = false;
	float MenuSavedDilation = 1.0f;
	EMouseCaptureMode MenuSavedCapture = EMouseCaptureMode::NoCapture;
	EMouseLockMode MenuSavedLock = EMouseLockMode::DoNotLock;
	EVDSCameraMode PreferredCamera = EVDSCameraMode::ThirdPerson;
	/** Saved graphics are applied on the second tick, after -ExecCmds has run. */
	int32 StartupTicks = 0;
	float ToastTimer = 0.0f;
	float AutoSlowMoRemainingRealSec = 0.0f;
	float AutoSlowMoCooldownRealSec = 0.0f;
	double LastRealWorldTimeSec = 0.0;

	// Automated visual QA showcase (-VDSAutoShowcase command-line flag; zero impact on normal play).
	bool bAutoShowcaseMode = false;
	float AutoShowcaseElapsedRealSec = 0.0f;
	float AutoShowcaseStageTimerSec = 0.0f;
	int32 AutoShowcaseStageFrames = 0;
	int32 AutoShowcaseStage = 0;
	bool bShowcaseImpactSeen = false;
	bool bShowcaseFirstPerson = false;

	/** Test switch -VDSReleaseAfterHit: lets go of the throttle and nitro 0.3 s after the car's first damage. */
	void ReleaseShowcaseThrottleAfterHit();
	bool bShowcaseReleaseAfterHit = false;
	bool bShowcaseReleased = false;
	double ShowcaseFirstHitSec = -1.0;
};
