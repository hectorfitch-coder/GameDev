// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#include "VDSGameMenu.h"
#include "VDSChallengeSubsystem.h"
#include "VDSDestructibleVehicle.h"
#include "VDSHighwayArena.h"
#include "VDSMenuStyle.h"
#include "VDSPauseMenu.h"
#include "VDSPlayerSettings.h"
#include "VDSSandboxPlayerController.h"
#include "Core/JobRules.h"
#include "Core/TrafficLayout.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "InputCoreTypes.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SConstraintCanvas.h"
#include "Widgets/Layout/SScaleBox.h"
#include "ShaderPipelineCache.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include <string>
#include <vector>

// The music and the menu sounds come with another branch, and are silent until it is merged.
#include "VDSCrashFXSubsystem.h"
#if __has_include("VDSMusicSubsystem.h")
#include "VDSMusicSubsystem.h"
#define VDS_HAS_MUSIC 1
#else
#define VDS_HAS_MUSIC 0
#endif

namespace VDSMenuAudio
{
	void PlayMenuSound(const AActor* Context, const TCHAR* Name)
	{
#if VDS_HAS_MUSIC
		UWorld* World = Context ? Context->GetWorld() : nullptr;
		UVDSCrashFXSubsystem* Sounds = World ? World->GetSubsystem<UVDSCrashFXSubsystem>() : nullptr;
		if (!Sounds) return;
		const FStringView Wanted(Name);
		Sounds->PlayUICue(Wanted == TEXTVIEW("select") ? EVDSUICue::MenuSelect
			: Wanted == TEXTVIEW("back") ? EVDSUICue::MenuBack
			: Wanted == TEXTVIEW("tick") ? EVDSUICue::ScoreTick
			: Wanted == TEXTVIEW("medal") ? EVDSUICue::MedalLand
			: Wanted == TEXTVIEW("aim") ? EVDSUICue::AimWon : EVDSUICue::MenuMove);
#endif
	}

	void SetMusicState(const AActor* Context, VDS::MusicState State)
	{
		UWorld* World = Context ? Context->GetWorld() : nullptr;
		if (!World) return;
		// The music belongs to the world, so a new one has to be told again.
		static TWeakObjectPtr<UWorld> ToldWorld;
		static VDS::MusicState Told = VDS::MusicState::Menu;
		if (ToldWorld.Get() == World && Told == State) return;
		ToldWorld = World;
		Told = State;
		UE_LOG(LogTemp, Display, TEXT("[VDSMenu] Music: %s"), State == VDS::MusicState::Menu ? TEXT("menu")
			: State == VDS::MusicState::Driving ? TEXT("driving") : TEXT("results"));
#if VDS_HAS_MUSIC
		if (UVDSMusicSubsystem* Music = World->GetSubsystem<UVDSMusicSubsystem>())
		{
			Music->SetScreen(State == VDS::MusicState::Menu ? EVDSMusicScreen::Menu
				: State == VDS::MusicState::Driving ? EVDSMusicScreen::Driving : EVDSMusicScreen::Results);
		}
#endif
	}
}

// Named, as a unity build joins the unnamed namespaces of several files.
namespace VDSGameMenuParts
{
	namespace Style = VDSMenuStyle;

	const TCHAR* const Roads[] = { TEXT("Junction T-Bone"), TEXT("Slip-road merge"), TEXT("Highway pile-up"), TEXT("Rush-hour gridlock"),
		TEXT("Head-on contraflow"), TEXT("Mega convoy and ramps"), TEXT("Stress pile-up") };
	const TCHAR* const ShortRoads[] = { TEXT("T-Bone"), TEXT("Slip road"), TEXT("Highway"), TEXT("Gridlock"), TEXT("Head-on"), TEXT("Convoy"), TEXT("Stress") };
	const TCHAR* const Heroes[] = { TEXT("Car"), TEXT("SUV"), TEXT("Van"), TEXT("Bus"), TEXT("Lorry"), TEXT("Breakable SUV") };
	const TCHAR* const Weathers[] = { TEXT("Clear"), TEXT("Overcast"), TEXT("Rain"), TEXT("Fog") };
	const TCHAR* const Times[] = { TEXT("Noon"), TEXT("Golden"), TEXT("Dusk"), TEXT("Midnight") };
	const TCHAR* const Amounts[] = { TEXT("Quiet"), TEXT("Standard"), TEXT("Busy"), TEXT("Packed") };
	const TCHAR* const Speeds[] = { TEXT("Slow"), TEXT("Standard"), TEXT("Fast") };
	const TCHAR* const Cameras[] = { TEXT("Driver's seat"), TEXT("Behind"), TEXT("Orbit") };
	const TCHAR* const SlowNames[] = { TEXT("Off"), TEXT("On impact"), TEXT("Always") };
	const TCHAR* const SlowBig[] = { TEXT("1.0"), TEXT("AUTO"), TEXT("0.5") };
	const TCHAR* const Pieces[] = { TEXT("Car"), TEXT("SUV"), TEXT("Van"), TEXT("Bus"), TEXT("Lorry"), TEXT("Ramp"), TEXT("Blockade"), TEXT("Drums") };
	const TCHAR* const Alphabet = TEXT("0123456789ABCDEFGHJKMNPQRSTVWXYZ");
	constexpr int32 CodeLetters = 8;
	constexpr float PageFootY = 676.0f;
	constexpr float TrayY = 526.0f;
	constexpr float SlideSeconds = 0.3f;
	constexpr float CountSeconds = 1.2f;

	FLinearColor Faded(const FLinearColor& Colour, bool bOn)
	{
		return FLinearColor(Colour.R, Colour.G, Colour.B, bOn ? Colour.A : Colour.A * 0.32f);
	}

	FString Money(double Pounds)
	{
		return UVDSChallengeSubsystem::GetMoneyText(Pounds);
	}

	VDS::ChallengeSpec SpecOfJob(int32 Job)
	{
		const VDS::Job& Found = VDS::GetJob(Job);
		return VDS::GetChallengeSpec(Found.Mode, Found.Layout);
	}

	double BestOfJob(int32 Job)
	{
		return UVDSChallengeSubsystem::GetBestScore(VDS::GetJob(Job).Mode, VDS::GetJob(Job).Layout);
	}

	int32 AimsOfJob(int32 Job)
	{
		return UVDSChallengeSubsystem::GetSavedAims(VDS::GetJob(Job).Mode, VDS::GetJob(Job).Layout);
	}

	FString NextMedalText(int32 Job)
	{
		const VDS::ChallengeSpec Spec = SpecOfJob(Job);
		const int32 Medal = VDS::MedalForScore(Spec, BestOfJob(Job));
		if (Medal >= 4) return TEXT("Platinum held");
		return FString::Printf(TEXT("%s at %s"), UVDSChallengeSubsystem::GetMedalName(Medal + 1), *Money(Spec.Medals[Medal]));
	}

	/** The job with the cheapest point to win, passing over Skip. */
	int32 NextOpenJob(int32 Skip)
	{
		int Medals[VDS::JobCount];
		int Aims[VDS::JobCount];
		for (int32 i = 0; i < VDS::JobCount; ++i)
		{
			Medals[i] = VDS::MedalForScore(SpecOfJob(i), BestOfJob(i));
			Aims[i] = AimsOfJob(i);
		}
		return VDS::NextJobToWin(Medals, Aims, Skip);
	}

	int32 RoadPeople()
	{
		const IConsoleVariable* People = IConsoleManager::Get().FindConsoleVariable(TEXT("vds.RoadPeople"));
		return People ? FMath::Clamp(People->GetInt(), 0, 2) : 1;
	}

	FString CodeWithDash(const FString& Code)
	{
		return Code.Len() > 4 ? Code.Left(4) + TEXT("-") + Code.Mid(4) : Code;
	}

	VDS::CodeRead ReadTyped(const FString& Code)
	{
		return VDS::ReadCode(TCHAR_TO_ANSI(*Code));
	}
}

void SVDSGameMenu::Construct(const FArguments& InArgs)
{
	Owner = InArgs._Owner;
	for (TSharedPtr<SConstraintCanvas>& Layer : Layers)
	{
		SAssignNew(Layer, SConstraintCanvas);
	}
	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			// Catches the mouse over the whole window.
			SAssignNew(Backdrop, SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("NoBorder"))
			.Padding(0.0f)
		]
		+ SOverlay::Slot()
		[
			SNew(SScaleBox)
			.Stretch(EStretch::ScaleToFit)
			.Visibility(EVisibility::HitTestInvisible)
			[
				SNew(SBox)
				.WidthOverride(static_cast<float>(VDSMenuStyle::PageSize.X))
				.HeightOverride(static_cast<float>(VDSMenuStyle::PageSize.Y))
				[
					SNew(SOverlay)
					+ SOverlay::Slot()[Layers[0].ToSharedRef()]
					+ SOverlay::Slot()[Layers[1].ToSharedRef()]
					+ SOverlay::Slot()[Layers[2].ToSharedRef()]
					+ SOverlay::Slot()[Layers[3].ToSharedRef()]
					+ SOverlay::Slot()[Layers[4].ToSharedRef()]
				]
			]
		]
	];
}

void SVDSGameMenu::ShowScreen()
{
	AVDSSandboxPlayerController* PC = Owner.Get();
	if (!PC) return;
	const VDS::MenuScreen Screen = PC->Flow.GetScreen();
	if (!Shown.IsSet() || Shown.GetValue() != Screen)
	{
		Shown = Screen;
		ScreenAge = 0.0f;
		SlideAge = UVDSPlayerSettings::Get()->bCalmMenus ? VDSGameMenuParts::SlideSeconds : 0.0f;
		if (Screen == VDS::MenuScreen::Results && !bCounted)
		{
			// Once for each run: the widget goes when driving starts, and coming back from another screen doesn't count again.
			bCounted = true;
			CountAge = UVDSPlayerSettings::Get()->bCalmMenus ? VDSGameMenuParts::CountSeconds : 0.0f;
		}
		bQuitArmed = false;
		for (bool& bKey : bHeld) bKey = false;
		DragLook = FVector2f::ZeroVector;
		if (Screen == VDS::MenuScreen::EnterCode) Code.Reset();
		if (Screen == VDS::MenuScreen::Build) PointerAt = FVector2f(640.0f, 300.0f);
	}
	Rebuild();
}

void SVDSGameMenu::Rebuild()
{
	using namespace VDSGameMenuParts;
	AVDSSandboxPlayerController* PC = Owner.Get();
	if (!PC) return;
	const VDS::MenuScreen Screen = PC->Flow.GetScreen();

	Tiles.Reset();
	Pointer.Reset();
	DefaultKey.Reset();
	Focus = INDEX_NONE;
	Pressed = INDEX_NONE;
	NextZ = 0;
	Into = ELayer::Still;
	for (const TSharedPtr<SConstraintCanvas>& Layer : Layers)
	{
		Layer->ClearChildren();
	}

	if (Screen == VDS::MenuScreen::Title)
	{
		Backdrop->SetContent(
			SNew(SScaleBox).Stretch(EStretch::ScaleToFill).Visibility(EVisibility::HitTestInvisible)
			[
				SNew(SImage).Image(Style::Picture(TEXT("Backdrops/Title")))
			]);
		Backdrop->SetBorderImage(Style::Plain());
		Backdrop->SetBorderBackgroundColor(Style::Board);
	}
	else
	{
		// Build, Pause and Results are over the 3D view.
		const bool bOverView = Screen == VDS::MenuScreen::Build || Screen == VDS::MenuScreen::Pause || Screen == VDS::MenuScreen::Results;
		Backdrop->SetContent(SNullWidget::NullWidget);
		Backdrop->SetBorderImage(bOverView ? FCoreStyle::Get().GetBrush("NoBorder") : Style::Plain());
		Backdrop->SetBorderBackgroundColor(Style::Board);
	}

	switch (Screen)
	{
	case VDS::MenuScreen::FirstStart: BuildFirstStart(); break;
	case VDS::MenuScreen::Title: BuildTitle(); break;
	case VDS::MenuScreen::Jobs: BuildJobs(); break;
	case VDS::MenuScreen::Setup: BuildSetup(); break;
	case VDS::MenuScreen::Build: BuildTray(); break;
	case VDS::MenuScreen::Results: BuildResults(); break;
	case VDS::MenuScreen::Pause: BuildPause(); break;
	case VDS::MenuScreen::Options: BuildOptions(); break;
	case VDS::MenuScreen::EnterCode: BuildEnterCode(); break;
	default: break;
	}
	BuildFooter();

	// The tile last focused here, else the screen's own first choice, else the first that can be.
	const FString& Last = PC->MenuFocus[static_cast<int32>(Screen)];
	const auto Find = [this](const FString& Key)
	{
		return Tiles.IndexOfByPredicate([&Key](const FTile& Each) { return Each.Key == Key && Each.Area.bEnabled; });
	};
	Focus = Find(Last);
	if (Focus == INDEX_NONE) Focus = Find(DefaultKey);
	if (Focus == INDEX_NONE) Focus = Tiles.IndexOfByPredicate([](const FTile& Each) { return Each.Area.bEnabled; });
}

