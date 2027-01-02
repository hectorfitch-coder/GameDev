#include "VDSSandboxHUD.h"
#include "VDSInjurySubsystem.h"
#include "VDSDestructibleVehicle.h"
#include "VDSChallengeSubsystem.h"
#include "VDSDLSSStatus.h"
#include "VDSDriveHud.h"
#include "VDSMenuStyle.h"
#include "VDSHighwayArena.h"
#include "VDSPlayerSettings.h"
#include "VDSSandboxGameMode.h"
#include "VDSSandboxPlayerController.h"
#include "VDSScoringSubsystem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "ShaderPipelineCache.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
	const auto Money = &UVDSChallengeSubsystem::GetMoneyText;

	// Appends Text, split on spaces into as many rows as it takes to stay within MaxW.
	void AddRow(const AHUD& HUD, FVDSHudRows& Rows, const FString& Text, const FLinearColor& Color, UFont* Font, float MaxW)
	{
		auto Push = [&](FString Line)
		{
			// A wrapped line should not start or end with a separator.
			Line.TrimStartAndEndInline();
			Line.RemoveFromStart(TEXT("|"));
			Line.RemoveFromEnd(TEXT("|"));
			Line.TrimStartAndEndInline();
			if (Line.IsEmpty()) return;
			float W = 0.0f, H = 0.0f;
			HUD.GetTextSize(Line, W, H, Font);
			Rows.Add({ MoveTemp(Line), Color, Font, W, H });
		};

		float W = 0.0f, H = 0.0f;
		HUD.GetTextSize(Text, W, H, Font);
		if (W <= MaxW)
		{
			Push(Text);
			return;
		}

		TArray<FString> Words;
		Text.ParseIntoArray(Words, TEXT(" "), false);
		FString Line;
		for (const FString& Word : Words)
		{
			FString Longer = Line.IsEmpty() ? Word : Line + TEXT(" ") + Word;
			HUD.GetTextSize(Longer, W, H, Font);
			if (W > MaxW && !Line.IsEmpty())
			{
				Push(Line);
				Line = Word;
			}
			else
			{
				Line = MoveTemp(Longer);
			}
		}
		Push(Line);
	}

	FVector2f RowsSize(const FVDSHudRows& Rows, float RowGap)
	{
		FVector2f Size(0.0f, 0.0f);
		for (const FVDSHudRow& Row : Rows)
		{
			Size.X = FMath::Max(Size.X, Row.W);
			Size.Y += Row.H + RowGap;
		}
		Size.Y = FMath::Max(0.0f, Size.Y - RowGap);
		return Size;
	}
}

void AVDSSandboxHUD::BeginPlay()
{
	Super::BeginPlay();
	UWorld* World = GetWorld();
	if (UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr)
	{
		DriveHud = SNew(SVDSDriveHud);
		Viewport->AddViewportWidgetContent(DriveHud.ToSharedRef(), 50);
	}
}

void AVDSSandboxHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UWorld* World = GetWorld();
	UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
	if (Viewport && DriveHud) Viewport->RemoveViewportWidgetContent(DriveHud.ToSharedRef());
	DriveHud.Reset();
	Super::EndPlay(EndPlayReason);
}

void AVDSSandboxHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas || !GEngine) return;

	// Everything is designed at 1280x720 and scaled by screen height (by width too on narrow screens).
	const float S = FMath::Max(0.5f, FMath::Min(Canvas->ClipY / 720.0f, Canvas->ClipX / 1280.0f));

	// The fonts are rasterised at the size they are drawn, so they stay sharp at 4K. Rebuilt only on a resize.
	const int32 BodySize = FMath::RoundToInt(10.0f * S);
	if (!BodyFont || !TitleFont || BodyFont->LegacyFontSize != BodySize)
	{
		RowsBuiltAt = 0.0;
		MarkerMetres = -1;
		auto MakeFont = [this](const TCHAR* Face, int32 Size)
		{
			UFont* NewFont = NewObject<UFont>(this, NAME_None, RF_Transient);
			NewFont->FontCacheType = EFontCacheType::Runtime;
			NewFont->RuntimeFontSource = ERuntimeFontSource::CoreStyleDefault;
			NewFont->LegacyFontName = Face;
			NewFont->LegacyFontSize = Size;
			return NewFont;
		};
		BodyFont = MakeFont(TEXT("Regular"), BodySize);
		TitleFont = MakeFont(TEXT("Bold"), FMath::RoundToInt(12.0f * S));
	}
	UWorld* World = GetWorld();
	AVDSSandboxPlayerController* PC = Cast<AVDSSandboxPlayerController>(GetOwningPlayerController());
	const bool bMenu = PC && PC->IsPauseMenuOpen();
	const bool bStaging = PC && PC->bInStagingMode;
	// Driving has its own display; the Canvas is left with staging and the marked vehicle's pointer.
	if (DriveHud) DriveHud->Update(PC, World, !bMenu && !bStaging, FMath::Min(static_cast<float>(FApp::GetDeltaTime()), 0.2f));
	if (bMenu) return;
	AVDSSandboxGameMode* GM = World ? Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()) : nullptr;
	AVDSHighwayArena* Arena = GM ? GM->GetArena() : nullptr;

	const UVDSChallengeSubsystem* Challenge = World ? World->GetSubsystem<UVDSChallengeSubsystem>() : nullptr;
	const bool bMode = Challenge && Challenge->IsModeActive();

	if (bStaging)
	{
		DrawStaging(*PC, S);
		return;
	}

	// --- The marked vehicle: a pointer over it, or an arrow at the screen's edge ---
	const AVDSDestructibleVehicle* Marked = bMode ? Challenge->GetMarkedVehicle() : nullptr;
	static const bool bClean = FParse::Param(FCommandLine::Get(), TEXT("VDSModeBotClean")); // pictures for the title
	if (PC && Marked && !bClean && Challenge->GetRun().IsRunning() && !Challenge->GetRun().IsTargetWrecked())
	{
		FTransform BodyTransform;
		FVector BodyHalf;
		Marked->GetStrikeBox(BodyTransform, BodyHalf);
		const FVector Above = BodyTransform.GetLocation() + FVector(0.0, 0.0, BodyHalf.Z + 60.0);

		FVector ViewLocation;
		FRotator ViewRotation;
		PC->GetPlayerViewPoint(ViewLocation, ViewRotation);
		const FVector Seen = ViewRotation.UnrotateVector(Above - ViewLocation); // ahead, right, up
		const AVDSDestructibleVehicle* Car = Arena ? Arena->GetPlayerVehicle() : nullptr;
		const double Metres = FVector::Dist(Car ? Car->GetActorLocation() : ViewLocation, Marked->GetActorLocation()) / 100.0;

		const float EdgeX = 40.0f * S;
		// Clear of the gantry above and the speed and prompts below.
		// The driving display's page is 16:9 and centred, so on a narrower screen it starts lower and ends higher.
		const float PageTop = FMath::Max(0.0f, (Canvas->ClipY - 720.0f * S) * 0.5f);
		const float EdgeTop = PageTop + 135.0f * S;
		const float EdgeBottom = Canvas->ClipY - PageTop - 130.0f * S;
		FVector2f Tip(0.0f, 0.0f);
		bool bOnScreen = false;
		if (Seen.X > 1.0)
		{
			const FVector Screen = Project(Above);
			Tip = FVector2f(static_cast<float>(Screen.X), static_cast<float>(Screen.Y));
			bOnScreen = Tip.X >= EdgeX && Tip.X <= Canvas->ClipX - EdgeX && Tip.Y >= EdgeTop && Tip.Y <= EdgeBottom;
		}
		// Which way the pointer points: down at a vehicle on screen, else towards it.
		FVector2f Way(0.0f, 1.0f);
		if (!bOnScreen)
		{
			const FVector2f Centre(Canvas->ClipX * 0.5f, (EdgeTop + EdgeBottom) * 0.5f);
			Way = FVector2f(static_cast<float>(Seen.Y), static_cast<float>(-Seen.Z));
			Way = Way.GetSafeNormal();
			if (Way.IsZero()) Way = FVector2f(0.0f, 1.0f); // dead ahead or dead behind
			const float ReachX = (Centre.X - EdgeX) / FMath::Max(FMath::Abs(Way.X), 0.001f);
			const float ReachY = (Centre.Y - EdgeTop) / FMath::Max(FMath::Abs(Way.Y), 0.001f);
			Tip = Centre + Way * FMath::Min(ReachX, ReachY);
		}

		// A filled triangle, drawn as lines from its back to its tip.
		const FVector2f Across(-Way.Y, Way.X);
		const float Length = 14.0f * S;
		const int32 Lines = FMath::CeilToInt(Length);
		for (int32 i = 0; i <= Lines; ++i)
		{
			const float Along = static_cast<float>(i) / Lines;
			const FVector2f Middle = Tip - Way * (Length * (1.0f - Along));
			const FVector2f Side = Across * (8.0f * S * (1.0f - Along));
			DrawLine(Middle.X - Side.X, Middle.Y - Side.Y, Middle.X + Side.X, Middle.Y + Side.Y, VDSMenuStyle::Amber, 2.0f);
		}

		const int32 WholeMetres = FMath::RoundToInt(static_cast<float>(Metres));
		if (WholeMetres != MarkerMetres)
		{
			MarkerMetres = WholeMetres;
			MarkerLabel = FString::Printf(TEXT("%d m"), WholeMetres);
			GetTextSize(MarkerLabel, MarkerSize.X, MarkerSize.Y, TitleFont);
		}
		// Clear of the arrow whichever way it points.
		const float LabelHalf = 0.5f * (FMath::Abs(Way.X) * MarkerSize.X + FMath::Abs(Way.Y) * MarkerSize.Y);
		const FVector2f LabelAt = Tip - Way * (Length + 4.0f * S + LabelHalf);
		DrawText(MarkerLabel, VDSMenuStyle::Amber, LabelAt.X - MarkerSize.X * 0.5f, LabelAt.Y - MarkerSize.Y * 0.5f, TitleFont);
	}
}

