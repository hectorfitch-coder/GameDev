#include "VDSSandboxHUD.h"
#include "VDSDestructibleVehicle.h"
#include "VDSHighwayArena.h"
#include "VDSSandboxGameMode.h"
#include "VDSSandboxPlayerController.h"
#include "VDSScoringSubsystem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

void AVDSSandboxHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas || !GEngine) return;

	UFont* Font = GEngine->GetSmallFont();
	UFont* MedFont = GEngine->GetMediumFont();
	UWorld* World = GetWorld();
	AVDSSandboxPlayerController* PC = Cast<AVDSSandboxPlayerController>(GetOwningPlayerController());
	AVDSSandboxGameMode* GM = World ? Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()) : nullptr;
	AVDSHighwayArena* Arena = GM ? GM->GetArena() : nullptr;

	// --- Top-left status card ---
	DrawRect(FLinearColor(0.04f, 0.05f, 0.08f, 0.80f), 20.0f, 20.0f, 360.0f, 174.0f);
	DrawText(TEXT("PILEUP LAB"), FLinearColor(0.98f, 0.62f, 0.14f), 34.0f, 30.0f, MedFont, 1.0f);

	FString PhaseStr = TEXT("DRIVING TIME");
	if (PC)
	{
		if (PC->bInStagingMode) PhaseStr = TEXT("STAGING TIME");
		else if (PC->bInSpectatorMode) PhaseStr = TEXT("SPECTATOR / PHYSICS");
		else if (UGameplayStatics::IsGamePaused(World)) PhaseStr = TEXT("PAUSED");
	}
	DrawText(FString::Printf(TEXT("Phase: %s"), *PhaseStr), FLinearColor::White, 34.0f, 58.0f, Font, 1.0f);

	float SpeedKmh = 0.0f;
	float DamagePct = 0.0f;
	FString CamStr = TEXT("Third Person");
	if (Arena && Arena->GetPlayerVehicle())
	{
		SpeedKmh = Arena->GetPlayerVehicle()->GetSpeedKmh();
		DamagePct = Arena->GetPlayerVehicle()->GetDamagePercent();
		switch (Arena->GetPlayerVehicle()->ActiveCameraMode)
		{
		case EVDSCameraMode::FirstPerson: CamStr = TEXT("First Person"); break;
		case EVDSCameraMode::ExteriorOrbit: CamStr = TEXT("Exterior Orbit"); break;
		default: CamStr = TEXT("Third Person"); break;
		}
	}
	DrawText(FString::Printf(TEXT("Speed: %.0f km/h  |  Chassis Damage: %.1f%%"), SpeedKmh, DamagePct), FLinearColor(0.82f, 0.90f, 1.0f), 34.0f, 78.0f, Font, 1.0f);

	FString WeatherStr = TEXT("Clear");
	FString ToDStr = TEXT("Golden Hour");
	FString PresetStr = TEXT("Highway Pileup (15)");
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
	DrawText(FString::Printf(TEXT("Preset: %s"), *PresetStr), FLinearColor(0.95f, 0.86f, 0.56f), 34.0f, 98.0f, Font, 1.0f);
	DrawText(FString::Printf(TEXT("Vehicles: %d  |  Props: %d  |  Cam: %s"), VehCount, PropCount, *CamStr), FLinearColor(0.82f, 0.85f, 0.90f), 34.0f, 118.0f, Font, 1.0f);
	DrawText(FString::Printf(TEXT("%s / %s (Grip %.2f)  |  Time: %.2fx"), *ToDStr, *WeatherStr, Friction, UGameplayStatics::GetGlobalTimeDilation(World)), FLinearColor(0.82f, 0.85f, 0.90f), 34.0f, 138.0f, Font, 1.0f);

	if (PC && !PC->StatusToast.IsEmpty())
	{
		DrawText(PC->StatusToast, FLinearColor(0.45f, 0.96f, 0.62f), 34.0f, 162.0f, Font, 1.0f);
	}

	// --- Top-centre unmistakable Phase Banner ---
	const float BannerW = 540.0f;
	const float BannerX = (Canvas->ClipX - BannerW) * 0.5f;
	if (PC && PC->bInStagingMode)
	{
		const FString BrushName = StaticEnum<EVDSStagingBrush>()->GetDisplayNameTextByValue(static_cast<int64>(PC->SelectedBrush)).ToString();
		DrawRect(FLinearColor(0.08f, 0.14f, 0.06f, 0.86f), BannerX, 20.0f, BannerW, 56.0f);
		DrawText(TEXT("STAGING TIME -- BUILD YOUR CRASH  |  Press ENTER to START DRIVING"), FLinearColor(0.48f, 1.0f, 0.58f), BannerX + 20.0f, 28.0f, Font, 1.0f);
		DrawText(
			FString::Printf(TEXT("Brush: [%s]  |  Yaw: %.0f deg  |  Hero: %s  |  AI Speed: %.0f km/h"), *BrushName, PC->PlacementYawDeg, *HeroStr, AISpeedKmh),
			FLinearColor(0.92f, 0.96f, 0.92f),
			BannerX + 20.0f,
			48.0f,
			Font,
			1.0f);
	}
	else if (PC && PC->bInSpectatorMode)
	{
		DrawRect(FLinearColor(0.08f, 0.10f, 0.18f, 0.84f), BannerX, 20.0f, BannerW, 42.0f);
		DrawText(TEXT("PHYSICS SIMULATION (SPECTATOR)  |  N: Runaway Wave  |  T: Slow-Mo  |  V: Drive  |  Tab: Staging"), FLinearColor(0.68f, 0.86f, 1.0f), BannerX + 16.0f, 34.0f, Font, 1.0f);
	}
	else
	{
		DrawRect(FLinearColor(0.18f, 0.07f, 0.04f, 0.82f), BannerX, 20.0f, BannerW, 42.0f);
		DrawText(TEXT("DRIVING TIME -- SMASH THE PILEUP  |  Shift: Nitro Ram  |  N: Runaway Wave  |  Tab: Staging"), FLinearColor(1.0f, 0.72f, 0.36f), BannerX + 16.0f, 34.0f, Font, 1.0f);
	}

	// --- Top-right fictional property-damage scoreboard ---
	const float RightX = Canvas->ClipX - 350.0f;
	DrawRect(FLinearColor(0.04f, 0.05f, 0.08f, 0.80f), RightX, 20.0f, 330.0f, 134.0f);
	DrawText(TEXT("PROPERTY DAMAGE"), FLinearColor(0.98f, 0.62f, 0.14f), RightX + 14.0f, 30.0f, MedFont, 1.0f);

	if (World)
	{
		if (UVDSScoringSubsystem* Scoring = World->GetSubsystem<UVDSScoringSubsystem>())
		{
			const FVDSDamageTelemetry T = Scoring->GetDamageTelemetry();
			DrawText(FString::Printf(TEXT("Damage Value: £%.0f"), T.TotalPropertyDamage), FLinearColor::White, RightX + 14.0f, 58.0f, Font, 1.0f);
			DrawText(FString::Printf(TEXT("Chain Bonus:  £%.0f  (Peak x%d)"), T.ChainBonusScore, T.PeakCombo), FLinearColor(0.45f, 0.96f, 0.62f), RightX + 14.0f, 78.0f, Font, 1.0f);
			DrawText(FString::Printf(TEXT("Vehicles Hit: %d  |  Parts Detached: %d"), T.VehiclesDamaged, T.DetachedParts), FLinearColor(0.84f, 0.88f, 0.92f), RightX + 14.0f, 98.0f, Font, 1.0f);
			DrawText(FString::Printf(TEXT("Glass Shattered: %d  |  Combo: x%d"), T.ShatteredGlassPanes, T.CurrentCombo), FLinearColor(0.75f, 0.88f, 1.0f), RightX + 14.0f, 118.0f, Font, 1.0f);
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

	// --- Context-aware bottom keybind bar ---
	DrawRect(FLinearColor(0.04f, 0.05f, 0.08f, 0.82f), 20.0f, Canvas->ClipY - 46.0f, Canvas->ClipX - 40.0f, 30.0f);
	const FString BarText = (PC && PC->bInStagingMode)
		? TEXT("ENTER/Tab Start Driving  |  WASD/Space/Ctrl Fly  |  1-5 Vehicles  |  6 Ramp  |  7 Blockade  |  8 Hazard Drums  |  LMB Place  |  RMB Delete  |  Wheel/Q/Z Rotate  |  H Hero  |  [ ] AI Speed  |  G Preset  |  L Time  |  E Weather")
		: TEXT("WASD Drive  |  Shift Nitro Ram  |  Space Handbrake  |  N Runaway Wave  |  C Cam  |  V Spectator  |  Tab/ENTER Staging  |  G Preset  |  L Time  |  E Weather  |  T Slow-Mo  |  P Pause  |  R Reset  |  F5/F9 Save/Load  |  F6/F7 Replay");
	DrawText(BarText, FLinearColor(0.88f, 0.90f, 0.94f), 32.0f, Canvas->ClipY - 38.0f, Font, 1.0f);
}