// --- Helpers ---

void SVDSGameMenu::Put(float X, float Y, float W, float H, const TSharedRef<SWidget>& Widget)
{
	Layers[static_cast<int32>(Into)]->AddSlot()
		.Offset(FMargin(X, Y, W, H))
		.Alignment(FVector2D(0.0, 0.0))
		.ZOrder(static_cast<float>(NextZ++))
		[
			Widget
		];
}

void SVDSGameMenu::Fill(float X, float Y, float W, float H, const FLinearColor& Colour)
{
	Put(X, Y, W, H, VDSMenuStyle::Box(Colour));
}

void SVDSGameMenu::Write(float X, float Y, float W, float H, const FString& Text, float Pixels, const FLinearColor& Colour, int32 Justify, bool bBold)
{
	Put(X, Y, W, H,
		SNew(STextBlock)
		.Font(VDSMenuStyle::Font(bBold ? VDSMenuStyle::EFace::Bold : VDSMenuStyle::EFace::SemiBold, Pixels))
		.ColorAndOpacity(Colour)
		.Justification(Justify == 1 ? ETextJustify::Center : Justify == 2 ? ETextJustify::Right : ETextJustify::Left)
		.AutoWrapText(true)
		.Text(FText::FromString(Text)));
}

void SVDSGameMenu::WriteLive(float X, float Y, float W, float H, TFunction<FString()> Text, float Pixels, const FLinearColor& Colour, int32 Justify)
{
	Put(X, Y, W, H,
		SNew(STextBlock)
		.Font(VDSMenuStyle::Font(VDSMenuStyle::EFace::Bold, Pixels))
		.ColorAndOpacity(Colour)
		.Justification(Justify == 1 ? ETextJustify::Center : Justify == 2 ? ETextJustify::Right : ETextJustify::Left)
		.Text_Lambda([Text]() { return FText::FromString(Text()); }));
}

void SVDSGameMenu::Title(float X, float Y, float W, const FString& Text, float Pixels, const FLinearColor& Colour)
{
	Put(X, Y, W, Pixels * 1.25f,
		SNew(STextBlock)
		.Font(VDSMenuStyle::Font(VDSMenuStyle::EFace::ExtraBoldItalic, Pixels))
		.ColorAndOpacity(Colour)
		.Text(FText::FromString(Text.ToUpper())));
}

void SVDSGameMenu::Picture(float X, float Y, float W, float H, const FString& Name, const FLinearColor& Tint)
{
	if (const FSlateBrush* Brush = VDSMenuStyle::Picture(*Name))
	{
		Put(X, Y, W, H, SNew(SImage).Image(Brush).ColorAndOpacity(Tint));
	}
}

void SVDSGameMenu::Frame(float X, float Y, float W, float H, float Thick, const FLinearColor& Colour)
{
	Fill(X, Y, W, Thick, Colour);
	Fill(X, Y + H - Thick, W, Thick, Colour);
	Fill(X, Y + Thick, Thick, H - 2.0f * Thick, Colour);
	Fill(X + W - Thick, Y + Thick, Thick, H - 2.0f * Thick, Colour);
}

void SVDSGameMenu::FocusFrame(int32 Index, float X, float Y, float W, float H, float Thick, const FLinearColor& Colour)
{
	const FVector4f Sides[4] = {
		FVector4f(X, Y, W, Thick), FVector4f(X, Y + H - Thick, W, Thick),
		FVector4f(X, Y + Thick, Thick, H - 2.0f * Thick), FVector4f(X + W - Thick, Y + Thick, Thick, H - 2.0f * Thick) };
	for (const FVector4f& Side : Sides)
	{
		Put(Side.X, Side.Y, Side.Z, Side.W,
			SNew(SImage)
			.Image(VDSMenuStyle::Plain())
			.ColorAndOpacity(Colour)
			.Visibility_Lambda([this, Index]() { return Focus == Index ? EVisibility::HitTestInvisible : EVisibility::Hidden; }));
	}
}

void SVDSGameMenu::Stripes(float X, float Y, float W, float H)
{
	Put(X, Y, W, H, VDSMenuStyle::Stripes());
}

void SVDSGameMenu::TopBand()
{
	// Past the page at the top and sides, for windows that aren't 16:9.
	Fill(-760.0f, -300.0f, 2800.0f, 300.0f, VDSMenuStyle::Ink);
	Stripes(-760.0f, 0.0f, 2800.0f, 12.0f);
}

int32 SVDSGameMenu::AddTile(float X, float Y, float W, float H, const FString& Key, const FString& Hint, TFunction<void()> Act, bool bEnabled)
{
	FTile& Added = Tiles.AddDefaulted_GetRef();
	Added.Area = { X, Y, W, H, bEnabled };
	Added.Key = Key;
	Added.Hint = Hint;
	Added.Act = MoveTemp(Act);
	return Tiles.Num() - 1;
}

int32 SVDSGameMenu::Tile(float X, float Y, float W, float H, const FString& Key, const FString& Hint, const FString& Icon, const FString& Big,
	const FString& Name, bool bChosen, TFunction<void()> Act, bool bEnabled)
{
	using namespace VDSGameMenuParts;
	const int32 Index = AddTile(X, Y, W, H, Key, Hint, MoveTemp(Act), bEnabled);
	const FLinearColor Ink = Faded(bChosen ? Style::Ink : Style::White, bEnabled);
	Fill(X, Y, W, H, Faded(bChosen ? Style::Yellow : Style::InkLight, bEnabled));
	Frame(X, Y, W, H, 3.0f, Faded(bChosen ? Style::Yellow : Style::Line, bEnabled));
	const float ArtH = H - 36.0f;
	if (!Icon.IsEmpty())
	{
		const float IconH = FMath::Min(ArtH - 6.0f, (W - 10.0f) * 0.6f);
		const float IconW = FMath::Min(W - 10.0f, IconH * (Icon.StartsWith(TEXT("Icons/Car")) || Icon.StartsWith(TEXT("Icons/Piece")) ? 2.22f
			: Icon.StartsWith(TEXT("Icons/Road")) ? 1.71f : 1.5f));
		Picture(X + (W - IconW) * 0.5f, Y + 7.0f + (ArtH - 6.0f - IconH) * 0.5f, IconW, IconH, Icon, Ink);
	}
	else if (!Big.IsEmpty())
	{
		Write(X, Y + 10.0f, W, 44.0f, Big, 34.0f, Ink, 1);
	}
	Write(X, Y + H - 28.0f, W, 24.0f, Name, 17.0f, Ink, 1);
	if (bChosen) Fill(X + W - 16.0f, Y + 4.0f, 12.0f, 12.0f, Style::Ink);
	FocusFrame(Index, X - 6.0f, Y - 6.0f, W + 12.0f, H + 12.0f, 4.0f, Style::White);
	return Index;
}

int32 SVDSGameMenu::Button(float X, float Y, float W, float H, const FString& Key, const FString& Hint, const FString& Caption,
	const FLinearColor& Face, const FLinearColor& Ink, float Pixels, TFunction<void()> Act, bool bEnabled)
{
	using namespace VDSGameMenuParts;
	const int32 Index = AddTile(X, Y, W, H, Key, Hint, MoveTemp(Act), bEnabled);
	Put(X - 5.0f, Y - 5.0f, W + 10.0f, H + 10.0f, Style::Slant(
		SNew(SImage)
		.Image(Style::Plain())
		.ColorAndOpacity(Style::White)
		.Visibility_Lambda([this, Index]() { return Focus == Index ? EVisibility::HitTestInvisible : EVisibility::Hidden; })));
	Put(X, Y, W, H, Style::Slant(Style::Box(bEnabled ? Face : Style::Line)));
	Write(X, Y + (H - Pixels * 1.2f) * 0.5f, W, Pixels * 1.3f, Caption, Pixels, Faded(Ink, bEnabled), 1);
	return Index;
}

int32 SVDSGameMenu::ListItem(float Y, float H, const FString& Key, const FString& Caption, TFunction<FString()> Line, TFunction<void()> Act)
{
	using namespace VDSGameMenuParts;
	const int32 Index = AddTile(0.0f, Y, 470.0f, H, Key, FString(), MoveTemp(Act));
	Put(-30.0f, Y, 500.0f, H, Style::Slant(
		SNew(SImage)
		.Image(Style::Plain())
		.ColorAndOpacity(Style::Yellow)
		.Visibility_Lambda([this, Index]() { return Focus == Index ? EVisibility::HitTestInvisible : EVisibility::Hidden; })));
	const bool bLine = static_cast<bool>(Line);
	const float LabelPx = H < 56.0f ? 30.0f : 34.0f;
	Put(46.0f, bLine ? Y + 2.0f : Y + (H - LabelPx * 1.2f) * 0.5f, 420.0f, LabelPx * 1.25f,
		SNew(STextBlock)
		.Font(Style::Font(Style::EFace::ExtraBold, LabelPx))
		.ColorAndOpacity_Lambda([this, Index]() { return FSlateColor(Focus == Index ? Style::Ink : Style::White); })
		.Text(FText::FromString(Caption.ToUpper())));
	if (bLine)
	{
		Put(46.0f, Y + H - 24.0f, 450.0f, 22.0f,
			SNew(STextBlock)
			.Font(Style::Font(Style::EFace::SemiBold, 18.0f))
			.ColorAndOpacity_Lambda([this, Index]() { return FSlateColor(Focus == Index ? Style::Ink : Style::Muted); })
			.Text_Lambda([Line]() { return FText::FromString(Line()); }));
	}
	return Index;
}

void SVDSGameMenu::Sign(float X, float Y, float W, float H)
{
	Fill(X - 5.0f, Y - 5.0f, W + 10.0f, H + 10.0f, VDSMenuStyle::Blue);
	Fill(X, Y, W, H, VDSMenuStyle::Blue);
	Frame(X, Y, W, H, 3.0f, VDSMenuStyle::White);
}

void SVDSGameMenu::Label(float X, float Y, const FString& Text)
{
	Write(X, Y, 100.0f, 60.0f, Text.ToUpper(), 21.0f, VDSMenuStyle::Yellow);
}

void SVDSGameMenu::RankBar(float X, float Y, float W, int32 Points, const FLinearColor& Ink)
{
	const int32 Rank = VDS::GetRank(Points);
	const int32 ToNext = VDS::PointsToNextRank(Points);
	float Along = 1.0f;
	if (ToNext > 0)
	{
		const int32 From = VDS::GetRankStart(Rank);
		Along = static_cast<float>(Points - From) / static_cast<float>(VDS::GetRankStart(Rank + 1) - From);
	}
	Fill(X, Y, W, 14.0f, VDSMenuStyle::Line);
	Fill(X, Y, W * Along, 14.0f, VDSMenuStyle::Yellow);
	Write(X, Y + 20.0f, W, 26.0f, ToNext > 0
		? FString::Printf(TEXT("%d more for %s"), ToNext, UTF8_TO_TCHAR(VDS::GetRankName(Rank + 1)))
		: FString(TEXT("The top rank")), 18.0f, Ink);
}

// --- Screens ---

void SVDSGameMenu::BuildFirstStart()
{
	using namespace VDSGameMenuParts;
	TopBand();
	Into = ELayer::FromBelow;
	Title(140.0f, 120.0f, 1000.0f, TEXT("How much blood?"), 64.0f, Style::White);
	static const TCHAR* const Names[] = { TEXT("Off"), TEXT("Low"), TEXT("Full") };
	static const TCHAR* const Lines[] = { TEXT("No blood and no lost limbs."), TEXT("Some blood and injuries."), TEXT("All the blood and lost limbs.") };
	const int32 Before = FMath::Clamp(UVDSPlayerSettings::Get()->GoreLevel, 0, 2);
	for (int32 i = 0; i < 3; ++i)
	{
		const float X = 140.0f + 345.0f * i;
		const int32 Index = AddTile(X, 270.0f, 310.0f, 180.0f, FString::Printf(TEXT("gore%d"), i), Lines[i], [this, i]()
		{
			if (AVDSSandboxPlayerController* PC = Owner.Get()) PC->MenuBegin(i);
		});
		Fill(X, 270.0f, 310.0f, 180.0f, Style::InkLight);
		Frame(X, 270.0f, 310.0f, 180.0f, 3.0f, Style::Line);
		Title(X + 28.0f, 296.0f, 260.0f, Names[i], 58.0f, Style::Yellow);
		Write(X + 28.0f, 384.0f, 260.0f, 56.0f, Lines[i], 21.0f, Style::White);
		FocusFrame(Index, X - 6.0f, 264.0f, 322.0f, 192.0f, 5.0f, Style::White);
	}
	Write(140.0f, 490.0f, 1000.0f, 60.0f, TEXT("Choose one and you are straight into a pile-up. You can change this in Options."), 22.0f, Style::Muted);
	DefaultKey = FString::Printf(TEXT("gore%d"), Before);
}

