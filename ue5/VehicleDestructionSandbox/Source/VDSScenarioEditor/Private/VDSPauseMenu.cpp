// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#include "VDSPauseMenu.h"
#include "VDSChallengeSubsystem.h"
#include "VDSColourStyle.h"
#include "VDSDLSSStatus.h"
#include "VDSHighwayArena.h"
#include "VDSSandboxPlayerController.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameUserSettings.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/Paths.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	// The HUD's colours.
	const FLinearColor DimColour(0.0f, 0.0f, 0.0f, 0.55f);
	const FLinearColor PanelColour(0.04f, 0.05f, 0.08f, 0.94f);
	const FLinearColor TitleColour(0.98f, 0.62f, 0.14f);
	const FLinearColor SelectedColour(0.45f, 0.96f, 0.62f);
	const FLinearColor SelectedBack(0.45f, 0.96f, 0.62f, 0.14f);
	const FLinearColor WarningColour(1.0f, 0.72f, 0.36f);
	const FLinearColor TextColour(0.88f, 0.90f, 0.94f);
	const FLinearColor DisabledColour(0.30f, 0.32f, 0.36f);

	constexpr int32 TitleSize = 34;
	constexpr int32 RowSize = 20;
	constexpr int32 HintSize = 16;
	constexpr double ConfirmSeconds = 15.0;

	const TCHAR* const VehicleNames[] = { TEXT("Car"), TEXT("SUV"), TEXT("Van"), TEXT("Bus"), TEXT("Lorry"), TEXT("Destructible SUV") };
	const TCHAR* const WeatherNames[] = { TEXT("Clear"), TEXT("Overcast"), TEXT("Rain"), TEXT("Fog") };
	const TCHAR* const CameraNames[] = { TEXT("First person"), TEXT("Third person"), TEXT("Exterior orbit") };
	const TCHAR* const PeopleNames[] = { TEXT("Pavements and bridges"), TEXT("Also hard shoulders"), TEXT("Also crossing the road") };
	const TCHAR* const CrashStyleNames[] = { TEXT("Realistic"), TEXT("Marker"), TEXT("Spray Paint"), TEXT("Chalk and Tape") };
	const TCHAR* const QualityNames[] = { TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Epic"), TEXT("Cinematic") };

	// Spelled out here: packaged builds drop the enums' display names.
	const TCHAR* PresetLabel(EVDSCrashPreset Preset)
	{
		switch (Preset)
		{
		case EVDSCrashPreset::JunctionTBone: return TEXT("Junction T-Bone");
		case EVDSCrashPreset::SlipRoadMerge: return TEXT("Slip-road merge");
		case EVDSCrashPreset::HighwayPileup15: return TEXT("Highway pile-up");
		case EVDSCrashPreset::RushHourGridlock30: return TEXT("Rush-hour gridlock");
		case EVDSCrashPreset::OncomingHeadOn40: return TEXT("Head-on contraflow");
		case EVDSCrashPreset::MegaConvoyRamps55: return TEXT("Mega convoy and ramps");
		case EVDSCrashPreset::StressPileup100: return TEXT("Stress pile-up");
		default: return TEXT("Custom");
		}
	}

	int32 Wrap(int32 Index, int32 Count)
	{
		return ((Index % Count) + Count) % Count;
	}

	/** Next value in a list of numbers, adding the current one if it is not a listed step. */
	float StepValue(TArray<float> Values, float Current, int32 Direction)
	{
		int32 Index = Values.IndexOfByPredicate([Current](float V) { return FMath::IsNearlyEqual(V, Current, 0.5f); });
		if (Index == INDEX_NONE)
		{
			Values.Add(Current);
			Values.Sort();
			Index = Values.Find(Current);
		}
		return Values[Wrap(Index + Direction, Values.Num())];
	}

	int32 CVarInt(const TCHAR* Name, int32 Fallback)
	{
		const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name);
		return CVar ? CVar->GetInt() : Fallback;
	}

	float CVarFloat(const TCHAR* Name, float Fallback)
	{
		const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name);
		return CVar ? CVar->GetFloat() : Fallback;
	}

	void SetCVarInt(const TCHAR* Name, int32 Value)
	{
		if (IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(Name))
		{
			CVar->Set(Value, ECVF_SetByConsole);
		}
	}

	FSlateFontInfo MenuFont(const ANSICHAR* Face, int32 Size)
	{
		return FCoreStyle::GetDefaultFontStyle(Face, Size);
	}

	FIntPoint DesktopResolution()
	{
		const UGameUserSettings* User = UGameUserSettings::GetGameUserSettings();
		return User ? User->GetDesktopResolution() : FIntPoint(1920, 1080);
	}
}

void SVDSPauseMenu::Construct(const FArguments& InArgs)
{
	Owner = InArgs._Owner;
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");

	ChildSlot
	[
		SNew(SBorder)
		.BorderImage(White)
		.BorderBackgroundColor(DimColour)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			// Sizes are at 1080p; the game viewport's DPI scale covers 720p to 4K.
			SNew(SBox)
			.WidthOverride(1000.0f)
			.MaxDesiredHeight(940.0f)
			[
				SNew(SBorder)
				.BorderImage(White)
				.BorderBackgroundColor(PanelColour)
				.Padding(FMargin(28.0f, 20.0f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 12.0f)
					[
						SNew(STextBlock)
						.Font(MenuFont("Bold", TitleSize))
						.ColorAndOpacity(TitleColour)
						.AutoWrapText(true)
						.Text_Lambda([this]()
						{
							switch (Modal)
							{
							case EModal::Quit: return FText::FromString(TEXT("Quit to desktop?"));
							case EModal::Unapplied: return FText::FromString(TEXT("Apply your changes?"));
							case EModal::Countdown: return FText::FromString(FString::Printf(TEXT("Keep this display? Reverting in %d"),
								FMath::Max(0, FMath::CeilToInt32(CountdownEnd - FPlatformTime::Seconds()))));
							default: break;
							}
							switch (Page)
							{
							case EPage::GameSetup: return FText::FromString(TEXT("GAME SETUP"));
							case EPage::Graphics: return FText::FromString(TEXT("GRAPHICS"));
							case EPage::Controls: return FText::FromString(TEXT("CONTROLS"));
							case EPage::Credits: return FText::FromString(TEXT("CREDITS"));
							default: return FText::FromString(TEXT("PAUSED"));
							}
						})
					]
					+ SVerticalBox::Slot().FillHeight(1.0f)
					[
						SAssignNew(Scroll, SScrollBox)
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Font(MenuFont("Regular", HintSize))
						.AutoWrapText(true)
						.ColorAndOpacity_Lambda([this]()
						{
							const bool bWarn = Page == EPage::GameSetup && Owner.IsValid() && !Owner->PendingSetup.IsEmpty();
							return FSlateColor(bWarn ? WarningColour : TextColour);
						})
						.Text_Lambda([this]()
						{
							if (Page == EPage::GameSetup && Owner.IsValid() && !Owner->PendingSetup.IsEmpty())
							{
								return FText::FromString(TEXT("Restarts the crash when you resume"));
							}
							return FText::FromString(Rows.IsValidIndex(Selected) ? Rows[Selected].Hint : FString());
						})
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 8.0f, 0.0f, 0.0f)
					[
						SNew(STextBlock)
						.Font(MenuFont("Regular", HintSize))
						.ColorAndOpacity(FLinearColor(0.55f, 0.60f, 0.70f))
						.Text(FText::FromString(TEXT("Up/Down: move   Left/Right: change   Enter/A: select   Esc/B: back   P/Start: close")))
					]
				]
			]
		]
	];

	ShowPage();
}

