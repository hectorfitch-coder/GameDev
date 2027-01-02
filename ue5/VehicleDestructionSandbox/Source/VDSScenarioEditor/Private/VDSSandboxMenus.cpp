// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).
// The controller's side of the menus: showing the screen the flow is on and doing what is chosen. See docs/menus.md.

#include "VDSSandboxPlayerController.h"
#include "VDSChallengeSubsystem.h"
#include "VDSDestructibleVehicle.h"
#include "VDSGameMenu.h"
#include "VDSHighwayArena.h"
#include "VDSPauseMenu.h"
#include "VDSPlayerSettings.h"
#include "Core/JobRules.h"
#include "Core/TrafficLayout.h"
#include "Components/BoxComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

// Named, as a unity build joins the unnamed namespaces of several files.
namespace VDSMenuRun
{
	// In the order of VDS::MenuScreen, for -VDSMenu= and the names of the pictures.
	const TCHAR* const ScreenNames[VDS::MenuScreenCount] = { TEXT("firststart"), TEXT("title"), TEXT("jobs"), TEXT("setup"),
		TEXT("build"), TEXT("drive"), TEXT("results"), TEXT("pause"), TEXT("options"), TEXT("entercode") };
	// The settings pages, pictured after the screens, in the order of EVDSSettingsPage.
	const TCHAR* const PageNames[] = { TEXT("graphics"), TEXT("controls"), TEXT("credits") };
	constexpr float ResultsDelaySec = 1.5f;
	constexpr float RollingStartKmh = 60.0f;

	// Bits of PickedSetup.
	constexpr uint32 PickedRoad = 1;
	constexpr uint32 PickedHero = 2;
	constexpr uint32 PickedWeather = 4;
	constexpr uint32 PickedTime = 8;
	constexpr uint32 PickedCamera = 16;
	constexpr uint32 PickedSlow = 32;
	constexpr uint32 PickedAmount = 64;
	constexpr uint32 PickedSpeed = 128;
}

void AVDSSandboxPlayerController::StartMenus()
{
	UWorld* World = GetWorld();
	if (!World || !IsLocalController()) return;
	if (World->IsPlayingReplay())
	{
		// Nothing on screen, but Esc can pause.
		Flow = VDS::MenuFlow(true);
		Flow.Begin();
		bInStagingMode = false;
		bInEditorMode = false;
		return;
	}
	if (!bMenus) return;

	bMenuShots = FParse::Param(FCommandLine::Get(), TEXT("VDSMenuShots"));
	if (bMenuShots)
	{
		if (UVDSChallengeSubsystem* Challenge = GetChallenge()) Challenge->bSaveBestScores = false;
		return; // TickMenus opens each screen
	}
	FString Wanted;
	if (FParse::Value(FCommandLine::Get(), TEXT("VDSMenu="), Wanted))
	{
		for (int32 i = 0; i < VDS::MenuScreenCount; ++i)
		{
			if (Wanted.Equals(VDSMenuRun::ScreenNames[i], ESearchCase::IgnoreCase))
			{
				OpenMenuAt(static_cast<VDS::MenuScreen>(i));
				return;
			}
		}
		UE_LOG(LogTemp, Warning, TEXT("[VDSMenu] No screen called '%s'"), *Wanted);
	}
	if (bNoMenu)
	{
		// As driving with nothing on screen, so that Esc can pause.
		Flow = VDS::MenuFlow(true);
		Flow.Begin();
		return;
	}
	Flow = VDS::MenuFlow(!UVDSPlayerSettings::Get()->bGoreAsked);
	ShowMenuScreen();
}