void SVDSGameMenu::BuildTitle()
{
	using namespace VDSGameMenuParts;
	Into = ELayer::FromLeft;
	// Past the page at the top, left and bottom, for windows that aren't 16:9.
	Put(-760.0f, -240.0f, 1280.0f, 1200.0f, Style::Slant(Style::Box(Style::Ink)));
	Put(520.0f, -240.0f, 16.0f, 1200.0f, Style::Slant(Style::Stripes()));
	Title(44.0f, 26.0f, 440.0f, TEXT("Pileup"), 104.0f, Style::White);
	Put(48.0f, 142.0f, 130.0f, 66.0f, Style::Slant(Style::Box(Style::Yellow)));
	Title(66.0f, 140.0f, 110.0f, TEXT("Lab"), 58.0f, Style::Ink);

	const int32 Next = NextOpenJob(-1);
	const VDS::Job& NextOne = VDS::GetJob(Next);
	const FString NextLine = FString::Printf(TEXT("%s, %s. %s"), UVDSChallengeSubsystem::GetModeName(NextOne.Mode), Roads[NextOne.Layout], *NextMedalText(Next));
	float Y = 226.0f;
	const auto Item = [this, &Y](const TCHAR* Key, const TCHAR* Name, const FString& Line, TFunction<void()> Act)
	{
		TFunction<FString()> Text;
		if (!Line.IsEmpty()) Text = [Line]() { return Line; };
		ListItem(Y, 64.0f, Key, Name, MoveTemp(Text), MoveTemp(Act));
		Y += 72.0f;
	};
	Item(TEXT("next"), TEXT("Next job"), NextLine, [this, Next]() { if (Owner.IsValid()) Owner->MenuOpenJobs(Next); });
	Item(TEXT("jobs"), TEXT("Job board"), FString::Printf(TEXT("%d jobs on 7 roads"), VDS::JobCount),
		[this]() { if (Owner.IsValid()) Owner->MenuOpenJobs(Owner->MenuJob); });
	Item(TEXT("free"), TEXT("Free drive"), TEXT("No goal, no clock, build what you like"), [this]() { if (Owner.IsValid()) Owner->MenuFreeDrive(); });
	Item(TEXT("code"), TEXT("Beat a code"), TEXT("Type in another player's code"), [this]() { if (Owner.IsValid()) Owner->MenuEnterCode(); });
	Item(TEXT("options"), TEXT("Options"), TEXT("Gore, sound, graphics, controls"), [this]() { if (Owner.IsValid()) Owner->MenuOptions(); });
	// Pressed twice, so that a stray click does not close the game.
	ListItem(Y, 64.0f, TEXT("quit"), TEXT("Quit"), [this]() { return FString(bQuitArmed ? TEXT("Press again to quit") : TEXT("")); }, [this]()
	{
		if (bQuitArmed && Owner.IsValid()) Owner->MenuQuit();
		else bQuitArmed = true;
	});
	DefaultKey = TEXT("next");

	Into = ELayer::FromRight;
	const int32 Points = UVDSChallengeSubsystem::GetAllPoints();
	Fill(930.0f, -240.0f, 1110.0f, 490.0f, Style::Paper);
	Write(954.0f, 18.0f, 300.0f, 24.0f, TEXT("YOUR RANK"), 18.0f, Style::Ink);
	Title(954.0f, 44.0f, 310.0f, UTF8_TO_TCHAR(VDS::GetRankName(VDS::GetRank(Points))), 42.0f, Style::Ink);
	Put(954.0f, 104.0f, 310.0f, 66.0f,
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)
		[
			SNew(STextBlock)
			.Font(Style::Font(Style::EFace::Bold, 54.0f))
			.ColorAndOpacity(Style::Ink)
			.Text(FText::FromString(FString::FromInt(Points)))
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top).Padding(FMargin(8.0f, 28.0f, 0.0f, 0.0f))
		[
			SNew(STextBlock)
			.Font(Style::Font(Style::EFace::Bold, 20.0f))
			.ColorAndOpacity(Style::Ink)
			.Text(FText::FromString(FString::Printf(TEXT("of %d points"), VDS::MaxPoints)))
		]);
	RankBar(954.0f, 180.0f, 300.0f, Points, Style::Ink);
}

void SVDSGameMenu::BuildJobs()
{
	using namespace VDSGameMenuParts;
	AVDSSandboxPlayerController* PC = Owner.Get();
	const int32 Chosen = FMath::Clamp(PC->MenuJob, 0, VDS::JobCount - 1);
	const VDS::Job& Job = VDS::GetJob(Chosen);
	const VDS::ChallengeSpec Spec = SpecOfJob(Chosen);
	const bool bSetPiece = Job.Mode == VDS::ChallengeMode::SetPiece;

	TopBand();
	Into = ELayer::FromLeft;
	Title(44.0f, 30.0f, 700.0f, TEXT("Job board"), 54.0f, Style::White);

	const VDS::ChallengeMode Modes[3] = { VDS::ChallengeMode::PileUp, VDS::ChallengeMode::RushHour, VDS::ChallengeMode::SetPiece };
	static const TCHAR* const ModeLines[3] = { TEXT("One crash. Make it count."), TEXT("90 seconds of crashing."), TEXT("Build it. Hit it once.") };
	for (int32 m = 0; m < 3; ++m)
	{
		const VDS::ChallengeMode Mode = Modes[m];
		const bool bOn = Mode == Job.Mode;
		const float X = 46.0f + 290.0f * m;
		int32 First = 0;
		while (VDS::GetJob(First).Mode != Mode && First + 1 < VDS::JobCount) ++First;
		const int32 Index = AddTile(X, 104.0f, 276.0f, 74.0f, FString::Printf(TEXT("mode%d"), m), ModeLines[m], [this, First]()
		{
			if (!Owner.IsValid()) return;
			Owner->MenuJob = First;
			Rebuild();
		});
		Put(X - 4.0f, 100.0f, 284.0f, 82.0f, Style::Slant(
			SNew(SImage)
			.Image(Style::Plain())
			.ColorAndOpacity(Style::White)
			.Visibility_Lambda([this, Index]() { return Focus == Index ? EVisibility::HitTestInvisible : EVisibility::Hidden; })));
		Put(X, 104.0f, 276.0f, 74.0f, Style::Slant(Style::Box(bOn ? Style::Yellow : Style::InkLight)));
		Title(X + 20.0f, 110.0f, 250.0f, UVDSChallengeSubsystem::GetModeName(Mode), 30.0f, bOn ? Style::Ink : Style::White);
		Write(X + 20.0f, 148.0f, 250.0f, 22.0f, ModeLines[m], 17.0f, bOn ? Style::Ink : Style::Muted);
	}

	Into = ELayer::FromBelow;
	int32 Number = 0;
	for (int32 i = 0; i < VDS::JobCount; ++i)
	{
		const VDS::Job& Each = VDS::GetJob(i);
		if (Each.Mode != Job.Mode) continue;
		const float X = 48.0f + 216.0f * (Number % 4);
		const float Y = 212.0f + 178.0f * (Number / 4);
		++Number;
		const int32 Index = AddTile(X, Y, 196.0f, 156.0f, FString::Printf(TEXT("road%d"), Each.Layout),
			FString::Printf(TEXT("%s: %s"), Roads[Each.Layout], *NextMedalText(i)), [this, i]()
		{
			if (!Owner.IsValid()) return;
			// A second press drives it.
			if (Owner->MenuJob == i)
			{
				Owner->MenuChooseJob(i, true);
				return;
			}
			Owner->MenuJob = i;
			Rebuild();
		});
		Sign(X, Y, 196.0f, 156.0f);
		if (i == Chosen) Frame(X - 11.0f, Y - 11.0f, 218.0f, 178.0f, 5.0f, Style::Yellow);
		Picture(X + 48.0f, Y + 10.0f, 100.0f, 58.0f, FString::Printf(TEXT("Icons/Road%d"), Each.Layout), Style::White);
		Write(X + 4.0f, Y + 74.0f, 188.0f, 52.0f, Roads[Each.Layout], 20.0f, Style::White, 1);
		Put(X + 20.0f, Y + 118.0f, 34.0f, 30.0f, Style::Medal(VDS::MedalForScore(SpecOfJob(i), BestOfJob(i)), 30.0f));
		const int32 Aims = AimsOfJob(i);
		for (int32 a = 0; a < VDS::JobAimCount; ++a)
		{
			Fill(X + 68.0f + 36.0f * a, Y + 128.0f, 28.0f, 11.0f, (Aims >> a) & 1 ? Style::Yellow : Style::Ink);
		}
		FocusFrame(Index, X - 11.0f, Y - 11.0f, 218.0f, 178.0f, 5.0f, Style::White);
	}
	if (Job.Mode != VDS::ChallengeMode::PileUp)
	{
		Write(48.0f, 410.0f, 560.0f, 90.0f, bSetPiece
			? TEXT("You build the crash before you drive. Vehicles your own car touches don't score, only the ones the chain reaches.")
			: TEXT("Needs traffic that keeps coming, so it runs at the two junctions."), 21.0f, Style::Muted);
	}

	Into = ELayer::FromRight;
	Fill(932.0f, 12.0f, 1108.0f, 664.0f, Style::Ink);
	Write(954.0f, 28.0f, 310.0f, 24.0f, FString(UVDSChallengeSubsystem::GetModeName(Job.Mode)).ToUpper(), 19.0f, Style::Yellow);
	Title(954.0f, 52.0f, 320.0f, Roads[Job.Layout], 30.0f, Style::White);
	Write(954.0f, 98.0f, 300.0f, 70.0f, UVDSChallengeSubsystem::GetModeGoal(Spec), 19.0f, Style::White);
	const double Best = BestOfJob(Chosen);
	const int32 Medal = VDS::MedalForScore(Spec, Best);
	for (int32 i = 0; i < 4; ++i)
	{
		const float Y = 174.0f + 34.0f * i;
		const FLinearColor Ink = Medal > i ? Style::White : Style::Muted;
		Put(954.0f, Y, 34.0f, 30.0f, Style::Medal(i + 1, 30.0f));
		Write(998.0f, Y + 2.0f, 150.0f, 28.0f, UVDSChallengeSubsystem::GetMedalName(i + 1), 21.0f, Ink);
		Write(1100.0f, Y + 2.0f, 156.0f, 28.0f, Money(Spec.Medals[i]), 21.0f, Ink, 2);
	}
	Fill(954.0f, 314.0f, 302.0f, 2.0f, Style::Line);
	Write(954.0f, 322.0f, 120.0f, 28.0f, TEXT("Your best"), 21.0f, Style::White);
	Write(1060.0f, 322.0f, 196.0f, 28.0f, Best > 0.0 ? Money(Best) : FString(TEXT("Not driven yet")), 21.0f, Style::Amber, 2);
	Write(954.0f, 356.0f, 302.0f, 24.0f, TEXT("EXTRA AIMS, 1 POINT EACH"), 18.0f, Style::Yellow);
	const int32 Aims = AimsOfJob(Chosen);
	for (int32 a = 0; a < VDS::JobAimCount; ++a)
	{
		const float Y = 382.0f + 44.0f * a;
		Fill(954.0f, Y + 6.0f, 24.0f, 11.0f, (Aims >> a) & 1 ? Style::Yellow : Style::Line);
		Write(988.0f, Y, 270.0f, 44.0f, UTF8_TO_TCHAR(Job.Aims[a].Text), 18.0f, Style::White);
	}
	Button(970.0f, 530.0f, 272.0f, 66.0f, TEXT("drive"),
		bSetPiece ? TEXT("Place your pieces, then drive") : TEXT("Straight into the car, with the setup you used last"),
		bSetPiece ? TEXT("BUILD IT") : TEXT("DRIVE"), Style::Yellow, Style::Ink, 36.0f,
		[this, Chosen]() { if (Owner.IsValid()) Owner->MenuChooseJob(Chosen, true); });
	Button(958.0f, 610.0f, 272.0f, 52.0f, TEXT("setup"), TEXT("Car, weather, time of day, traffic and camera"), TEXT("CHANGE SETUP"),
		Style::InkLight, Style::White, 24.0f, [this, Chosen]() { if (Owner.IsValid()) Owner->MenuChooseJob(Chosen, false); });
	DefaultKey = TEXT("drive");
}