SVDSPauseMenu::FRow& SVDSPauseMenu::AddAction(const FString& Label, const FString& Hint, TFunction<void()> Activate)
{
	FRow& Row = Rows.AddDefaulted_GetRef();
	Row.Label = Label;
	Row.Hint = Hint;
	Row.Activate = MoveTemp(Activate);
	return Row;
}

SVDSPauseMenu::FRow& SVDSPauseMenu::AddSelector(const FString& Label, const FString& Hint, TFunction<FString()> Value, TFunction<void(int32)> Step)
{
	FRow& Row = Rows.AddDefaulted_GetRef();
	Row.Kind = EKind::Selector;
	Row.Label = Label;
	Row.Hint = Hint;
	Row.Value = MoveTemp(Value);
	Row.Step = MoveTemp(Step);
	return Row;
}

void SVDSPauseMenu::AddText(EKind Kind, const FString& Label, const FString& Value)
{
	FRow& Row = Rows.AddDefaulted_GetRef();
	Row.Kind = Kind;
	Row.Label = Label;
	Row.Value = [Value]() { return Value; };
}

void SVDSPauseMenu::AddInfo(const FString& Label, TFunction<FString()> Value)
{
	FRow& Row = Rows.AddDefaulted_GetRef();
	Row.Kind = EKind::Info;
	Row.Label = Label;
	Row.Value = MoveTemp(Value);
}

void SVDSPauseMenu::ShowPage(int32 SelectRow)
{
	Rows.Reset();
	PressedRow = INDEX_NONE;
	if (Modal != EModal::None) BuildModalRows();
	else if (Page == EPage::GameSetup) BuildSetupRows();
	else if (Page == EPage::Graphics) BuildGraphicsRows();
	else if (Page == EPage::Controls) BuildControlsRows();
	else if (Page == EPage::Credits) BuildCreditsRows();
	else BuildMainRows();

	Scroll->ClearChildren();
	Scroll->ScrollToStart();
	if (Modal == EModal::None && Page == EPage::Credits) AddCreditsLogo();
	for (int32 i = 0; i < Rows.Num(); ++i)
	{
		Scroll->AddSlot().Padding(0.0f, 1.0f)
		[
			MakeRowWidget(i)
		];
	}

	Selected = SelectRow;
	if (!IsSelectable(Selected))
	{
		Selected = Rows.Num() - 1;
		Move(1);
	}
	else
	{
		Scroll->ScrollDescendantIntoView(Rows[Selected].Widget, false);
	}
}

TSharedRef<SWidget> SVDSPauseMenu::MakeRowWidget(int32 Index)
{
	FRow& Row = Rows[Index];
	const EKind Kind = Row.Kind;

	const auto Colour = [this, Index, Kind]()
	{
		if (Kind == EKind::Header) return FSlateColor(TitleColour);
		if (Index == Selected) return FSlateColor(SelectedColour);
		const bool bDisabled = Rows.IsValidIndex(Index) && Rows[Index].Enabled && !Rows[Index].Enabled();
		return FSlateColor(bDisabled ? DisabledColour : TextColour);
	};
	const auto ValueText = [this, Index]()
	{
		return FText::FromString(Rows.IsValidIndex(Index) && Rows[Index].Value ? Rows[Index].Value() : FString());
	};
	const auto Arrow = [&Colour](const TCHAR* Glyph)
	{
		return SNew(SBox).WidthOverride(48.0f).HAlign(HAlign_Center)
			[
				SNew(STextBlock).Font(MenuFont("Bold", RowSize)).ColorAndOpacity_Lambda(Colour).Text(FText::FromString(Glyph))
			];
	};

	TSharedRef<SHorizontalBox> Line = SNew(SHorizontalBox);
	Line->AddSlot().FillWidth(Kind == EKind::Info ? 0.42f : 0.5f).VAlign(VAlign_Center)
	[
		SNew(STextBlock)
		.Font(MenuFont(Kind == EKind::Info ? "Regular" : "Bold", RowSize))
		.ColorAndOpacity_Lambda(Colour)
		.AutoWrapText(true)
		.Text(FText::FromString(Row.Label))
	];
	if (Kind == EKind::Selector)
	{
		TSharedRef<SWidget> Left = Arrow(TEXT("<"));
		TSharedRef<SWidget> Right = Arrow(TEXT(">"));
		Row.LeftArrow = Left;
		Row.RightArrow = Right;
		Line->AddSlot().AutoWidth()[Left];
		Line->AddSlot().FillWidth(0.5f).HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Font(MenuFont("Regular", RowSize)).ColorAndOpacity_Lambda(Colour).Text_Lambda(ValueText)
		];
		Line->AddSlot().AutoWidth()[Right];
	}
	else if (Kind == EKind::Info)
	{
		Line->AddSlot().FillWidth(0.58f).VAlign(VAlign_Center)
		[
			SNew(STextBlock).Font(MenuFont("Regular", RowSize)).ColorAndOpacity_Lambda(Colour).AutoWrapText(true).Text_Lambda(ValueText)
		];
	}

	TSharedRef<SBorder> Widget = SNew(SBorder)
		.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
		.BorderBackgroundColor_Lambda([this, Index]() { return FSlateColor(Index == Selected ? SelectedBack : FLinearColor::Transparent); })
		.Padding(FMargin(14.0f, 5.0f))
		[
			Line
		];
	Row.Widget = Widget;
	return Widget;
}

void SVDSPauseMenu::BuildMainRows()
{
	const bool bStaging = Owner.IsValid() && Owner->bInStagingMode;
	// No arena during replay playback, so there is nothing to restart or set up.
	const bool bHasArena = Owner.IsValid() && Owner->GetArena();

	AddAction(TEXT("Resume"), TEXT(""), [this]() { Close(EVDSMenuExit::Resume); });
	AddAction(bStaging ? TEXT("Restore layout") : TEXT("Restart crash"), TEXT("Puts your staged vehicles and props back"),
		[this]() { Close(EVDSMenuExit::Restart); })
		.Enabled = [bHasArena]() { return bHasArena; };
	AddAction(TEXT("Back to staging"), TEXT("Rebuild the layout and place more"), [this]() { Close(EVDSMenuExit::Staging); })
		.Enabled = [bStaging, bHasArena]() { return bHasArena && !bStaging; };
	AddAction(TEXT("Game setup"), TEXT("Layout, vehicle, weather, traffic and more"), [this]() { OpenPage(EPage::GameSetup); })
		.Enabled = [bHasArena]() { return bHasArena; };
	AddAction(TEXT("Graphics"), TEXT("Display and quality settings"), [this]() { OpenPage(EPage::Graphics); });
	AddAction(TEXT("Controls"), TEXT("Keyboard, mouse and gamepad"), [this]() { OpenPage(EPage::Controls); });
	AddAction(TEXT("Credits"), TEXT("Who made what, and the licences"), [this]() { OpenPage(EPage::Credits); });
	AddAction(TEXT("Quit to desktop"), TEXT(""), [this]() { Ask(EModal::Quit, EAfter::Stay); });
}

