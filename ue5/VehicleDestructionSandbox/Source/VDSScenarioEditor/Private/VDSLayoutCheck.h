#pragma once

#include "CoreMinimal.h"

class AVDSHighwayArena;

/** State of -VDSLayoutCheck, which builds every layout at its lowest, standard and highest number and checks what was spawned. */
struct FVDSLayoutCheck
{
	/** Checks one build. True when all are done. */
	bool Tick(AVDSHighwayArena& Arena);

	int32 Step = 0;
	int32 Failures = 0;
};
