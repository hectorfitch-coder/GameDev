// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#include "VDSDriveHud.h"
#include "VDSChallengeSubsystem.h"
#include "VDSDestructibleVehicle.h"
#include "VDSDLSSStatus.h"
#include "VDSHighwayArena.h"
#include "VDSInjurySubsystem.h"
#include "VDSMenuStyle.h"
#include "VDSPlayerSettings.h"
#include "VDSSandboxGameMode.h"
#include "VDSSandboxPlayerController.h"
#include "VDSScoringSubsystem.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Rendering/SlateRenderTransform.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScaleBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

// Named, so as not to meet another file's helpers when the two are compiled together.
namespace VDSDriveHudParts
{
	using VDSMenuStyle::EFace;

	TSharedRef<SWidget> Words(TSharedPtr<STextBlock>& Out, EFace Face, float Pixels, const FLinearColor& Colour, const TCHAR* Fixed = TEXT(""))
	{
		return SAssignNew(Out, STextBlock)
			.Font(VDSMenuStyle::Font(Face, Pixels))
			.ColorAndOpacity(Colour)
			.Text(FText::FromString(Fixed));
	}

	/** A slanted plate with upright content. */
	TSharedRef<SWidget> Plate(const FLinearColor& Colour, const TSharedRef<SWidget>& Content, const FMargin& Pad = FMargin(16.0f, 3.0f))
	{
		return VDSMenuStyle::Slant(
			SNew(SBorder)
			.BorderImage(VDSMenuStyle::Plain())
			.BorderBackgroundColor(Colour)
			.HAlign(HAlign_Fill)
			.VAlign(VAlign_Center)
			.Padding(Pad)
			[
				VDSMenuStyle::Slant(Content, true)
			]);
	}

	void Show(const TSharedPtr<SWidget>& Widget, bool bShow)
	{
		const EVisibility Wanted = bShow ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
		if (Widget->GetVisibility() != Wanted) Widget->SetVisibility(Wanted);
	}

	void Say(const TSharedPtr<STextBlock>& Block, const FString& Text)
	{
		Block->SetText(FText::FromString(Text));
	}

	/** True when Value is not what was kept, which it then becomes. */
	bool Changed(int64& Kept, int64 Value)
	{
		if (Kept == Value) return false;
		Kept = Value;
		return true;
	}

	/** Shrinks a bar towards its left end; one with nothing in it is hidden. */
	void Fill(const TSharedPtr<SWidget>& Bar, float& Kept, float Amount)
	{
		if (FMath::IsNearlyEqual(Kept, Amount, 0.002f)) return;
		Kept = Amount;
		Show(Bar, Amount > 0.0f);
		using namespace UE::Math;
		Bar->SetRenderTransform(FSlateRenderTransform(TScale2<float>(Amount, 1.0f), FVector2f::ZeroVector));
	}

	TSharedRef<SWidget> MakeBar(TSharedPtr<SWidget>& OutFill, const FLinearColor& Back, const FLinearColor& Front)
	{
		OutFill = VDSMenuStyle::Box(Front);
		OutFill->SetRenderTransformPivot(FVector2D(0.0, 0.5));
		return SNew(SBox).HeightOverride(12.0f)
			[
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					VDSMenuStyle::Box(Back)
				]
				+ SOverlay::Slot()
				[
					OutFill.ToSharedRef()
				]
			];
	}
}