int32 SVDSPauseMenu::ShownRoadPeople() const
{
	const int32 Value = Owner.IsValid() && Owner->PendingSetup.RoadPeople.IsSet()
		? Owner->PendingSetup.RoadPeople.GetValue() : CVarInt(TEXT("vds.RoadPeople"), 1);
	return FMath::Clamp(Value, 0, 2);
}

void SVDSPauseMenu::BuildSetupRows()
{
	AVDSSandboxPlayerController* PC = Owner.Get();
	AVDSHighwayArena* Arena = PC ? PC->GetArena() : nullptr;
	if (!Arena)
	{
		AddAction(TEXT("Back"), TEXT(""), [this]() { Back(); });
		return;
	}
	const TWeakObjectPtr<AVDSHighwayArena> WeakArena(Arena);

	// Mode, layout, vehicle and people need a rebuild, so they are held until the menu closes.
	const auto ShownMode = [this]()
	{
		return Owner->PendingSetup.Mode.Get(Owner->GetChallengeMode());
	};
	const auto ShownPreset = [this, WeakArena, ShownMode]()
	{
		return UVDSChallengeSubsystem::GetSupportedPreset(ShownMode(), Owner->PendingSetup.Preset.Get(WeakArena->ActivePreset));
	};
	AddSelector(TEXT("Mode"), TEXT("Changing the mode discards the objects you placed"),
		[ShownMode]() { return FString(UVDSChallengeSubsystem::GetModeName(ShownMode())); },
		[this, ShownMode](int32 Direction)
		{
			const VDS::ChallengeMode Next = static_cast<VDS::ChallengeMode>(Wrap(static_cast<int32>(ShownMode()) + Direction, VDS::ChallengeModeCount));
			Owner->PendingSetup.Mode.Reset();
			if (Next != Owner->GetChallengeMode()) Owner->PendingSetup.Mode = Next;
		});
	AddSelector(TEXT("Crash layout"), TEXT("Changing the layout discards the objects you placed"),
		[ShownPreset]() { return FString(PresetLabel(ShownPreset())); },
		[this, WeakArena, ShownMode, ShownPreset](int32 Direction)
		{
			const TConstArrayView<EVDSCrashPreset> Presets = AVDSSandboxPlayerController::PresetOrder();
			int32 Index = Presets.Find(ShownPreset());
			do
			{
				Index = Wrap(Index + Direction, Presets.Num());
			}
			while (!VDS::ModeSupportsLayout(ShownMode(), Index));
			const EVDSCrashPreset Next = Presets[Index];
			Owner->PendingSetup.Preset.Reset();
			if (Next != WeakArena->ActivePreset) Owner->PendingSetup.Preset = Next;
		});

	// What the mode and layout shown above ask for, and how the player has done at them.
	AddInfo(TEXT("Goal and best score"), [ShownMode, ShownPreset]()
	{
		const int32 Layout = UVDSChallengeSubsystem::GetLayoutIndex(ShownPreset());
		const VDS::ChallengeSpec Spec = VDS::GetChallengeSpec(ShownMode(), Layout);
		if (Spec.Mode == VDS::ChallengeMode::FreePlay) return FString(TEXT("None in free play"));
		const double Best = UVDSChallengeSubsystem::GetBestScore(Spec.Mode, Layout);
		const int32 Medal = VDS::MedalForScore(Spec, Best);
		FString Text = UVDSChallengeSubsystem::GetModeGoal(Spec) + LINE_TERMINATOR;
		Text += Best > 0.0 ? FString::Printf(TEXT("Best: %s (%s)"), *UVDSChallengeSubsystem::GetMoneyText(Best), UVDSChallengeSubsystem::GetMedalName(Medal)) : FString(TEXT("Not scored yet"));
		if (Medal < 4) Text += FString::Printf(TEXT(". %s: %s"), UVDSChallengeSubsystem::GetMedalName(Medal + 1), *UVDSChallengeSubsystem::GetMoneyText(Spec.Medals[Medal]));
		return Text;
	});
	int32 Runs = 0;
	int32 Won[5] = {};
	for (int32 Mode = 0; Mode < VDS::ChallengeModeCount; ++Mode)
	{
		for (int32 Layout = 0; Layout < AVDSSandboxPlayerController::PresetOrder().Num(); ++Layout)
		{
			const VDS::ChallengeMode Each = static_cast<VDS::ChallengeMode>(Mode);
			const VDS::ChallengeSpec Spec = VDS::GetChallengeSpec(Each, Layout);
			if (Each == VDS::ChallengeMode::FreePlay || !VDS::ModeSupportsLayout(Each, Layout)) continue;
			++Runs;
			++Won[VDS::MedalForScore(Spec, UVDSChallengeSubsystem::GetBestScore(Each, Layout))];
		}
	}
	AddText(EKind::Info, TEXT("Your medals"), FString::Printf(TEXT("%d of %d: %d bronze, %d silver, %d gold, %d platinum"),
		Runs - Won[0], Runs, Won[1], Won[2], Won[3], Won[4]));

	// The traffic settings of the layout shown above. Speed applies at once; a new number needs a rebuild.
	const auto ShownTraffic = [WeakArena, ShownPreset]() { return WeakArena->GetLayoutSettings(ShownPreset()); };
	const auto SetTraffic = [this, WeakArena, ShownPreset](const VDS::LayoutSettings& Settings, bool bSaveBoth)
	{
		WeakArena->SetLayoutSettings(ShownPreset(), Settings, true, bSaveBoth);
		Owner->PendingSetup.bRelayout = Owner->bInStagingMode ? WeakArena->NeedsRelayout() : WeakArena->IsVehicleCountPending();
	};
	AddSelector(TEXT("Traffic speed"), TEXT("Speed of this layout's fastest traffic"),
		[ShownTraffic]() { return FString::Printf(TEXT("%.0f km/h"), ShownTraffic().SpeedKmh); },
		[ShownTraffic, SetTraffic](int32 Direction)
		{
			VDS::LayoutSettings Settings = ShownTraffic();
			Settings.SpeedKmh = VDS::StepTrafficSpeed(Settings.SpeedKmh, Direction);
			SetTraffic(Settings, false);
		});
	AddSelector(TEXT("Vehicles"), TEXT("Other vehicles in this layout; takes effect when the crash is rebuilt"),
		[ShownTraffic]() { return FString::Printf(TEXT("%d"), ShownTraffic().Vehicles); },
		[ShownTraffic, SetTraffic, ShownPreset](int32 Direction)
		{
			VDS::LayoutSettings Settings = ShownTraffic();
			Settings.Vehicles = VDS::StepVehicleCount(UVDSChallengeSubsystem::GetLayoutIndex(ShownPreset()), Settings.Vehicles, Direction);
			SetTraffic(Settings, false);
		});
	AddAction(TEXT("Standard traffic"), TEXT("Restores this layout's standard speed and number"), [SetTraffic, ShownPreset]()
	{
		SetTraffic(VDS::GetStandardSettings(UVDSChallengeSubsystem::GetLayoutIndex(ShownPreset())), true);
	});

	const auto ShownHero = [this, WeakArena]()
	{
		return Owner->PendingSetup.HeroChoice.Get(WeakArena->GetHeroChoice());
	};
	AddSelector(TEXT("Your vehicle"), TEXT("The vehicle you drive"),
		[ShownHero]() { return FString(VehicleNames[FMath::Clamp(ShownHero(), 0, 5)]); },
		[this, WeakArena, ShownHero](int32 Direction)
		{
			const int32 Next = Wrap(ShownHero() + Direction, AVDSHighwayArena::GetHeroChoiceCount());
			Owner->PendingSetup.HeroChoice.Reset();
			if (Next != WeakArena->GetHeroChoice()) Owner->PendingSetup.HeroChoice = Next;
		});

	AddSelector(TEXT("Weather"), TEXT("Changes the light and the road grip"),
		[WeakArena]() { return FString(WeatherNames[FMath::Clamp(static_cast<int32>(WeakArena->ActiveWeather), 0, 3)]); },
		[WeakArena](int32 Direction)
		{
			WeakArena->ApplyWeather(static_cast<EVDSWeatherCondition>(Wrap(static_cast<int32>(WeakArena->ActiveWeather) + Direction, 4)));
		});

	AddSelector(TEXT("Time of day"), TEXT(""),
		[WeakArena]() { return FString(VDSColourStyle::TimeName(WeakArena->ActiveTimeOfDay, WeakArena->ActiveWeather)); },
		[WeakArena](int32 Direction)
		{
			WeakArena->ApplyTimeOfDay(static_cast<EVDSTimeOfDay>(Wrap(static_cast<int32>(WeakArena->ActiveTimeOfDay) + Direction, 4)));
		});

	AddSelector(TEXT("Automatic slow motion"), TEXT("Slows time on a heavy impact"),
		[this]() { return FString(Owner->bAutoImpactSlowMo ? TEXT("On") : TEXT("Off")); },
		[this](int32)
		{
			Owner->ToggleAutoSlowMo();
			Owner->SaveGameplayChoices(ShownRoadPeople());
		});

	AddSelector(TEXT("Camera"), TEXT("Used when you drive"),
		[this]() { return FString(CameraNames[FMath::Clamp(static_cast<int32>(Owner->PreferredCamera), 0, 2)]); },
		[this](int32 Direction)
		{
			Owner->SetPreferredCamera(static_cast<EVDSCameraMode>(Wrap(static_cast<int32>(Owner->PreferredCamera) + Direction, 3)));
			Owner->SaveGameplayChoices(ShownRoadPeople());
		});

	AddSelector(TEXT("Gore"), TEXT("Blood and dismemberment"),
		[]() { return FString(CVarInt(TEXT("vds.Gore"), 1) != 0 ? TEXT("On") : TEXT("Off")); },
		[this](int32)
		{
			SetCVarInt(TEXT("vds.Gore"), CVarInt(TEXT("vds.Gore"), 1) != 0 ? 0 : 1);
			Owner->SaveGameplayChoices(ShownRoadPeople());
		});

	AddSelector(TEXT("People near the road"), TEXT("Takes effect when the crash is rebuilt"),
		[this]() { return FString(PeopleNames[ShownRoadPeople()]); },
		[this](int32 Direction)
		{
			const int32 Next = Wrap(ShownRoadPeople() + Direction, 3);
			Owner->PendingSetup.RoadPeople.Reset();
			if (Next != CVarInt(TEXT("vds.RoadPeople"), 1)) Owner->PendingSetup.RoadPeople = Next;
			Owner->SaveGameplayChoices(Next);
		});

	AddAction(TEXT("Apply and restart"), TEXT("Rebuilds the crash and returns to the game"), [this]() { Close(EVDSMenuExit::Resume); })
		.Enabled = [this]() { return Owner.IsValid() && !Owner->PendingSetup.IsEmpty(); };
	AddAction(TEXT("Back"), TEXT(""), [this]() { Back(); });
}