void SVDSGameMenu::BuildSetup()
{
	using namespace VDSGameMenuParts;
	AVDSSandboxPlayerController* PC = Owner.Get();
	const FVDSRunSetup& Setup = PC->Setup;
	const bool bFree = Setup.Mode == VDS::ChallengeMode::FreePlay;
	const bool bSetPiece = Setup.Mode == VDS::ChallengeMode::SetPiece;
	const VDS::LayoutSettings Chosen = VDS::GetChosenSettings(Setup.Layout, Setup.Amount, Setup.Speed);

	// A press sets one number of the setup and shows it.
	const auto Set = [this](int32 FVDSRunSetup::*Member, int32 Value) -> TFunction<void()>
	{
		return [this, Member, Value]()
		{
			if (!Owner.IsValid()) return;
			Owner->PickSetup(Member, Value);
			Rebuild();
		};
	};
	const auto Key = [](const TCHAR* Row, int32 i) { return FString::Printf(TEXT("%s%d"), Row, i); };

	TopBand();
	Into = ELayer::FromLeft;
	Title(44.0f, 28.0f, 700.0f, bFree ? TEXT("Free drive") : TEXT("Set up"), 54.0f, Style::White);

	Into = ELayer::FromBelow;
	Label(40.0f, 132.0f, TEXT("Road"));
	for (int32 i = 0; i < VDS::ChallengeLayoutCount; ++i)
	{
		Tile(150.0f + 109.4f * i, 104.0f, 99.4f, 84.0f, Key(TEXT("road"), i),
			FString::Printf(TEXT("%s: %d vehicles at %.0f km/h"), Roads[i], VDS::GetStandardSettings(i).Vehicles, VDS::GetStandardSettings(i).SpeedKmh),
			FString::Printf(TEXT("Icons/Road%d"), i), FString(), ShortRoads[i], i == Setup.Layout, [this, i]()
			{
				if (!Owner.IsValid()) return;
				Owner->PickSetup(&FVDSRunSetup::Layout, i);
				Rebuild();
			}, VDS::ModeSupportsLayout(Setup.Mode, i));
	}
	Label(40.0f, 238.0f, TEXT("Your car"));
	const int32 HeroCount = FMath::Min<int32>(AVDSHighwayArena::GetHeroChoiceCount(), UE_ARRAY_COUNT(Heroes));
	// A saved breakable SUV shows as the SUV it drives as, where it is not installed.
	const int32 Hero = Setup.Hero >= 0 && Setup.Hero < HeroCount ? Setup.Hero : 1;
	for (int32 i = 0; i < HeroCount; ++i)
	{
		Tile(150.0f + 127.6f * i, 210.0f, 117.6f, 84.0f, Key(TEXT("car"), i), Heroes[i],
			FString::Printf(TEXT("Icons/Car%d"), i), FString(), Heroes[i], i == Hero, Set(&FVDSRunSetup::Hero, i));
	}
	Label(40.0f, 344.0f, TEXT("Weather"));
	Label(546.0f, 344.0f, TEXT("Time"));
	for (int32 i = 0; i < 4; ++i)
	{
		Tile(150.0f + 96.0f * i, 316.0f, 86.0f, 84.0f, Key(TEXT("weather"), i), Weathers[i],
			FString::Printf(TEXT("Icons/Weather%d"), i), FString(), Weathers[i], i == Setup.Weather, Set(&FVDSRunSetup::Weather, i));
		Tile(614.0f + 74.5f * i, 316.0f, 64.5f, 84.0f, Key(TEXT("time"), i), Times[i],
			FString::Printf(TEXT("Icons/Time%d"), i), FString(), Times[i], i == Setup.Time, Set(&FVDSRunSetup::Time, i));
	}
	Label(40.0f, 450.0f, TEXT("Traffic"));
	Label(546.0f, 450.0f, TEXT("Speed"));
	for (int32 i = 0; i < 4; ++i)
	{
		Tile(150.0f + 96.0f * i, 422.0f, 86.0f, 84.0f, Key(TEXT("amount"), i),
			FString::Printf(TEXT("%d other vehicles. %s"), VDS::GetChosenSettings(Setup.Layout, i, 1).Vehicles, i == 1 ? TEXT("Medals count") : TEXT("No medals")),
			FString::Printf(TEXT("Icons/Amount%d"), i), FString(), Amounts[i], i == Setup.Amount, Set(&FVDSRunSetup::Amount, i));
	}
	for (int32 i = 0; i < 3; ++i)
	{
		Tile(614.0f + 99.0f * i, 422.0f, 89.0f, 84.0f, Key(TEXT("speed"), i),
			FString::Printf(TEXT("Traffic at %.0f km/h. %s"), VDS::GetChosenSettings(Setup.Layout, 1, i).SpeedKmh, i == 1 ? TEXT("Medals count") : TEXT("No medals")),
			FString::Printf(TEXT("Icons/Speed%d"), i), FString(), Speeds[i], i == Setup.Speed, Set(&FVDSRunSetup::Speed, i));
	}
	Label(40.0f, 556.0f, TEXT("Camera"));
	Label(546.0f, 546.0f, TEXT("Slow motion"));
	for (int32 i = 0; i < 3; ++i)
	{
		Tile(150.0f + 128.0f * i, 528.0f, 118.0f, 84.0f, Key(TEXT("camera"), i), Cameras[i],
			FString::Printf(TEXT("Icons/Camera%d"), i), FString(), Cameras[i], i == Setup.Camera, Set(&FVDSRunSetup::Camera, i));
		Tile(614.0f + 99.0f * i, 528.0f, 89.0f, 84.0f, Key(TEXT("slow"), i), SlowNames[i],
			FString(), SlowBig[i], SlowNames[i], i == Setup.SlowMo, Set(&FVDSRunSetup::SlowMo, i));
	}

	Into = ELayer::FromRight;
	Fill(932.0f, 12.0f, 1108.0f, 664.0f, Style::Ink);
	Sign(962.0f, 38.0f, 288.0f, 166.0f);
	Picture(1026.0f, 50.0f, 160.0f, 93.0f, FString::Printf(TEXT("Icons/Road%d"), Setup.Layout), Style::White);
	Write(966.0f, 160.0f, 280.0f, 36.0f, Roads[Setup.Layout], 28.0f, Style::White, 1);
	Write(962.0f, 224.0f, 300.0f, 28.0f, bFree ? TEXT("Free drive") : UVDSChallengeSubsystem::GetModeName(Setup.Mode), 22.0f, Style::Yellow);
	Write(962.0f, 252.0f, 300.0f, 110.0f, FString::Printf(TEXT("%s, %s camera\n%s, %s\n%d vehicles at %.0f km/h"),
		Heroes[Hero], *FString(Cameras[Setup.Camera]).ToLower(),
		Setup.Time == 1 ? TEXT("Golden hour") : Times[Setup.Time], *FString(Weathers[Setup.Weather]).ToLower(),
		Chosen.Vehicles, Chosen.SpeedKmh), 21.0f, Style::White);

	const bool bStandard = Setup.Amount == 1 && Setup.Speed == 1;
	const int32 Job = VDS::FindJob(Setup.Mode, Setup.Layout);
	Fill(962.0f, 366.0f, 292.0f, 62.0f, bFree ? Style::InkLight : bStandard ? Style::Green : Style::Red);
	Write(974.0f, 372.0f, 272.0f, 56.0f, bFree ? FString(TEXT("Nothing is scored here."))
		: !bStandard ? FString(TEXT("Custom traffic: no medal or best score."))
		: FString::Printf(TEXT("Medals count. Next: %s."), *NextMedalText(Job)), 20.0f, Style::White);
	const UVDSChallengeSubsystem* Challenge = PC->GetChallenge();
	const double ToBeat = Challenge ? Challenge->GetTotalToBeat(Setup.Mode, Setup.Layout) : 0.0;
	if (ToBeat > 0.0)
	{
		Write(962.0f, 438.0f, 292.0f, 60.0f, bStandard ? FString::Printf(TEXT("To beat: %s"), *Money(ToBeat))
			: FString(TEXT("Custom traffic doesn't count against a code.")), bStandard ? 24.0f : 19.0f, Style::Amber);
	}

	if (bFree)
	{
		Button(958.0f, 522.0f, 280.0f, 52.0f, TEXT("build"), TEXT("Put vehicles, ramps, blockades and drums on the road"), TEXT("PLACE OBJECTS"),
			Style::InkLight, Style::White, 24.0f, [this]() { if (Owner.IsValid()) Owner->MenuBuild(); });
	}
	Button(970.0f, 590.0f, 272.0f, 66.0f, TEXT("drive"), bSetPiece ? TEXT("Place your pieces, then drive") : TEXT("Start the run"),
		bSetPiece ? TEXT("BUILD IT") : TEXT("DRIVE"), Style::Yellow, Style::Ink, 36.0f,
		[this]() { if (Owner.IsValid()) Owner->MenuSetupDrive(); });
	DefaultKey = TEXT("drive");
}

void SVDSGameMenu::BuildTray()
{
	using namespace VDSGameMenuParts;
	AVDSSandboxPlayerController* PC = Owner.Get();
	AVDSHighwayArena* Arena = PC->GetArena();
	const bool bSetPiece = PC->Setup.Mode == VDS::ChallengeMode::SetPiece;
	const int32 Budget = VDS::GetChallengeSpec(VDS::ChallengeMode::SetPiece, PC->Setup.Layout).Budget;
	const int32 Spent = Arena ? Arena->GetPlacedCost() : 0;
	const int32 Brush = static_cast<int32>(PC->SelectedBrush);

	Into = ELayer::Still;
	Fill(420.0f, 0.0f, 440.0f, 82.0f, Style::Ink);
	Fill(420.0f, 82.0f, 440.0f, 4.0f, Style::Yellow);
	Write(434.0f, 8.0f, 420.0f, 26.0f, FString::Printf(TEXT("%s, %s"), bSetPiece ? TEXT("SET PIECE") : TEXT("FREE DRIVE"),
		*FString(Roads[PC->Setup.Layout]).ToUpper()), 18.0f, Style::White, 1);
	Write(420.0f, 32.0f, 440.0f, 46.0f, bSetPiece ? FString::Printf(TEXT("%d of %d credits left"), Budget - Spent, Budget)
		: FString::Printf(TEXT("%d placed"), PC->PlacedAt.Num()), 38.0f, Style::Amber, 1);
	// What the last press did.
	Put(390.0f, 94.0f, 500.0f, 32.0f,
		SNew(SBorder)
		.BorderImage(Style::Plain())
		.BorderBackgroundColor(Style::Ink)
		.HAlign(HAlign_Center)
		.Visibility_Lambda([this]() { return Owner.IsValid() && !Owner->StatusToast.IsEmpty() ? EVisibility::HitTestInvisible : EVisibility::Hidden; })
		[
			SNew(STextBlock)
			.Font(Style::Font(Style::EFace::Bold, 20.0f))
			.ColorAndOpacity(Style::White)
			.Text_Lambda([this]() { return FText::FromString(Owner.IsValid() ? Owner->StatusToast : FString()); })
		]);

	Into = ELayer::FromBelow;
	Fill(-760.0f, TrayY, 2800.0f, 150.0f, Style::Ink);
	Fill(-760.0f, TrayY, 2800.0f, 4.0f, Style::Yellow);
	for (int32 i = 0; i < 8; ++i)
	{
		const int32 Cost = VDS::SetPieceCost(i);
		const FString Icon = i < 5 ? FString::Printf(TEXT("Icons/Car%d"), i) : FString::Printf(TEXT("Icons/Piece%d"), i - 5);
		const int32 Index = Tile(44.0f + 97.0f * i, 542.0f, 88.0f, 104.0f, FString::Printf(TEXT("piece%d"), i),
			bSetPiece ? FString::Printf(TEXT("%s: %d %s"), Pieces[i], Cost, Cost == 1 ? TEXT("credit") : TEXT("credits")) : FString(Pieces[i]), Icon, FString(),
			bSetPiece ? FString::Printf(TEXT("%s %d"), Pieces[i], Cost) : FString(Pieces[i]), i == Brush, [this, i]()
			{
				if (!Owner.IsValid()) return;
				Owner->SelectBrush(static_cast<EVDSStagingBrush>(i));
				Rebuild();
			}, !bSetPiece || i == Brush || Cost <= Budget - Spent);
		Tiles[Index].Piece = i;
	}
	Button(846.0f, 542.0f, 112.0f, 46.0f, TEXT("turn"), TEXT("Turn the next piece round"), TEXT("TURN"), Style::InkLight, Style::White, 24.0f,
		[this]() { if (Owner.IsValid()) Owner->RotatePlacementCW(); });
	Button(834.0f, 602.0f, 112.0f, 46.0f, TEXT("undo"), TEXT("Take back the last piece"), TEXT("UNDO"), Style::InkLight, Style::White, 24.0f,
		[this]()
		{
			if (!Owner.IsValid()) return;
			Owner->UndoPlacement();
			Rebuild();
		}, PC->PlacedAt.Num() > 0);
	Button(990.0f, 562.0f, 240.0f, 66.0f, TEXT("go"), TEXT("Start the run"), TEXT("DRIVE"), Style::Yellow, Style::Ink, 36.0f,
		[this]() { if (Owner.IsValid()) Owner->MenuBuildDrive(); });
	DefaultKey = FString::Printf(TEXT("piece%d"), Brush);

	// The pointer, moved by the mouse or the left stick.
	Into = ELayer::Still;
	SAssignNew(Pointer, SOverlay)
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(30.0f).HeightOverride(4.0f)[Style::Box(Style::Yellow)]
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SBox).WidthOverride(4.0f).HeightOverride(30.0f)[Style::Box(Style::Yellow)]
		];
	Put(-15.0f, -15.0f, 30.0f, 30.0f, Pointer.ToSharedRef());
	Pointer->SetRenderTransform(TOptional<FSlateRenderTransform>(FSlateRenderTransform(PointerAt)));
}

