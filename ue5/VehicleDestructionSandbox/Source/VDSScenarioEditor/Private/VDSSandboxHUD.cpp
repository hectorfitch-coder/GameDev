#include "VDSSandboxHUD.h"
#include "VDSInjurySubsystem.h"
#include "VDSDestructibleVehicle.h"
#include "VDSDLSSStatus.h"
#include "VDSHighwayArena.h"
#include "VDSPlayerSettings.h"
#include "VDSSandboxGameMode.h"
#include "VDSSandboxPlayerController.h"
#include "VDSScoringSubsystem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"

void AVDSSandboxHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas || !GEngine) return;

	UFont* Font = GEngine->GetSmallFont();
	UFont* MedFont = GEngine->GetMediumFont();
	UWorld* World = GetWorld();
	AVDSSandboxPlayerController* PC = Cast<AVDSSandboxPlayerController>(GetOwningPlayerController());
	if (PC && PC->IsPauseMenuOpen()) return;
	AVDSSandboxGameMode* GM = World ? Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()) : nullptr;
	AVDSHighwayArena* Arena = GM ? GM->GetArena() : nullptr;

	// --- Top-left status card (widened cleanly to prevent toast overflow at 1280x720) ---
	const float LeftSideW = 355.0f;
	const float RightSideW = 295.0f;
	const float LeftX = 16.0f;
	DrawRect(FLinearColor(0.04f, 0.05f, 0.08f, 0.86f), LeftX, 16.0f, LeftSideW, 246.0f);
	DrawText(TEXT("PILEUP LAB"), FLinearColor(0.98f, 0.62f, 0.14f), LeftX + 12.0f, 24.0f, MedFont, 1.0f);

	FString PhaseStr = TEXT("DRIVING TIME");
	if (PC)
	{
		if (PC->bInStagingMode) PhaseStr = TEXT("STAGING TIME");
		else if (PC->bInSpectatorMode) PhaseStr = TEXT("SPECTATOR / PHYSICS");
		else if (UGameplayStatics::IsGamePaused(World)) PhaseStr = TEXT("PAUSED");
	}
	DrawText(FString::Printf(TEXT("Phase: %s"), *PhaseStr), FLinearColor::White, LeftX + 12.0f, 52.0f, Font, 1.0f);

	float SpeedKmh = 0.0f;
	float DamagePct = 0.0f;
	FString CamStr = TEXT("Third Person");
	FString MechStr = TEXT("Engine: OK");
	FLinearColor MechCol(0.45f, 0.96f, 0.62f);
	if (Arena && Arena->GetPlayerVehicle())
	{
		AVDSDestructibleVehicle* PV = Arena->GetPlayerVehicle();
		SpeedKmh = PV->GetSpeedKmh();
		DamagePct = PV->GetDamagePercent();
		if (PV->bEngineOnFire) { MechStr = TEXT("Engine: ON FIRE!"); MechCol = FLinearColor(1.0f, 0.28f, 0.08f); }
		else if (PV->EngineHealth <= 0.12f) { MechStr = TEXT("Engine: STALLED"); MechCol = FLinearColor(1.0f, 0.25f, 0.22f); }
		else if (PV->EngineHealth < 0.35f) { MechStr = TEXT("Engine: SMOKING"); MechCol = FLinearColor(1.0f, 0.52f, 0.18f); }
		else if (PV->EngineHealth < 0.65f) { MechStr = TEXT("Engine: STEAMING"); MechCol = FLinearColor(1.0f, 0.85f, 0.32f); }
		if (PV->bHasBlownTyre) { MechStr += TEXT(" | TYRE BLOWN"); }
		if (PV->bFluidLeaking) { MechStr += TEXT(" | OIL LEAK"); }
		if (PV->bHasBentAxle) { MechStr += TEXT(" | AXLE BENT"); }
		switch (PV->ActiveCameraMode)
		{
		case EVDSCameraMode::FirstPerson: CamStr = TEXT("First Person"); break;
		case EVDSCameraMode::ExteriorOrbit: CamStr = TEXT("Exterior Orbit"); break;
		default: CamStr = TEXT("Third Person"); break;
		}
	}
	DrawText(FString::Printf(TEXT("Speed: %.0f km/h | Dmg: %.1f%%"), SpeedKmh, DamagePct), FLinearColor(0.82f, 0.90f, 1.0f), LeftX + 12.0f, 72.0f, Font, 1.0f);

	FString WeatherStr = TEXT("Clear");
	FString ToDStr = TEXT("Golden Hour");
	FString PresetStr = TEXT("Junction T-Bone");
	float Friction = 0.92f;
	int32 VehCount = 0;
	int32 PropCount = 0;
	float AISpeedKmh = 94.0f;
	FString HeroStr = TEXT("SUV");
	if (Arena)
	{
		VehCount = Arena->ActiveVehicleCount;
		PropCount = Arena->ActivePropCount;
		Friction = Arena->ActiveRoadFriction;
		AISpeedKmh = Arena->StagedTrafficSpeedMps * 3.6f;
		ToDStr = StaticEnum<EVDSTimeOfDay>()->GetDisplayNameTextByValue(static_cast<int64>(Arena->ActiveTimeOfDay)).ToString();
		PresetStr = StaticEnum<EVDSCrashPreset>()->GetDisplayNameTextByValue(static_cast<int64>(Arena->ActivePreset)).ToString();
		HeroStr = StaticEnum<EVDSVehicleCategory>()->GetDisplayNameTextByValue(static_cast<int64>(Arena->HeroCategory)).ToString();
		switch (Arena->ActiveWeather)
		{
		case EVDSWeatherCondition::Overcast: WeatherStr = TEXT("Overcast"); break;
		case EVDSWeatherCondition::Rain: WeatherStr = TEXT("Rain"); break;
		case EVDSWeatherCondition::Fog: WeatherStr = TEXT("Fog"); break;
		default: WeatherStr = TEXT("Clear"); break;
		}
	}
	DrawText(FString::Printf(TEXT("Preset: %s"), *PresetStr), FLinearColor(0.95f, 0.86f, 0.56f), LeftX + 12.0f, 92.0f, Font, 1.0f);
	DrawText(FString::Printf(TEXT("Veh: %d | Props: %d | %s"), VehCount, PropCount, *CamStr), FLinearColor(0.82f, 0.85f, 0.90f), LeftX + 12.0f, 112.0f, Font, 1.0f);
	DrawText(FString::Printf(TEXT("%s / %s (%.2f) | %.2fx"), *ToDStr, *WeatherStr, Friction, UGameplayStatics::GetGlobalTimeDilation(World)), FLinearColor(0.82f, 0.85f, 0.90f), LeftX + 12.0f, 132.0f, Font, 1.0f);
	DrawText(FString::Printf(TEXT("%s | Auto Slow-Mo [K]: %s"), *MechStr, (PC && PC->bAutoImpactSlowMo) ? TEXT("ON") : TEXT("OFF")), MechCol, LeftX + 12.0f, 150.0f, Font, 1.0f);

	const VDSDLSS::FStatus& DLSS = VDSDLSS::GetStatus();
	const FLinearColor ActiveCol(0.46f, 0.73f, 0.0f);
	const FLinearColor InactiveCol(0.62f, 0.66f, 0.72f);
	DrawText(DLSS.DLSSLine, DLSS.bDLSSActive ? ActiveCol : InactiveCol, LeftX + 12.0f, 168.0f, Font, 1.0f);
	DrawText(DLSS.FrameGenLine, DLSS.bFrameGenActive ? ActiveCol : InactiveCol, LeftX + 12.0f, 188.0f, Font, 1.0f);
	DrawText(DLSS.NeuralLine, InactiveCol, LeftX + 12.0f, 208.0f, Font, 1.0f);

	if (PC && !PC->StatusToast.IsEmpty())
	{
		DrawText(PC->StatusToast, FLinearColor(0.45f, 0.96f, 0.62f), LeftX + 12.0f, 228.0f, Font, 1.0f);
	}

	// --- Top-centre unmistakable Phase Banner (guaranteed non-overlapping gap on 1280x720) ---
	const float GapLeft = LeftX + LeftSideW + 24.0f;
	const float GapRight = Canvas->ClipX - RightSideW - 16.0f - 24.0f;
	const float BannerW = FMath::Max(320.0f, FMath::Min(500.0f, GapRight - GapLeft));
	const float BannerX = GapLeft + ((GapRight - GapLeft) - BannerW) * 0.5f;
	if (PC && PC->bInStagingMode)
	{
		const FString BrushName = StaticEnum<EVDSStagingBrush>()->GetDisplayNameTextByValue(static_cast<int64>(PC->SelectedBrush)).ToString();
		DrawRect(FLinearColor(0.08f, 0.14f, 0.06f, 0.88f), BannerX, 16.0f, BannerW, 56.0f);
		DrawText(TEXT("STAGING TIME -- ENTER to START DRIVING"), FLinearColor(0.48f, 1.0f, 0.58f), BannerX + 16.0f, 24.0f, Font, 1.0f);
		DrawText(
			FString::Printf(TEXT("Brush: [%s] | Yaw: %.0f deg | Hero: %s | AI: %.0f km/h"), *BrushName, PC->PlacementYawDeg, *HeroStr, AISpeedKmh),
			FLinearColor(0.92f, 0.96f, 0.92f),
			BannerX + 16.0f,
			44.0f,
			Font,
			1.0f);
	}
	else if (PC && PC->bInSpectatorMode)
	{
		DrawRect(FLinearColor(0.08f, 0.10f, 0.18f, 0.86f), BannerX, 16.0f, BannerW, 42.0f);
		DrawText(TEXT("SPECTATOR  |  N: Wave  |  T: Slow-Mo  |  V: Drive  |  Tab: Staging"), FLinearColor(0.68f, 0.86f, 1.0f), BannerX + 16.0f, 30.0f, Font, 1.0f);
	}
	else
	{
		DrawRect(FLinearColor(0.18f, 0.07f, 0.04f, 0.86f), BannerX, 16.0f, BannerW, 42.0f);
		DrawText(TEXT("DRIVING  |  Shift: Nitro Ram  |  N: Wave  |  Tab: Staging"), FLinearColor(1.0f, 0.72f, 0.36f), BannerX + 16.0f, 30.0f, Font, 1.0f);
	}

	// --- Top-right fictional property-damage scoreboard ---
	const float RightX = Canvas->ClipX - RightSideW - 16.0f;
	DrawRect(FLinearColor(0.04f, 0.05f, 0.08f, 0.86f), RightX, 16.0f, RightSideW, 132.0f);
	DrawText(TEXT("PROPERTY DAMAGE"), FLinearColor(0.98f, 0.62f, 0.14f), RightX + 12.0f, 24.0f, MedFont, 1.0f);

	if (World)
	{
		if (UVDSScoringSubsystem* Scoring = World->GetSubsystem<UVDSScoringSubsystem>())
		{
			const FVDSDamageTelemetry T = Scoring->GetDamageTelemetry();
			DrawText(FString::Printf(TEXT("Damage Value: £%.0f"), T.TotalPropertyDamage), FLinearColor::White, RightX + 12.0f, 52.0f, Font, 1.0f);
			DrawText(FString::Printf(TEXT("Chain Bonus:  £%.0f (Peak x%d)"), T.ChainBonusScore, T.PeakCombo), FLinearColor(0.45f, 0.96f, 0.62f), RightX + 12.0f, 72.0f, Font, 1.0f);
			DrawText(FString::Printf(TEXT("Vehicles Hit: %d | Parts: %d"), T.VehiclesDamaged, T.DetachedParts), FLinearColor(0.84f, 0.88f, 0.92f), RightX + 12.0f, 92.0f, Font, 1.0f);
			DrawText(FString::Printf(TEXT("Glass: %d | Combo: x%d"), T.ShatteredGlassPanes, T.CurrentCombo), FLinearColor(0.75f, 0.88f, 1.0f), RightX + 12.0f, 112.0f, Font, 1.0f);
		}
	}

	// --- Staging placement crosshair ---
	if (PC && PC->bInStagingMode)
	{
		const float CX = Canvas->ClipX * 0.5f;
		const float CY = Canvas->ClipY * 0.5f;
		DrawLine(CX - 14.0f, CY, CX + 14.0f, CY, FLinearColor(0.48f, 1.0f, 0.58f), 2.0f);
		DrawLine(CX, CY - 14.0f, CX, CY + 14.0f, FLinearColor(0.48f, 1.0f, 0.58f), 2.0f);
	}

	// Injury report, only once somebody is hurt. The strings are built when the injuries change, not here.
	if (const UVDSInjurySubsystem* Injury = World ? World->GetSubsystem<UVDSInjurySubsystem>() : nullptr)
	{
		const FVDSInjurySummary& Report = Injury->GetSummary();
		if (Report.HasAny())
		{
			const bool bDriver = !Report.DriverLine.IsEmpty();
			const float Height = 58.0f + 20.0f * (Report.LastInjuries.Num() + (Report.LastPersonLine.IsEmpty() ? 0 : 1) + (bDriver ? 1 : 0));
			float Y = 158.0f;
			DrawRect(FLinearColor(0.04f, 0.05f, 0.08f, 0.86f), RightX, Y, RightSideW, Height);
			DrawText(TEXT("INJURIES"), FLinearColor(0.95f, 0.36f, 0.30f), RightX + 12.0f, Y + 8.0f, MedFont, 1.0f);
			Y += 34.0f;
			DrawText(FString::Printf(TEXT("Hurt %d | Unconscious %d | Dead %d | Limbs %d"), Report.Hurt, Report.Unconscious, Report.Dead, Report.LimbsLost), FLinearColor::White, RightX + 12.0f, Y, Font, 1.0f);
			if (!Report.LastPersonLine.IsEmpty())
			{
				Y += 20.0f;
				DrawText(Report.LastPersonLine, FLinearColor(0.95f, 0.86f, 0.56f), RightX + 12.0f, Y, Font, 1.0f);
			}
			for (const FString& Line : Report.LastInjuries)
			{
				Y += 20.0f;
				DrawText(Line, FLinearColor(0.88f, 0.90f, 0.94f), RightX + 12.0f, Y, Font, 1.0f);
			}
			if (bDriver)
			{
				Y += 20.0f;
				DrawText(Report.DriverLine, FLinearColor(1.0f, 0.72f, 0.36f), RightX + 12.0f, Y, Font, 1.0f);
			}
		}
	}

	// --- FPS counter, bottom right above the key bar (the left card is left free to grow) ---
	if (UVDSPlayerSettings::Get()->bShowFps)
	{
		FpsSampleSec += static_cast<float>(FApp::GetDeltaTime());
		++FpsSampleFrames;
		if (FpsSampleSec >= 0.5f)
		{
			ShownFps = FpsSampleFrames / FpsSampleSec;
			FpsSampleSec = 0.0f;
			FpsSampleFrames = 0;
		}
		DrawRect(FLinearColor(0.04f, 0.05f, 0.08f, 0.82f), Canvas->ClipX - 100.0f, Canvas->ClipY - 76.0f, 80.0f, 24.0f);
		DrawText(FString::Printf(TEXT("%.0f FPS"), ShownFps), FLinearColor::White, Canvas->ClipX - 90.0f, Canvas->ClipY - 72.0f, Font, 1.0f);
	}

	// --- Context-aware bottom keybind bar ---
	DrawRect(FLinearColor(0.04f, 0.05f, 0.08f, 0.82f), 20.0f, Canvas->ClipY - 46.0f, Canvas->ClipX - 40.0f, 30.0f);
	const FString BarText = (PC && PC->bInStagingMode)
		? TEXT("Esc Menu  |  ENTER/Tab Start Driving  |  WASD/Space/Ctrl Fly  |  1-5 Vehicles  |  6 Ramp  |  7 Blockade  |  8 Hazard Drums  |  LMB Place  |  RMB Delete  |  Wheel/Q/Z Rotate  |  H Hero  |  [ ] AI Speed  |  G Preset  |  L Time  |  E Weather")
		: TEXT("WASD Drive  |  Shift Nitro Ram  |  Space Handbrake  |  N Runaway Wave  |  C Cam  |  V Spectator  |  Tab/ENTER Staging  |  G Preset  |  L Time  |  E Weather  |  T Slow-Mo  |  Esc/P Menu  |  R Reset  |  F5/F9 Save/Load  |  F6/F7 Replay");
	// Only the DLSS test build advertises the extra keys, at the front so they are not clipped.
	const FString KeyPrefix = (DLSS.bDLSSPlugin || DLSS.bNeuralPlugin) ? TEXT("F8 DLSS  |  F10 NR  |  ") : TEXT("");
	DrawText(KeyPrefix + BarText, FLinearColor(0.88f, 0.90f, 0.94f), 32.0f, Canvas->ClipY - 38.0f, Font, 1.0f);
}
