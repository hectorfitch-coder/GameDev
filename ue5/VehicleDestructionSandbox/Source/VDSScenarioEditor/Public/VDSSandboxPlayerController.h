#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineBaseTypes.h"
#include "GameFramework/PlayerController.h"
#include "VDSTypes.h"
#include "Core/ChallengeRules.h"
#include "Core/MenuFlow.h"
#include "VDSSandboxPlayerController.generated.h"

class AVDSDestructibleVehicle;
class AVDSHighwayArena;
class AVDSSpectatorPawn;
class SVDSGameMenu;
class SVDSPauseMenu;
class UVDSChallengeSubsystem;
struct FVDSLayoutCheck;
struct FVDSModeBot;
struct FVDSTrafficTest;
enum class EVDSSettingsPage : uint8;

/** What the menus show as chosen, applied with one rebuild when driving or building starts. */
struct FVDSRunSetup
{
	VDS::ChallengeMode Mode = VDS::ChallengeMode::FreePlay;
	int32 Layout = 0; // as PresetOrder numbers them
	int32 Hero = 1;   // as AVDSHighwayArena::GetHeroChoice
	int32 Weather = 0;
	int32 Time = 1;
	int32 Amount = 1; // 0 quiet to 3 packed
	int32 Speed = 1;  // 0 slow to 2 fast
	int32 Camera = 1;
	int32 SlowMo = 1; // 0 off, 1 on impact, 2 always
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

	/** True when the player has chosen slow motion all the time. */
	bool IsSlowMoAlways() const { return bSlowAlways; }

	/** True whenever a menu screen is up, which hides the driving display. */
	bool IsPauseMenuOpen() const { return GameMenu.IsValid() || PauseMenu.IsValid(); }

	/** The order the menus show the crash layouts in. */
	static TConstArrayView<EVDSCrashPreset> PresetOrder();

protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	friend class SVDSPauseMenu;
	friend class SVDSGameMenu;

	AVDSHighwayArena* GetArena() const;
	UVDSChallengeSubsystem* GetChallenge() const;
	VDS::ChallengeMode GetChallengeMode() const;
	/** Rebuilds the layout for the mode: into staging for free play and Set Piece, else straight into the car. For test runs. */
	void ApplyMode(VDS::ChallengeMode Mode, EVDSCrashPreset Preset);
	void Blast();
	/** In Rush Hour, once the crash has stopped scoring: a new car at the start. */
	bool TakeFreshCar();
	void InitModeBot();
	void StartModeBotRun();
	void TickModeBot(float DeltaTime);
	void TickTrafficTest(float DeltaTime);
	/** Pauses the drive. */
	void OpenPauseMenu();
	/** SetGamePaused that also works during replay playback. */
	void SetMenuPaused(bool bPause);
	/** Common end of a rebuild: camera, possession, impact slow-mo and toast. */
	void FinishRebuild(AVDSDestructibleVehicle* PlayerVeh, const FString& Toast);
	void SetPreferredCamera(EVDSCameraMode Mode);
	/** The time dilation when no impact slow motion is going on. */
	float GetBaseDilation() const { return bSlowAlways ? 0.5f : 1.0f; }

	// The menus: VDSSandboxMenus.cpp.
	/** On the second tick: the first screen, if this run has menus. */
	void StartMenus();
	/** Shows the screen the flow is on. */
	void ShowMenuScreen();
	void RemoveGameMenu();
	void RemovePauseMenuWidget();
	void OpenSettingsPage(EVDSSettingsPage Page);
	void CloseSettingsPage();
	void TickMenus(float RealDt);
	/** Opens a screen from nowhere, for -VDSMenu and its pictures. */
	void OpenMenuAt(VDS::MenuScreen Screen);
	void MenuBack();
	void MenuOpenJobs(int32 Job);
	/** From the job board: to its setup, or quick to drive it. */
	void MenuChooseJob(int32 Job, bool bQuick);
	void MenuFreeDrive();
	void MenuEnterCode();
	void MenuAcceptCode(int32 Job, double Total);
	void MenuOptions();
	/** Setup's main button: drives, or builds first in Set Piece. */
	void MenuSetupDrive();
	void MenuBuild();
	void MenuBuildDrive();
	void MenuDriveAgain();
	/** The restart key while driving. */
	void MenuRestart();
	void MenuNextJob(int32 Job);
	/** From Pause or Results. */
	void MenuChangeSetup();
	void MenuResume();
	void MenuQuitToTitle();
	void MenuLookAround();
	void MenuRunaway();
	void MenuLoadScene();
	void MenuPlayReplay();
	/** FirstStart's answer: 0 off, 1 low, 2 full. */
	void MenuBegin(int32 Gore);
	void MenuQuit();
	/** Makes a job the chosen one. */
	void SelectJob(int32 Job);
	void SelectLayout(int32 Layout);
	/** Amount and speed as the arena has them for the chosen layout. */
	void ReadTrafficChoice();
	void ReadSetupFromWorld();
	/** Builds what the setup asks for: into staging to build, else straight into the car. */
	void ApplySetup(bool bStaging);
	/** Camera, slow motion, weather and time, which need no rebuild. */
	void ApplyLiveSetup();
	/** The player's own choice of a setup value, which SaveSetup then keeps. Layout also reads that road's traffic. */
	void PickSetup(int32 FVDSRunSetup::*Member, int32 Value);
	/** Saves what the player has picked, and nothing else. */
	void SaveSetup();
	/** Takes the menu off and gives the game the input back. */
	void LeaveMenu();
	/** With -VDSNoMenu, where no menu has the Drive button. */
	void DriveFromStaging();
	void TestNextRoad();
	void TestNextTime();
	void TestLoad();
	/** Notes where points and bests stand, for the results to compare with. */
	void NoteStanding();