TArray<FIntPoint> SVDSPauseMenu::Resolutions() const
{
	TArray<FIntPoint> List;
	if (Draft.WindowMode == EWindowMode::Fullscreen)
	{
		UKismetSystemLibrary::GetSupportedFullscreenResolutions(List);
	}
	else
	{
		UKismetSystemLibrary::GetConvenientWindowedResolutions(List);
	}
	List.AddUnique(Draft.Resolution);
	List.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X != B.X ? A.X < B.X : A.Y < B.Y; });
	return List;
}

void SVDSPauseMenu::StepPreset(int32 Direction)
{
	Scalability::FQualityLevels& Levels = Draft.Levels;
	int32 Current = Levels.ViewDistanceQuality;
	for (const VDSGraphics::FGroup& Group : VDSGraphics::Groups())
	{
		if (Levels.*Group.Level != Current) Current = INDEX_NONE;
	}
	// From Custom, right starts at Low and left at Epic.
	const int32 Next = Current == INDEX_NONE ? (Direction > 0 ? 0 : 3) : Wrap(FMath::Min(Current, 3) + Direction, 4);
	// Each group on its own: SetFromSingleQualityLevel would also change the resolution scale.
	for (const VDSGraphics::FGroup& Group : VDSGraphics::Groups())
	{
		Levels.*Group.Level = Next;
	}
}

void SVDSPauseMenu::StepWindowMode(int32 Direction)
{
	static const EWindowMode::Type Modes[] = { EWindowMode::Fullscreen, EWindowMode::WindowedFullscreen, EWindowMode::Windowed };
	int32 Index = 0;
	for (int32 i = 0; i < UE_ARRAY_COUNT(Modes); ++i)
	{
		if (Modes[i] == Draft.WindowMode) Index = i;
	}
	Draft.WindowMode = Modes[Wrap(Index + Direction, UE_ARRAY_COUNT(Modes))];

	if (Draft.WindowMode == Applied.WindowMode)
	{
		Draft.Resolution = Applied.Resolution;
	}
	else if (Draft.WindowMode == EWindowMode::Windowed)
	{
		TArray<FIntPoint> Windowed;
		UKismetSystemLibrary::GetConvenientWindowedResolutions(Windowed);
		Draft.Resolution = Windowed.Num() > 0 ? Windowed.Last() : FIntPoint(1280, 720);
	}
	else
	{
		Draft.Resolution = DesktopResolution();
	}
}