void AVDSSandboxPlayerController::ShowMenuScreen()
{
	UWorld* World = GetWorld();
	UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
	if (!Viewport) return;
	const VDS::MenuScreen Screen = Flow.GetScreen();
	VDSMenuAudio::SetMusicState(this, Flow.GetMusic());

	if (Screen == VDS::MenuScreen::Drive)
	{
		LeaveMenu();
		SetMenuPaused(false);
		LastRealWorldTimeSec = World->GetRealTimeSeconds(); // the pause must not eat into slow motion
		const UVDSChallengeSubsystem* Challenge = GetChallenge();
		if (Challenge && Challenge->GetRun().GetState() != VDS::ChallengeState::Finished) NoteStanding();
		return;
	}

	if (!GameMenu.IsValid())
	{
		bMenuSavedCursor = bShowMouseCursor;
		MenuSavedCapture = Viewport->GetMouseCaptureMode();
		MenuSavedLock = Viewport->GetMouseLockMode();
		GameMenu = SNew(SVDSGameMenu).Owner(this);
		Viewport->AddViewportWidgetContent(GameMenu.ToSharedRef(), 100);
		// UI only: the viewport ignores input, so no game key or click gets through.
		SetInputMode(FInputModeUIOnly().SetWidgetToFocus(GameMenu).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
		SetShowMouseCursor(true);
		FlushPressedKeys(); // or a held W stays down
	}
	// Building and the results are over a world that goes on. The controller does not tick while paused, so nor can the pictures.
	SetMenuPaused(!bMenuShots && Screen != VDS::MenuScreen::Build && Screen != VDS::MenuScreen::Results);
	GameMenu->ShowScreen();
}

void AVDSSandboxPlayerController::LeaveMenu()
{
	if (!GameMenu.IsValid()) return;
	RemoveGameMenu();
	SetInputMode(FInputModeGameOnly().SetConsumeCaptureMouseDown(false));
	UWorld* World = GetWorld();
	if (UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr)
	{
		Viewport->SetMouseCaptureMode(MenuSavedCapture);
		Viewport->SetMouseLockMode(MenuSavedLock);
	}
	SetShowMouseCursor(bMenuSavedCursor);
	FlushPressedKeys();
}

void AVDSSandboxPlayerController::DriveFromStaging()
{
	if (bNoMenu && bInStagingMode && !GameMenu.IsValid() && GetArena()) LaunchDrivingMode();
}

void AVDSSandboxPlayerController::TestNextRoad()
{
	AVDSHighwayArena* Arena = GetArena();
	if (!Arena || !bInStagingMode) return;
	const TConstArrayView<EVDSCrashPreset> Presets = PresetOrder();
	Arena->BuildPreset(Presets[(FMath::Max(0, Presets.Find(Arena->ActivePreset)) + 1) % Presets.Num()], true);
	EnterStagingMode(false);
}

void AVDSSandboxPlayerController::TestNextTime()
{
	if (AVDSHighwayArena* Arena = GetArena()) Arena->CycleTimeOfDay();
}

void AVDSSandboxPlayerController::TestLoad()
{
	LoadScenario();
}

void AVDSSandboxPlayerController::RemoveGameMenu()
{
	if (!GameMenu.IsValid()) return;
	if (UWorld* World = GetWorld())
	{
		if (UGameViewportClient* Viewport = World->GetGameViewport())
		{
			Viewport->RemoveViewportWidgetContent(GameMenu.ToSharedRef());
		}
	}
	GameMenu.Reset();
}

void AVDSSandboxPlayerController::RemovePauseMenuWidget()
{
	VDSGraphics::RevertDisplay(); // an unconfirmed display change never survives the menu
	if (!PauseMenu.IsValid()) return;
	if (UWorld* World = GetWorld())
	{
		if (UGameViewportClient* Viewport = World->GetGameViewport())
		{
			Viewport->RemoveViewportWidgetContent(PauseMenu.ToSharedRef());
		}
	}
	PauseMenu.Reset();
}

void AVDSSandboxPlayerController::OpenSettingsPage(EVDSSettingsPage Page)
{
	UWorld* World = GetWorld();
	UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
	if (!Viewport || !GameMenu.IsValid() || PauseMenu.IsValid()) return;
	PauseMenu = SNew(SVDSPauseMenu).Owner(this).Start(Page);
	Viewport->AddViewportWidgetContent(PauseMenu.ToSharedRef(), 101);
	GameMenu->SetVisibility(EVisibility::Hidden);
	SetInputMode(FInputModeUIOnly().SetWidgetToFocus(PauseMenu).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
}

void AVDSSandboxPlayerController::CloseSettingsPage()
{
	RemovePauseMenuWidget();
	if (!GameMenu.IsValid()) return;
	GameMenu->SetVisibility(EVisibility::Visible);
	SetInputMode(FInputModeUIOnly().SetWidgetToFocus(GameMenu).SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
	GameMenu->ShowScreen(); // the pages can change what Options shows
}

void AVDSSandboxPlayerController::TickMenus(float RealDt)
{
	if (bMenuShots)
	{
		if (StartupTicks < 2) return;
		ShotSeconds += RealDt;
		++ShotFrames;
		if (ShotIndex >= 0 && !bShotTaken)
		{
			// Long enough for the panels to slide in, the total to count up and textures to arrive.
			if (ShotSeconds < 2.0f || ShotFrames < 10) return;
			const TCHAR* const Name = ShotIndex < VDS::MenuScreenCount ? VDSMenuRun::ScreenNames[ShotIndex] : VDSMenuRun::PageNames[ShotIndex - VDS::MenuScreenCount];
			const FString File = FPaths::ProjectSavedDir() / TEXT("MenuShots") / FString::Printf(TEXT("%02d-%s.png"), ShotIndex, Name);
			UE_LOG(LogTemp, Display, TEXT("[VDSMenu] Picture %s"), *File);
			FScreenshotRequest::RequestScreenshot(File, true, false);
			bShotTaken = true;
			ShotSeconds = 0.0f;
			ShotFrames = 0;
			return;
		}
		if (ShotIndex >= 0 && (ShotSeconds < 0.7f || ShotFrames < 3)) return;
		if (++ShotIndex >= VDS::MenuScreenCount + static_cast<int32>(UE_ARRAY_COUNT(VDSMenuRun::PageNames)))
		{
			bMenuShots = false;
			bMenus = false;
			FPlatformMisc::RequestExit(false);
			return;
		}
		ShotSeconds = 0.0f;
		ShotFrames = 0;
		bShotTaken = false;
		if (ShotIndex < VDS::MenuScreenCount)
		{
			OpenMenuAt(static_cast<VDS::MenuScreen>(ShotIndex));
			return;
		}
		if (ShotIndex == VDS::MenuScreenCount) OpenMenuAt(VDS::MenuScreen::Options);
		RemovePauseMenuWidget();
		OpenSettingsPage(static_cast<EVDSSettingsPage>(ShotIndex - VDS::MenuScreenCount));
		return;
	}

	if (bRollingStart)
	{
		// A frame after the launch, as the first crash should be on its way.
		bRollingStart = false;
		AVDSHighwayArena* Arena = GetArena();
		AVDSDestructibleVehicle* Car = Arena ? Arena->GetPlayerVehicle() : nullptr;
		if (Car && Car->ChassisBox)
		{
			Car->ChassisBox->SetPhysicsLinearVelocity(Car->GetActorForwardVector() * (VDSMenuRun::RollingStartKmh / 3.6f * 100.0f));
		}
	}

	// The results come up by themselves, and unpaused, so that the wreck goes on behind them.
	const UVDSChallengeSubsystem* Challenge = GetChallenge();
	if (Flow.GetScreen() != VDS::MenuScreen::Drive || bInStagingMode || !Challenge || !Challenge->IsModeActive()
		|| Challenge->GetRun().GetState() != VDS::ChallengeState::Finished)
	{
		ResultsWait = 0.0f;
		return;
	}
	ResultsWait += RealDt;
	if (ResultsWait < VDSMenuRun::ResultsDelaySec) return;
	ResultsWait = 0.0f;
	MenuFocus[static_cast<int32>(VDS::MenuScreen::Results)].Reset();
	if (Flow.FinishRun()) ShowMenuScreen();
}

void AVDSSandboxPlayerController::OpenMenuAt(VDS::MenuScreen Screen)
{
	Flow = VDS::MenuFlow(Screen == VDS::MenuScreen::FirstStart);
	switch (Screen)
	{
	case VDS::MenuScreen::Jobs:
		Flow.OpenJobs();
		break;
	case VDS::MenuScreen::Setup:
		SelectJob(0);
		Flow.OpenJobs();
		Flow.ChooseJob(Setup.Mode);
		break;
	case VDS::MenuScreen::Build:
		SelectJob(VDS::FindJob(VDS::ChallengeMode::SetPiece, 2));
		Flow.OpenJobs();
		Flow.ChooseJob(Setup.Mode);
		Flow.OpenBuild();
		ApplySetup(true);
		break;
	case VDS::MenuScreen::Drive:
	case VDS::MenuScreen::Results:
	case VDS::MenuScreen::Pause:
		SelectJob(0);
		Flow.OpenJobs();
		Flow.QuickDrive(Setup.Mode);
		ApplySetup(false);
		if (Screen == VDS::MenuScreen::Results) Flow.FinishRun();
		if (Screen == VDS::MenuScreen::Pause) Flow.PauseDrive();
		break;
	case VDS::MenuScreen::Options:
		Flow.OpenOptions();
		break;
	case VDS::MenuScreen::EnterCode:
		Flow.OpenEnterCode();
		break;
	default:
		break;
	}
	ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuBack()
{
	if (!Flow.Back()) return;
	// A run that has since been cleared has no results to go back to.
	const UVDSChallengeSubsystem* Challenge = GetChallenge();
	if (Flow.GetScreen() == VDS::MenuScreen::Results && (!Challenge || Challenge->GetRun().GetState() != VDS::ChallengeState::Finished))
	{
		Flow.Back();
	}
	// Nor is there a drive to pause once the world has been taken back to build in.
	if (Flow.GetScreen() == VDS::MenuScreen::Pause && bInStagingMode && !bPausedInStaging && GetArena())
	{
		Flow.QuitToTitle();
	}
	if (Flow.GetScreen() == VDS::MenuScreen::Pause || Flow.GetScreen() == VDS::MenuScreen::Results)
	{
		ReadSetupFromWorld();
	}
	ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuOpenJobs(int32 Job)
{
	MenuJob = Job;
	if (Flow.OpenJobs()) ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuChooseJob(int32 Job, bool bQuick)
{
	SelectJob(Job);
	if (!bQuick)
	{
		if (Flow.ChooseJob(Setup.Mode)) ShowMenuScreen();
		return;
	}
	if (!Flow.QuickDrive(Setup.Mode)) return;
	ApplySetup(Flow.GetScreen() == VDS::MenuScreen::Build);
	ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuFreeDrive()
{
	Setup.Mode = VDS::ChallengeMode::FreePlay;
	SelectLayout(UVDSPlayerSettings::Get()->FreeLayout);
	if (Flow.OpenFreeDrive()) ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuEnterCode()
{
	if (Flow.OpenEnterCode()) ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuAcceptCode(int32 Job, double Total)
{
	SelectJob(Job);
	// A total is only beaten at the standard traffic. The player's saved choice is left as it was.
	Setup.Amount = 1;
	Setup.Speed = 1;
	if (UVDSChallengeSubsystem* Challenge = GetChallenge()) Challenge->SetTotalToBeat(Job, Total);
	if (Flow.AcceptCode(Setup.Mode)) ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuOptions()
{
	if (Flow.OpenOptions()) ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuSetupDrive()
{
	if (Setup.Mode == VDS::ChallengeMode::SetPiece)
	{
		MenuBuild();
		return;
	}
	if (!Flow.StartDrive()) return;
	ApplySetup(false);
	ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuBuild()
{
	if (!Flow.OpenBuild()) return;
	ApplySetup(true);
	ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuBuildDrive()
{
	if (!Flow.StartDrive()) return;
	LaunchDrivingMode();
	ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuDriveAgain()
{
	if (!Flow.DriveAgain()) return;
	ResetScenario(); // Set Piece goes back to building
	if (Flow.GetScreen() == VDS::MenuScreen::Build && !bInStagingMode) EnterStagingMode(true);
	ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuRestart()
{
	if (!bMenus) ResetScenario();
	else if (Flow.PauseDrive()) MenuDriveAgain();
}

void AVDSSandboxPlayerController::MenuNextJob(int32 Job)
{
	SelectJob(Job);
	if (Flow.NextJob(Setup.Mode)) ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuChangeSetup()
{
	bool bMoved = false;
	if (Flow.GetScreen() == VDS::MenuScreen::Pause)
	{
		ReadSetupFromWorld();
		bMoved = Flow.ChangeSetup();
	}
	else
	{
		// From the results: the setup of the same job.
		bMoved = Flow.NextJob(Setup.Mode);
	}
	if (bMoved) ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuResume()
{
	if (Flow.Resume()) ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuQuitToTitle()
{
	UWorld* World = GetWorld();
	if (World && World->IsPlayingReplay())
	{
		// Only a new load of the map leaves a replay.
		FString Map(TEXT("/Engine/Maps/Templates/Template_Default"));
		GConfig->GetString(TEXT("/Script/EngineSettings.GameMapsSettings"), TEXT("GameDefaultMap"), Map, GEngineIni);
		SetMenuPaused(false);
		LeaveMenu(); // or the next world would take the menu's mouse settings for the game's
		UGameplayStatics::OpenLevel(this, FName(*Map));
		return;
	}
	if (Flow.QuitToTitle()) ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuLookAround()
{
	if (!Flow.Resume()) return;
	ShowMenuScreen();
	ToggleSpectator();
}

void AVDSSandboxPlayerController::MenuRunaway()
{
	if (!Flow.Resume()) return;
	ShowMenuScreen();
	TriggerRunawayWave();
}

void AVDSSandboxPlayerController::MenuLoadScene()
{
	// A failure is told on the pause screen.
	if (Flow.GetScreen() != VDS::MenuScreen::Pause || !LoadScenario()) return;
	if (UVDSChallengeSubsystem* Challenge = GetChallenge()) Challenge->SetMode(VDS::ChallengeMode::FreePlay);
	ReadSetupFromWorld();
	Flow.ChangeSetup();
	Flow.OpenBuild();
	ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuPlayReplay()
{
	if (!Flow.Resume()) return;
	ShowMenuScreen();
	PlayLastReplay();
}

void AVDSSandboxPlayerController::MenuBegin(int32 Gore)
{
	if (Flow.GetScreen() != VDS::MenuScreen::FirstStart) return;
	UVDSPlayerSettings* Settings = UVDSPlayerSettings::Get();
	Settings->GoreLevel = Gore;
	Settings->bGoreAsked = true;
	Settings->bKeepChoices = true;
	if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("vds.Gore"))) Variable->Set(Gore, ECVF_SetByConsole);
	if (!bMenuShots) VDSGraphics::Save();
	SelectJob(VDS::FindJob(VDS::ChallengeMode::PileUp, 2));
	Flow.Begin();
	ApplySetup(false);
	bRollingStart = true;
	ShowMenuScreen();
}

void AVDSSandboxPlayerController::MenuQuit()
{
	UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
}

void AVDSSandboxPlayerController::SelectJob(int32 Job)
{
	const VDS::Job& Chosen = VDS::GetJob(Job);
	MenuJob = Job;
	Setup.Mode = Chosen.Mode;
	SelectLayout(Chosen.Layout);
	// A total from a code stays only with its own job.
	UVDSChallengeSubsystem* Challenge = GetChallenge();
	if (Challenge && Challenge->GetTotalToBeat(Chosen.Mode, Chosen.Layout) <= 0.0) Challenge->SetTotalToBeat(-1, 0.0);
}

void AVDSSandboxPlayerController::SelectLayout(int32 Layout)
{
	Setup.Layout = FMath::Clamp(Layout, 0, PresetOrder().Num() - 1);
	ReadTrafficChoice();
}

void AVDSSandboxPlayerController::ReadTrafficChoice()
{
	AVDSHighwayArena* Arena = GetArena();
	if (!Arena) return;
	const VDS::LayoutSettings Chosen = Arena->GetLayoutSettings(PresetOrder()[Setup.Layout]);
	Setup.Amount = VDS::NearestAmount(Setup.Layout, Chosen.Vehicles);
	Setup.Speed = VDS::NearestSpeed(Setup.Layout, Chosen.SpeedKmh);
	PickedSetup &= ~(VDSMenuRun::PickedAmount | VDSMenuRun::PickedSpeed);
}

void AVDSSandboxPlayerController::ReadSetupFromWorld()
{
	const AVDSHighwayArena* Arena = GetArena();
	if (!Arena) return;
	Setup.Mode = GetChallengeMode();
	Setup.Layout = FMath::Max(0, PresetOrder().Find(Arena->ActivePreset));
	Setup.Hero = Arena->GetHeroChoice();
	Setup.Weather = static_cast<int32>(Arena->ActiveWeather);
	Setup.Time = static_cast<int32>(Arena->ActiveTimeOfDay);
	Setup.Camera = FMath::Clamp(static_cast<int32>(PreferredCamera), 0, 2);
	Setup.SlowMo = bSlowAlways ? 2 : bAutoImpactSlowMo ? 1 : 0;
	ReadTrafficChoice();
	PickedSetup = 0; // the world's values are not the player's picks
}

void AVDSSandboxPlayerController::ApplySetup(bool bStaging)
{
	UWorld* World = GetWorld();
	AVDSHighwayArena* Arena = GetArena();
	UVDSChallengeSubsystem* Challenge = GetChallenge();
	if (!World || !Arena || !Challenge) return;

	UGameplayStatics::SetGamePaused(World, false);
	UGameplayStatics::SetGlobalTimeDilation(World, 1.0f);
	AutoSlowMoRemainingRealSec = 0.0f;

	PresetIndex = Setup.Layout;
	const EVDSCrashPreset Preset = PresetOrder()[Setup.Layout];
	// What the player has placed stays, on the same road in the same mode.
	const bool bKeep = Arena->ActivePreset == Preset && Challenge->GetMode() == Setup.Mode && Arena->IsLayoutEdited();
	Challenge->SetMode(Setup.Mode);
	Arena->SetHeroChoice(Setup.Hero);
	// A test run keeps the traffic its command line gave it.
	if (!AVDSHighwayArena::IsTestRun())
	{
		// For this session: SaveSetup keeps what the player picked.
		Arena->SetLayoutSettings(Preset, VDS::GetChosenSettings(Setup.Layout, Setup.Amount, Setup.Speed), false);
	}
	Arena->ApplyWeather(static_cast<EVDSWeatherCondition>(Setup.Weather));
	Arena->ApplyTimeOfDay(static_cast<EVDSTimeOfDay>(Setup.Time));
	SetPreferredCamera(static_cast<EVDSCameraMode>(Setup.Camera));
	bAutoImpactSlowMo = Setup.SlowMo == 1;
	bSlowAlways = Setup.SlowMo == 2;
	if (!bKeep) PlacedAt.Reset();

	// One rebuild either way.
	if (bStaging)
	{
		bInStagingMode = true;
		if (bKeep) Arena->RebuildFromStagedLayout(true);
		else Arena->BuildPreset(Preset, true);
		EnterStagingMode(false);
	}
	else
	{
		bInStagingMode = false;
		bInEditorMode = false;
		bInSpectatorMode = false;
		AVDSDestructibleVehicle* Car = bKeep ? Arena->RebuildFromStagedLayout(false) : Arena->BuildPreset(Preset, false);
		const VDS::ChallengeMode Mode = Setup.Mode;
		FinishRebuild(Car, Mode == VDS::ChallengeMode::FreePlay || Mode == VDS::ChallengeMode::SetPiece
			? TEXT("DRIVING: Shift Nitro") : TEXT("DRIVING: Shift Nitro | B Blast"));
	}
	SaveSetup();
}

void AVDSSandboxPlayerController::ApplyLiveSetup()
{
	SetPreferredCamera(static_cast<EVDSCameraMode>(Setup.Camera));
	bAutoImpactSlowMo = Setup.SlowMo == 1;
	bSlowAlways = Setup.SlowMo == 2;
	AutoSlowMoRemainingRealSec = 0.0f;
	if (UWorld* World = GetWorld()) UGameplayStatics::SetGlobalTimeDilation(World, GetBaseDilation());
	if (AVDSHighwayArena* Arena = GetArena())
	{
		const EVDSWeatherCondition Weather = static_cast<EVDSWeatherCondition>(Setup.Weather);
		const EVDSTimeOfDay Time = static_cast<EVDSTimeOfDay>(Setup.Time);
		if (Arena->ActiveWeather != Weather) Arena->ApplyWeather(Weather);
		if (Arena->ActiveTimeOfDay != Time) Arena->ApplyTimeOfDay(Time);
	}
	SaveSetup();
}

void AVDSSandboxPlayerController::PickSetup(int32 FVDSRunSetup::*Member, int32 Value)
{
	using namespace VDSMenuRun;
	if (Member == &FVDSRunSetup::Layout)
	{
		SelectLayout(Value);
		PickedSetup |= PickedRoad;
		return;
	}
	Setup.*Member = Value;
	PickedSetup |= Member == &FVDSRunSetup::Hero ? PickedHero
		: Member == &FVDSRunSetup::Weather ? PickedWeather
		: Member == &FVDSRunSetup::Time ? PickedTime
		: Member == &FVDSRunSetup::Camera ? PickedCamera
		: Member == &FVDSRunSetup::SlowMo ? PickedSlow
		: Member == &FVDSRunSetup::Amount ? PickedAmount
		: Member == &FVDSRunSetup::Speed ? PickedSpeed : 0u;
}

void AVDSSandboxPlayerController::SaveSetup()
{
	using namespace VDSMenuRun;
	if (bMenuShots || AVDSHighwayArena::IsTestRun() || PickedSetup == 0) return;
	UVDSPlayerSettings* Settings = UVDSPlayerSettings::Get();
	if (PickedSetup & PickedHero) Settings->HeroChoice = Setup.Hero;
	if (PickedSetup & PickedWeather) Settings->Weather = Setup.Weather;
	if (PickedSetup & PickedTime) Settings->TimeOfDay = Setup.Time;
	if (PickedSetup & PickedCamera) Settings->CameraMode = Setup.Camera;
	if (PickedSetup & PickedSlow)
	{
		Settings->bAutoSlowMo = Setup.SlowMo == 1;
		Settings->bSlowAlways = Setup.SlowMo == 2;
	}
	if ((PickedSetup & PickedRoad) && Setup.Mode == VDS::ChallengeMode::FreePlay) Settings->FreeLayout = Setup.Layout;
	if (PickedSetup & (PickedAmount | PickedSpeed))
	{
		const VDS::LayoutSettings Chosen = VDS::GetChosenSettings(Setup.Layout, Setup.Amount, Setup.Speed);
		VDS::LayoutSettings Kept = VDS::GetStandardSettings(Setup.Layout);
		Settings->GetLayoutChoice(Setup.Layout, Kept);
		if (PickedSetup & PickedAmount) Kept.Vehicles = Chosen.Vehicles;
		if (PickedSetup & PickedSpeed) Kept.SpeedKmh = Chosen.SpeedKmh;
		Settings->SetLayoutChoice(Setup.Layout, Kept);
	}
	Settings->bGameplayChosen = true;
	PickedSetup = 0;
	VDSGraphics::Save();
}

void AVDSSandboxPlayerController::NoteStanding()
{
	const UVDSChallengeSubsystem* Challenge = GetChallenge();
	if (!Challenge || !Challenge->IsModeActive()) return;
	const VDS::ChallengeMode Mode = Challenge->GetMode();
	const int32 Layout = Challenge->GetRun().GetSpec().Layout;
	PointsBefore = UVDSChallengeSubsystem::GetAllPoints();
	AimsBefore = UVDSChallengeSubsystem::GetSavedAims(Mode, Layout);
	BestBefore = UVDSChallengeSubsystem::GetBestScore(Mode, Layout);
}

void AVDSSandboxPlayerController::MoveMenuCamera(const FVector2D& Move, const FVector2D& Look, float DeltaTime)
{
	if (AVDSDestructibleVehicle* Car = Cast<AVDSDestructibleVehicle>(GetPawn()))
	{
		if (!Look.IsZero()) Car->AddCameraOrbitInput(static_cast<float>(Look.X), static_cast<float>(Look.Y));
		return;
	}
	APawn* Camera = GetPawn();
	if (!Camera) return;
	FRotator View = GetControlRotation();
	if (!Look.IsZero())
	{
		View.Yaw += Look.X;
		View.Pitch = FMath::Clamp(FRotator::NormalizeAxis(View.Pitch) + Look.Y, -85.0, 85.0);
		SetControlRotation(View);
	}
	if (!Move.IsZero())
	{
		// Level, whatever the tilt of the view.
		const FRotationMatrix Flat(FRotator(0.0, View.Yaw, 0.0));
		const FVector Step = Flat.GetUnitAxis(EAxis::X) * Move.X + Flat.GetUnitAxis(EAxis::Y) * Move.Y;
		Camera->AddActorWorldOffset(Step.GetSafeNormal() * 2200.0 * DeltaTime, false);
	}
}