void SVDSGameMenu::BuildResults()
{
	using namespace VDSGameMenuParts;
	AVDSSandboxPlayerController* PC = Owner.Get();
	const UVDSChallengeSubsystem* Challenge = PC->GetChallenge();
	if (!Challenge) return;
	const VDS::ChallengeRun& Run = Challenge->GetRun();
	const VDS::ChallengeSpec& Spec = Run.GetSpec();
	const int32 Job = VDS::FindJob(Challenge->GetMode(), Spec.Layout);
	const bool bStandard = Challenge->IsStandardSettings();
	const bool bCounts = bStandard && Challenge->IsLayoutAsShipped();
	const bool bCrashed = Run.GetEndReason() != VDS::ChallengeEnd::NoCrash;
	const double Score = Run.GetScore();
	const int32 Medal = static_cast<int32>(Run.GetMedal());
	ResultTotal = Score;
	MedalToSound = bStandard ? Medal : 0;
	const int32 NewAims = bCounts ? Challenge->GetAimsMet() & ~PC->AimsBefore : 0;
	AimsToSound = 0;

	// Down the sides, so that the middle of the view stays clear.
	Into = ELayer::FromLeft;
	Fill(24.0f, 34.0f, 400.0f, 626.0f, Style::Paper);
	Title(46.0f, 46.0f, 360.0f, TEXT("Results"), 48.0f, Style::Ink);
	Write(46.0f, 108.0f, 360.0f, 26.0f, FString::Printf(TEXT("%s, %s"), UVDSChallengeSubsystem::GetModeName(Challenge->GetMode()),
		Roads[FMath::Clamp(Spec.Layout, 0, 6)]), 20.0f, Style::Ink);
	Fill(46.0f, 138.0f, 356.0f, 5.0f, Style::Ink);
	float Y = 150.0f;
	const auto Line = [this, &Y](const FString& Name, double Pounds)
	{
		Write(46.0f, Y, 260.0f, 28.0f, Name, 20.0f, Style::Ink);
		Write(266.0f, Y, 136.0f, 28.0f, Money(Pounds), 20.0f, Style::Ink, 2);
		Fill(46.0f, Y + 30.0f, 356.0f, 2.0f, Style::Muted);
		Y += 38.0f;
	};
	if (bCrashed)
	{
		const double Wrecks = static_cast<double>(Run.GetWrecks()) * Spec.WreckBonus;
		Line(TEXT("Damage"), FMath::Max(0.0, Score - Wrecks - Run.GetBlastBonus() - Run.GetTargetBonus()));
		Line(FString::Printf(TEXT("%d wrecked, %s each"), Run.GetWrecks(), *Money(Spec.WreckBonus)), Wrecks);
		if (Run.GetTargetBonus() > 0.0) Line(TEXT("Marked vehicle"), Run.GetTargetBonus());
		if (Run.GetBlastBonus() > 0.0)
		{
			Line(FString::Printf(TEXT("%d caught by blasts"), FMath::RoundToInt32(Run.GetBlastBonus() / Spec.BlastWreckBonus)), Run.GetBlastBonus());
		}
	}
	else
	{
		Write(46.0f, Y, 356.0f, 28.0f, TEXT("No crash"), 22.0f, Style::Ink);
	}
	Title(46.0f, 318.0f, 120.0f, TEXT("Total"), 30.0f, Style::Ink);
	Put(46.0f, 344.0f, 356.0f, 80.0f,
		SNew(STextBlock)
		.Font(Style::Font(Style::EFace::ExtraBold, 66.0f))
		.ColorAndOpacity(Style::Ink)
		.Justification(ETextJustify::Right)
		.Text_Lambda([this]()
		{
			const float Along = FMath::Clamp(CountAge / CountSeconds, 0.0f, 1.0f);
			return FText::FromString(Money(ResultTotal * Along * (2.0f - Along)));
		}));
	if (bCounts && Challenge->IsNewBest())
	{
		Frame(228.0f, 428.0f, 174.0f, 46.0f, 5.0f, Style::Red);
		Write(228.0f, 434.0f, 174.0f, 38.0f, TEXT("NEW BEST"), 30.0f, Style::Red, 1);
	}
	if (Job >= 0)
	{
		Write(46.0f, 488.0f, 356.0f, 24.0f, TEXT("EXTRA AIMS"), 18.0f, Style::Ink);
		const int32 Met = PC->AimsBefore | (bCounts ? Challenge->GetAimsMet() : 0);
		for (int32 a = 0; a < VDS::JobAimCount; ++a)
		{
			const float AimY = 516.0f + 40.0f * a;
			Frame(46.0f, AimY + 2.0f, 22.0f, 22.0f, 3.0f, Style::Ink);
			if ((Met >> a) & 1) Fill(51.0f, AimY + 7.0f, 12.0f, 12.0f, Style::Red);
			Write(78.0f, AimY, 262.0f, 40.0f, UTF8_TO_TCHAR(VDS::GetJob(Job).Aims[a].Text), 18.0f, Style::Ink);
			if ((NewAims >> a) & 1)
			{
				++AimsToSound;
				Write(330.0f, AimY, 72.0f, 28.0f, TEXT("+1 point"), 18.0f, Style::Red, 2);
			}
		}
	}

	Into = ELayer::FromRight;
	Fill(856.0f, 34.0f, 1184.0f, 388.0f, Style::Ink);
	Put(876.0f, 54.0f, 113.0f, 100.0f, Style::Medal(bStandard ? Medal : 0, 100.0f));
	Write(1008.0f, 52.0f, 260.0f, 26.0f, bStandard ? TEXT("MEDAL") : TEXT("CUSTOM TRAFFIC"), 20.0f, Style::Yellow);
	Title(1008.0f, 74.0f, 268.0f, !bStandard ? TEXT("Unrated") : Medal > 0 ? UVDSChallengeSubsystem::GetMedalName(Medal) : TEXT("No medal"), 44.0f, Style::White);
	const double Best = Challenge->GetBestScore();
	Write(1008.0f, 130.0f, 260.0f, 48.0f, !bStandard ? FString(TEXT("Custom traffic: no medal or best score."))
		: !bCounts ? FString(TEXT("Layout changed: best score not saved."))
		: Challenge->IsNewBest() && PC->BestBefore > 0.0 ? FString::Printf(TEXT("Best %s, was %s"), *Money(Best), *Money(PC->BestBefore))
		: FString::Printf(TEXT("Best %s"), *Money(Best)), 19.0f, Style::White);
	Fill(876.0f, 186.0f, 6.0f, 48.0f, Style::Yellow);
	Write(894.0f, 184.0f, 370.0f, 24.0f, TEXT("NEXT GOAL"), 18.0f, Style::Yellow);
	Write(894.0f, 206.0f, 370.0f, 32.0f, !bStandard ? FString(TEXT("Drive at standard traffic for a medal"))
		: Medal < 4 ? FString::Printf(TEXT("%s needs %s more"), UVDSChallengeSubsystem::GetMedalName(Medal + 1), *Money(Run.GetToNextMedal()))
		: FString(TEXT("Platinum. Try another road")), 23.0f, Style::White);

	const double ToBeat = Challenge->GetTotalToBeat(Challenge->GetMode(), Spec.Layout);
	if (ToBeat > 0.0)
	{
		Write(876.0f, 242.0f, 390.0f, 28.0f, !bStandard ? FString(TEXT("Custom traffic doesn't count against a code."))
			: !bCounts ? FString(TEXT("A changed layout doesn't count against a code."))
			: Score > ToBeat
			? FString::Printf(TEXT("Beaten: %s, by %s"), *Money(ToBeat), *Money(Score - ToBeat))
			: FString::Printf(TEXT("To beat: %s, %s short"), *Money(ToBeat), *Money(ToBeat - Score)), 21.0f, Style::Amber);
	}
	const int32 Points = UVDSChallengeSubsystem::GetAllPoints();
	Write(876.0f, 278.0f, 200.0f, 32.0f, UTF8_TO_TCHAR(VDS::GetRankName(VDS::GetRank(Points))), 25.0f, Style::White);
	Write(1040.0f, 282.0f, 220.0f, 28.0f, Points > PC->PointsBefore
		? FString::Printf(TEXT("%d points, +%d"), Points, Points - PC->PointsBefore)
		: FString::Printf(TEXT("%d points"), Points), 21.0f, Points > PC->PointsBefore ? Style::Yellow : Style::White, 2);
	RankBar(876.0f, 314.0f, 384.0f, Points, Style::Muted);
	if (bCounts && bCrashed && Job >= 0 && Score >= 1.0)
	{
		const std::string Made = VDS::MakeCode(Job, Score);
		Write(876.0f, 378.0f, 150.0f, 28.0f, TEXT("Code to beat"), 19.0f, Style::Muted);
		Write(1030.0f, 372.0f, 230.0f, 38.0f, UTF8_TO_TCHAR(Made.c_str()), 30.0f, Style::White, 2);
	}

	Into = ELayer::FromBelow;
	Button(870.0f, 444.0f, 184.0f, 66.0f, TEXT("again"), TEXT("No loading, no countdown"), TEXT("DRIVE AGAIN"), Style::Yellow, Style::Ink, 30.0f,
		[this]() { if (Owner.IsValid()) Owner->MenuDriveAgain(); });
	const int32 Next = NextOpenJob(Job);
	Button(1074.0f, 444.0f, 184.0f, 66.0f, TEXT("next"),
		FString::Printf(TEXT("%s, %s"), UVDSChallengeSubsystem::GetModeName(VDS::GetJob(Next).Mode), Roads[VDS::GetJob(Next).Layout]),
		TEXT("NEXT JOB"), Style::White, Style::Ink, 30.0f, [this, Next]() { if (Owner.IsValid()) Owner->MenuNextJob(Next); });
	Button(862.0f, 530.0f, 184.0f, 52.0f, TEXT("setup"), TEXT("Car, weather, time of day, traffic and camera"), TEXT("CHANGE SETUP"),
		Style::InkLight, Style::White, 22.0f, [this]() { if (Owner.IsValid()) Owner->MenuChangeSetup(); });
	Button(1066.0f, 530.0f, 184.0f, 52.0f, TEXT("jobs"), TEXT("All the jobs"), TEXT("JOB BOARD"), Style::InkLight, Style::White, 22.0f,
		[this, Job]() { if (Owner.IsValid()) Owner->MenuOpenJobs(Job); });
	DefaultKey = TEXT("again");
}

