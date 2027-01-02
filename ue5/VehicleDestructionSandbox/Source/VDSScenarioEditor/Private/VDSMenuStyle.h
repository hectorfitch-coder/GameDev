// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).
// The one look of the menus and the driving display: colours, lettering and pictures. See docs/menus.md.

#pragma once

#include "CoreMinimal.h"
#include "Fonts/SlateFontInfo.h"
#include "Styling/SlateBrush.h"

class SWidget;

namespace VDSMenuStyle
{
	/** Every screen is laid out on a page this big and scaled to fit the window. */
	const FVector2D PageSize(1280.0, 720.0);

	// The main colours, agreed for all the game's art.
	extern const FLinearColor Ink;       // #111315
	extern const FLinearColor Yellow;    // #ffc20e
	extern const FLinearColor White;     // #f8f5ec
	extern const FLinearColor Red;       // #d8231b
	// The rest.
	extern const FLinearColor InkLight;  // #1e2226, tiles
	extern const FLinearColor Board;     // #2a2e33, behind them
	extern const FLinearColor Line;      // #3b4147
	extern const FLinearColor Muted;     // #b9bec3
	extern const FLinearColor Blue;      // #0b4ea2, motorway signs
	extern const FLinearColor Green;     // #0f7a43
	extern const FLinearColor Amber;     // #ffb21a, money
	extern const FLinearColor Paper;     // #f2ecdc
	/** None, bronze, silver, gold, platinum. */
	extern const FLinearColor Medals[5];

	enum class EFace : uint8 { SemiBold, Bold, ExtraBold, ExtraBoldItalic };
	/** Barlow Condensed, Pixels high on the page. */
	FSlateFontInfo Font(EFace Face, float Pixels);

	/** A picture from Content/UI, such as "Icons/Road0" or "Backdrops/Title"; null if the file is not there. Kept once loaded. */
	const FSlateBrush* Picture(const TCHAR* Name);
	/** A plain white box, to be tinted. */
	const FSlateBrush* Plain();

	/** Flat colour. */
	TSharedRef<SWidget> Box(const FLinearColor& Colour);
	/** Yellow and ink road-works stripes, slanted. */
	TSharedRef<SWidget> Stripes();
	/** The slant of the logo and the buttons. */
	extern const float SlantDeg;
	/** Leans a widget over about its middle, or Back to straight again inside one that does. */
	TSharedRef<SWidget> Slant(const TSharedRef<SWidget>& Content, bool bBack = false);
	/** A medal as a six-sided badge with its letter: 0 none to 4 platinum. */
	TSharedRef<SWidget> Medal(int32 Medal, float Pixels);
}