void SVDSDriveHud::Construct(const FArguments&)
{
	using namespace VDSDriveHudParts;
	SetVisibility(EVisibility::HitTestInvisible);

	const TSharedRef<SWidget> Layers =
		SNew(SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top)
		[
			MakeGantry()
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(FMargin(0.0f, 120.0f, 0.0f, 0.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				SAssignNew(GoalPanel, SBox)
				[
					Plate(VDSMenuStyle::Ink, Words(GoalText, EFace::Bold, 20.0f, VDSMenuStyle::White))
				]
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))
			[
				SAssignNew(BeatPanel, SBox)
				[
					Plate(VDSMenuStyle::Ink, Words(BeatText, EFace::ExtraBold, 22.0f, VDSMenuStyle::Amber))
				]
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(FMargin(0.0f, 6.0f, 0.0f, 0.0f))
			[
				SAssignNew(HintPanel, SBox)
				[
					Plate(VDSMenuStyle::Ink, Words(HintText, EFace::Bold, 20.0f, VDSMenuStyle::Yellow))
				]
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(0.0f, 164.0f, 0.0f, 0.0f))
		[
			MakeBanner()
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(FMargin(0.0f, 132.0f, 30.0f, 0.0f))
		[
			MakeChain()
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(FMargin(0.0f, 268.0f, 30.0f, 0.0f))
		[
			MakeFeed()
		]
		// In the corner, clear of the player's car.
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(FMargin(0.0f, 0.0f, 30.0f, 30.0f))
		[
			MakePrompt()
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(FMargin(34.0f, 0.0f, 0.0f, 30.0f))
		[
			MakeCar()
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(FMargin(0.0f, 0.0f, 0.0f, 30.0f))
		[
			SAssignNew(ToastPanel, SBox)
			[
				Plate(VDSMenuStyle::Ink, Words(ToastText, EFace::Bold, 20.0f, VDSMenuStyle::White))
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(FMargin(0.0f, 0.0f, 30.0f, 102.0f))
		[
			SAssignNew(FpsPanel, SBox)
			[
				Plate(VDSMenuStyle::Ink, Words(FpsText, EFace::Bold, 20.0f, VDSMenuStyle::White))
			]
		]
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(16.0f, 16.0f, 0.0f, 0.0f))
		[
			SAssignNew(DetailPanel, SBorder)
			.BorderImage(VDSMenuStyle::Plain())
			.BorderBackgroundColor(VDSMenuStyle::Ink)
			.Padding(FMargin(10.0f, 6.0f))
			[
				SAssignNew(DetailText, STextBlock)
				.Font(VDSMenuStyle::Font(EFace::SemiBold, 16.0f))
				.ColorAndOpacity(VDSMenuStyle::Muted)
				.WrapTextAt(380.0f)
			]
		];

	ChildSlot
	[
		SNew(SScaleBox)
		.Stretch(EStretch::ScaleToFit)
		[
			SAssignNew(Page, SBox)
			.WidthOverride(static_cast<float>(VDSMenuStyle::PageSize.X))
			.HeightOverride(static_cast<float>(VDSMenuStyle::PageSize.Y))
			[
				Layers
			]
		]
	];
	// The banner comes and goes past the page's edges.
	Page->SetClipping(EWidgetClipping::ClipToBounds);

	const TSharedPtr<SWidget> Hidden[] = { Page, Gantry, GoalPanel, BeatPanel, BannerPanel, ChainPanel, PromptPanel,
		CarPanel, PropertyPanel, ToastPanel, HintPanel, FpsPanel, DetailPanel };
	for (const TSharedPtr<SWidget>& Widget : Hidden) Show(Widget, false);
	for (const FRow& Row : Rows) Show(Row.Panel, false);
}

TSharedRef<SWidget> SVDSDriveHud::MakeGantry()
{
	using namespace VDSDriveHudParts;
	const TSharedRef<SHorizontalBox> BarLine = SNew(SHorizontalBox);
	for (int32 i = 0; i < BarCount; ++i)
	{
		BarLine->AddSlot().FillWidth(1.0f).Padding(FMargin(i == 0 ? 0.0f : 5.0f, 0.0f, 0.0f, 0.0f))
		[
			MakeBar(BarFills[i], VDSMenuStyle::Line, VDSMenuStyle::Yellow)
		];
	}
	Bars = BarLine;

	return SAssignNew(Gantry, SBox).WidthOverride(400.0f).HeightOverride(112.0f)
		[
			SNew(SOverlay)
			+ SOverlay::Slot()
			[
				VDSMenuStyle::Box(VDSMenuStyle::Ink)
			]
			+ SOverlay::Slot().VAlign(VAlign_Bottom)
			[
				SNew(SBox).HeightOverride(4.0f)
				[
					VDSMenuStyle::Box(VDSMenuStyle::Yellow)
				]
			]
			+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(14.0f, 6.0f, 0.0f, 0.0f))
			[
				Words(JobText, EFace::Bold, 18.0f, VDSMenuStyle::White)
			]
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(FMargin(0.0f, 6.0f, 14.0f, 0.0f))
			[
				Words(WaitText, EFace::Bold, 18.0f, VDSMenuStyle::White)
			]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(FMargin(0.0f, 24.0f, 0.0f, 0.0f))
			[
				Words(ScoreText, EFace::ExtraBold, 58.0f, VDSMenuStyle::Amber)
			]
			+ SOverlay::Slot().VAlign(VAlign_Bottom).Padding(FMargin(14.0f, 0.0f, 14.0f, 7.0f))
			[
				BarLine
			]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
			[
				Words(NoMedalText, EFace::Bold, 17.0f, VDSMenuStyle::Muted, TEXT("No medals: custom traffic"))
			]
		];
}

TSharedRef<SWidget> SVDSDriveHud::MakeBanner()
{
	using namespace VDSDriveHudParts;
	return SAssignNew(BannerPanel, SBox).WidthOverride(700.0f).HeightOverride(78.0f)
		[
			VDSMenuStyle::Slant(
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					VDSMenuStyle::Box(VDSMenuStyle::Yellow)
				]
				+ SOverlay::Slot().HAlign(HAlign_Left)
				[
					SNew(SBox).WidthOverride(90.0f)
					[
						VDSMenuStyle::Stripes()
					]
				]
				+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Center).Padding(FMargin(120.0f, 0.0f, 0.0f, 0.0f))
				[
					VDSMenuStyle::Slant(Words(BannerText, EFace::ExtraBoldItalic, 60.0f, VDSMenuStyle::Ink), true)
				])
		];
}

TSharedRef<SWidget> SVDSDriveHud::MakeChain()
{
	using namespace VDSDriveHudParts;
	TSharedPtr<STextBlock> Title;
	TSharedPtr<STextBlock> Note;
	return SAssignNew(ChainPanel, SBox).WidthOverride(226.0f).HeightOverride(118.0f)
		[
			VDSMenuStyle::Slant(
				SNew(SOverlay)
				+ SOverlay::Slot()
				[
					VDSMenuStyle::Box(VDSMenuStyle::Yellow)
				]
				+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(FMargin(18.0f, 8.0f, 0.0f, 0.0f))
				[
					VDSMenuStyle::Slant(Words(Title, EFace::ExtraBold, 23.0f, VDSMenuStyle::Ink, TEXT("CHAIN")), true)
				]
				+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(FMargin(0.0f, 0.0f, 18.0f, 0.0f))
				[
					VDSMenuStyle::Slant(Words(ChainText, EFace::ExtraBoldItalic, 84.0f, VDSMenuStyle::Ink), true)
				]
				+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(FMargin(14.0f, 0.0f, 0.0f, 16.0f))
				[
					VDSMenuStyle::Slant(Words(Note, EFace::Bold, 17.0f, VDSMenuStyle::Ink, TEXT("Still scoring")), true)
				]
				+ SOverlay::Slot().VAlign(VAlign_Bottom)
				[
					MakeBar(ChainBar, VDSMenuStyle::Ink, VDSMenuStyle::Red)
				])
		];
}

TSharedRef<SWidget> SVDSDriveHud::MakeFeed()
{
	using namespace VDSDriveHudParts;
	const TSharedRef<SVerticalBox> List = SNew(SVerticalBox);
	for (FRow& Row : Rows)
	{
		List->AddSlot().AutoHeight().HAlign(HAlign_Right).Padding(FMargin(0.0f, 0.0f, 0.0f, 4.0f))
		[
			SAssignNew(Row.Panel, SBorder)
			.BorderImage(VDSMenuStyle::Plain())
			.BorderBackgroundColor(VDSMenuStyle::Ink)
			.Padding(FMargin(12.0f, 2.0f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()
				[
					Words(Row.Label, EFace::Bold, 20.0f, VDSMenuStyle::White)
				]
				+ SHorizontalBox::Slot().AutoWidth().Padding(FMargin(7.0f, 0.0f, 0.0f, 0.0f))
				[
					Words(Row.Money, EFace::ExtraBold, 20.0f, VDSMenuStyle::Amber)
				]
			]
		];
	}
	return List;
}

TSharedRef<SWidget> SVDSDriveHud::MakePrompt()
{
	using namespace VDSDriveHudParts;
	return SAssignNew(PromptPanel, SBox).MinDesiredWidth(280.0f).HeightOverride(62.0f)
		[
			Plate(VDSMenuStyle::Red,
				SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(FMargin(0.0f, 0.0f, 12.0f, 0.0f))
					[
						SNew(SBorder)
						.BorderImage(VDSMenuStyle::Plain())
						.BorderBackgroundColor(VDSMenuStyle::Ink)
						.Padding(FMargin(10.0f, 1.0f))
						[
							Words(KeyText, EFace::Bold, 24.0f, VDSMenuStyle::White)
						]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						Words(PromptText, EFace::ExtraBoldItalic, 36.0f, VDSMenuStyle::White)
					]
				])
		];
}

TSharedRef<SWidget> SVDSDriveHud::MakeCar()
{
	using namespace VDSDriveHudParts;
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(FMargin(0.0f, 0.0f, 0.0f, 6.0f))
		[
			SAssignNew(PropertyPanel, SBox)
			[
				Plate(VDSMenuStyle::Ink, Words(PropertyText, EFace::Bold, 20.0f, VDSMenuStyle::Amber))
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SAssignNew(CarPanel, SBox).WidthOverride(250.0f).HeightOverride(62.0f)
			[
				Plate(VDSMenuStyle::Ink,
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						Words(SpeedText, EFace::ExtraBold, 44.0f, VDSMenuStyle::White)
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(FMargin(6.0f, 0.0f, 0.0f, 10.0f))
					[
						SNew(STextBlock)
						.Font(VDSMenuStyle::Font(EFace::SemiBold, 20.0f))
						.ColorAndOpacity(VDSMenuStyle::White)
						.Text(FText::FromString(TEXT("km/h")))
					]
					+ SHorizontalBox::Slot().FillWidth(1.0f).HAlign(HAlign_Right).VAlign(VAlign_Center)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
						[
							Words(DamageText, EFace::Bold, 17.0f, VDSMenuStyle::White)
						]
						+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right)
						[
							Words(EngineText, EFace::Bold, 17.0f, VDSMenuStyle::White)
						]
					])
			]
		];
}

void SVDSDriveHud::Update(const AVDSSandboxPlayerController* PC, UWorld* World, bool bShow, float DeltaSeconds)
{
	using namespace VDSDriveHudParts;
	Show(Page, bShow && World);
	if (!bShow || !World) return;

	const AVDSSandboxGameMode* GM = Cast<AVDSSandboxGameMode>(World->GetAuthGameMode());
	const AVDSHighwayArena* Arena = GM ? GM->GetArena() : nullptr;
	const UVDSChallengeSubsystem* Challenge = World->GetSubsystem<UVDSChallengeSubsystem>();
	const bool bMode = Challenge && Challenge->IsModeActive();
	const bool bRun = bMode && Challenge->GetRun().GetState() != VDS::ChallengeState::Idle;

	UpdateRun(bRun ? Challenge : nullptr, Arena, DeltaSeconds);
	UpdateBanner();
	UpdateFeed();
	AVDSDestructibleVehicle* Car = Arena ? Arena->GetPlayerVehicle() : nullptr;
	// A car at rest on its side or roof stays there: 1.5 s, so that one still rolling isn't meant.
	const bool bTipped = Car && Car->GetActorUpVector().Z < 0.5 && Car->GetSpeedKmh() < 5.0f;
	TippedFor = bTipped ? TippedFor + DeltaSeconds : 0.0f;
	UpdatePrompt(PC, bRun ? Challenge : nullptr);
	UpdateCar(Car);
	UpdateExtras(PC, World, Arena, !bMode, DeltaSeconds);
}

void SVDSDriveHud::UpdateRun(const UVDSChallengeSubsystem* Challenge, const AVDSHighwayArena* Arena, float DeltaSeconds)
{
	using namespace VDSDriveHudParts;
	Show(Gantry, Challenge != nullptr);
	if (!Challenge)
	{
		Feed.Reset();
		ShownScore = 0.0;
		Show(GoalPanel, false);
		Show(BeatPanel, false);
		Show(ChainPanel, false);
		return;
	}

	const VDS::ChallengeRun& Run = Challenge->GetRun();
	const VDS::ChallengeSpec& Spec = Run.GetSpec();
	const VDS::ChallengeState State = Run.GetState();

	VDS::DriveSample Sample;
	Sample.Elapsed = Run.GetElapsed();
	Sample.Score = Run.GetScore();
	Sample.BlastBonus = Run.GetBlastBonus();
	Sample.TargetBonus = Run.GetTargetBonus();
	// Only a run at standard settings can beat a code.
	Sample.ToBeat = Challenge->IsStandardSettings() ? Challenge->GetTotalToBeat(Challenge->GetMode(), Spec.Layout) : 0.0;
	Sample.Wrecks = Run.GetWrecks();
	Sample.BlastsHeld = Run.GetBlastsHeld();
	Sample.bTimeUp = Run.IsFinalSettle() || (State == VDS::ChallengeState::Finished && Run.GetEndReason() == VDS::ChallengeEnd::TimeUp);
	Sample.bChain = Spec.ChainSeconds > 0.0f && Run.IsRunning() && Run.IsInvolved() && Run.IsChainLive();
	Feed.Update(Sample, DeltaSeconds);

	// The job's name.
	const EVDSCrashPreset Preset = Arena ? Arena->ActivePreset : EVDSCrashPreset::JunctionTBone;
	if (Changed(JobKey, static_cast<int64>(Challenge->GetMode()) * 100 + static_cast<int64>(Preset)))
	{
		const FString Road = StaticEnum<EVDSCrashPreset>()->GetDisplayNameTextByValue(static_cast<int64>(Preset)).ToString();
		Say(JobText, (FString(UVDSChallengeSubsystem::GetModeName(Challenge->GetMode())) + TEXT(", ") + Road).ToUpper());
	}
	// The goal, and what the marked vehicle is worth, if there is one.
	const bool bMarked = Run.GetTarget() != 0 && Spec.TargetBonus > 0.0;
	if (Changed(GoalKey, JobKey * 2 + (bMarked ? 1 : 0)))
	{
		FString Goal = UVDSChallengeSubsystem::GetModeGoal(Spec);
		if (bMarked) Goal += TEXT("  |  Marked vehicle: +") + UVDSChallengeSubsystem::GetMoneyText(Spec.TargetBonus);
		Say(GoalText, Goal);
	}

	// The time, or what is being waited for.
	int32 Kind = 0;
	int32 Value = 0;
	if (State == VDS::ChallengeState::Finished) Kind = 1;
	else if (Run.IsFinalSettle()) Kind = 2;
	else if (Spec.DriveSeconds > 0.0f) { Kind = 3; Value = FMath::CeilToInt32(Run.GetTimeLeft()); }
	else if (State == VDS::ChallengeState::Ready) { Kind = 4; Value = FMath::CeilToInt32(Run.GetTimeLeft()); }
	else if (Run.GetEscapeCountdown() > 0.0f) { Kind = 5; Value = FMath::CeilToInt32(Run.GetEscapeCountdown()); }
	else if (Spec.EscapesAllowed > 0) { Kind = 6; Value = Spec.EscapesAllowed - Run.GetEscapes(); }
	if (Changed(WaitKey, static_cast<int64>(Kind) * 100000 + Value))
	{
		switch (Kind)
		{
		case 1: Say(WaitText, TEXT("Finished")); break;
		case 2: Say(WaitText, TEXT("Time up")); break;
		case 3: Say(WaitText, FString::Printf(TEXT("%d s left"), Value)); break;
		case 4: Say(WaitText, FString::Printf(TEXT("Crash within %d s"), Value)); break;
		case 5: Say(WaitText, FString::Printf(TEXT("Escapes count in %d s"), Value)); break;
		case 6: Say(WaitText, FString::Printf(TEXT("Escapes left: %d"), Value)); break;
		default: Say(WaitText, TEXT("Crashing")); break;
		}
	}

	ShownScore = VDS::CountTowards(ShownScore, Sample.Score, DeltaSeconds);
	if (Changed(ScoreKey, static_cast<int64>(ShownScore + 0.5))) Say(ScoreText, UVDSChallengeSubsystem::GetMoneyText(ShownScore));

	const bool bStandard = Challenge->IsStandardSettings();
	Show(Bars, bStandard);
	Show(NoMedalText, !bStandard);
	for (int32 i = 0; i < BarCount; ++i) Fill(BarFills[i], BarShown[i], VDS::MedalBarFill(Spec.Medals, i, ShownScore));

	Show(GoalPanel, State == VDS::ChallengeState::Ready && Sample.Wrecks == 0);
	Show(BeatPanel, Sample.ToBeat > 0.0);
	if (Sample.ToBeat > 0.0 && Changed(BeatKey, Feed.IsBeaten() ? -1 : static_cast<int64>(Sample.ToBeat + 0.5)))
	{
		Say(BeatText, Feed.IsBeaten() ? FString(TEXT("Beaten")) : TEXT("To beat ") + UVDSChallengeSubsystem::GetMoneyText(Sample.ToBeat));
	}

	Show(ChainPanel, Sample.bChain);
	if (Sample.bChain)
	{
		if (Changed(ChainKey, Feed.GetChainWrecks())) Say(ChainText, FString::FromInt(Feed.GetChainWrecks()));
		// The last settle is not timed by the chain.
		Fill(ChainBar, ChainShown, Run.IsFinalSettle() ? 1.0f : FMath::Clamp(Run.GetChainLeft() / Spec.ChainSeconds, 0.0f, 1.0f));
	}
}

void SVDSDriveHud::UpdateBanner()
{
	using namespace VDSDriveHudParts;
	const VDS::DriveBanner Banner = Feed.GetBanner();
	Show(BannerPanel, Banner != VDS::DriveBanner::None);
	if (Banner == VDS::DriveBanner::None) return;

	if (Changed(BannerKey, static_cast<int64>(Banner)))
	{
		const TCHAR* Text = TEXT("");
		switch (Banner)
		{
		case VDS::DriveBanner::FirstCrash: Text = TEXT("FIRST CRASH!"); break;
		case VDS::DriveBanner::BlastEarned: Text = TEXT("BLAST EARNED"); break;
		case VDS::DriveBanner::Marked: Text = TEXT("MARKED VEHICLE"); break;
		case VDS::DriveBanner::Beaten: Text = TEXT("TOTAL BEATEN"); break;
		case VDS::DriveBanner::TimeUp: Text = TEXT("TIME UP"); break;
		default: break;
		}
		Say(BannerText, Text);
	}
	// In quickly, held, then away.
	constexpr float InSeconds = 0.2f;
	constexpr float OutAt = 1.1f;
	constexpr float Rest = -40.0f;
	const float Age = Feed.GetBannerAge();
	float X = Rest;
	if (Age < InSeconds) X = FMath::Lerp(-760.0f, Rest, 1.0f - FMath::Square(1.0f - Age / InSeconds));
	else if (Age > OutAt) X = FMath::Lerp(Rest, 1340.0f, FMath::Square((Age - OutAt) / (VDS::DriveFeed::BannerSeconds - OutAt)));
	BannerPanel->SetRenderTransform(FSlateRenderTransform(FVector2D(X, 0.0)));
}

void SVDSDriveHud::UpdateFeed()
{
	using namespace VDSDriveHudParts;
	for (int32 i = 0; i < RowCount; ++i)
	{
		FRow& Row = Rows[i];
		const bool bLine = i < Feed.GetLineCount();
		Show(Row.Panel, bLine);
		if (!bLine) continue;

		const VDS::FeedLine& Line = Feed.GetLine(i);
		if (Row.Serial != Line.Serial)
		{
			Row.Serial = Line.Serial;
			switch (Line.Kind)
			{
			case VDS::FeedKind::BlastBonus: Say(Row.Label, TEXT("Blast bonus")); break;
			case VDS::FeedKind::Marked: Say(Row.Label, TEXT("Marked vehicle wrecked")); break;
			default: Say(Row.Label, Line.Count == 1 ? FString(TEXT("Vehicle wrecked")) : FString::Printf(TEXT("%d vehicles wrecked"), Line.Count)); break;
			}
			Say(Row.Money, UVDSChallengeSubsystem::GetMoneyText(Line.Money));
		}
		// Older lines are fainter, and each fades as it goes.
		const float Opacity = (1.0f - 0.15f * i) * FMath::Clamp((VDS::DriveFeed::LineSeconds - Line.Age) / 0.4f, 0.0f, 1.0f);
		if (!FMath::IsNearlyEqual(Row.Opacity, Opacity, 0.01f))
		{
			Row.Opacity = Opacity;
			Row.Panel->SetRenderOpacity(Opacity);
		}
		const float Slide = 60.0f * (1.0f - FMath::Min(Line.Age / 0.15f, 1.0f));
		if (Row.Slide != Slide)
		{
			Row.Slide = Slide;
			Row.Panel->SetRenderTransform(FSlateRenderTransform(FVector2D(Slide, 0.0)));
		}
	}
}

void SVDSDriveHud::UpdatePrompt(const AVDSSandboxPlayerController* PC, const UVDSChallengeSubsystem* Challenge)
{
	using namespace VDSDriveHudParts;
	// Which of the two is in use, going by what is held now.
	if (PC)
	{
		const bool bPad = FMath::Abs(PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftX)) > 0.3f
			|| PC->GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis) > 0.3f
			|| PC->GetInputAnalogKeyState(EKeys::Gamepad_LeftTriggerAxis) > 0.3f
			|| PC->IsInputKeyDown(EKeys::Gamepad_FaceButton_Left) || PC->IsInputKeyDown(EKeys::Gamepad_FaceButton_Bottom);
		const bool bKeys = PC->IsInputKeyDown(EKeys::W) || PC->IsInputKeyDown(EKeys::A) || PC->IsInputKeyDown(EKeys::S)
			|| PC->IsInputKeyDown(EKeys::D) || PC->IsInputKeyDown(EKeys::Up) || PC->IsInputKeyDown(EKeys::Down)
			|| PC->IsInputKeyDown(EKeys::Left) || PC->IsInputKeyDown(EKeys::Right) || PC->IsInputKeyDown(EKeys::B)
			|| PC->IsInputKeyDown(EKeys::SpaceBar);
		if (bPad) Device = 2;
		else if (bKeys) Device = 1;
	}

	int32 Prompt = 0; // 1 blast, 2 fresh car
	int32 Hint = 0;   // 1 spectator, 2 nothing scores, 3 car on its side in a run, 4 the same in Free Drive
	if (PC && PC->bInSpectatorMode) Hint = 1;
	if (Challenge)
	{
		const VDS::ChallengeRun& Run = Challenge->GetRun();
		const VDS::ChallengeSpec& Spec = Run.GetSpec();
		if (Run.IsRunning() && !Run.IsFinalSettle())
		{
			if (Spec.MaxBlastsPerRun != 0 && Run.GetBlastsHeld() > 0) Prompt = 1;
			else if (Run.CanTakeFreshCar()) Prompt = 2;
			// Said beside the prompt too: a blast or a fresh car is there to start the scoring again.
			if (Hint == 0 && Spec.ChainSeconds > 0.0f && (Run.IsInvolved() || Prompt != 0) && !Run.IsChainLive()) Hint = 2;
			// Rush Hour has its fresh car for this.
			if (Hint == 0 && Spec.ChainSeconds <= 0.0f && TippedFor >= 1.5f) Hint = 3;
		}
	}
	else if (Hint == 0 && TippedFor >= 1.5f) Hint = 4;

	Show(PromptPanel, Prompt != 0);
	if (Prompt != 0)
	{
		if (Changed(DeviceKey, Device)) Say(KeyText, Device == 2 ? TEXT("X") : Device == 1 ? TEXT("B") : TEXT("B / X"));
		if (Changed(PromptKey, Prompt)) Say(PromptText, Prompt == 1 ? TEXT("BLAST READY") : TEXT("FRESH CAR"));
	}
	Show(HintPanel, Hint != 0);
	if (Hint != 0 && Changed(HintKey, Hint * 10 + Device))
	{
		const TCHAR* const KeyLines[] = { TEXT("Looking around  |  Esc: menu, then Back to the car"), TEXT("Not scoring: hit another vehicle"),
			TEXT("Car stuck, but other crashes still count  |  R: drive again"), TEXT("Car stuck  |  R: drive again") };
		const TCHAR* const PadLines[] = { TEXT("Looking around  |  Start: menu, then Back to the car"), KeyLines[1],
			TEXT("Car stuck, but other crashes still count  |  Start: menu, to drive again"), TEXT("Car stuck  |  Start: menu, to drive again") };
		Say(HintText, (Device == 2 ? PadLines : KeyLines)[Hint - 1]);
	}
}

void SVDSDriveHud::UpdateCar(AVDSDestructibleVehicle* Car)
{
	using namespace VDSDriveHudParts;
	Show(CarPanel, Car != nullptr);
	if (!Car) return;

	const int32 Speed = FMath::RoundToInt32(Car->GetSpeedKmh());
	if (Changed(SpeedKey, Speed)) Say(SpeedText, FString::FromInt(Speed));
	const int32 Damage = FMath::RoundToInt32(Car->GetDamagePercent());
	if (Changed(DamageKey, Damage)) Say(DamageText, FString::Printf(TEXT("Damage %d%%"), Damage));

	const int32 Engine = Car->bEngineOnFire ? 4 : Car->EngineHealth <= 0.12f ? 3 : Car->EngineHealth < 0.35f ? 2 : Car->EngineHealth < 0.65f ? 1 : 0;
	if (Changed(EngineKey, Engine))
	{
		static const TCHAR* const Names[] = { TEXT("Engine OK"), TEXT("Engine steaming"), TEXT("Engine smoking"), TEXT("Engine stalled"), TEXT("Engine on fire") };
		Say(EngineText, Names[Engine]);
		EngineText->SetColorAndOpacity(FSlateColor(Engine == 0 ? VDSMenuStyle::Muted : Engine < 3 ? VDSMenuStyle::Amber : VDSMenuStyle::Red));
	}
}

void SVDSDriveHud::UpdateExtras(const AVDSSandboxPlayerController* PC, UWorld* World, const AVDSHighwayArena* Arena, bool bFreeDrive, float DeltaSeconds)
{
	using namespace VDSDriveHudParts;
	const bool bToast = PC && !PC->StatusToast.IsEmpty();
	Show(ToastPanel, bToast);
	if (bToast && !PC->StatusToast.Equals(ShownToast, ESearchCase::CaseSensitive))
	{
		ShownToast = PC->StatusToast;
		Say(ToastText, ShownToast);
	}

	const bool bFps = UVDSPlayerSettings::Get()->bShowFps;
	Show(FpsPanel, bFps);
	Show(DetailPanel, bFps);
	Show(PropertyPanel, bFreeDrive && Arena); // a replay has none, and no damage tally
	if (bFps)
	{
		FpsSeconds += DeltaSeconds;
		++FpsFrames;
		// Over half a second; the first frame shows at once.
		if (FpsSeconds >= 0.5f || FpsKey < 0)
		{
			const int32 Fps = FMath::RoundToInt32(FpsFrames / FMath::Max(FpsSeconds, 0.001f));
			if (Changed(FpsKey, Fps)) Say(FpsText, FString::Printf(TEXT("%d FPS"), Fps));
			FpsSeconds = 0.0f;
			FpsFrames = 0;
		}
	}

	// What follows is read a few times a second only.
	SlowWait -= DeltaSeconds;
	if (SlowWait > 0.0f) return;
	SlowWait = 0.25f;

	if (bFreeDrive)
	{
		if (const UVDSScoringSubsystem* Scoring = World->GetSubsystem<UVDSScoringSubsystem>())
		{
			const double Pounds = Scoring->GetDamageTelemetry().TotalPropertyDamage;
			if (Changed(PropertyKey, static_cast<int64>(Pounds + 0.5)))
			{
				Say(PropertyText, TEXT("Property damage ") + UVDSChallengeSubsystem::GetMoneyText(Pounds));
			}
		}
	}
	if (bFps)
	{
		FString Details = GetDetails(PC, World, Arena);
		if (!Details.Equals(ShownDetails, ESearchCase::CaseSensitive))
		{
			ShownDetails = MoveTemp(Details);
			Say(DetailText, ShownDetails);
		}
	}
}

FString SVDSDriveHud::GetDetails(const AVDSSandboxPlayerController* PC, UWorld* World, const AVDSHighwayArena* Arena) const
{
	TArray<FString> Lines;
	if (Arena)
	{
		Lines.Add(FString::Printf(TEXT("Vehicles: %d | Props: %d | Friction %.2f | Time %.2fx"), Arena->ActiveVehicleCount,
			Arena->ActivePropCount, Arena->ActiveRoadFriction, UGameplayStatics::GetGlobalTimeDilation(World)));
		if (const AVDSDestructibleVehicle* Car = Arena->GetPlayerVehicle())
		{
			if (Car->bHasBlownTyre) Lines.Add(TEXT("Tyre blown"));
			if (Car->bFluidLeaking) Lines.Add(TEXT("Oil leak"));
			if (Car->bHasBentAxle) Lines.Add(TEXT("Axle bent"));
		}
	}
	if (PC)
	{
		const TCHAR* SlowMo = PC->IsSlowMoAlways() ? TEXT("always") : PC->bAutoImpactSlowMo ? TEXT("on impact") : TEXT("off");
		Lines.Add(FString::Printf(TEXT("Slow motion: %s"), SlowMo));
	}
	if (const UVDSScoringSubsystem* Scoring = World->GetSubsystem<UVDSScoringSubsystem>())
	{
		const FVDSDamageTelemetry T = Scoring->GetDamageTelemetry();
		Lines.Add(FString::Printf(TEXT("Vehicles hit: %d | Parts: %d | Glass: %d | Combo: x%d"),
			T.VehiclesDamaged, T.DetachedParts, T.ShatteredGlassPanes, T.CurrentCombo));
	}
	// Shown only in the DLSS build: the normal build has no plugin to report on.
	const VDSDLSS::FStatus& DLSS = VDSDLSS::GetStatus();
	if (DLSS.bDLSSPlugin)
	{
		Lines.Add(DLSS.DLSSLine);
		Lines.Add(DLSS.FrameGenLine);
	}
	if (DLSS.bNeuralPlugin) Lines.Add(DLSS.NeuralLine);
	if (const UVDSInjurySubsystem* Injury = World->GetSubsystem<UVDSInjurySubsystem>())
	{
		const FVDSInjurySummary& Report = Injury->GetSummary();
		if (Report.HasAny())
		{
			Lines.Add(FString::Printf(TEXT("Hurt %d | Unconscious %d | Dead %d | Limbs %d"), Report.Hurt, Report.Unconscious, Report.Dead, Report.LimbsLost));
			Lines.Add(Report.LastPersonLine);
			Lines.Append(Report.LastInjuries);
			Lines.Add(Report.DriverLine);
		}
	}
	return FString::Join(Lines, TEXT("\n"));
}