void SVDSGameMenu::BuildPause()
{
	using namespace VDSGameMenuParts;
	AVDSSandboxPlayerController* PC = Owner.Get();
	// No arena during replay playback, so there is nothing to restart or set up.
	const bool bArena = PC->GetArena() != nullptr;
	const bool bFree = bArena && PC->GetChallengeMode() == VDS::ChallengeMode::FreePlay;

	Into = ELayer::FromLeft;
	// Past the page at the top, left and bottom, for windows that aren't 16:9.
	Put(-760.0f, -240.0f, 1280.0f, 1200.0f, Style::Slant(Style::Box(Style::Ink)));
	Put(520.0f, -240.0f, 16.0f, 1200.0f, Style::Slant(Style::Stripes()));
	Title(44.0f, 30.0f, 420.0f, TEXT("Paused"), 74.0f, Style::White);
	if (bArena)
	{
		const int32 Layout = UVDSChallengeSubsystem::GetLayoutIndex(PC->GetArena()->ActivePreset);
		Write(46.0f, 118.0f, 420.0f, 28.0f, FString::Printf(TEXT("%s, %s"), UVDSChallengeSubsystem::GetModeName(PC->GetChallengeMode()),
			Roads[FMath::Clamp(Layout, 0, 6)]), 20.0f, Style::Muted);
	}

	float Y = 158.0f;
	const auto Item = [this, &Y](const TCHAR* Key, const TCHAR* Name, TFunction<void()> Act)
	{
		ListItem(Y, 50.0f, Key, Name, TFunction<FString()>(), MoveTemp(Act));
		Y += 56.0f;
	};
	Item(TEXT("resume"), TEXT("Resume"), [this]() { if (Owner.IsValid()) Owner->MenuResume(); });
	if (bArena)
	{
		Item(TEXT("again"), TEXT("Drive again"), [this]() { if (Owner.IsValid()) Owner->MenuDriveAgain(); });
		Item(TEXT("setup"), TEXT("Change setup"), [this]() { if (Owner.IsValid()) Owner->MenuChangeSetup(); });
	}
	Item(TEXT("options"), TEXT("Options"), [this]() { if (Owner.IsValid()) Owner->MenuOptions(); });
	if (bArena) Item(TEXT("title"), TEXT("Main menu"), [this]() { if (Owner.IsValid()) Owner->MenuQuitToTitle(); });
	else
	{
		// A replay: the map has to be loaded again to leave it.
		Item(TEXT("title"), TEXT("Main menu"), [this]() { if (Owner.IsValid()) Owner->MenuQuitToTitle(); });
		Item(TEXT("quit"), TEXT("Quit"), [this]() { if (Owner.IsValid()) Owner->MenuQuit(); });
	}

	if (bFree)
	{
		int32 Number = 0;
		const auto Extra = [this, &Number](const TCHAR* Key, const TCHAR* Name, const TCHAR* Hint, TFunction<void()> Act)
		{
			Button(44.0f + 220.0f * (Number % 2), 462.0f + 60.0f * (Number / 2), 200.0f, 46.0f, Key, Hint, Name,
				Style::InkLight, Style::White, 20.0f, MoveTemp(Act));
			++Number;
		};
		Extra(TEXT("lorries"), TEXT("RUNAWAY LORRIES"), TEXT("Send a wave of them down the road"), [this]() { if (Owner.IsValid()) Owner->MenuRunaway(); });
		Extra(TEXT("look"), PC->bInSpectatorMode ? TEXT("BACK TO THE CAR") : TEXT("LOOK AROUND"), TEXT("Fly a camera while the crash goes on"),
			[this]() { if (Owner.IsValid()) Owner->MenuLookAround(); });
		Extra(TEXT("save"), TEXT("SAVE SCENE"), TEXT("The road and what you placed"), [this]() { if (Owner.IsValid()) Owner->SaveScenario(); });
		Extra(TEXT("load"), TEXT("LOAD SCENE"), TEXT("Brings back the saved scene, ready to build on"), [this]() { if (Owner.IsValid()) Owner->MenuLoadScene(); });
		Extra(TEXT("record"), PC->bRecordingReplay ? TEXT("STOP RECORDING") : TEXT("RECORD REPLAY"), TEXT("Records what happens from now"), [this]()
		{
			if (!Owner.IsValid()) return;
			Owner->ToggleReplayRecord();
			Rebuild();
		});
		Extra(TEXT("play"), TEXT("PLAY REPLAY"), TEXT("Plays the last one recorded"), [this]() { if (Owner.IsValid()) Owner->MenuPlayReplay(); });
	}
	WriteLive(44.0f, 646.0f, 440.0f, 26.0f, [this]() { return Owner.IsValid() ? Owner->StatusToast : FString(); }, 19.0f, Style::Amber);
	DefaultKey = TEXT("resume");

	if (!bArena) return;
	Into = ELayer::FromRight;
	Fill(810.0f, 70.0f, 1230.0f, 530.0f, Style::Ink);
	Write(838.0f, 86.0f, 440.0f, 32.0f, TEXT("CHANGE IT NOW, NO RESTART"), 24.0f, Style::Yellow);
	const auto Row = [this, PC](int32 Number, const TCHAR* Name, const TCHAR* Key, int32 FVDSRunSetup::*Member,
		TConstArrayView<const TCHAR*> Names, const TCHAR* Icons, float W)
	{
		const float Top = 124.0f + 116.0f * Number;
		Write(838.0f, Top, 300.0f, 24.0f, Name, 18.0f, Style::White);
		for (int32 i = 0; i < Names.Num(); ++i)
		{
			Tile(838.0f + (W + 12.0f) * i, Top + 24.0f, W, 82.0f, FString::Printf(TEXT("%s%d"), Key, i), Names[i],
				Icons ? FString::Printf(TEXT("Icons/%s%d"), Icons, i) : FString(), Icons ? FString() : FString(SlowBig[FMath::Min(i, 2)]),
				Names[i], PC->Setup.*Member == i, [this, Member, i]()
				{
					if (!Owner.IsValid()) return;
					Owner->PickSetup(Member, i);
					Owner->ApplyLiveSetup();
					Rebuild();
				});
		}
	};
	Row(0, TEXT("Camera"), TEXT("camera"), &FVDSRunSetup::Camera, MakeArrayView(Cameras), TEXT("Camera"), 126.0f);
	Row(1, TEXT("Slow motion"), TEXT("slow"), &FVDSRunSetup::SlowMo, MakeArrayView(SlowNames), nullptr, 126.0f);
	Row(2, TEXT("Weather"), TEXT("weather"), &FVDSRunSetup::Weather, MakeArrayView(Weathers), TEXT("Weather"), 92.0f);
	Row(3, TEXT("Time of day"), TEXT("time"), &FVDSRunSetup::Time, MakeArrayView(Times), TEXT("Time"), 92.0f);
}

void SVDSGameMenu::BuildOptions()
{
	using namespace VDSGameMenuParts;
	AVDSSandboxPlayerController* PC = Owner.Get();
	UVDSPlayerSettings* Settings = UVDSPlayerSettings::Get();
	TopBand();
	Into = ELayer::FromLeft;
	Title(44.0f, 28.0f, 700.0f, TEXT("Options"), 54.0f, Style::White);

	Into = ELayer::FromBelow;
	float Y = 108.0f;
	const auto Row = [this, &Y](const TCHAR* Name, const TCHAR* Key, TConstArrayView<const TCHAR*> Names, int32 Chosen, TFunction<void(int32)> Set)
	{
		Fill(48.0f, Y, 770.0f, 54.0f, Style::Ink);
		Write(70.0f, Y + 12.0f, 300.0f, 32.0f, Name, 23.0f, Style::White);
		const float W = 140.0f;
		for (int32 i = 0; i < Names.Num(); ++i)
		{
			const float X = 810.0f - (W + 10.0f) * (Names.Num() - i) + 2.0f;
			const int32 Index = AddTile(X, Y + 7.0f, W, 40.0f, FString::Printf(TEXT("%s%d"), Key, i),
				FString::Printf(TEXT("%s: %s"), Name, Names[i]), [this, Set, i]()
				{
					Set(i);
					Rebuild();
				});
			const bool bOn = i == Chosen;
			Fill(X, Y + 7.0f, W, 40.0f, bOn ? Style::Yellow : Style::InkLight);
			Write(X, Y + 14.0f, W, 28.0f, Names[i], 19.0f, bOn ? Style::Ink : Style::White, 1);
			FocusFrame(Index, X - 5.0f, Y + 2.0f, W + 10.0f, 50.0f, 4.0f, Style::White);
		}
		Y += 60.0f;
	};

	static const TCHAR* const Gores[] = { TEXT("Off"), TEXT("Low"), TEXT("Full") };
	static const TCHAR* const Movements[] = { TEXT("Calm"), TEXT("Full") };
	static const TCHAR* const People[] = { TEXT("Pavements"), TEXT("Shoulders too"), TEXT("Crossing too") };
	static const TCHAR* const OffOn[] = { TEXT("Off"), TEXT("On") };
	Row(TEXT("Gore"), TEXT("gore"), MakeArrayView(Gores), FMath::Clamp(Settings->GoreLevel, 0, 2), [](int32 Value)
	{
		UVDSPlayerSettings* Saved = UVDSPlayerSettings::Get();
		Saved->GoreLevel = Value;
		Saved->bGoreAsked = true;
		Saved->bKeepChoices = true;
		if (IConsoleVariable* Gore = IConsoleManager::Get().FindConsoleVariable(TEXT("vds.Gore"))) Gore->Set(Value, ECVF_SetByConsole);
		VDSGraphics::Save();
	});
	Row(TEXT("Menu movement"), TEXT("movement"), MakeArrayView(Movements), Settings->bCalmMenus ? 0 : 1, [](int32 Value)
	{
		UVDSPlayerSettings::Get()->bCalmMenus = Value == 0;
		UVDSPlayerSettings::Get()->bKeepChoices = true;
		VDSGraphics::Save();
	});
	Row(TEXT("People near the road"), TEXT("people"), MakeArrayView(People), RoadPeople(), [](int32 Value)
	{
		if (IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(TEXT("vds.RoadPeople"))) Variable->Set(Value, ECVF_SetByConsole);
		// Saved only from here, not when the console has set it.
		UVDSPlayerSettings* Saved = UVDSPlayerSettings::Get();
		Saved->RoadPeople = Value;
		Saved->bGameplayChosen = true;
		VDSGraphics::Save();
	});
	Row(TEXT("Slow motion on impact"), TEXT("impact"), MakeArrayView(OffOn), PC->Setup.SlowMo == 1 ? 1 : 0, [this](int32 Value)
	{
		if (!Owner.IsValid()) return;
		Owner->PickSetup(&FVDSRunSetup::SlowMo, Value);
		Owner->ApplyLiveSetup();
	});
	Row(TEXT("Frame rate counter"), TEXT("fps"), MakeArrayView(OffOn), Settings->bShowFps ? 1 : 0, [](int32 Value)
	{
		UVDSPlayerSettings::Get()->bShowFps = Value != 0;
		VDSGraphics::Save();
	});

	static const TCHAR* const VolumeNames[] = { TEXT("Volume"), TEXT("Effects volume"), TEXT("Music volume"), TEXT("Menu volume") };
	static_assert(UE_ARRAY_COUNT(VolumeNames) == UVDSPlayerSettings::VolumeCount, "A name for each volume");
	for (int32 v = 0; v < UVDSPlayerSettings::VolumeCount; ++v)
	{
		IConsoleVariable* Volume = IConsoleManager::Get().FindConsoleVariable(UVDSPlayerSettings::GetVolumeCVar(v));
		if (!Volume) continue;
		const int32 Tenths = FMath::Clamp(FMath::RoundToInt32(Volume->GetFloat() * 10.0f), 0, 10);
		const auto Set = [this, v, Volume](int32 Value)
		{
			const float Level = FMath::Clamp(Value, 0, 10) * 0.1f;
			Volume->Set(Level, ECVF_SetByConsole);
			UVDSPlayerSettings::Get()->VolumeSetting(v) = Level;
			VDSGraphics::Save();
			Rebuild();
		};
		Fill(48.0f, Y, 770.0f, 54.0f, Style::Ink);
		Write(70.0f, Y + 12.0f, 300.0f, 32.0f, VolumeNames[v], 23.0f, Style::White);
		const float X = 360.0f;
		// A press goes up a step, and round to silent from the top.
		const int32 Index = AddTile(X, Y + 7.0f, 440.0f, 40.0f, FString::Printf(TEXT("volume%d"), v),
			TEXT("Left and right change it"), [Set, Tenths]() { Set(Tenths >= 10 ? 0 : Tenths + 1); });
		Tiles[Index].Step = [Set, Tenths](int32 Direction) { Set(Tenths + Direction); };
		Fill(X, Y + 7.0f, 440.0f, 40.0f, Style::InkLight);
		Write(X + 12.0f, Y + 12.0f, 30.0f, 30.0f, TEXT("<"), 23.0f, Style::White);
		Write(X + 398.0f, Y + 12.0f, 30.0f, 30.0f, TEXT(">"), 23.0f, Style::White, 2);
		Fill(X + 54.0f, Y + 21.0f, 260.0f, 12.0f, Style::Line);
		Fill(X + 54.0f, Y + 21.0f, 26.0f * Tenths, 12.0f, Style::Yellow);
		Write(X + 320.0f, Y + 13.0f, 70.0f, 28.0f, FString::Printf(TEXT("%d%%"), Tenths * 10), 21.0f, Style::White, 2);
		FocusFrame(Index, X - 5.0f, Y + 2.0f, 450.0f, 50.0f, 4.0f, Style::White);
		Y += 60.0f;
	}

	Into = ELayer::FromRight;
	Fill(870.0f, 12.0f, 1170.0f, 664.0f, Style::Ink);
	const auto Page = [this](float Top, const TCHAR* Key, const TCHAR* Name, const TCHAR* Hint, EVDSSettingsPage Start)
	{
		Button(930.0f, Top, 290.0f, 56.0f, Key, Hint, Name, Style::InkLight, Style::White, 26.0f,
			[this, Start]() { if (Owner.IsValid()) Owner->OpenSettingsPage(Start); });
	};
	Page(130.0f, TEXT("graphics"), TEXT("GRAPHICS"), TEXT("Display, quality, colours and crash effects"), EVDSSettingsPage::Graphics);
	Page(206.0f, TEXT("controls"), TEXT("CONTROLS"), TEXT("Keyboard, mouse and gamepad"), EVDSSettingsPage::Controls);
	Page(282.0f, TEXT("credits"), TEXT("CREDITS"), TEXT("Who made what, and the licences"), EVDSSettingsPage::Credits);
	Button(930.0f, 590.0f, 290.0f, 56.0f, TEXT("back"), TEXT(""), TEXT("BACK"), Style::Yellow, Style::Ink, 30.0f, [this]() { Back(); });
	DefaultKey = TEXT("gore1");
}