void SVDSPauseMenu::BuildGraphicsRows()
{
	AddSelector(TEXT("Overall preset"), TEXT("Sets all the quality rows below"),
		[this]()
		{
			const int32 First = Draft.Levels.ViewDistanceQuality;
			for (const VDSGraphics::FGroup& Group : VDSGraphics::Groups())
			{
				if (Draft.Levels.*Group.Level != First) return FString(TEXT("Custom"));
			}
			return FString(QualityNames[FMath::Clamp(First, 0, 4)]);
		},
		[this](int32 Direction) { StepPreset(Direction); });

	if (VDSGraphics::CanChangeWindow())
	{
		AddSelector(TEXT("Window mode"), TEXT("Reverts by itself unless you keep it"),
			[this]()
			{
				return FString(Draft.WindowMode == EWindowMode::Fullscreen ? TEXT("Fullscreen")
					: Draft.WindowMode == EWindowMode::WindowedFullscreen ? TEXT("Borderless") : TEXT("Windowed"));
			},
			[this](int32 Direction) { StepWindowMode(Direction); });

		AddSelector(TEXT("Resolution"), TEXT("Borderless always uses the desktop resolution"),
			[this]()
			{
				const FIntPoint Size = Draft.WindowMode == EWindowMode::WindowedFullscreen ? DesktopResolution() : Draft.Resolution;
				return FString::Printf(TEXT("%d x %d"), Size.X, Size.Y);
			},
			[this](int32 Direction)
			{
				const TArray<FIntPoint> List = Resolutions();
				Draft.Resolution = List[Wrap(List.Find(Draft.Resolution) + Direction, List.Num())];
			})
			.Enabled = [this]() { return Draft.WindowMode != EWindowMode::WindowedFullscreen; };
	}

	AddSelector(TEXT("Resolution scale"), TEXT("Lower renders fewer pixels and runs faster"),
		[this]() { return Draft.ScreenPercentage <= 0.0f ? FString(TEXT("Auto")) : FString::Printf(TEXT("%.0f%%"), Draft.ScreenPercentage); },
		[this](int32 Direction)
		{
			Draft.ScreenPercentage = StepValue({ 0.0f, 50.0f, 58.0f, 67.0f, 75.0f, 83.0f, 90.0f, 100.0f }, Draft.ScreenPercentage, Direction);
		});

	AddUpscalerRows();

	AddSelector(TEXT("V-Sync"), TEXT("Stops tearing; can add input delay"),
		[this]() { return FString(Draft.bVSync ? TEXT("On") : TEXT("Off")); },
		[this](int32) { Draft.bVSync = !Draft.bVSync; });

	AddSelector(TEXT("Frame limit"), TEXT("Caps the frame rate"),
		[this]() { return Draft.FrameLimit <= 0.0f ? FString(TEXT("Off")) : FString::Printf(TEXT("%.0f FPS"), Draft.FrameLimit); },
		[this](int32 Direction)
		{
			Draft.FrameLimit = StepValue({ 0.0f, 30.0f, 60.0f, 90.0f, 120.0f, 144.0f, 165.0f, 240.0f }, Draft.FrameLimit, Direction);
		});

	for (const VDSGraphics::FGroup& Group : VDSGraphics::Groups())
	{
		if (!Group.Label) continue; // foliage and landscape follow the preset
		const auto Member = Group.Level;
		AddSelector(Group.Label, Group.Hint,
			[this, Member]() { return FString(QualityNames[FMath::Clamp(Draft.Levels.*Member, 0, 4)]); },
			[this, Member](int32 Direction) { Draft.Levels.*Member = Wrap(Draft.Levels.*Member + Direction, 5); });
	}

	if (VDSGraphics::SupportsRayTracing())
	{
		AddSelector(TEXT("Lumen hardware ray tracing"), TEXT("Uses the graphics card's ray tracing for lighting and reflections"),
			[this]() { return FString(Draft.bRayTracing ? TEXT("On") : TEXT("Off")); },
			[this](int32) { Draft.bRayTracing = !Draft.bRayTracing; });
	}

	// The parts of the look that no quality level above controls. These change at once.
	auto SaveLook = []()
	{
		UVDSPlayerSettings* Settings = UVDSPlayerSettings::Get();
		Settings->MotionBlur = CVarFloat(TEXT("vds.MotionBlur"), 0.35f);
		Settings->ColourGrade = CVarFloat(TEXT("vds.ColourGrade"), 1.0f);
		Settings->bPhotographedSky = CVarInt(TEXT("vds.HDRISky"), 1) != 0;
		Settings->bVibrantColours = CVarInt(TEXT("vds.Style"), 1) != 0;
		Settings->CrashStyle = CVarInt(TEXT("vds.CrashStyle"), 0);
		Settings->PuddleMirror = CVarInt(TEXT("vds.PlanarReflections"), 0);
		Settings->bLookChosen = true;
		VDSGraphics::Save();
	};
	auto AddStrength = [this, SaveLook](const TCHAR* Label, const TCHAR* Hint, const TCHAR* CVar, float Low, float Medium, float High)
	{
		AddSelector(Label, Hint,
			[CVar, Low, Medium]()
			{
				const float Strength = CVarFloat(CVar, 0.0f);
				return FString(Strength <= 0.0f ? TEXT("Off") : Strength < 0.5f * (Low + Medium) ? TEXT("Low")
					: Strength <= Medium + 0.01f ? TEXT("Medium") : TEXT("High"));
			},
			[SaveLook, CVar, Low, Medium, High](int32 Direction)
			{
				if (IConsoleVariable* Strength = IConsoleManager::Get().FindConsoleVariable(CVar))
				{
					// In hundredths, as StepValue takes numbers less than a half apart for the same.
					Strength->Set(StepValue({ 0.0f, 100.0f * Low, 100.0f * Medium, 100.0f * High }, Strength->GetFloat() * 100.0f, Direction) / 100.0f, ECVF_SetByConsole);
					SaveLook();
				}
			});
	};
	AddSelector(TEXT("Colours"), TEXT("Vibrant: Heatwave at noon and Afterglow at golden hour. Traffic is repainted at the next restart"),
		[]() { return FString(CVarInt(TEXT("vds.Style"), 1) != 0 ? TEXT("Vibrant") : TEXT("Natural")); },
		[SaveLook](int32)
		{
			SetCVarInt(TEXT("vds.Style"), CVarInt(TEXT("vds.Style"), 1) != 0 ? 0 : 1);
			SaveLook();
		});
	AddSelector(TEXT("Crash effects"), TEXT("Changes at once; how smoke, fire, sparks and impacts are drawn"),
		[]() { return FString(CrashStyleNames[FMath::Clamp(CVarInt(TEXT("vds.CrashStyle"), 0), 0, 3)]); },
		[SaveLook](int32 Direction)
		{
			SetCVarInt(TEXT("vds.CrashStyle"), Wrap(FMath::Clamp(CVarInt(TEXT("vds.CrashStyle"), 0), 0, 3) + Direction, 4));
			SaveLook();
		});
	AddStrength(TEXT("Motion blur"), TEXT("Changes at once; needs Post-processing at Medium or higher"), TEXT("vds.MotionBlur"), 0.2f, 0.35f, 0.6f);
	AddStrength(TEXT("Colour grade"), TEXT("Changes at once; a tint for each time of day and weather"), TEXT("vds.ColourGrade"), 0.35f, 0.7f, 1.0f);
	AddSelector(TEXT("Sky"), TEXT("Changes at once; a computed sky has clouds from Effects at Medium"),
		[]()
		{
			// The photographs aren't in Git, so a build can lack them.
			static const bool bHasPhotographs = FPackageName::DoesPackageExist(TEXT("/Game/Skies/MI_VDS_Sky_Noon"));
			if (!bHasPhotographs) return FString(TEXT("Computed (no photographs in this version)"));
			return FString(CVarInt(TEXT("vds.HDRISky"), 1) != 0 ? TEXT("Photographed") : TEXT("Computed"));
		},
		[SaveLook](int32)
		{
			SetCVarInt(TEXT("vds.HDRISky"), CVarInt(TEXT("vds.HDRISky"), 1) != 0 ? 0 : 1);
			SaveLook();
		});
	AddSelector(TEXT("Puddle mirror"), TEXT("Draws the scene twice in rain, so it is slow; needs Effects at Medium or higher"),
		[]()
		{
			const int32 Level = FMath::Clamp(CVarInt(TEXT("vds.PlanarReflections"), 0), 0, 3);
			return FString(Level == 0 ? TEXT("Off") : QualityNames[Level - 1]);
		},
		[SaveLook](int32 Direction)
		{
			SetCVarInt(TEXT("vds.PlanarReflections"), Wrap(FMath::Clamp(CVarInt(TEXT("vds.PlanarReflections"), 0), 0, 3) + Direction, 4));
			SaveLook();
		});

	AddSelector(TEXT("FPS counter"), TEXT("Shown when you resume; no need to apply"),
		[]() { return FString(UVDSPlayerSettings::Get()->bShowFps ? TEXT("On") : TEXT("Off")); },
		[](int32)
		{
			UVDSPlayerSettings* Settings = UVDSPlayerSettings::Get();
			Settings->bShowFps = !Settings->bShowFps;
			VDSGraphics::Save();
		});

	AddAction(TEXT("Apply"), TEXT("Uses these settings and remembers them"), [this]() { ApplyGraphics(EAfter::Stay); })
		.Enabled = [this]() { return IsGraphicsDirty(); };
	AddAction(TEXT("Cancel"), TEXT("Drops changes not yet applied"), [this]() { Draft = Applied; Finish(EAfter::Back); });
	AddAction(TEXT("Reset to defaults"), TEXT("Goes back to the settings the game was launched with"), [this]() { ResetGraphics(); });
	AddAction(TEXT("Back"), TEXT(""), [this]() { Back(); });
}

