// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).

#include "VDSMenuStyle.h"
#include "Brushes/SlateDynamicImageBrush.h"
#include "Fonts/CompositeFont.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/Paths.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Rendering/SlateRenderTransform.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	FLinearColor Hex(uint8 R, uint8 G, uint8 B)
	{
		return FLinearColor::FromSRGBColor(FColor(R, G, B));
	}

	/** Fills a shape given as points from 0 to 1 across the widget, as a fan from the first. */
	void FillShape(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry, TConstArrayView<FVector2f> Points, const FLinearColor& Colour)
	{
		const FSlateBrush* White = VDSMenuStyle::Plain();
		const FSlateResourceHandle Handle = FSlateApplication::Get().GetRenderer()->GetResourceHandle(*White);
		const FSlateRenderTransform Transform = Geometry.GetAccumulatedRenderTransform();
		const FVector2f Size = FVector2f(Geometry.GetLocalSize());
		TArray<FSlateVertex> Vertices;
		TArray<SlateIndex> Indices;
		for (const FVector2f& Point : Points)
		{
			Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(Transform, Point * Size, FVector2f(0.5f, 0.5f), Colour.ToFColor(true)));
		}
		for (int32 i = 1; i + 1 < Points.Num(); ++i)
		{
			Indices.Add(0);
			Indices.Add(static_cast<SlateIndex>(i));
			Indices.Add(static_cast<SlateIndex>(i + 1));
		}
		FSlateDrawElement::MakeCustomVerts(Out, Layer, Handle, Vertices, Indices, nullptr, 0, 0);
	}

	/** Yellow with slanted ink stripes. */
	class SVDSStripes : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SVDSStripes) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&) { SetClipping(EWidgetClipping::ClipToBounds); }
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(16.0, 16.0); }
		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override
		{
			const FVector2f Size = FVector2f(Geometry.GetLocalSize());
			if (Size.X < 1.0f || Size.Y < 1.0f) return Layer;
			FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(), VDSMenuStyle::Plain(), ESlateDrawEffect::None, VDSMenuStyle::Yellow);
			constexpr float Step = 44.0f; // along the wider way
			const bool bTall = Size.Y > Size.X;
			const float Long = bTall ? Size.Y : Size.X;
			const float Lean = 0.7f * (bTall ? Size.X : Size.Y);
			for (float At = -Lean; At < Long; At += Step)
			{
				const float A = At / Long, B = (At + 0.5f * Step) / Long, L = Lean / Long;
				const FVector2f Points[4] = { { A, 1.0f }, { B, 1.0f }, { B + L, 0.0f }, { A + L, 0.0f } };
				const FVector2f Turned[4] = { { 1.0f, A }, { 1.0f, B }, { 0.0f, B + L }, { 0.0f, A + L } };
				FillShape(Out, Layer + 1, Geometry, bTall ? MakeArrayView(Turned) : MakeArrayView(Points), VDSMenuStyle::Ink);
			}
			return Layer + 1;
		}
	};

	class SVDSHexagon : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SVDSHexagon) : _Colour(FLinearColor::White), _Pixels(30.0f) {}
			SLATE_ARGUMENT(FLinearColor, Colour)
			SLATE_ARGUMENT(float, Pixels)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Colour = InArgs._Colour;
			Pixels = InArgs._Pixels;
		}
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(Pixels * 1.13, Pixels); }
		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Out,
			int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override
		{
			static const FVector2f Points[6] = { { 0.25f, 0.03f }, { 0.75f, 0.03f }, { 1.0f, 0.5f }, { 0.75f, 0.97f }, { 0.25f, 0.97f }, { 0.0f, 0.5f } };
			FillShape(Out, Layer, Geometry, MakeArrayView(Points), Colour * Style.GetColorAndOpacityTint());
			return Layer;
		}

	private:
		FLinearColor Colour;
		float Pixels = 30.0f;
	};
}