	// Building.
	void PlaceFromView(const FVector& Origin, const FVector& Direction);
	void RemoveFromView(const FVector& Origin, const FVector& Direction);
	void UndoPlacement();
	/** Move is forward and right, Look is yaw and pitch in degrees. Turns the car's camera when in one. */
	void MoveMenuCamera(const FVector2D& Move, const FVector2D& Look, float DeltaTime);

	void TickAutoShowcase(float RealDt);
	void SetToast(const FString& Msg);
	void ToggleSpectator();
	void ToggleDLSS();
	void ToggleNeuralRendering();
	void CycleCamera();
	void TriggerRunawayWave();
	void RotatePlacementCW();
	void RotatePlacementCCW();
	void BindPlayerImpactDelegate(class AVDSDestructibleVehicle* Veh);

	UFUNCTION()
	void HandlePlayerHeavyImpact(float ImpactDeltaVMps);

	void ResetScenario();
	void SaveScenario();
	bool LoadScenario();
	void ToggleReplayRecord();
	void PlayLastReplay();

	void SelectBrush(EVDSStagingBrush Brush);

	void HandleSpectatorMove(float DeltaTime);
	void EnsureOverviewCamera();

	UPROPERTY()
	TWeakObjectPtr<AVDSSpectatorPawn> FreeSpectatorPawn;

	bool bSlowAlways = false;
	int32 PresetIndex = 0;
	bool bRecordingReplay = false;

	TSharedPtr<SVDSPauseMenu> PauseMenu;
	TSharedPtr<SVDSGameMenu> GameMenu;
	VDS::MenuFlow Flow;
	FVDSRunSetup Setup;
	/** False in test runs, which start as they always have. */
	bool bMenus = false;
	bool bMenusStarted = false;
	/** -VDSNoMenu and -VDSPersonTest: no menu opens by itself and the game starts in staging. Esc still pauses. */
	bool bNoMenu = false;
	/** The pause was over a staging world, which Back may return to. */
	bool bPausedInStaging = false;
	/** FirstStart: give the car its speed on the next tick. */
	bool bRollingStart = false;
	/** The setup values the player has picked and that are not yet saved, as VDSSandboxMenus numbers them. */
	uint32 PickedSetup = 0;
	/** -VDSMenuShots: every screen in turn, saved as a picture; nothing is paused or written. */
	bool bMenuShots = false;
	int32 ShotIndex = -1;
	int32 ShotFrames = 0;
	float ShotSeconds = 0.0f;
	bool bShotTaken = false;
	/** Seconds the finished run has been on view. */
	float ResultsWait = 0.0f;
	/** The tile last focused on each screen, and the job last looked at on the job board. */
	FString MenuFocus[VDS::MenuScreenCount];
	int32 MenuJob = 0;
	int32 PointsBefore = 0;
	int32 AimsBefore = 0;
	double BestBefore = 0.0;
	/** Where the player has placed objects in this layout, for Undo. */
	TArray<FVector> PlacedAt;
	/** Set only when the game was launched with -VDSModeBot. */
	TSharedPtr<FVDSModeBot> ModeBot;
	/** Set only when the game was launched with -VDSLayoutCheck. */
	TSharedPtr<FVDSLayoutCheck> LayoutCheck;
	/** Set only when the game was launched with -VDSTrafficTest. */
	TSharedPtr<FVDSTrafficTest> TrafficTest;
	bool bMenuSavedCursor = false;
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