void SVDSPauseMenu::AddUpscalerRows()
{
	const VDSDLSS::FStatus& Status = VDSDLSS::GetStatus();
	if (Status.bDLSSPlugin)
	{
		AddSelector(TEXT("DLSS"), TEXT("Same as F8. Changes at once; no need to apply"),
			[]() { return VDSDLSS::GetStatus().DLSSLine.Replace(TEXT("DLSS: "), TEXT("")).Replace(TEXT(" [F8]"), TEXT("")); },
			[](int32) { VDSDLSS::ToggleDLSS(); });
		AddText(EKind::Info, TEXT("Frame generation"));
		Rows.Last().Value = []() { return VDSDLSS::GetStatus().FrameGenLine.Replace(TEXT("FG: "), TEXT("")); };
	}
	else
	{
		AddText(EKind::Info, TEXT("DLSS"), TEXT("Not in this version"));
	}
	if (Status.bNeuralPlugin)
	{
		// The plugin's own checks decide whether it runs: this only asks, as F10 does.
		AddSelector(TEXT("Neural rendering"), TEXT("Same as F10. Off unless you ask for it"),
			[]() { return VDSDLSS::GetStatus().NeuralLine.Replace(TEXT("NR: "), TEXT("")).Replace(TEXT(" [F10]"), TEXT("")); },
			[](int32) { VDSDLSS::ToggleNeuralRendering(); });
	}
}

void SVDSPauseMenu::AddCreditsLogo()
{
	if (!VDSDLSS::GetStatus().bDLSSPlugin) return;
	if (!LogoBrush)
	{
		// A loose file that only Build-DLSS.ps1 stages; it is not in Git.
		const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("NVIDIA/nvidia_logo.png"));
		if (!FPaths::FileExists(File)) return;
		LogoBrush = MakeShared<FSlateDynamicImageBrush>(FName(*File), FVector2D(298.0, 167.5));
	}
	// Half the file's 596 x 335, so the proportions are exact.
	Scroll->AddSlot().HAlign(HAlign_Center).Padding(0.0f, 0.0f, 0.0f, 10.0f)
	[
		SNew(SBox).WidthOverride(298.0f).HeightOverride(167.5f)
		[
			SNew(SImage).Image(LogoBrush.Get())
		]
	];
}

void SVDSPauseMenu::BuildCreditsRows()
{
	const VDSDLSS::FStatus& Status = VDSDLSS::GetStatus();
	if (Status.bDLSSPlugin)
	{
		AddText(EKind::Header, TEXT("NVIDIA"));
		AddText(EKind::Info, TEXT("DLSS / NGX SDK and Streamline"), TEXT("(c) NVIDIA Corporation. All rights reserved."));
		AddText(EKind::Info, TEXT("Trademarks"),
			TEXT("NVIDIA, GeForce, RTX, DLSS, NGX and Reflex are trademarks and/or registered trademarks of NVIDIA Corporation. This is not an NVIDIA product and NVIDIA does not endorse it."));
	}
	AddText(EKind::Header, TEXT("Game"));
	AddText(EKind::Info, TEXT("Pileup Lab"), TEXT("(c) 2026 Hector Fitch"));
	AddText(EKind::Info, TEXT("Sound effects"),
		TEXT("Made for this game, partly from Freesound recordings (CC0) by squareal, magnuswaker, SamsterBirdies, felix.blume, unfa, mgamabile, RutgerMuller, BehanSean, audible-edge, romanholtwick, SamuelGremaud and flood-mix"));
	AddText(EKind::Info, TEXT("Smoke and fire pictures"), TEXT("Unity Labs Paris, VFX image sequences (CC0)"));
	AddText(EKind::Header, TEXT("Epic Games and Fab"));
	AddText(EKind::Info, TEXT("Unreal Engine"),
		TEXT("Pileup Lab uses Unreal(R) Engine. Unreal(R) is a trademark or registered trademark of Epic Games, Inc. in the United States of America and elsewhere. Unreal(R) Engine, Copyright 1998 - 2026, Epic Games, Inc. All rights reserved."));
	AddText(EKind::Info, TEXT("City Sample Vehicles, Buildings and Crowd"), TEXT("Epic Games, Fab UE-Only licence"));
	AddText(EKind::Info, TEXT("Anim Starter Pack, Substrate Materials"), TEXT("From Fab, used under Fab's licence"));
	AddText(EKind::Header, TEXT("Other licences"));
	AddText(EKind::Info, TEXT("Poly Haven textures"), TEXT("CC0 1.0 (public domain)"));
	if (Status.bNeuralPlugin)
	{
		AddText(EKind::Info, TEXT("DLSS5ForUE5 (parts, modified)"), TEXT("Copyright (c) 2026 Praveen Kumar. MIT licence."));
	}
	if (Status.bDLSSPlugin)
	{
		AddText(EKind::Info, TEXT("Full licence texts"), TEXT("In the Licences folder next to the game"));
	}
	AddAction(TEXT("Back"), TEXT(""), [this]() { Back(); });
}