namespace VDSMenuStyle
{
	const FLinearColor Ink = Hex(0x11, 0x13, 0x15);
	const FLinearColor Yellow = Hex(0xff, 0xc2, 0x0e);
	const FLinearColor White = Hex(0xf8, 0xf5, 0xec);
	const FLinearColor Red = Hex(0xd8, 0x23, 0x1b);
	const FLinearColor InkLight = Hex(0x1e, 0x22, 0x26);
	const FLinearColor Board = Hex(0x2a, 0x2e, 0x33);
	const FLinearColor Line = Hex(0x3b, 0x41, 0x47);
	const FLinearColor Muted = Hex(0xb9, 0xbe, 0xc3);
	const FLinearColor Blue = Hex(0x0b, 0x4e, 0xa2);
	const FLinearColor Green = Hex(0x0f, 0x7a, 0x43);
	const FLinearColor Amber = Hex(0xff, 0xb2, 0x1a);
	const FLinearColor Paper = Hex(0xf2, 0xec, 0xdc);
	const FLinearColor Medals[5] = { Hex(0x59, 0x61, 0x6a), Hex(0xd9, 0x8a, 0x4a), Hex(0xd5, 0xdc, 0xe2), Hex(0xff, 0xc2, 0x0e), Hex(0xa8, 0xec, 0xff) };
	const float SlantDeg = 12.0f;

	FSlateFontInfo Font(EFace Face, float Pixels)
	{
		static const TCHAR* const Files[] = { TEXT("SemiBold"), TEXT("Bold"), TEXT("ExtraBold"), TEXT("ExtraBoldItalic") };
		static TSharedPtr<const FCompositeFont> Loaded[UE_ARRAY_COUNT(Files)];
		const int32 Index = static_cast<int32>(Face);
		if (!Loaded[Index])
		{
			const FString File = FPaths::ProjectContentDir() / TEXT("UI/Fonts/BarlowCondensed-") + Files[Index] + TEXT(".ttf");
			if (!FPaths::FileExists(File)) return FCoreStyle::GetDefaultFontStyle("Bold", FMath::RoundToInt32(Pixels * 0.6f));
			Loaded[Index] = MakeShared<FStandaloneCompositeFont>(NAME_None, File, EFontHinting::Default, EFontLoadingPolicy::LazyLoad);
		}
		return FSlateFontInfo(Loaded[Index], Pixels * 0.75f); // points, at 96 to the inch
	}

	const FSlateBrush* Picture(const TCHAR* Name)
	{
		static TMap<FString, TSharedPtr<FSlateDynamicImageBrush>> Loaded;
		if (const TSharedPtr<FSlateDynamicImageBrush>* Found = Loaded.Find(Name)) return Found->Get();
		const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("UI") / Name + TEXT(".png"));
		TSharedPtr<FSlateDynamicImageBrush> Brush;
		if (FPaths::FileExists(File))
		{
			Brush = MakeShared<FSlateDynamicImageBrush>(FName(*File), FString(Name).StartsWith(TEXT("Backdrops")) ? PageSize : FVector2D(120.0, 70.0));
		}
		return Loaded.Add(Name, Brush).Get();
	}

	const FSlateBrush* Plain()
	{
		return FCoreStyle::Get().GetBrush("WhiteBrush");
	}

	TSharedRef<SWidget> Box(const FLinearColor& Colour)
	{
		return SNew(SImage).Image(Plain()).ColorAndOpacity(Colour);
	}

	TSharedRef<SWidget> Stripes()
	{
		return SNew(SVDSStripes);
	}

	TSharedRef<SWidget> Slant(const TSharedRef<SWidget>& Content, bool bBack)
	{
		using namespace UE::Math; // where the engine keeps the shear type has varied
		const float Lean = FMath::Tan(FMath::DegreesToRadians(SlantDeg)) * (bBack ? 1.0f : -1.0f);
		return SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("NoBorder"))
			.Padding(0.0f)
			.RenderTransform(FSlateRenderTransform(TShear2<float>(Lean, 0.0f), FVector2f::ZeroVector))
			.RenderTransformPivot(FVector2D(0.5, 0.5))
			[
				Content
			];
	}

	TSharedRef<SWidget> Medal(int32 Level, float Pixels)
	{
		static const TCHAR* const Letters[] = { TEXT("-"), TEXT("B"), TEXT("S"), TEXT("G"), TEXT("P") };
		const int32 Index = FMath::Clamp(Level, 0, 4);
		return SNew(SOverlay)
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(SVDSHexagon).Colour(Medals[Index]).Pixels(Pixels)
			]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				SNew(STextBlock).Font(Font(EFace::ExtraBold, Pixels * 0.68f)).ColorAndOpacity(Index == 0 ? White : Ink).Text(FText::FromString(Letters[Index]))
			];
	}
}
