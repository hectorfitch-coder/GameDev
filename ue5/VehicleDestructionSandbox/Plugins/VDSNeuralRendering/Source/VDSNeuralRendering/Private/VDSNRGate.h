#pragma once

#include "CoreMinimal.h"

namespace VDSNR
{
	// Published to the game as r.DLSS5.State. Keep in step with VDSDLSSStatus.cpp in the game.
	enum class EState : int32
	{
		NotRequested = 0,
		NotD3D12 = 1,
		NoRuntimeFile = 2,
		NotSignedByNvidia = 3,
		RejectedByNgxCore = 4,
		AcceptedAwaitingRelease = 5
	};

	/** Game thread. Checks for an NVIDIA NR runtime file. It never loads the file itself. */
	EState CheckRuntime();

	/** False until NVIDIA publishes the feature and evaluation is written against it. */
	bool CanEvaluate();
}
