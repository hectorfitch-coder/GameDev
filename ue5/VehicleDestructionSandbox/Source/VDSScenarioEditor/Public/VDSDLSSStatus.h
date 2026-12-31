#pragma once

#include "CoreMinimal.h"

/**
 * Talks to the optional NVIDIA and VDSNeuralRendering plugins through console variables and
 * reflection only, so the game has no compile-time or link dependency on either.
 */
namespace VDSDLSS
{
	struct FStatus
	{
		bool bDLSSPlugin = false;
		bool bNeuralPlugin = false;
		bool bDLSSActive = false;
		bool bFrameGenActive = false;
		FString DLSSLine;
		FString FrameGenLine;
		FString NeuralLine;
	};

	/** What is really on, or why not. Refreshed at most twice a second. */
	const FStatus& GetStatus();

	/** F8. Returns the toast text. */
	FString ToggleDLSS();

	/** F10. Returns the toast text. */
	FString ToggleNeuralRendering();
}