void SVDSGameMenu::BuildEnterCode()
{
	using namespace VDSGameMenuParts;
	TopBand();
	Into = ELayer::FromLeft;
	Title(44.0f, 28.0f, 700.0f, TEXT("Beat a code"), 54.0f, Style::White);

	Into = ELayer::FromBelow;
	for (int32 i = 0; i < CodeLetters; ++i)
	{
		const float X = 260.0f + 92.0f * i + (i >= 4 ? 40.0f : 0.0f);
		Fill(X, 116.0f, 80.0f, 88.0f, Style::Ink);
		Frame(X, 116.0f, 80.0f, 88.0f, 3.0f, i == Code.Len() ? Style::Yellow : Style::Line);
		if (i < Code.Len()) Write(X, 128.0f, 80.0f, 70.0f, Code.Mid(i, 1), 56.0f, Style::White, 1);
	}
	Fill(633.0f, 157.0f, 22.0f, 6.0f, Style::Muted);

	const VDS::CodeRead Read = ReadTyped(Code);
	const bool bGood = Code.Len() == CodeLetters && Read.Result == VDS::CodeResult::Good && Read.Job >= 0;
	FString Says = TEXT("Type the eight characters of the code, or pick them here");
	if (Code.Len() == CodeLetters)
	{
		if (bGood)
		{
			const VDS::Job& Job = VDS::GetJob(Read.Job);
			Says = FString::Printf(TEXT("%s, %s: beat %s"), UVDSChallengeSubsystem::GetModeName(Job.Mode), Roads[Job.Layout], *Money(Read.Score));
		}
		else if (Read.Result == VDS::CodeResult::OtherVersion)
		{
			Says = FString::Printf(TEXT("From another version of the game. Its total was %s"), *Money(Read.Score));
		}
		else
		{
			Says = TEXT("That is not a code");
		}
	}
	Write(240.0f, 220.0f, 800.0f, 34.0f, Says, 24.0f, bGood ? Style::Yellow : Style::White, 1);

	for (int32 i = 0; i < 32; ++i)
	{
		const float X = 326.0f + 80.0f * (i % 8);
		const float Y = 272.0f + 70.0f * (i / 8);
		const FString Character = FString(Alphabet).Mid(i, 1);
		const int32 Index = AddTile(X, Y, 68.0f, 58.0f, TEXT("letter") + Character, FString(), [this, i]() { TypeCode(Alphabet[i]); });
		Fill(X, Y, 68.0f, 58.0f, Style::InkLight);
		Write(X, Y + 9.0f, 68.0f, 44.0f, Character, 34.0f, Style::White, 1);
		FocusFrame(Index, X - 5.0f, Y - 5.0f, 78.0f, 68.0f, 4.0f, Style::White);
	}
	Button(340.0f, 580.0f, 160.0f, 56.0f, TEXT("erase"), TEXT("Takes off the last one"), TEXT("DELETE"), Style::InkLight, Style::White, 24.0f,
		[this]() { EraseCode(false); }, Code.Len() > 0);
	Button(520.0f, 580.0f, 160.0f, 56.0f, TEXT("clear"), TEXT("Starts again"), TEXT("CLEAR"), Style::InkLight, Style::White, 24.0f,
		[this]() { EraseCode(true); }, Code.Len() > 0);
	Button(720.0f, 576.0f, 240.0f, 64.0f, TEXT("open"), TEXT("Set up that job"), TEXT("OPEN"), Style::Yellow, Style::Ink, 34.0f,
		[this, Read]() { if (Owner.IsValid()) Owner->MenuAcceptCode(Read.Job, static_cast<double>(Read.Score)); }, bGood);
	DefaultKey = TEXT("letter0");
}

void SVDSGameMenu::BuildFooter()
{
	using namespace VDSGameMenuParts;
	Into = ELayer::Front;
	AVDSSandboxPlayerController* PC = Owner.Get();
	const VDS::MenuScreen Screen = PC->Flow.GetScreen();
	const bool bBuild = Screen == VDS::MenuScreen::Build;
	const bool bNoBack = Screen == VDS::MenuScreen::Title || Screen == VDS::MenuScreen::FirstStart;
	// Past the page at the sides and bottom, for windows that aren't 16:9.
	Fill(-760.0f, PageFootY, 2800.0f, 300.0f, Style::Ink);
	WriteLive(44.0f, PageFootY + 10.0f, 820.0f, 28.0f, [this, bBuild, bNoBack]()
	{
		if (bBuild)
		{
			return FString(bPad
				? TEXT("Left stick: point    A: place    X: take away    LB/RB: turn    D-pad: tray    B: back")
				: TEXT("Click: place    Right click: take away    Wheel: turn    W A S D: move view    Esc: back"));
		}
		FString Keys = bPad ? TEXT("D-pad: move    A: select") : TEXT("Arrows: move    Enter: select");
		if (!bNoBack) Keys += bPad ? TEXT("    B: back") : TEXT("    Esc: back");
		// DirectX 12 compiles most shaders on the first start after an install or a new driver. DirectX 11 reports none.
		if (const uint32 ShadersLeft = FShaderPipelineCache::NumPrecompilesRemaining())
		{
			Keys += FString::Printf(TEXT("    Preparing graphics: %u left"), ShadersLeft);
		}
		return Keys;
	}, 18.0f, Style::White);
	WriteLive(760.0f, PageFootY + 10.0f, 476.0f, 28.0f, [this]()
	{
		return Tiles.IsValidIndex(Focus) ? Tiles[Focus].Hint : FString();
	}, 18.0f, Style::Muted, 2);
}

// --- Input ---

void SVDSGameMenu::SetFocus(int32 Index)
{
	if (Index == Focus || !Tiles.IsValidIndex(Index) || !Tiles[Index].Area.bEnabled || !Owner.IsValid()) return;
	Focus = Index;
	if (Tiles[Index].Key != TEXT("quit")) bQuitArmed = false;
	Owner->MenuFocus[static_cast<int32>(Owner->Flow.GetScreen())] = Tiles[Index].Key;
	VDSMenuAudio::PlayMenuSound(Owner.Get(), TEXT("move"));
}

void SVDSGameMenu::Navigate(VDS::MenuDirection Direction)
{
	if (!Tiles.IsValidIndex(Focus) || !Owner.IsValid()) return;
	// A stepped row keeps left and right for its value.
	if (Tiles[Focus].Step && (Direction == VDS::MenuDirection::Left || Direction == VDS::MenuDirection::Right))
	{
		VDSMenuAudio::PlayMenuSound(Owner.Get(), TEXT("move"));
		const TFunction<void(int32)> Step = Tiles[Focus].Step;
		Step(Direction == VDS::MenuDirection::Left ? -1 : 1);
		return;
	}
	std::vector<VDS::MenuTile> Areas;
	for (const FTile& Each : Tiles)
	{
		Areas.push_back(Each.Area);
	}
	const int32 Next = VDS::NextTile(Areas, Focus, Direction);
	if (Next == Focus) return;
	SetFocus(Next);
	// Along the tray, the piece under the focus is the one in hand.
	if (Tiles.IsValidIndex(Focus) && Tiles[Focus].Piece != INDEX_NONE)
	{
		Owner->SelectBrush(static_cast<EVDSStagingBrush>(Tiles[Focus].Piece));
		Rebuild();
	}
}

void SVDSGameMenu::Press(int32 Index)
{
	if (!Tiles.IsValidIndex(Index) || !Tiles[Index].Area.bEnabled || !Tiles[Index].Act) return;
	VDSMenuAudio::PlayMenuSound(Owner.Get(), TEXT("select"));
	// A copy, as the screen may be rebuilt by it.
	const TFunction<void()> Act = Tiles[Index].Act;
	Act();
}

void SVDSGameMenu::Back()
{
	if (AVDSSandboxPlayerController* PC = Owner.Get())
	{
		VDSMenuAudio::PlayMenuSound(Owner.Get(), TEXT("back"));
		PC->MenuBack();
	}
}

void SVDSGameMenu::TypeCode(TCHAR Character)
{
	using namespace VDSGameMenuParts;
	TCHAR Typed = FChar::ToUpper(Character);
	if (Typed == TEXT('I') || Typed == TEXT('L')) Typed = TEXT('1');
	if (Typed == TEXT('O')) Typed = TEXT('0');
	int32 Found = INDEX_NONE;
	if (!Owner.IsValid() || Code.Len() >= CodeLetters || !FString(Alphabet).FindChar(Typed, Found)) return;
	Code.AppendChar(Typed);
	VDSMenuAudio::PlayMenuSound(Owner.Get(), TEXT("tick"));
	// A full, good code is one press from its job.
	if (Code.Len() == CodeLetters && ReadTyped(CodeWithDash(Code)).Result == VDS::CodeResult::Good)
	{
		Owner->MenuFocus[static_cast<int32>(VDS::MenuScreen::EnterCode)] = TEXT("open");
	}
	Rebuild();
}

void SVDSGameMenu::EraseCode(bool bAll)
{
	if (bAll) Code.Reset();
	else if (!Code.IsEmpty()) Code.LeftChopInline(1);
	Rebuild();
}

bool SVDSGameMenu::PointerRay(FVector& Origin, FVector& Direction) const
{
	const AVDSSandboxPlayerController* PC = Owner.Get();
	if (!PC || PointerAt.Y >= VDSGameMenuParts::TrayY) return false;
	int32 Width = 0;
	int32 Height = 0;
	PC->GetViewportSize(Width, Height);
	const FVector2f Size = FVector2f(GetTickSpaceGeometry().GetLocalSize());
	if (Size.X < 1.0f || Size.Y < 1.0f) return false;
	const FVector2f Page = FVector2f(VDSMenuStyle::PageSize);
	const float Scale = FMath::Min(Size.X / Page.X, Size.Y / Page.Y);
	const FVector2f Local = (Size - Page * Scale) * 0.5f + PointerAt * Scale;
	return PC->DeprojectScreenPositionToWorld(Local.X / Size.X * Width, Local.Y / Size.Y * Height, Origin, Direction);
}

void SVDSGameMenu::PlaceAtPointer()
{
	FVector Origin, Direction;
	if (!PointerRay(Origin, Direction)) return;
	VDSMenuAudio::PlayMenuSound(Owner.Get(), TEXT("select"));
	Owner->PlaceFromView(Origin, Direction);
	Rebuild();
}

void SVDSGameMenu::RemoveAtPointer()
{
	FVector Origin, Direction;
	if (!PointerRay(Origin, Direction)) return;
	VDSMenuAudio::PlayMenuSound(Owner.Get(), TEXT("back"));
	Owner->RemoveFromView(Origin, Direction);
	Rebuild();
}