void SVDSPauseMenu::BuildControlsRows()
{
	// The real bindings. A null action is a section heading.
	static const TCHAR* const Controls[][2] = {
		{ TEXT("Driving"), nullptr },
		{ TEXT("W A S D / arrows"), TEXT("Accelerate, brake and steer") },
		{ TEXT("Left Shift"), TEXT("Nitro") },
		{ TEXT("Space"), TEXT("Handbrake") },
		{ TEXT("Mouse"), TEXT("Look around") },
		{ TEXT("C"), TEXT("Change camera") },
		{ TEXT("V"), TEXT("Spectator camera") },
		{ TEXT("N"), TEXT("Runaway convoy wave") },
		{ TEXT("T"), TEXT("Slow motion") },
		{ TEXT("K"), TEXT("Automatic slow motion on or off") },
		{ TEXT("R"), TEXT("Reset the crash, or retry the run") },
		{ TEXT("B"), TEXT("Blast, or fresh car in Rush Hour") },
		{ TEXT("Setup"), nullptr },
		{ TEXT("Enter / F1 / Tab"), TEXT("Switch between staging and driving") },
		{ TEXT("M"), TEXT("Next game mode") },
		{ TEXT("G"), TEXT("Next crash layout") },
		{ TEXT("H"), TEXT("Next vehicle for you") },
		{ TEXT("E"), TEXT("Next weather") },
		{ TEXT("L"), TEXT("Next time of day") },
		{ TEXT("[ and ]"), TEXT("Traffic speed") },
		{ TEXT(", and ."), TEXT("Fewer or more vehicles (staging)") },
		{ TEXT("Staging and spectator"), nullptr },
		{ TEXT("W A S D, mouse"), TEXT("Fly and look") },
		{ TEXT("Space / Left Ctrl"), TEXT("Up / down") },
		{ TEXT("Left Shift"), TEXT("Fly fast") },
		{ TEXT("1 to 8"), TEXT("Choose what to place (staging)") },
		{ TEXT("Left / right mouse"), TEXT("Place / delete (staging)") },
		{ TEXT("Wheel, Q, Z"), TEXT("Rotate (staging)") },
		{ TEXT("Files and menu"), nullptr },
		{ TEXT("F5 / F9"), TEXT("Save (staging) / load the scene") },
		{ TEXT("F6 / F7"), TEXT("Record / play a replay") },
		{ TEXT("Esc / P"), TEXT("Pause menu") },
		{ TEXT("Gamepad"), nullptr },
		{ TEXT("Right / left trigger"), TEXT("Accelerate / brake") },
		{ TEXT("Left stick"), TEXT("Steer; press for nitro") },
		{ TEXT("A"), TEXT("Handbrake") },
		{ TEXT("B"), TEXT("Spectator camera") },
		{ TEXT("X"), TEXT("Blast, or fresh car in Rush Hour") },
		{ TEXT("Y"), TEXT("Change camera") },
		{ TEXT("View / Back"), TEXT("Switch between staging and driving") },
		{ TEXT("Start / Menu"), TEXT("Pause menu") },
	};
	for (const auto& Line : Controls)
	{
		if (Line[1]) AddText(EKind::Info, Line[0], Line[1]);
		else AddText(EKind::Header, Line[0]);
	}
	AddAction(TEXT("Back"), TEXT(""), [this]() { Back(); });
}

void SVDSPauseMenu::BuildModalRows()
{
	switch (Modal)
	{
	case EModal::Quit:
		AddAction(TEXT("No, keep playing"), TEXT(""), [this]() { Back(); });
		AddAction(TEXT("Yes, quit"), TEXT(""), [this]() { Close(EVDSMenuExit::Quit); });
		break;
	case EModal::Unapplied:
		AddAction(TEXT("Apply"), TEXT(""), [this]() { Modal = EModal::None; ApplyGraphics(After); });
		AddAction(TEXT("Discard"), TEXT(""), [this]() { Modal = EModal::None; Draft = Applied; Finish(After); });
		AddAction(TEXT("Stay on this page"), TEXT(""), [this]() { Back(); });
		break;
	case EModal::Countdown:
		AddAction(TEXT("Keep"), TEXT(""), [this]() { EndCountdown(true); });
		AddAction(TEXT("Revert"), TEXT(""), [this]() { EndCountdown(false); });
		break;
	default:
		break;
	}
}

bool SVDSPauseMenu::IsSelectable(int32 Index) const
{
	return Rows.IsValidIndex(Index) && Rows[Index].Kind != EKind::Header && (!Rows[Index].Enabled || Rows[Index].Enabled());
}

void SVDSPauseMenu::Move(int32 Direction)
{
	int32 Index = Selected;
	for (int32 Tries = 0; Tries < Rows.Num(); ++Tries)
	{
		Index = Wrap(Index + Direction, Rows.Num());
		if (IsSelectable(Index))
		{
			Selected = Index;
			// At the top, show the heading above the first row too.
			if (Index <= 1) Scroll->ScrollToStart();
			else Scroll->ScrollDescendantIntoView(Rows[Index].Widget, false);
			return;
		}
	}
}

// Rows are rebuilt by some of these calls, so each runs from a copy of the function.
void SVDSPauseMenu::StepSelected(int32 Direction)
{
	if (IsSelectable(Selected) && Rows[Selected].Step)
	{
		const TFunction<void(int32)> Step = Rows[Selected].Step;
		Step(Direction);
	}
}

void SVDSPauseMenu::ActivateSelected()
{
	if (!IsSelectable(Selected)) return;
	if (Rows[Selected].Activate)
	{
		const TFunction<void()> Activate = Rows[Selected].Activate;
		Activate();
	}
	else
	{
		StepSelected(1);
	}
}

void SVDSPauseMenu::OpenPage(EPage NewPage)
{
	Page = NewPage;
	if (Page == EPage::Graphics)
	{
		Applied = VDSGraphics::Read();
		Draft = Applied;
	}
	ShowPage();
}

void SVDSPauseMenu::Ask(EModal NewModal, EAfter NewAfter)
{
	Modal = NewModal;
	After = NewAfter;
	ShowPage(); // selects the first row: "No" or "Apply"
}

void SVDSPauseMenu::Finish(EAfter Next)
{
	if (Next == EAfter::Close)
	{
		Close(EVDSMenuExit::Resume);
		return;
	}
	if (Next == EAfter::Back)
	{
		// Land on the Main page entry we came from.
		const int32 Row = Page == EPage::GameSetup ? 3 : Page == EPage::Graphics ? 4 : Page == EPage::Controls ? 5 : 6;
		Page = EPage::Main;
		ShowPage(Row);
		return;
	}
	ShowPage(Selected);
}

void SVDSPauseMenu::Back()
{
	if (Modal == EModal::Countdown)
	{
		EndCountdown(false);
	}
	else if (Modal != EModal::None)
	{
		Modal = EModal::None;
		ShowPage();
	}
	else if (Page == EPage::Main)
	{
		Close(EVDSMenuExit::Resume);
	}
	else if (Page == EPage::Graphics && IsGraphicsDirty())
	{
		Ask(EModal::Unapplied, EAfter::Back);
	}
	else
	{
		Finish(EAfter::Back);
	}
}

void SVDSPauseMenu::RequestClose()
{
	if (Modal == EModal::Countdown)
	{
		EndCountdown(false);
	}
	else if (Page == EPage::Graphics && IsGraphicsDirty())
	{
		Ask(EModal::Unapplied, EAfter::Close);
	}
	else
	{
		Close(EVDSMenuExit::Resume);
	}
}

