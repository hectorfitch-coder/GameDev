#include "VDSSandboxHUD.h"
#include "VDSDestructibleVehicle.h"
#include "VDSGameMode.h"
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
	DrawRect(FLinearColor(0.04f, 0.05f, 0.08f, 0.78f), 20.0f, 20.0f, 340.0f, 152.0f);
	DrawText(TEXT("PILEUP LAB"), FLinearColor(0.98f, 0.62f, 0.14f), 34.0f, 30.0f, MedFont, 1.0f);

	FString PhaseStr = TEXT("DRIVING");
	if (PC)
	{
		if (PC->bInEditorMode) PhaseStr = TEXT("SCENARIO EDITOR");
		else if (PC->bInSpectatorMode) PhaseStr = TEXT("FREE SPECTATOR");
		else if (UGameplayStatics::IsGamePaused(World)) PhaseStr = TEXT("PAUSED");
	}
	DrawText(FString::Printf(TEXT("Mode: %s"), *PhaseStr), FLinearColor::White, 34.0f, 58.0f, Font, 1.0f);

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
	float Friction = 0.92f;
	int32 VehCount = 0;
	if (Arena)
	{
		VehCount = Arena->ActiveVehicleCount;
		Friction = Arena->ActiveRoadFriction;
		switch (Arena->ActiveWeather)
		{
		case EVDSWeatherCondition::Overcast: WeatherStr = TEXT("Overcast"); break;
		case EVDSWeatherCondition::Rain: WeatherStr = TEXT("Rain"); break;
		case EVDSWeatherCondition::Fog: WeatherStr = TEXT("Fog"); break;
		default: WeatherStr = TEXT("Clear"); break;
		}
	}
	DrawText(FString::Printf(TEXT("Cam: %s  |  Vehicles: %d"), *CamStr, VehCount), FLinearColor(0.82f, 0.85f, 0.90f), 34.0f, 98.0f, Font, 1.0f);
	DrawText(FString::Printf(TEXT("Weather: %s (Grip %.2f)  |  Time: %.2fx"), *WeatherStr, Friction, UGameplayStatics::GetGlobalTimeDilation(World)), FLinearColor(0.82f, 0.85f, 0.90f), 34.0f, 118.0f, Font, 1.0f);

	if (PC && PC->bInEditorMode)
	{
		const FString CatName = StaticEnum<EVDSVehicleCategory>()->GetDisplayNameTextByValue(static_cast<int64>(PC->SelectedSpawnCategory)).ToString();
		DrawText(FString::Printf(TEXT("Spawn Brush: [%s]  (1-5 switch, LMB place, RMB delete)"), *CatName), FLinearColor(0.45f, 0.96f, 0.62f), 34.0f, 140.0f, Font, 1.0f);
	}
	else if (PC && !PC->StatusToast.IsEmpty())
	{
		DrawText(PC->StatusToast, FLinearColor(0.45f, 0.96f, 0.62f), 34.0f, 140.0f, Font, 1.0f);
	}

	// --- Top-right fictional property-damage scoreboard ---
	const float RightX = Canvas->ClipX - 350.0f;
	DrawRect(FLinearColor(0.04f, 0.05f, 0.08f, 0.78f), RightX, 20.0f, 330.0f, 134.0f);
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

	// --- Scenario Editor centre crosshair ---
	if (PC && PC->bInEditorMode)
	{
		const float CX = Canvas->ClipX * 0.5f;
		const float CY = Canvas->ClipY * 0.5f;
		DrawLine(CX - 12.0f, CY, CX + 12.0f, CY, FLinearColor(0.45f, 0.96f, 0.62f), 2.0f);
		DrawLine(CX, CY - 12.0f, CX, CY + 12.0f, FLinearColor(0.45f, 0.96f, 0.62f), 2.0f);
	}

	// --- Bottom keybind bar ---
	DrawRect(FLinearColor(0.04f, 0.05f, 0.08f, 0.78f), 20.0f, Canvas->ClipY - 46.0f, Canvas->ClipX - 40.0f, 30.0f);
	DrawText(
		TEXT("WASD Drive  |  Shift Boost  |  Space Handbrake  |  C Cam  |  V Spectator  |  Tab Editor (1-5/LMB/RMB)  |  G 10/25/50  |  E Weather  |  T Slow-Mo  |  P Pause  |  R Reset  |  F5/F9 Save/Load  |  F6/F7 Replay"),
		FLinearColor(0.88f, 0.90f, 0.94f),
		34.0f,
		Canvas->ClipY - 38.0f,
		Font,
		1.0f);
}