void AVDSSandboxHUD::DrawStaging(const AVDSSandboxPlayerController& PC, float S)
{
	UFont* Font = BodyFont;
	UWorld* World = GetWorld();
	const AVDSSandboxGameMode* GM = World ? Cast<AVDSSandboxGameMode>(World->GetAuthGameMode()) : nullptr;
	AVDSHighwayArena* Arena = GM ? GM->GetArena() : nullptr;
	const UVDSChallengeSubsystem* Challenge = World ? World->GetSubsystem<UVDSChallengeSubsystem>() : nullptr;
	const bool bMode = Challenge && Challenge->IsModeActive();

	const float Margin = 16.0f * S;
	const float Pad = 10.0f * S;
	const float RowGap = 2.0f * S;
	const float SideMaxText = Canvas->ClipX * 0.30f - 2.0f * Pad;
	const float BarW = Canvas->ClipX - 2.0f * Margin;
	const FLinearColor PanelColor(0.04f, 0.05f, 0.08f, 0.86f);
	const FLinearColor TitleColor(0.98f, 0.62f, 0.14f);

	auto DrawRows = [&](const FVDSHudRows& Rows, float X, float Y, float Width, const FLinearColor& Back, bool bCentre = false)
	{
		const float Height = RowsSize(Rows, RowGap).Y + 2.0f * Pad;
		DrawRect(Back, X, Y, Width, Height);
		float TextY = Y + Pad;
		for (const FVDSHudRow& Row : Rows)
		{
			DrawText(Row.Text, Row.Color, bCentre ? X + (Width - Row.W) * 0.5f : X + Pad, TextY, Row.Font);
			TextY += Row.H + RowGap;
		}
		return Height;
	};

	// Building and measuring the text is the costly part, so the rows are kept: built again ten times a second, and at
	// once when the screen, the phase, the run or the message changes.
	const uint32 Phase = bMode ? 1u + static_cast<uint32>(Challenge->GetMode()) : 0u;
	const FString Toast = PC.StatusToast;
	const FVector2f ScreenSize(Canvas->ClipX, Canvas->ClipY);
	const double Now = FPlatformTime::Seconds();
	const bool bRebuild = Now - RowsBuiltAt >= 0.1 || Phase != RowsPhase || ScreenSize != RowsScreen || !Toast.Equals(RowsToast, ESearchCase::CaseSensitive);

	if (bRebuild)
	{
		RowsBuiltAt = Now;
		RowsPhase = Phase;
		RowsScreen = ScreenSize;
		RowsToast = Toast;

		// --- Top-left status card ---
		StatusRows.Reset();
		auto AddStatus = [&](const FString& Text, const FLinearColor& Color)
		{
			AddRow(*this, StatusRows, Text, Color, Font, SideMaxText);
		};
		AddRow(*this, StatusRows, TEXT("PILEUP LAB"), TitleColor, TitleFont, SideMaxText);

		AddStatus(TEXT("Phase: STAGING TIME"), FLinearColor::White);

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
		AddStatus(FString::Printf(TEXT("Speed: %.0f km/h | Dmg: %.1f%%"), SpeedKmh, DamagePct), FLinearColor(0.82f, 0.90f, 1.0f));

		FString WeatherStr = TEXT("Clear");
		FString ToDStr = TEXT("Golden Hour");
		FString PresetStr = TEXT("Junction T-Bone");
		float Friction = 0.92f;
		int32 VehCount = 0;
		int32 PropCount = 0;
		float AISpeedKmh = 70.0f;
		FString HeroStr = TEXT("SUV");
		if (Arena)
		{
			VehCount = Arena->ActiveVehicleCount;
			PropCount = Arena->ActivePropCount;
			Friction = Arena->ActiveRoadFriction;
			AISpeedKmh = Arena->StagedTrafficSpeedMps * 3.6f;
			ToDStr = StaticEnum<EVDSTimeOfDay>()->GetDisplayNameTextByValue(static_cast<int64>(Arena->ActiveTimeOfDay)).ToString();
			PresetStr = StaticEnum<EVDSCrashPreset>()->GetDisplayNameTextByValue(static_cast<int64>(Arena->ActivePreset)).ToString();
			HeroStr = AVDSHighwayArena::GetHeroChoiceName(Arena->GetHeroChoice());
			switch (Arena->ActiveWeather)
			{
			case EVDSWeatherCondition::Overcast: WeatherStr = TEXT("Overcast"); break;
			case EVDSWeatherCondition::Rain: WeatherStr = TEXT("Rain"); break;
			case EVDSWeatherCondition::Fog: WeatherStr = TEXT("Fog"); break;
			default: WeatherStr = TEXT("Clear"); break;
			}
		}
		AddStatus(FString::Printf(TEXT("Preset: %s"), *PresetStr), FLinearColor(0.95f, 0.86f, 0.56f));
		AddStatus(FString::Printf(TEXT("Veh: %d | Props: %d | %s"), VehCount, PropCount, *CamStr), FLinearColor(0.82f, 0.85f, 0.90f));
		AddStatus(FString::Printf(TEXT("%s / %s (%.2f) | %.2fx"), *ToDStr, *WeatherStr, Friction, UGameplayStatics::GetGlobalTimeDilation(World)), FLinearColor(0.82f, 0.85f, 0.90f));
		AddStatus(MechStr, MechCol);
		const TCHAR* SlowMo = PC.IsSlowMoAlways() ? TEXT("always") : PC.bAutoImpactSlowMo ? TEXT("on impact") : TEXT("off");
		AddStatus(FString::Printf(TEXT("Slow motion: %s"), SlowMo), MechCol);
		// Shown only in the DLSS build: the normal build has no plugin to report on.
		const VDSDLSS::FStatus& DLSS = VDSDLSS::GetStatus();
		const FLinearColor ActiveCol(0.46f, 0.73f, 0.0f);
		const FLinearColor InactiveCol(0.62f, 0.66f, 0.72f);
		if (DLSS.bDLSSPlugin)
		{
			AddStatus(DLSS.DLSSLine, DLSS.bDLSSActive ? ActiveCol : InactiveCol);
			AddStatus(DLSS.FrameGenLine, DLSS.bFrameGenActive ? ActiveCol : InactiveCol);
		}
		if (DLSS.bNeuralPlugin)
		{
			AddStatus(DLSS.NeuralLine, InactiveCol);
		}
		if (!PC.StatusToast.IsEmpty())
		{
			AddStatus(PC.StatusToast, FLinearColor(0.45f, 0.96f, 0.62f));
		}
		// --- Top-right fictional property-damage scoreboard, and the injury report under it ---
		// A mode has its own score, so no second one is shown.
		DamageRows.Reset();
		AddRow(*this, DamageRows, bMode ? TEXT("DAMAGE") : TEXT("PROPERTY DAMAGE"), TitleColor, TitleFont, SideMaxText);
		auto AddDamage = [&](const FString& Text, const FLinearColor& Color)
		{
			AddRow(*this, DamageRows, Text, Color, Font, SideMaxText);
		};
		if (World)
		{
			if (UVDSScoringSubsystem* Scoring = World->GetSubsystem<UVDSScoringSubsystem>())
			{
				const FVDSDamageTelemetry T = Scoring->GetDamageTelemetry();
				if (!bMode)
				{
					AddDamage(FString::Printf(TEXT("Damage Value: %s"), *Money(T.TotalPropertyDamage)), FLinearColor::White);
					AddDamage(FString::Printf(TEXT("Chain Bonus:  %s (Peak x%d)"), *Money(T.ChainBonusScore), T.PeakCombo), FLinearColor(0.45f, 0.96f, 0.62f));
				}
				AddDamage(FString::Printf(TEXT("Vehicles Hit: %d | Parts: %d"), T.VehiclesDamaged, T.DetachedParts), FLinearColor(0.84f, 0.88f, 0.92f));
				AddDamage(FString::Printf(TEXT("Glass: %d | Combo: x%d"), T.ShatteredGlassPanes, T.CurrentCombo), FLinearColor(0.75f, 0.88f, 1.0f));
			}
		}

		// Injury report, only once somebody is hurt. The strings are built when the injuries change, not here.
		InjuryRows.Reset();
		if (const UVDSInjurySubsystem* Injury = World ? World->GetSubsystem<UVDSInjurySubsystem>() : nullptr)
		{
			const FVDSInjurySummary& Report = Injury->GetSummary();
			if (Report.HasAny())
			{
				auto AddInjury = [&](const FString& Text, const FLinearColor& Color)
				{
					AddRow(*this, InjuryRows, Text, Color, Font, SideMaxText);
				};
				AddRow(*this, InjuryRows, TEXT("INJURIES"), FLinearColor(0.95f, 0.36f, 0.30f), TitleFont, SideMaxText);
				AddInjury(FString::Printf(TEXT("Hurt %d | Unconscious %d | Dead %d | Limbs %d"), Report.Hurt, Report.Unconscious, Report.Dead, Report.LimbsLost), FLinearColor::White);
				AddInjury(Report.LastPersonLine, FLinearColor(0.95f, 0.86f, 0.56f));
				for (const FString& Line : Report.LastInjuries)
				{
					AddInjury(Line, FLinearColor(0.88f, 0.90f, 0.94f));
				}
				AddInjury(Report.DriverLine, FLinearColor(1.0f, 0.72f, 0.36f));
			}
		}

		// --- Top-centre phase banner, kept in the gap between the two cards ---
		const float LeftCardW = FMath::Max(300.0f * S, RowsSize(StatusRows, RowGap).X + 2.0f * Pad);
		const float RightCardW = FMath::Max3(280.0f * S, RowsSize(DamageRows, RowGap).X + 2.0f * Pad, RowsSize(InjuryRows, RowGap).X + 2.0f * Pad);
		const float BannerMaxText = FMath::Max(100.0f * S, Canvas->ClipX - RightCardW - LeftCardW - 4.0f * Margin - 2.0f * Pad);
		BannerRows.Reset();
		auto AddBanner = [&](const FString& Text, const FLinearColor& Color)
		{
			AddRow(*this, BannerRows, Text, Color, Font, BannerMaxText);
		};
		const FString BrushName = StaticEnum<EVDSStagingBrush>()->GetDisplayNameTextByValue(static_cast<int64>(PC.SelectedBrush)).ToString();
		AddBanner(TEXT("STAGING TIME -- ENTER to START DRIVING"), FLinearColor(0.48f, 1.0f, 0.58f));
		// DirectX 12 compiles most shaders on the first start after an install or a new driver. DirectX 11 reports none.
		if (const uint32 ShadersLeft = FShaderPipelineCache::NumPrecompilesRemaining())
		{
			AddBanner(FString::Printf(TEXT("Preparing graphics: %u left. Driving is smoother once this is done."), ShadersLeft), TitleColor);
		}
		AddBanner(FString::Printf(TEXT("Brush: [%s] | Turn: %.0f deg | Hero: %s"), *BrushName, PC.PlacementYawDeg, *HeroStr), FLinearColor(0.92f, 0.96f, 0.92f));
		if (Arena)
		{
			AddBanner(FString::Printf(TEXT("Traffic: %.0f km/h | %d vehicles"), AISpeedKmh,
				Arena->GetLayoutSettings(Arena->ActivePreset).Vehicles), FLinearColor(0.92f, 0.96f, 0.92f));
		}
		if (bMode && Arena)
		{
			FString ModeLine = FString::Printf(TEXT("Mode: %s"), UVDSChallengeSubsystem::GetModeName(Challenge->GetMode()));
			if (Challenge->GetMode() == VDS::ChallengeMode::SetPiece)
			{
				const int32 Budget = VDS::GetChallengeSpec(VDS::ChallengeMode::SetPiece, UVDSChallengeSubsystem::GetLayoutIndex(Arena->ActivePreset)).Budget;
				ModeLine += FString::Printf(TEXT(" | Credits: %d of %d left | This brush: %d"),
					Budget - Arena->GetPlacedCost(), Budget, VDS::SetPieceCost(static_cast<int32>(PC.SelectedBrush)));
			}
			AddBanner(ModeLine, TitleColor);
			AddBanner(UVDSChallengeSubsystem::GetModeGoal(VDS::GetChallengeSpec(Challenge->GetMode(), UVDSChallengeSubsystem::GetLayoutIndex(Arena->ActivePreset))), FLinearColor::White);
		}
		// --- Bottom key bar ---
		const FLinearColor BarColor(0.88f, 0.90f, 0.94f);
		BarRows.Reset();
		AddRow(*this, BarRows, TEXT("Esc Menu  |  Enter Start Driving  |  WASD/Space/Ctrl Fly"),
			BarColor, Font, BarW - 2.0f * Pad);

		// --- FPS counter, over the last half second ---
		FpsRows.Reset();
		if (UVDSPlayerSettings::Get()->bShowFps)
		{
			AddRow(*this, FpsRows, FString::Printf(TEXT("%.0f FPS"), ShownFps), FLinearColor::White, Font, BarW);
		}
	}

	// The minimum width stops the card twitching as the numbers change.
	const float LeftW = FMath::Max(300.0f * S, RowsSize(StatusRows, RowGap).X + 2.0f * Pad);
	const float RightW = FMath::Max3(280.0f * S, RowsSize(DamageRows, RowGap).X + 2.0f * Pad, RowsSize(InjuryRows, RowGap).X + 2.0f * Pad);
	const float RightX = Canvas->ClipX - Margin - RightW;
	const float GapLeft = Margin + LeftW + Margin;
	const float GapRight = RightX - Margin;

	DrawRows(StatusRows, Margin, Margin, LeftW, PanelColor);
	const float DamageH = DrawRows(DamageRows, RightX, Margin, RightW, PanelColor);
	if (InjuryRows.Num() > 0)
	{
		DrawRows(InjuryRows, RightX, Margin + DamageH + Pad, RightW, PanelColor);
	}
	if (BannerRows.Num() > 0)
	{
		const float BannerW = RowsSize(BannerRows, RowGap).X + 2.0f * Pad;
		const float BannerX = FMath::Max(GapLeft, FMath::Min((Canvas->ClipX - BannerW) * 0.5f, GapRight - BannerW));
		DrawRows(BannerRows, BannerX, Margin, BannerW, FLinearColor(0.08f, 0.14f, 0.06f, 0.88f), true);
	}

	// --- Staging placement crosshair ---
	{
		const float CX = Canvas->ClipX * 0.5f;
		const float CY = Canvas->ClipY * 0.5f;
		DrawLine(CX - 14.0f * S, CY, CX + 14.0f * S, CY, FLinearColor(0.48f, 1.0f, 0.58f), 2.0f * S);
		DrawLine(CX, CY - 14.0f * S, CX, CY + 14.0f * S, FLinearColor(0.48f, 1.0f, 0.58f), 2.0f * S);
	}

	const float BarH = RowsSize(BarRows, RowGap).Y + 2.0f * Pad;
	DrawRows(BarRows, Margin, Canvas->ClipY - Margin - BarH, BarW, FLinearColor(0.04f, 0.05f, 0.08f, 0.82f), true);
	const float Bottom = Canvas->ClipY - Margin - BarH - Margin;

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
	}
	if (FpsRows.Num() > 0)
	{
		const FVector2f FpsSize = RowsSize(FpsRows, RowGap) + FVector2f(2.0f * Pad, 2.0f * Pad);
		DrawRows(FpsRows, Canvas->ClipX - Margin - FpsSize.X, Bottom - FpsSize.Y, FpsSize.X, FLinearColor(0.04f, 0.05f, 0.08f, 0.82f), true);
	}
}
