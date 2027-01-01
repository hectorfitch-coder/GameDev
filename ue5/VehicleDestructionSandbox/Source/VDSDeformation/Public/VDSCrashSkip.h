// Copyright (c) 2026 Hector Fitch. Vehicle Destruction Sandbox (UE 5.9).
#pragma once

#include "CoreMinimal.h"

/** For finding what makes a crash slow: leaves out parts of it, and counts what the crash sends to the graphics card. */
namespace VDSCrashSkip
{
	enum EPart : int32
	{
		Crumple = 1,    // bodies keep their shape
		LooseParts = 2, // nothing breaks off
		Glass = 4,      // no cracks and no shards
		Flash = 8,      // no light at a hit
		Effects = 16,   // no smoke, sparks or fire
		OwnBody = 32,   // other cars keep the shared mesh, so they don't crumple either
		Drivers = 64,   // people in cars are not hurt
		Streaming = 128, // the speed test loads no finer textures and meshes during its crash
	};

	/** True when vds.CrashSkip holds this part. */
	VDSDEFORMATION_API bool Is(EPart Part);

	/** Vertices of car bodies and loose parts since the last frame, game thread only. */
	extern VDSDEFORMATION_API int32 VerticesMade; // in new buffers
	extern VDSDEFORMATION_API int32 VerticesSent; // over the old ones
}