FReply SVDSGameMenu::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	// Leave Alt+F4 and Alt+Enter to the engine.
	if (Event.IsAltDown() && (Key == EKeys::F4 || Key == EKeys::Enter))
	{
		return FReply::Unhandled();
	}
	AVDSSandboxPlayerController* PC = Owner.Get();
	if (!PC) return FReply::Handled();
	bPad = Key.IsGamepadKey();
	const VDS::MenuScreen Screen = PC->Flow.GetScreen();
	const bool bBuild = Screen == VDS::MenuScreen::Build;
	// W, A, S and D move the view while building, and are typed in a code.
	const bool bLetters = !bBuild && Screen != VDS::MenuScreen::EnterCode;
	if (bBuild)
	{
		const FKey Fly[4] = { EKeys::W, EKeys::S, EKeys::A, EKeys::D };
		for (int32 i = 0; i < 4; ++i)
		{
			if (Key == Fly[i])
			{
				bHeld[i] = true;
				return FReply::Handled();
			}
		}
		// The left stick moves the pointer here, not the focus.
		if (Key == EKeys::Gamepad_LeftStick_Up || Key == EKeys::Gamepad_LeftStick_Down
			|| Key == EKeys::Gamepad_LeftStick_Left || Key == EKeys::Gamepad_LeftStick_Right) return FReply::Handled();
	}

	if (Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up || Key == EKeys::Gamepad_LeftStick_Up || (bLetters && Key == EKeys::W))
	{
		Navigate(VDS::MenuDirection::Up);
	}
	else if (Key == EKeys::Down || Key == EKeys::Gamepad_DPad_Down || Key == EKeys::Gamepad_LeftStick_Down || (bLetters && Key == EKeys::S))
	{
		Navigate(VDS::MenuDirection::Down);
	}
	else if (Key == EKeys::Left || Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_LeftStick_Left || (bLetters && Key == EKeys::A))
	{
		Navigate(VDS::MenuDirection::Left);
	}
	else if (Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Right || Key == EKeys::Gamepad_LeftStick_Right || (bLetters && Key == EKeys::D))
	{
		Navigate(VDS::MenuDirection::Right);
	}
	else if (Screen == VDS::MenuScreen::EnterCode && Key == EKeys::BackSpace)
	{
		EraseCode(false);
	}
	else if (Event.IsRepeat())
	{
		// The press that opened the screen keeps repeating into it.
	}
	else if (Screen == VDS::MenuScreen::EnterCode && Key == EKeys::SpaceBar)
	{
		// Spaces in a code are ignored.
	}
	else if (Screen == VDS::MenuScreen::Results && ScreenAge < 0.4f && Key != EKeys::R)
	{
		// The results come up by themselves, so a tap of the handbrake must not leave them at once.
	}
	else if (Key == EKeys::Enter || Key == EKeys::SpaceBar || Key == EKeys::Gamepad_FaceButton_Bottom)
	{
		if (bBuild && (!Tiles.IsValidIndex(Focus) || Tiles[Focus].Piece != INDEX_NONE)) PlaceAtPointer();
		else Press(Focus);
	}
	else if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right)
	{
		Back();
	}
	else if (Screen == VDS::MenuScreen::Pause && (Key == EKeys::P || Key == EKeys::Gamepad_Special_Right))
	{
		PC->MenuResume();
	}
	else if ((Screen == VDS::MenuScreen::Results || Screen == VDS::MenuScreen::Pause) && Key == EKeys::R)
	{
		PC->MenuDriveAgain();
	}
	else if (bBuild && (Key == EKeys::Gamepad_FaceButton_Left || Key == EKeys::Delete))
	{
		RemoveAtPointer();
	}
	else if (bBuild && (Key == EKeys::Q || Key == EKeys::Gamepad_LeftShoulder))
	{
		PC->RotatePlacementCCW();
	}
	else if (bBuild && (Key == EKeys::Z || Key == EKeys::Gamepad_RightShoulder))
	{
		PC->RotatePlacementCW();
	}
	else if (bBuild)
	{
		const FKey Numbers[8] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight };
		for (int32 i = 0; i < 8; ++i)
		{
			if (Key != Numbers[i]) continue;
			PC->SelectBrush(static_cast<EVDSStagingBrush>(i));
			PC->MenuFocus[static_cast<int32>(Screen)] = FString::Printf(TEXT("piece%d"), i);
			Rebuild();
			break;
		}
	}
	// Everything is handled: an unhandled key would bubble to the game viewport.
	return FReply::Handled();
}

FReply SVDSGameMenu::OnKeyUp(const FGeometry& MyGeometry, const FKeyEvent& Event)
{
	const FKey Key = Event.GetKey();
	const FKey Fly[4] = { EKeys::W, EKeys::S, EKeys::A, EKeys::D };
	for (int32 i = 0; i < 4; ++i)
	{
		if (Key == Fly[i]) bHeld[i] = false;
	}
	return FReply::Handled();
}

FReply SVDSGameMenu::OnKeyChar(const FGeometry& MyGeometry, const FCharacterEvent& Event)
{
	if (Owner.IsValid() && Owner->Flow.GetScreen() == VDS::MenuScreen::EnterCode)
	{
		bPad = false;
		TypeCode(Event.GetCharacter());
	}
	return FReply::Handled();
}

FReply SVDSGameMenu::OnAnalogValueChanged(const FGeometry& MyGeometry, const FAnalogInputEvent& Event)
{
	const FKey Key = Event.GetKey();
	const float Value = Event.GetAnalogValue();
	if (Key == EKeys::Gamepad_LeftX) LeftStick.X = Value;
	else if (Key == EKeys::Gamepad_LeftY) LeftStick.Y = Value;
	else if (Key == EKeys::Gamepad_RightX) RightStick.X = Value;
	else if (Key == EKeys::Gamepad_RightY) RightStick.Y = Value;
	if (FMath::Abs(Value) > 0.5f) bPad = true;
	return FReply::Handled();
}

void SVDSGameMenu::OnFocusLost(const FFocusEvent& Event)
{
	for (bool& bKey : bHeld) bKey = false;
	LeftStick = FVector2f::ZeroVector;
	RightStick = FVector2f::ZeroVector;
}

int32 SVDSGameMenu::HitTile(const FVector2f& At) const
{
	for (int32 i = 0; i < Tiles.Num(); ++i)
	{
		const VDS::MenuTile& Area = Tiles[i].Area;
		if (Area.bEnabled && At.X >= Area.X && At.X < Area.X + Area.W && At.Y >= Area.Y && At.Y < Area.Y + Area.H) return i;
	}
	return INDEX_NONE;
}

FVector2f SVDSGameMenu::ToPage(const FGeometry& Geometry, const FPointerEvent& Event) const
{
	const FVector2f Local = FVector2f(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()));
	const FVector2f Size = FVector2f(Geometry.GetLocalSize());
	const FVector2f Page = FVector2f(VDSMenuStyle::PageSize);
	const float Scale = FMath::Max(KINDA_SMALL_NUMBER, FMath::Min(Size.X / Page.X, Size.Y / Page.Y));
	return (Local - (Size - Page * Scale) * 0.5f) / Scale;
}

FReply SVDSGameMenu::OnMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& Event)
{
	bPad = false;
	const FVector2f At = ToPage(MyGeometry, Event);
	const FKey Used = Event.GetEffectingButton();
	const bool bBuild = Owner.IsValid() && Owner->Flow.GetScreen() == VDS::MenuScreen::Build;
	Pressed = Used == EKeys::LeftMouseButton ? HitTile(At) : INDEX_NONE;
	bPressedRoad = bBuild && Pressed == INDEX_NONE && At.Y < VDSGameMenuParts::TrayY
		&& (Used == EKeys::LeftMouseButton || Used == EKeys::RightMouseButton);
	return FReply::Handled();
}

FReply SVDSGameMenu::OnMouseButtonDoubleClick(const FGeometry& MyGeometry, const FPointerEvent& Event)
{
	// Slate sends this instead of the second press of a quick pair.
	return OnMouseButtonDown(MyGeometry, Event);
}

FReply SVDSGameMenu::OnMouseButtonUp(const FGeometry& MyGeometry, const FPointerEvent& Event)
{
	const FVector2f At = ToPage(MyGeometry, Event);
	const FKey Used = Event.GetEffectingButton();
	const int32 Down = Pressed;
	const bool bRoad = bPressedRoad;
	Pressed = INDEX_NONE;
	bPressedRoad = false;
	if (bRoad)
	{
		PointerAt = At;
		if (Used == EKeys::LeftMouseButton) PlaceAtPointer();
		else if (Used == EKeys::RightMouseButton) RemoveAtPointer();
		return FReply::Handled();
	}
	if (Used != EKeys::LeftMouseButton || Down == INDEX_NONE || HitTile(At) != Down) return FReply::Handled();
	SetFocus(Down);
	if (Tiles[Down].Step)
	{
		// The left half steps down, the right half up.
		VDSMenuAudio::PlayMenuSound(Owner.Get(), TEXT("select"));
		const TFunction<void(int32)> Step = Tiles[Down].Step;
		Step(At.X < Tiles[Down].Area.X + Tiles[Down].Area.W * 0.5f ? -1 : 1);
	}
	else
	{
		Press(Down);
	}
	return FReply::Handled();
}

FReply SVDSGameMenu::OnMouseMove(const FGeometry& MyGeometry, const FPointerEvent& Event)
{
	// Only a moving mouse selects, so a resting cursor does not fight the keys.
	if (Event.GetCursorDelta().IsZero()) return FReply::Handled();
	bPad = false;
	const FVector2f At = ToPage(MyGeometry, Event);
	if (Owner.IsValid() && Owner->Flow.GetScreen() == VDS::MenuScreen::Build)
	{
		PointerAt = At;
		if (Event.IsMouseButtonDown(EKeys::MiddleMouseButton))
		{
			const FVector2f Delta = FVector2f(Event.GetCursorDelta());
			DragLook += FVector2f(Delta.X, -Delta.Y) * 0.25f;
		}
	}
	SetFocus(HitTile(At));
	return FReply::Handled();
}

FReply SVDSGameMenu::OnMouseWheel(const FGeometry& MyGeometry, const FPointerEvent& Event)
{
	AVDSSandboxPlayerController* PC = Owner.Get();
	if (PC && PC->Flow.GetScreen() == VDS::MenuScreen::Build)
	{
		if (Event.GetWheelDelta() > 0.0f) PC->RotatePlacementCW();
		else PC->RotatePlacementCCW();
	}
	return FReply::Handled();
}

void SVDSGameMenu::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	using namespace VDSGameMenuParts;
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	AVDSSandboxPlayerController* PC = Owner.Get();
	if (!PC) return;

	// Alt-tab and window changes can leave focus elsewhere.
	FSlateApplication& Slate = FSlateApplication::Get();
	if (Slate.IsActive() && !HasAnyUserFocus().IsSet())
	{
		Slate.SetAllUserFocus(SharedThis(this));
	}

	// Panels slide in by position only.
	SlideAge += InDeltaTime;
	ScreenAge += InDeltaTime;
	const float Left = 1.0f - FMath::Clamp(SlideAge / SlideSeconds, 0.0f, 1.0f);
	const float Out = Left * Left;
	const FVector2f Offsets[4] = { FVector2f::ZeroVector, FVector2f(-90.0f * Out, 0.0f), FVector2f(90.0f * Out, 0.0f), FVector2f(0.0f, 40.0f * Out) };
	for (int32 i = 1; i < 4; ++i)
	{
		Layers[i]->SetRenderTransform(TOptional<FSlateRenderTransform>(FSlateRenderTransform(Offsets[i])));
	}

	const VDS::MenuScreen Screen = PC->Flow.GetScreen();
	if (Screen == VDS::MenuScreen::Results)
	{
		CountAge += InDeltaTime;
		if (CountAge < CountSeconds && ResultTotal > 0.0 && CountAge >= NextTickAge)
		{
			NextTickAge = CountAge + 0.08f;
			VDSMenuAudio::PlayMenuSound(Owner.Get(), TEXT("tick"));
		}
		if (CountAge >= CountSeconds && !bSounded)
		{
			bSounded = true;
			if (MedalToSound > 0) VDSMenuAudio::PlayMenuSound(Owner.Get(), TEXT("medal"));
			if (AimsToSound > 0) VDSMenuAudio::PlayMenuSound(Owner.Get(), TEXT("aim"));
		}
	}

	const auto Dead = [](const FVector2f& Stick) { return Stick.Size() < 0.2f ? FVector2f::ZeroVector : Stick; };
	const FVector2f Look = Dead(RightStick);
	if (Screen == VDS::MenuScreen::Build)
	{
		const FVector2f Point = Dead(LeftStick);
		if (!Point.IsZero())
		{
			PointerAt.X = FMath::Clamp(PointerAt.X + Point.X * 500.0f * InDeltaTime, 0.0f, 1280.0f);
			PointerAt.Y = FMath::Clamp(PointerAt.Y - Point.Y * 500.0f * InDeltaTime, 0.0f, TrayY - 6.0f);
		}
		if (Pointer) Pointer->SetRenderTransform(TOptional<FSlateRenderTransform>(FSlateRenderTransform(PointerAt)));
		const FVector2D Move((bHeld[0] ? 1.0 : 0.0) - (bHeld[1] ? 1.0 : 0.0), (bHeld[3] ? 1.0 : 0.0) - (bHeld[2] ? 1.0 : 0.0));
		PC->MoveMenuCamera(Move, FVector2D(Look.X * 90.0f * InDeltaTime + DragLook.X, Look.Y * 60.0f * InDeltaTime + DragLook.Y), InDeltaTime);
		DragLook = FVector2f::ZeroVector;
	}
	else if (Screen == VDS::MenuScreen::Results && !Look.IsZero())
	{
		PC->MoveMenuCamera(FVector2D::ZeroVector, FVector2D(Look.X * 90.0f * InDeltaTime, Look.Y * 60.0f * InDeltaTime), InDeltaTime);
	}
}