void SVDSPauseMenu::Close(EVDSMenuExit Action)
{
	if (AVDSSandboxPlayerController* PC = Owner.Get())
	{
		PC->ClosePauseMenu(Action); // removes this widget
	}
}

void SVDSPauseMenu::SyncWindow()
{
	const VDSGraphics::FState Live = VDSGraphics::Read();
	const bool bEdited = Draft.WindowMode != Applied.WindowMode || Draft.Resolution != Applied.Resolution;
	Applied.WindowMode = Live.WindowMode;
	Applied.Resolution = Live.Resolution;
	if (!bEdited)
	{
		Draft.WindowMode = Live.WindowMode;
		Draft.Resolution = Live.Resolution;
	}
}

void SVDSPauseMenu::ApplyGraphics(EAfter Next)
{
	SyncWindow();
	RevertResolution = Applied.Resolution;
	RevertWindowMode = Applied.WindowMode;
	const bool bNeedsConfirm = VDSGraphics::Apply(Draft);
	Applied = Draft;
	if (bNeedsConfirm) StartCountdown(Next);
	else Finish(Next);
}

void SVDSPauseMenu::ResetGraphics()
{
	SyncWindow();
	RevertResolution = Applied.Resolution;
	RevertWindowMode = Applied.WindowMode;
	const bool bNeedsConfirm = VDSGraphics::ResetToDefaults(Applied);
	Draft = Applied;
	if (bNeedsConfirm) StartCountdown(EAfter::Stay);
	else Finish(EAfter::Stay);
}

void SVDSPauseMenu::StartCountdown(EAfter Next)
{
	Modal = EModal::Countdown;
	After = Next;
	CountdownEnd = FPlatformTime::Seconds() + ConfirmSeconds; // real time: the game is paused
	ShowPage(1); // Revert
}

void SVDSPauseMenu::EndCountdown(bool bKeep)
{
	Modal = EModal::None;
	if (bKeep)
	{
		VDSGraphics::KeepDisplay();
		Finish(After);
		return;
	}
	VDSGraphics::RevertDisplay();
	Applied.Resolution = RevertResolution;
	Applied.WindowMode = RevertWindowMode;
	Draft = Applied;
	ShowPage(); // stay here: a timed-out player should not be dropped back into the game
}

void SVDSPauseMenu::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

	// Alt-tab and window changes can leave focus elsewhere.
	FSlateApplication& Slate = FSlateApplication::Get();
	if (Slate.IsActive() && !HasAnyUserFocus().IsSet())
	{
		Slate.SetAllUserFocus(SharedThis(this));
	}
	// The player can drag the window border while the page is open.
	if (Page == EPage::Graphics && Modal == EModal::None)
	{
		SyncWindow();
	}
	if (Modal == EModal::Countdown && FPlatformTime::Seconds() >= CountdownEnd)
	{
		EndCountdown(false);
	}
}

FReply SVDSPauseMenu::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	// Leave Alt+F4 and Alt+Enter to the engine.
	if (Event.IsAltDown() && (Key == EKeys::F4 || Key == EKeys::Enter))
	{
		return FReply::Unhandled();
	}

	if (Key == EKeys::Up || Key == EKeys::W || Key == EKeys::Gamepad_DPad_Up || Key == EKeys::Gamepad_LeftStick_Up)
	{
		Move(-1);
	}
	else if (Key == EKeys::Down || Key == EKeys::S || Key == EKeys::Gamepad_DPad_Down || Key == EKeys::Gamepad_LeftStick_Down)
	{
		Move(1);
	}
	else if (Key == EKeys::Left || Key == EKeys::A || Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_LeftStick_Left)
	{
		StepSelected(-1);
	}
	else if (Key == EKeys::Right || Key == EKeys::D || Key == EKeys::Gamepad_DPad_Right || Key == EKeys::Gamepad_LeftStick_Right)
	{
		StepSelected(1);
	}
	else if (Event.IsRepeat())
	{
		// The press that opened the menu keeps repeating into it.
	}
	else if (Key == EKeys::Enter || Key == EKeys::SpaceBar || Key == EKeys::Gamepad_FaceButton_Bottom)
	{
		ActivateSelected();
	}
	else if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right)
	{
		Back();
	}
	else if (Key == EKeys::P || Key == EKeys::Gamepad_Special_Right)
	{
		RequestClose();
	}
	// Everything is handled: an unhandled key would bubble to the game viewport.
	return FReply::Handled();
}

bool SVDSPauseMenu::HitRow(const FPointerEvent& Event, int32& OutRow, EPart& OutPart) const
{
	const auto Position = Event.GetScreenSpacePosition();
	// Rows scrolled out of view still have geometry.
	if (!Scroll->GetTickSpaceGeometry().IsUnderLocation(Position)) return false;

	for (int32 i = 0; i < Rows.Num(); ++i)
	{
		const FRow& Row = Rows[i];
		if (!Row.Widget || !Row.Widget->GetTickSpaceGeometry().IsUnderLocation(Position)) continue;
		OutRow = i;
		OutPart = EPart::Body;
		if (Row.LeftArrow && Row.LeftArrow->GetTickSpaceGeometry().IsUnderLocation(Position)) OutPart = EPart::Left;
		if (Row.RightArrow && Row.RightArrow->GetTickSpaceGeometry().IsUnderLocation(Position)) OutPart = EPart::Right;
		return true;
	}
	return false;
}

FReply SVDSPauseMenu::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& Event)
{
	PressedRow = INDEX_NONE;
	int32 Row = INDEX_NONE;
	EPart Part = EPart::Body;
	if (Event.GetEffectingButton() == EKeys::LeftMouseButton && HitRow(Event, Row, Part))
	{
		PressedRow = Row;
		PressedPart = Part;
	}
	return FReply::Handled();
}

FReply SVDSPauseMenu::OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& Event)
{
	// Slate sends this instead of the second press of a quick pair.
	return OnMouseButtonDown(MyGeometry, Event);
}

FReply SVDSPauseMenu::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& Event)
{
	// Act on release, so the click never reaches vehicle placement.
	int32 Row = INDEX_NONE;
	EPart Part = EPart::Body;
	const bool bSame = Event.GetEffectingButton() == EKeys::LeftMouseButton
		&& HitRow(Event, Row, Part) && Row == PressedRow && Part == PressedPart;
	PressedRow = INDEX_NONE;
	if (bSame && IsSelectable(Row))
	{
		Selected = Row;
		if (Part == EPart::Left) StepSelected(-1);
		else if (Part == EPart::Right) StepSelected(1);
		else if (Rows[Row].Activate) ActivateSelected();
	}
	return FReply::Handled();
}

FReply SVDSPauseMenu::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& Event)
{
	int32 Row = INDEX_NONE;
	EPart Part = EPart::Body;
	// Only a moving mouse selects, so a resting cursor does not fight the keys.
	if (!Event.GetCursorDelta().IsZero() && HitRow(Event, Row, Part) && IsSelectable(Row))
	{
		Selected = Row;
	}
	return FReply::Handled();
}
