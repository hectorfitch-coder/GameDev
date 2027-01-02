#include "VDSCrashFXSubsystem.h"
#include "VDSCrashSkip.h"
#include "Core/TrafficLayout.h"
#include "VDSDestructibleVehicle.h"
#include "VDSDrawnFX.h"
#include "VDSDriverHelper.h"
#include "VDSInjurySubsystem.h"
#include "VDSRagdollComponent.h"
#include "VDSVolume.h"
#include "AudioMixerBlueprintLibrary.h"
#include "Camera/CameraActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Components/BoxComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreMisc.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "ProceduralMeshComponent.h"
#include "RenderTimer.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundConcurrency.h"
#include "Stats/Stats.h"
#include "SubmixEffects/AudioMixerSubmixEffectDynamicsProcessor.h"
#include "UnrealClient.h"

DECLARE_STATS_GROUP(TEXT("VDS FX"), STATGROUP_VDSFX, STATCAT_Advanced);
DECLARE_CYCLE_STAT(TEXT("Particle rebuild"), STAT_VDSParticleRebuild, STATGROUP_VDSFX);
DECLARE_CYCLE_STAT(TEXT("Audio voice update"), STAT_VDSVoiceUpdate, STATGROUP_VDSFX);
DECLARE_FLOAT_ACCUMULATOR_STAT(TEXT("Automatic effects factor"), STAT_VDSAutoFactor, STATGROUP_VDSFX);

namespace
{
	TAutoConsoleVariable<float> CVarVDSFXScale(
		TEXT("VDS.FXScale"),
		1.0f,
		TEXT("Scales how many sparks, smoke puffs, fragments and flames are spawned and kept, from 0.25 to 1."),
		ECVF_Scalability);

	TAutoConsoleVariable<int32> CVarVDSFXAuto(
		TEXT("VDS.FXAuto"),
		1,
		TEXT("1 eases the effects off while frames are slow, on top of VDS.FXScale. 0 turns that off."),
		ECVF_Scalability);

	TAutoConsoleVariable<int32> CVarVDSFXOneSmokeMesh(
		TEXT("VDS.FXOneSmokeMesh"),
		1,
		TEXT("1 sorts smoke and flames together, which costs twice the texture samples. 0 draws smoke behind flames. Read once, at the start of a level."),
		ECVF_Default);

	/** Set by the FX actor from its FxGovernor. */
	float GVDSAutoScale = 1.0f;
	/** Above zero while an effects test runs, which must measure every effect in full. */
	int32 GVDSAutoHeld = 0;
	/** Time spent in AVDSCrashFXActor::Tick so far, for the effects test. */
	double GVDSTickSeconds = 0.0;

	float GetVDSUserScale()
	{
		// The Effects setting: half at Low, three quarters at Medium. An effects test always runs in full.
		static const IConsoleVariable* Quality = IConsoleManager::Get().FindConsoleVariable(TEXT("sg.EffectsQuality"));
		const int32 Level = Quality && GVDSAutoHeld == 0 ? Quality->GetInt() : 2;
		const float Share = Level <= 0 ? 0.5f : Level == 1 ? 0.75f : 1.0f;
		return FMath::Clamp(CVarVDSFXScale.GetValueOnGameThread() * Share, 0.25f, 1.0f);
	}

	/** How much of each new effect to make. */
	float GetVDSFXScale()
	{
		return GetVDSUserScale() * GVDSAutoScale;
	}

	/** A pool's cap. Without the automatic factor, or what is already lying would vanish when it falls. */
	int32 ScaleVDSCount(int32 Count)
	{
		return VDS::ThinnedCount(Count, GetVDSUserScale());
	}

	/** True when the next single puff should be made. */
	bool TakeVDSPuff(float Share = 1.0f)
	{
		// By chance, not by a shared count, which burning cars fall into step with.
		const float Chance = GetVDSFXScale() * Share;
		return Chance >= 1.0f || FMath::FRand() < Chance;
	}

	/** Makes room for one more, dropping the oldest, many at once so that a full pool costs little. */
	template <typename ParticleType>
	void TrimVDSPool(TArray<ParticleType>& Pool, int32 MaxCount, int32 Chunk)
	{
		const int32 Cap = ScaleVDSCount(MaxCount);
		if (Pool.Num() >= Cap)
		{
			Pool.RemoveAt(0, FMath::Min(Pool.Num(), Pool.Num() - Cap + FMath::Max(1, Chunk)));
		}
	}

	/** How fast sound runs in slow motion: lower and slower, though not as far as the picture. */
	float GetVDSSoundSpeed(float Dilation)
	{
		return FMath::Clamp(FMath::Sqrt(FMath::Max(Dilation, 0.0f)), 0.4f, 1.0f);
	}

	UMaterialInterface* LoadFXMat(const TCHAR* PrimaryPath, const TCHAR* FallbackPath)
	{
		if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, PrimaryPath))
		{
			return Mat;
		}
		return LoadObject<UMaterialInterface>(nullptr, FallbackPath);
	}

	// Frames across and down the flipbook textures. The asset step sets these to match what it imports.
	constexpr int32 VDSSmokeFlipColumns = 8;
	constexpr int32 VDSSmokeFlipRows = 8;
	// Tall cells, twice as high as wide.
	constexpr int32 VDSFireFlipColumns = 16;
	constexpr int32 VDSFireFlipRows = 4;
	constexpr int32 VDSBlastFlipColumns = 5;
	constexpr int32 VDSBlastFlipRows = 5;
	// Rows of the blood sheet: round splats, thrown splats, fine spatter, then two pools and two smears.
	constexpr int32 VDSBloodColumns = 4;
	constexpr int32 VDSBloodRows = 4;

	/** A drop that never lands. */
	constexpr float VDSBloodDropSeconds = 6.0f;
	constexpr float VDSBloodOnEdgeCm = 12.0f;
	/** A drop this large is a clot, which always leaves a mark, and a large one. */
	constexpr float VDSBloodClotCm = 2.0f;
	const FLinearColor VDSBloodDropColour(0.06f, 0.002f, 0.002f, 1.0f);
	/** Also how ClearBlood tells the mist from other smoke. */
	const FLinearColor VDSBloodMistColour(0.20f, 0.008f, 0.006f, 0.35f);

	constexpr float VDSFlashCandelas = 400.0f;
	constexpr float VDSFireCandelas = 60.0f; // the low sun gives the road only about 1 lux
	constexpr float VDSFireLightFullCm = 400.0f;
	constexpr float VDSFlashSeconds = 0.12f;
	constexpr float VDSFlashLiftCm = 80.0f;

	/** How long a lent voice takes to fade out. */
	constexpr float VDSLoopFadeSeconds = 0.25f;

	/** How long the slow adaptation to brightness outlasts a flash or explosion, and the quick return after that. */
	constexpr float VDSExposureUpSeconds = 0.5f;
	constexpr float VDSExposureDownSeconds = 6.0f;

	/** For a fragment that never comes to rest. */
	constexpr float VDSBitLifeSeconds = 14.0f;
	constexpr float VDSLitterDrawCm = 12000.0f;

	/** Vertex alpha of glass in the air. The further under a half, the more light it gives off. */
	constexpr float VDSGlassAlpha = 0.42f;

	/** Vertex alpha of a fragment that lies still. A half: a glint that catches the light, and gives off none.
	 *  Just over, as the vertex colour is stored in 255 steps and rounded down. */
	float VDSRestingAlpha(bool bGlint)
	{
		return bGlint ? 0.505f : 1.0f;
	}

	/** Quads collected for one pooled mesh section. */
	struct FVDSQuadBatch
	{
		TArray<FVector> Verts;
		TArray<FVector> Normals;
		TArray<FVector2D> UV0;
		TArray<FVector2D> UV1;
		TArray<FVector2D> UV2;
		TArray<FVector2D> UV3;
		TArray<FLinearColor> Colors;
		TArray<FProcMeshTangent> Tangents;

		int32 Num() const { return Verts.Num() / 4; }

		/** Corners in order round the quad. The first two take ColourA, the last two ColourB. */
		void Add(const FVector& P0, const FVector& P1, const FVector& P2, const FVector& P3, const FVector& Normal,
			const FProcMeshTangent& Tangent, const FLinearColor& ColourA, const FLinearColor& ColourB)
		{
			Verts.Add(P0); Verts.Add(P1); Verts.Add(P2); Verts.Add(P3);
			for (int32 k = 0; k < 4; ++k)
			{
				Normals.Add(Normal);
				Tangents.Add(Tangent);
			}
			Colors.Add(ColourA); Colors.Add(ColourA); Colors.Add(ColourB); Colors.Add(ColourB);
		}

		void AddPlainUVs()
		{
			const FVector2D Corners[4] = { FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, 1), FVector2D(0, 1) };
			AddUVs(Corners, Corners, 0.0f);
		}

		/** Kind is UV3.x, which the combined material reads: 0 smoke, 1 flame. */
		void AddUVs(const FVector2D (&FrameA)[4], const FVector2D (&FrameB)[4], float Blend, float Kind = 0.0f)
		{
			for (int32 k = 0; k < 4; ++k)
			{
				UV0.Add(FrameA[k]);
				UV1.Add(FrameB[k]);
				// UV2.y is the height within the quad, whose last two corners are the top ones.
				UV2.Add(FVector2D(Blend, k < 2 ? 0.0f : 1.0f));
				UV3.Add(FVector2D(Kind, 0.0f));
			}
		}
	};

	/** One empty batch shared by every rebuild, which all run on the game thread one after another, so that none allocates each frame. */
	FVDSQuadBatch& GetVDSScratchBatch()
	{
		static FVDSQuadBatch Batch;
		Batch.Verts.Reset();
		Batch.Normals.Reset();
		Batch.UV0.Reset();
		Batch.UV1.Reset();
		Batch.UV2.Reset();
		Batch.UV3.Reset();
		Batch.Colors.Reset();
		Batch.Tangents.Reset();
		return Batch;
	}

	/** The corners of one flipbook cell, in the order of a billboard's corners: bottom left, bottom right, top right, top left. */
	void GetVDSFlipUVs(int32 Frame, int32 Columns, int32 Rows, bool bMirror, FVector2D (&Out)[4])
	{
		// Half a pixel of a 1024 sheet inside the cell on each side, so that no line of the next frame shows.
		constexpr double Inset = 0.5 / 1024.0;
		const double CellU = static_cast<double>(Frame % Columns) / Columns;
		const double CellV = static_cast<double>((Frame / Columns) % Rows) / Rows;
		const double U0 = CellU + Inset;
		const double V0 = CellV + Inset;
		const double U1 = CellU + 1.0 / Columns - Inset;
		const double V1 = CellV + 1.0 / Rows - Inset;
		const double Left = bMirror ? U1 : U0;
		const double Right = bMirror ? U0 : U1;
		Out[0] = FVector2D(Left, V1);
		Out[1] = FVector2D(Right, V1);
		Out[2] = FVector2D(Right, V0);
		Out[3] = FVector2D(Left, V0);
	}

	/** The two frames showing at this age, and how far between them. The sheets are seamless loops, so they go round. */
	float GetVDSFlipBlend(int32 StartFrame, float Age, int32 Columns, int32 Rows, bool bMirror, FVector2D (&OutA)[4], FVector2D (&OutB)[4])
	{
		constexpr float FramesPerSecond = 30.0f;
		const int32 Count = Columns * Rows;
		const float Frame = static_cast<float>(StartFrame) + FMath::Max(Age, 0.0f) * FramesPerSecond;
		const int32 Whole = FMath::FloorToInt32(Frame);
		GetVDSFlipUVs(Whole % Count, Columns, Rows, bMirror, OutA);
		GetVDSFlipUVs((Whole + 1) % Count, Columns, Rows, bMirror, OutB);
		return FMath::Clamp(Frame - static_cast<float>(Whole), 0.0f, 1.0f);
	}

	/**
	 * Something that the camera is in or right next to would be drawn over much of the screen: it fades out from 1.3 of
	 * its widths away, and is gone at about a third of one. What Unreal calls Near Camera Falloff.
	 */
	float NearVDSFade(double DistanceCm, float SizeCm)
	{
		return FMath::Clamp((static_cast<float>(DistanceCm) / FMath::Max(SizeCm, 1.0f) - 0.35f) / 0.95f, 0.0f, 1.0f);
	}

	/** The camera's place and directions, as the flames need them. */
	struct FVDSFlameView
	{
		FVector Location;
		FVector Right;
		FVector Facing;
		/** The world's up as it lies on the screen, and the direction across it. */
		FVector Upright;
		FVector Sideways;

		FVDSFlameView(const FVector& CamLoc, const FRotator& CamRot)
			: Location(CamLoc)
		{
			const FVector Forward = FRotationMatrix(CamRot).GetUnitAxis(EAxis::X);
			Right = FRotationMatrix(CamRot).GetUnitAxis(EAxis::Y);
			Facing = -Forward;
			Upright = (FVector::UpVector - Forward * Forward.Z).GetSafeNormal();
			// Looking straight down there is none, so the screen's up serves.
			if (Upright.IsNearlyZero()) Upright = FRotationMatrix(CamRot).GetUnitAxis(EAxis::Z);
			Sideways = FVector::CrossProduct(Upright, Forward).GetSafeNormal();
		}
	};

	/**
	 * One flame or fireball drawn from the flame sheet: a tongue of the sheet's own shape, twice as high as wide,
	 * standing on its base, or for a fireball centred on its place at a third of the brightness.
	 */
	template <typename ParticleType>
	void AddVDSFlameQuad(FVDSQuadBatch& Batch, const ParticleType& F, const FVDSFlameView& View, float Kind)
	{
		const float T = F.Age / F.Lifetime;
		const float Size = FMath::Lerp(F.StartSizeCm, F.EndSizeCm, FMath::Sqrt(T));
		const bool bBall = F.Drag > 0.0f;
		const float Cos = FMath::Cos(F.Rotation);
		const float Sin = FMath::Sin(F.Rotation);
		const float HalfWidth = Size * (bBall ? 0.5f : 0.375f);
		const float Near = NearVDSFade(FVector::Dist(View.Location, F.Pos), Size);
		if (Near <= 0.0f)
		{
			return;
		}
		const FVector Along = View.Upright * Cos + View.Sideways * Sin;
		const FVector Across = (View.Sideways * Cos - View.Upright * Sin) * HalfWidth;
		// A flame's foot is below its place by more than shows, as the material rounds its lowest part away.
		const FVector Bottom = F.Pos - Along * (bBall ? HalfWidth * 2.0f : Size * 0.45f);
		const FVector Top = Bottom + Along * (HalfWidth * 4.0f);
		// Only alpha is used: the sheet has its own colours.
		const float Alpha = FMath::Clamp(T * 6.0f, 0.0f, 1.0f) * FMath::Pow(FMath::Max(1.0f - T, 0.0f), 0.8f)
			* (bBall ? 1.0f / 3.0f : 1.0f) * Near;
		const FLinearColor Col(1.0f, 1.0f, 1.0f, Alpha);
		Batch.Add(Bottom - Across, Bottom + Across, Top + Across, Top - Across, View.Facing, FProcMeshTangent(View.Right, false), Col, Col);

		FVector2D UVsA[4];
		FVector2D UVsB[4];
		const float Blend = GetVDSFlipBlend(F.StartFrame, F.Age, VDSFireFlipColumns, VDSFireFlipRows, F.bMirror, UVsA, UVsB);
		Batch.AddUVs(UVsA, UVsB, Blend, Kind);
		// UV3.y is across the quad, -1 on its left corners and 1 on its right, for the rounded foot.
		const int32 First = Batch.UV3.Num() - 4;
		for (int32 k = 0; k < 4; ++k)
		{
			Batch.UV3[First + k].Y = k == 1 || k == 2 ? 1.0 : -1.0;
		}
	}

	/** One fragment. Alpha below one makes the material smoother and shinier, and below a half gives it light. */
	template <typename ParticleType>
	void AddVDSBitQuad(FVDSQuadBatch& Batch, const ParticleType& B, float Alpha)
	{
		const FVector Across = B.Rotation.RotateVector(FVector(B.SizeCm, 0.0f, 0.0f));
		const FVector Side = B.Rotation.RotateVector(FVector(0.0f, B.SizeCm * 0.6f, 0.0f));
		// Lit from above: halfway between its own face, turned upwards, and straight up.
		const FVector Face = B.Rotation.RotateVector(FVector::UpVector);
		const bool bFaceDown = Face.Z < 0.0;
		const FVector Normal = ((bFaceDown ? -Face : Face) + FVector::UpVector).GetSafeNormal();
		FLinearColor Colour = B.Color;
		Colour.A = Alpha;
		const FVector P0 = B.Pos - Across - Side;
		const FVector P1 = B.Pos + Across - Side * 0.6f;
		const FVector P2 = B.Pos + Across * 0.7f + Side;
		const FVector P3 = B.Pos - Across * 0.8f + Side;
		// The material is two-sided and turns the normal round on a back face, so the upper side must be the front.
		Batch.Add(P0, bFaceDown ? P3 : P1, P2, bFaceDown ? P1 : P3, Normal, FProcMeshTangent(1, 0, 0), Colour, Colour);
		Batch.AddPlainUVs();
	}

	/**
	 * Writes the quads into one section that is only re-created when it has to grow, in steps of 64 quads.
	 * Spare quads are collapsed to a point. Capacity is the number of quads the section was created with.
	 */
	void SubmitVDSQuads(UProceduralMeshComponent* Mesh, FVDSQuadBatch& Batch, int32& Capacity, UMaterialInterface* Material)
	{
		const int32 Used = VDSCrashSkip::Is(VDSCrashSkip::Effects) ? 0 : Batch.Num();
		if (Used == 0)
		{
			if (Capacity > 0)
			{
				Mesh->ClearMeshSection(0);
				Capacity = 0;
			}
			return;
		}

		const int32 NewCapacity = FMath::Max(Capacity, FMath::DivideAndRoundUp(Used, 64) * 64);
		const FVector Spare = Batch.Verts[0];
		for (int32 i = Used; i < NewCapacity; ++i)
		{
			Batch.Add(Spare, Spare, Spare, Spare, FVector::UpVector, FProcMeshTangent(1, 0, 0), FLinearColor::Transparent, FLinearColor::Transparent);
			Batch.AddPlainUVs();
		}

		if (NewCapacity == Capacity)
		{
			Mesh->UpdateMeshSection_LinearColor(0, Batch.Verts, Batch.Normals, Batch.UV0, Batch.UV1, Batch.UV2, Batch.UV3, Batch.Colors, Batch.Tangents, false);
			return;
		}

		TArray<int32> Tris;
		Tris.Reserve(NewCapacity * 6);
		for (int32 i = 0; i < NewCapacity; ++i)
		{
			const int32 Base = i * 4;
			Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
			Tris.Add(Base); Tris.Add(Base + 3); Tris.Add(Base + 2);
		}
		Mesh->CreateMeshSection_LinearColor(0, Batch.Verts, Tris, Batch.Normals, Batch.UV0, Batch.UV1, Batch.UV2, Batch.UV3, Batch.Colors, Batch.Tangents, false, false);
		if (Material) Mesh->SetMaterial(0, Material);
		Capacity = NewCapacity;
	}

	void GetVDSViewPoint(const UWorld* World, FVector& OutLocation, FRotator& OutRotation)
	{
		if (World)
		{
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				PC->GetPlayerViewPoint(OutLocation, OutRotation);
			}
		}
	}

	/** Road noise gives way to crash noises: see VDS::SelectLoopVoicesByClass. */
	VDS::LoopClass VDSLoopClass(EVDSSound Kind)
	{
		switch (Kind)
		{
		case EVDSSound::RoadNoise:
			return VDS::LoopClass::Road;
		case EVDSSound::EngineIdle:
		case EVDSSound::EngineLow:
		case EVDSSound::EngineHigh:
		case EVDSSound::TruckIdle:
		case EVDSSound::TruckHigh:
			return VDS::LoopClass::Engine;
		default:
			return VDS::LoopClass::Crash;
		}
	}

	TWeakObjectPtr<UWorld> GVDSRecordingWorld;
	FString GVDSRecordingName;
	uint32 GVDSRecordingNumber = 0;

	/** Stops and saves the recording made in this world, if one is running. */
	void FinishVDSRecording(UWorld* World)
	{
		if (!World || GVDSRecordingName.IsEmpty() || GVDSRecordingWorld.Get() != World)
		{
			return;
		}
		UAudioMixerBlueprintLibrary::StopRecordingOutput(World, EAudioRecordingExportType::WavFile, GVDSRecordingName, FString());
		UE_LOG(LogTemp, Log, TEXT("VDS audio: recorded %s"), *GVDSRecordingName);
		GVDSRecordingName.Reset();
	}

	/** Starts recording the final mix, finishing any recording already running. Returns its number. */
	uint32 StartVDSRecording(UWorld* World, const FString& Name, float ExpectedSeconds)
	{
		FinishVDSRecording(World); // one at a time
		GVDSRecordingWorld = World;
		GVDSRecordingName = Name;
		UAudioMixerBlueprintLibrary::StartRecordingOutput(World, ExpectedSeconds);
		return ++GVDSRecordingNumber;
	}

	/** VDS.RecordAudio <seconds> <name>: the final mix, as a WAV file under Saved/, so that a test can hear the game. */
	void RecordVDSAudio(const TArray<FString>& Args, UWorld* World)
	{
		if (!World || Args.Num() < 2)
		{
			UE_LOG(LogTemp, Warning, TEXT("Use: VDS.RecordAudio <seconds> <name>"));
			return;
		}
		const float Seconds = FMath::Clamp(FCString::Atof(*Args[0]), 0.5f, 600.0f);
		const uint32 Number = StartVDSRecording(World, Args[1], Seconds);
		// The core ticker runs in real time, which slow motion does not stretch.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Number](float)
		{
			if (Number == GVDSRecordingNumber)
			{
				FinishVDSRecording(GVDSRecordingWorld.Get());
			}
			return false;
		}), Seconds);
	}

	/**
	 * VDS.FXTest [quit] [record]: every effect and most sounds in turn on empty road by the camera, one every two seconds, with a
	 * picture of each and its frame times in the log. The first step does nothing, to compare the others with.
	 * It starts once the frames are steady, and with record saves the sound of the whole test.
	 */
	struct FVDSFXTest
	{
		static constexpr float StepSeconds = 2.0f;
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<AActor> Camera;
		TWeakObjectPtr<AActor> OldView;
		FVector Spot = FVector::ZeroVector;
		FVector Side = FVector::RightVector;
		double StepStart = 0.0;
		double LastTime = 0.0;
		double WorstMs = 0.0;
		double TickSecondsBefore = 0.0;
		int32 Step = -1;
		int32 Frames = 0;
		int32 Pictures = 0; // taken in this step
		bool bQuit = false;
		bool bRecord = false;
		bool bReady = false;
		/** Frames in a row under a quarter of a second, before the first step. */
		int32 SteadyFrames = 0;
		double WaitStart = 0.0;
		double RecordStart = 0.0;
		/** Set when the last step is over and the recording still has to reach the disk. */
		double QuitAt = 0.0;
		uint32 RecordingNumber = 0;

		FVDSFXTest() { ++GVDSAutoHeld; }
		~FVDSFXTest() { --GVDSAutoHeld; }

		static const TCHAR* Name(int32 Index)
		{
			static const TCHAR* const Names[] = { TEXT("Nothing"), TEXT("Light"), TEXT("Medium"), TEXT("Heavy"), TEXT("Barrier"), TEXT("Glass"), TEXT("Skids"),
				TEXT("Scrape"), TEXT("Fire"), TEXT("Blowout"), TEXT("Explosion"), TEXT("Parts"), TEXT("Pileup"), TEXT("After"), TEXT("End") };
			return Index >= 0 && Index < static_cast<int32>(UE_ARRAY_COUNT(Names)) ? Names[Index] : nullptr;
		}

		void Hit(UVDSCrashFXSubsystem* FX, const FVector& Pos, float DeltaVMps, bool bScenery = false) const
		{
			const FVector Normal = (FVector::UpVector * 0.4f - Side).GetSafeNormal();
			const FVector Velocity = Side * (DeltaVMps * 60.0f);
			FX->SpawnSparkBurst(Pos, Normal, Velocity, VDS::ImpactSparkCount(DeltaVMps, DeltaVMps * 0.6f), 1.0f);
			for (int32 i = 0; i < FMath::Clamp(static_cast<int32>(DeltaVMps / 3.0f), 2, 6); ++i)
			{
				FX->SpawnSmokePuff(Pos + FMath::VRand() * 35.0f, FVector(0.0f, 0.0f, 80.0f), FLinearColor(0.72f, 0.70f, 0.68f, 0.45f), 35.0f, 150.0f, 1.2f);
			}
			FX->SpawnBits(Pos, Velocity, Normal, FMath::Clamp(static_cast<int32>(DeltaVMps * 2.5f), 5, 30) / (bScenery ? 2 : 1), FLinearColor(0.5f, 0.03f, 0.02f), 1.5f, 5.0f, 420.0f);
			if (bScenery)
			{
				// The grit and dust of AVDSDestructibleVehicle::PlayImpactEffects against concrete.
				FX->SpawnBits(Pos, Velocity, Normal, FMath::Clamp(static_cast<int32>(DeltaVMps * 2.0f), 5, 20), FLinearColor(0.45f, 0.44f, 0.42f), 1.0f, 3.5f, 380.0f);
				FX->SpawnSmokePuff(Pos + Normal * 25.0f, Normal * 60.0f + FVector(0.0f, 0.0f, 40.0f), FLinearColor(0.70f, 0.68f, 0.64f, 0.4f), 40.0f, 170.0f, 1.3f);
			}
			FX->PlayCrashSound(Pos, DeltaVMps, bScenery);
		}

		void Begin(UVDSCrashFXSubsystem* FX) const
		{
			const FVector Pos = Spot + FVector(0.0f, 0.0f, 70.0f);
			switch (Step)
			{
			case 1: Hit(FX, Pos, 3.5f); break;
			case 2: Hit(FX, Pos, 9.0f); break;
			case 3: Hit(FX, Pos, 18.0f); break;
			case 4: Hit(FX, Pos, 9.0f, true); break; // as hard as Medium, to compare the two
			case 5:
				// As a window breaks in the game: the burst and the pale puff.
				FX->SpawnGlassBurst(Pos, Side * 200.0f, 45);
				FX->SpawnSmokePuff(Pos, FVector(0.0f, 0.0f, 95.0f), FLinearColor(0.88f, 0.92f, 0.96f, 0.52f), 32.0f, 130.0f, 1.0f);
				FX->PlayGlassShatterSound(Pos);
				break;
			case 9: FX->PlayTyreBlowoutSound(Pos); break;
			case 10:
				FX->PlayShockwaveSound(Pos);
				break;
			case 11:
				FX->PlayPartLanding(Pos, 4.0f, false);
				FX->PlayPartLanding(Pos + Side * 200.0f, 5.0f, true);
				break;
			case 12:
				for (int32 i = 0; i < 12; ++i) Hit(FX, Pos + Side * (i * 160.0f - 880.0f), 6.0f + i);
				break;
			default: break;
			}
		}

		void During(UVDSCrashFXSubsystem* FX, float Elapsed, float Delta) const
		{
			if (Step == 11)
			{
				// The sounds of a wreck after a crash, with the parts.
				const FVector Wreck = Spot + FVector(0.0f, 0.0f, 70.0f);
				FX->ReportLoop(FX, EVDSSound::SteamHiss, Wreck, VDS::SteamHissVolume(0.0f), 1.0f, false);
				FX->ReportLoop(FX, EVDSSound::HornStuck, Wreck, 0.35f, VDS::HornPitch(Elapsed, StepSeconds, 2.5f), false);
				const int32 TickIndex = FMath::FloorToInt32(Elapsed / 0.5f);
				if (Elapsed - 0.5f * TickIndex < 0.3f)
				{
					FX->ReportLoop(FX, EVDSSound::HotMetal, Wreck, 0.3f, 1.0f, false, static_cast<uint32>(TickIndex) + 1);
				}
			}
			const FVector Along = Spot + Side * (Elapsed * 500.0f - 500.0f);
			// Sixty a second at any frame rate, so that runs can be compared.
			const int32 Due = FMath::Clamp(FMath::FloorToInt32(Elapsed * 60.0f) - FMath::FloorToInt32((Elapsed - Delta) * 60.0f), 0, 6);
			if (Step == 6)
			{
				FX->AddSkidSegment(Along - Side * FMath::Max(Delta * 500.0f, 9.0f), Along);
				for (int32 i = 0; i < Due; ++i) FX->SpawnSmokePuff(Along + FVector(0.0f, 0.0f, 14.0f), FVector(0.0f, 0.0f, 65.0f), FLinearColor(0.84f, 0.84f, 0.86f, 0.42f), 26.0f, 115.0f, 0.95f);
				FX->ReportLoop(FX, EVDSSound::TyreScreech, Along, 0.6f, 1.0f);
			}
			else if (Step == 7)
			{
				for (int32 i = 0; i < Due; ++i) FX->SpawnScrapeSparks(Along, FVector::UpVector, Side * 1200.0f, 3);
				FX->ReportLoop(FX, EVDSSound::MetalScrape, Along, 0.7f, 1.0f);
			}
			else if (Step == 8 || Step == 10)
			{
				// Fewer than the other steps: a fire keeps only so many flames.
				const int32 Flames = FMath::Clamp(FMath::FloorToInt32(Elapsed * 24.0f) - FMath::FloorToInt32((Elapsed - Delta) * 24.0f), 0, 3);
				// Beside the explosion, as a car burns on the road when a drum goes up next to it.
				const FVector Fire = Step == 8 ? Spot : Spot + Side * 350.0f;
				for (int32 i = 0; i < Flames; ++i) FX->SpawnFirePuff(Fire + FMath::VRand() * 25.0f + FVector(0.0f, 0.0f, 60.0f), FVector(0.0f, 0.0f, 60.0f), 60.0f, 150.0f, 0.7f);
				FX->ReportLoop(FX, EVDSSound::FireLoop, Fire, 0.8f, 1.0f);
			}
		}

		/** False when the test is over. */
		bool Tick()
		{
			UWorld* Current = World.Get();
			UVDSCrashFXSubsystem* FX = Current && !Current->bIsTearingDown ? Current->GetSubsystem<UVDSCrashFXSubsystem>() : nullptr;
			const double Now = FPlatformTime::Seconds();
			if (QuitAt > 0.0)
			{
				if (Now < QuitAt)
				{
					return true;
				}
				FPlatformMisc::RequestExit(false);
				return false;
			}
			if (!FX)
			{
				// The level has changed. A run that was to close the game still does.
				QuitAt = bQuit ? Now + 5.0 : 0.0;
				return bQuit;
			}
			const float Delta = static_cast<float>(Now - LastTime);
			LastTime = Now;
			// A first load freezes frames for seconds, which would eat the early steps.
			if (!bReady)
			{
				SteadyFrames = Delta < 0.25f ? SteadyFrames + 1 : 0;
				const bool bTimedOut = Now - WaitStart >= 60.0;
				if (SteadyFrames < 10 && !bTimedOut)
				{
					return true;
				}
				bReady = true;
				if (SteadyFrames < 10)
				{
					UE_LOG(LogTemp, Warning, TEXT("[VDSFXTest] The frames were not steady after 60 s. Starting anyway."));
				}
				if (bRecord)
				{
					int32 Steps = 0;
					while (Name(Steps)) ++Steps;
					// The length is only what room to set aside: the end of the test stops it.
					RecordingNumber = StartVDSRecording(Current, TEXT("FXTest"), Steps * StepSeconds + 30.0f);
					RecordStart = Now;
				}
			}
			if (Step >= 0)
			{
				++Frames;
				WorstMs = FMath::Max(WorstMs, Delta * 1000.0);
			}
			const float Elapsed = static_cast<float>(Now - StepStart);
			if (Step < 0 || Elapsed >= StepSeconds)
			{
				if (Step >= 0)
				{
					const int32 Count = FMath::Max(Frames, 1);
					UE_LOG(LogTemp, Display, TEXT("[VDSFXTest] %s: %.2f ms a frame, worst %.2f ms, %d frames, %.3f ms a frame in the effects actor"),
						Name(Step), Elapsed * 1000.0f / Count, WorstMs, Frames, (GVDSTickSeconds - TickSecondsBefore) * 1000.0 / Count);
				}
				++Step;
				if (!Name(Step))
				{
					UE_LOG(LogTemp, Display, TEXT("[VDSFXTest] Finished"));
					APlayerController* PC = Current->GetFirstPlayerController();
					if (PC && OldView.IsValid()) PC->SetViewTarget(OldView.Get());
					if (Camera.IsValid()) Camera->Destroy();
					// Only the test's own recording: another may have been started since.
					const bool bRecorded = bRecord && RecordingNumber == GVDSRecordingNumber;
					if (bRecorded) FinishVDSRecording(Current);
					// Leaves no marks, litter or fires of its own behind.
					FX->ClearAllFX();
					if (bQuit && bRecorded)
					{
						// The file is written in the background, which closing at once would cut short.
						QuitAt = Now + 5.0;
						return true;
					}
					if (bQuit) FPlatformMisc::RequestExit(false);
					return false;
				}
				StepStart = Now;
				Frames = 0;
				WorstMs = 0.0;
				TickSecondsBefore = GVDSTickSeconds;
				Pictures = 0;
				if (bRecord)
				{
					UE_LOG(LogTemp, Display, TEXT("[VDSFXTest] %s starts %.2f s into the recording"), Name(Step), Now - RecordStart);
				}
				Begin(FX);
				return true;
			}
			During(FX, Elapsed, Delta);
			// One picture a step, and four of the explosion, which changes quickly.
			constexpr float ExplosionTimes[] = { 0.1f, 0.4f, 0.9f, 1.7f };
			const bool bExplosion = Step == 10;
			const float NextPicture = bExplosion ? ExplosionTimes[FMath::Min(Pictures, 3)] : Step == 6 || Step == 8 ? 1.2f : 0.25f;
			if (Pictures < (bExplosion ? 4 : 1) && Elapsed >= NextPicture)
			{
				++Pictures;
				const FString Part = bExplosion ? FString::Printf(TEXT("_%d"), Pictures) : FString();
				FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("VDS_FX_%02d_%s%s.png"), Step, Name(Step), *Part), false, false);
			}
			return true;
		}
	};

	struct FVDSTestCamera
	{
		TWeakObjectPtr<AActor> Camera;
		TWeakObjectPtr<AActor> OldView;
		/** The empty road that the camera looks at, and the direction across its view. */
		FVector Spot = FVector::ZeroVector;
		FVector Side = FVector::RightVector;
		double ClearCm = 0.0;
	};

	/** Points the player's view at empty road from a low camera of its own. */
	FVDSTestCamera SetUpVDSTestCamera(UWorld* World, APlayerController* PC, double AheadCm = 650.0)
	{
		FVDSTestCamera View;
		FVector Eye;
		FRotator Look;
		PC->GetPlayerViewPoint(Eye, Look);
		const FCollisionObjectQueryParams Scenery(ECC_WorldStatic);
		FHitResult Hit;
		const FVector Below = World->LineTraceSingleByObjectType(Hit, Eye, Eye - FVector(0.0, 0.0, 5000.0), Scenery) ? Hit.ImpactPoint : FVector(Eye.X, Eye.Y, 0.0);
		// A low camera of its own, looking whichever way has the most empty road.
		const FVector Stand = Below + FVector(0.0, 0.0, 190.0);
		double BestClear = -1.0;
		float BestYaw = 0.0f;
		for (int32 i = 0; i < 16; ++i)
		{
			const float Yaw = Look.Yaw + i * 22.5f;
			const FVector End = Stand + FRotator(0.0f, Yaw, 0.0f).Vector() * 3000.0;
			const bool bBlocked = World->SweepSingleByChannel(Hit, Stand, End, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(120.0f));
			const double Clear = bBlocked ? Hit.Distance : 3000.0;
			if (Clear > BestClear)
			{
				BestClear = Clear;
				BestYaw = Yaw;
			}
		}
		const FVector Ahead = Stand + FRotator(0.0f, BestYaw, 0.0f).Vector() * AheadCm;
		View.Side = FRotationMatrix(FRotator(0.0f, BestYaw, 0.0f)).GetUnitAxis(EAxis::Y);
		View.Spot = World->LineTraceSingleByObjectType(Hit, Ahead, Ahead - FVector(0.0, 0.0, 3000.0), Scenery) ? Hit.ImpactPoint : FVector(Ahead.X, Ahead.Y, Below.Z);
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		const FRotator Aim = (View.Spot + FVector(0.0, 0.0, 70.0) - Stand).Rotation();
		if (ACameraActor* Camera = World->SpawnActor<ACameraActor>(Stand, Aim, Params))
		{
			View.Camera = Camera;
			View.OldView = PC->GetViewTarget();
			PC->SetViewTarget(Camera);
		}
		View.ClearCm = BestClear;
		return View;
	}

	void RunVDSFXTest(const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (!PC)
		{
			UE_LOG(LogTemp, Warning, TEXT("VDS.FXTest needs a running game with a player."));
			return;
		}
		// Only a running test holds the automatic thinning.
		if (GVDSAutoHeld > 0)
		{
			UE_LOG(LogTemp, Warning, TEXT("VDS.FXTest is already running."));
			return;
		}
		TSharedRef<FVDSFXTest> Test = MakeShared<FVDSFXTest>();
		Test->World = World;
		Test->bQuit = Args.Contains(TEXT("quit"));
		Test->bRecord = Args.Contains(TEXT("record"));
		Test->LastTime = FPlatformTime::Seconds();
		Test->WaitStart = Test->LastTime;
		const FVDSTestCamera View = SetUpVDSTestCamera(World, PC, Args.Contains(TEXT("far")) ? 2500.0 : 650.0);
		Test->Camera = View.Camera;
		Test->OldView = View.OldView;
		Test->Spot = View.Spot;
		Test->Side = View.Side;
		const double BestClear = View.ClearCm;
		UE_LOG(LogTemp, Display, TEXT("[VDSFXTest] Started at %s, clear for %.0f cm"), *Test->Spot.ToString(), BestClear);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float) { return Test->Tick(); }));
	}

	FAutoConsoleCommandWithWorldAndArgs GVDSFXTestCommand(
		TEXT("VDS.FXTest"),
		TEXT("VDS.FXTest [quit] [record] [far] shows and plays each crash effect in turn, with pictures and frame times. It can record the sound and then close the game. With far they are 25 m away."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunVDSFXTest));

	/**
	 * VDS.GoreTest [quit]: (1) the sixteen shapes of the blood sheet on the road, (2) a burst at each gore level,
	 * (3) and (4) the player's car into a standing person at 14 and then 27 m/s, and at the end of each the pool
	 * nearest to them from above, with the car taken away, (5) two stains thrown forwards on the
	 * car's right side. Pictures and frame times of each. (6) is what blood costs: one still view of the parked car and
	 * the road, with gore off and then full of blood, four times in turn. For that, start from the Junction T-Bone: in
	 * other layouts the car is parked among traffic, which may hit it.
	 */
	struct FVDSGoreTest
	{
		TWeakObjectPtr<UWorld> World;
		FVDSTestCamera View;
		TWeakObjectPtr<UVDSRagdollComponent> Target;
		double StepStart = 0.0;
		/** When the frames now being counted began. */
		double CountFrom = 0.0;
		double LastTime = 0.0;
		double WaitStart = 0.0;
		double HitAt = 0.0;
		double QuitAt = 0.0;
		double WorstMs = 0.0;
		int32 Step = 0;
		int32 Frames = 0;
		int32 Pictures = 0;
		int32 MostDrops = 0;
		int32 SteadyFrames = 0;
		int32 OldGore = 1;
		int32 OldRoad = INDEX_NONE;
		bool bQuit = false;
		bool bReady = false;
		bool bFullBurst = false;
		bool bStained = false;
		/** In steps 3 and 4, how many times the camera has been pointed at the body or its pool. */
		int32 Looks = 0;
		/** Where the player's car was before the test drove it. */
		FTransform CarStart = FTransform::Identity;
		bool bHaveStart = false;

		static constexpr int32 LastStep = 6;
		static constexpr int32 CostTurns = 8;
		static constexpr double CostTurnSeconds = 2.5;
		/** Step 6, in milliseconds, without blood and then with it. */
		struct FCost { double Frame = 0.0, Worst = 0.0, Game = 0.0, Render = 0.0, Card = 0.0; int32 Frames = 0; };
		FCost Costs[2];
		int32 CostTurn = -1;
		double NextBurst = 0.0;

		FVDSGoreTest() { ++GVDSAutoHeld; }
		~FVDSGoreTest() { --GVDSAutoHeld; }

		static void SetGore(int32 Level)
		{
			if (IConsoleVariable* Gore = IConsoleManager::Get().FindConsoleVariable(TEXT("vds.Gore")))
			{
				Gore->Set(Level, ECVF_SetByConsole);
			}
		}

		/** vds.UKMotorway. Returns what it was, or INDEX_NONE if there is no such setting. */
		static int32 SetRoad(int32 Value)
		{
			IConsoleVariable* Road = IConsoleManager::Get().FindConsoleVariable(TEXT("vds.UKMotorway"));
			const int32 Old = Road ? Road->GetInt() : INDEX_NONE;
			if (Road && Value >= 0 && Old != Value) Road->Set(Value, ECVF_SetByConsole);
			return Old;
		}

		void Burst(UVDSCrashFXSubsystem* FX) const
		{
			FX->SpawnBloodBurst(View.Spot + FVector(0.0f, 0.0f, 110.0f), View.Side, FVector::ZeroVector, 0.7f);
		}

		static AVDSDestructibleVehicle* PlayerCar(UWorld* Current)
		{
			const APlayerController* PC = Current->GetFirstPlayerController();
			return PC ? Cast<AVDSDestructibleVehicle>(PC->GetPawn()) : nullptr;
		}

		/** Puts the car there, clean of what the last step left on it. */
		static void Place(AVDSDestructibleVehicle* Car, UVDSInjurySubsystem* Injury, const FTransform& At, float SpeedMps)
		{
			TInlineComponentArray<UVDSDriverMeshComponent*> Drivers(Car);
			for (UVDSDriverMeshComponent* Driver : Drivers)
			{
				Injury->ForgetDriver(Driver);
			}
			Car->SetStagingFrozen(false);
			Car->ResetVehicle(At, SpeedMps, Car->VehicleCategory, false);
		}

		/** The car goes 14 m short of the nearest standing person, pointing as it does now. */
		void Drive(UWorld* Current, float SpeedMps)
		{
			APlayerController* PC = Current->GetFirstPlayerController();
			AVDSDestructibleVehicle* Car = PlayerCar(Current);
			UVDSInjurySubsystem* Injury = Current->GetSubsystem<UVDSInjurySubsystem>();
			Target = Car && Injury ? Injury->FindStandingPerson(Car->GetActorLocation()) : nullptr;
			if (PC) PC->SetViewTarget(View.OldView.IsValid() ? View.OldView.Get() : PC->GetPawn());
			if (!Car || !Target.IsValid())
			{
				UE_LOG(LogTemp, Warning, TEXT("[VDSGoreTest] No car of the player's, or nobody standing."));
				return;
			}
			if (!bHaveStart)
			{
				CarStart = Car->GetActorTransform();
				bHaveStart = true;
			}
			const FRotator Yaw(0.0f, Car->GetActorRotation().Yaw, 0.0f);
			const FVector CarAt = Car->GetActorLocation();
			const FVector Feet = Target->GetOwner()->GetActorLocation();
			FVector At = Feet - Yaw.Vector() * 1400.0;
			FHitResult Hit;
			// As high above the road there as it is here.
			const double Above = UVDSCrashFXSubsystem::TraceScenery(*Current, CarAt + FVector(0.0, 0.0, 50.0), CarAt - FVector(0.0, 0.0, 500.0), Hit)
				? CarAt.Z - Hit.ImpactPoint.Z : 100.0;
			const double Ground = UVDSCrashFXSubsystem::TraceScenery(*Current, At + FVector(0.0, 0.0, 200.0), At - FVector(0.0, 0.0, 500.0), Hit)
				? Hit.ImpactPoint.Z : Feet.Z;
			At.Z = Ground + Above;
			Place(Car, Injury, FTransform(Yaw, At), SpeedMps);
		}

		FVector BodyAt() const
		{
			// Not the middle of the mesh's bounds: once a limb is lost, those reach to the middle of the world.
			return Target.IsValid() ? Target->GetCentre() : FVector::ZeroVector;
		}

		/** The test's own camera looks down at the body from 4 m, from the side the car came from. */
		void LookAtBody(UWorld* Current)
		{
			const AVDSDestructibleVehicle* Car = PlayerCar(Current);
			APlayerController* PC = Current->GetFirstPlayerController();
			const FVector Body = BodyAt();
			if (!Car || !PC || !View.Camera.IsValid() || Body.IsZero())
			{
				return;
			}
			const FVector Eye = Body - Car->GetActorForwardVector().GetSafeNormal2D() * 300.0 + FVector(0.0, 0.0, 260.0);
			View.Camera->SetActorLocationAndRotation(Eye, (Body - Eye).Rotation());
			PC->SetViewTarget(View.Camera.Get());
			TArray<FVector4> Pools;
			Current->GetSubsystem<UVDSCrashFXSubsystem>()->GetBloodPools(Pools);
			FHitResult Hit;
			const bool bGround = Current->GetSubsystem<UVDSCrashFXSubsystem>()->TraceBlood(Body + FVector(0.0, 0.0, 50.0), Body - FVector(0.0, 0.0, 300.0), Hit);
			UE_LOG(LogTemp, Display, TEXT("[VDSGoreTest] Step %d: body at %s, ground %.1f (%s), %d pools, the last at %s"), Step, *Body.ToString(),
				bGround ? Hit.ImpactPoint.Z : 0.0, *GetNameSafe(Hit.GetComponent()), Pools.Num(), Pools.Num() > 0 ? *Pools.Last().ToString() : TEXT("nowhere"));
		}

		/** From above at the pool nearest to the body. The car may be over it, so that goes first. */
		void LookAtPool(UWorld* Current)
		{
			APlayerController* PC = Current->GetFirstPlayerController();
			const FVector Body = BodyAt();
			TArray<FVector4> Pools;
			Current->GetSubsystem<UVDSCrashFXSubsystem>()->GetBloodPools(Pools);
			if (Pools.Num() == 0 || Body.IsZero() || !PC || !View.Camera.IsValid())
			{
				UE_LOG(LogTemp, Warning, TEXT("[VDSGoreTest] Step %d: no pool to look at."), Step);
				return;
			}
			FVector4 Nearest = Pools[0];
			for (const FVector4& Pool : Pools)
			{
				if (FVector::DistSquared(FVector(Pool), Body) < FVector::DistSquared(FVector(Nearest), Body)) Nearest = Pool;
			}
			Park(Current);
			const FVector At(Nearest);
			const FVector Eye = At + FVector(-150.0, 0.0, 320.0);
			View.Camera->SetActorLocationAndRotation(Eye, (At - Eye).Rotation());
			PC->SetViewTarget(View.Camera.Get());
			UE_LOG(LogTemp, Display, TEXT("[VDSGoreTest] Step %d: picture 5 is the pool at %s, %.0f cm in radius, %.0f cm from the body, which was at %s"), Step,
				*At.ToString(), Nearest.W, FVector::Dist(At, Body), *Body.ToString());
		}

		/** Back where it began, and still. */
		void Park(UWorld* Current)
		{
			AVDSDestructibleVehicle* Car = PlayerCar(Current);
			UVDSInjurySubsystem* Injury = Current->GetSubsystem<UVDSInjurySubsystem>();
			if (Car && Injury && bHaveStart)
			{
				Place(Car, Injury, CarStart, 0.0f);
				Car->SetStagingFrozen(true);
			}
		}

		/** A round-headed and a fine thrown stain on the right side, both thrown towards the front. */
		void Stain(UWorld* Current)
		{
			AVDSDestructibleVehicle* Car = PlayerCar(Current);
			UVDSInjurySubsystem* Injury = Current->GetSubsystem<UVDSInjurySubsystem>();
			APlayerController* PC = Current->GetFirstPlayerController();
			if (!Car || !Car->ChassisBox || !Injury || !PC || !View.Camera.IsValid())
			{
				UE_LOG(LogTemp, Warning, TEXT("[VDSGoreTest] No car of the player's or no camera for the stains."));
				return;
			}
			const FTransform Box = Car->ChassisBox->GetComponentTransform();
			const FVector Extent = Car->ChassisBox->GetScaledBoxExtent();
			const FVector Forward = Box.GetUnitAxis(EAxis::X);
			const FVector Right = Box.GetUnitAxis(EAxis::Y);
			// Below the windows, as blood does not show on glass.
			const FVector Side = Box.GetLocation() + Right * Extent.Y - FVector(0.0, 0.0, 30.0);
			Injury->AddCarStain(Car, Side - Forward * 70.0, Right, Forward, 20.0f, 4);
			Injury->AddCarStain(Car, Side + Forward * 70.0, Right, Forward, 20.0f, 8);
			const FVector Eye = Side + Right * 350.0 + FVector(0.0, 0.0, 60.0);
			View.Camera->SetActorLocationAndRotation(Eye, (Side - Eye).Rotation());
			PC->SetViewTarget(View.Camera.Get());
			UE_LOG(LogTemp, Display, TEXT("[VDSGoreTest] Step 5: cell 4 (rear) and cell 8 (front) on the right side, thrown towards the front, which is to the right in the picture."));
		}

		/** As much blood in view as a bad crash leaves. */
		void Spread(UWorld* Current, UVDSCrashFXSubsystem* FX)
		{
			const FVector Forward = FVector::CrossProduct(View.Side, FVector::UpVector);
			for (int32 i = 0; i < 120; ++i)
			{
				const FVector At = View.Spot + View.Side * ((i % 12 - 5.5f) * 45.0f) + Forward * ((i / 12 - 4.5f) * 60.0f);
				FX->AddBloodMark(EVDSBloodMark::Splat, At, At + View.Side, 22.0f, 1.0f, i % 16);
			}
			AVDSDestructibleVehicle* Car = PlayerCar(Current);
			UVDSInjurySubsystem* Injury = Current->GetSubsystem<UVDSInjurySubsystem>();
			for (int32 i = 0; Car && Car->ChassisBox && Injury && i < 24; ++i)
			{
				const FTransform Box = Car->ChassisBox->GetComponentTransform();
				const FVector Extent = Car->ChassisBox->GetScaledBoxExtent();
				const FVector Back = -Box.GetUnitAxis(EAxis::X);
				Injury->AddCarStain(Car, Box.GetLocation() + Back * Extent.X + Box.GetUnitAxis(EAxis::Y) * FMath::FRandRange(-Extent.Y, Extent.Y)
					+ FVector(0.0, 0.0, FMath::FRandRange(-0.5, 0.8) * Extent.Z), Back, FVector::UpVector, 20.0f);
			}
		}

		/** Step 6. True when it is over. */
		bool Compare(UWorld* Current, UVDSCrashFXSubsystem* FX, double Elapsed, double Now, float Delta)
		{
			const int32 Turn = static_cast<int32>(Elapsed / CostTurnSeconds);
			if (Turn >= CostTurns)
			{
				for (int32 i = 0; i < 2; ++i)
				{
					const FCost& C = Costs[i];
					const double N = FMath::Max(C.Frames, 1);
					UE_LOG(LogTemp, Display, TEXT("[VDSGoreTest] Cost, gore %s: frame %.2f ms (worst %.2f), game thread %.2f, render thread %.2f, card %.2f, %d frames"),
						i == 0 ? TEXT("off") : TEXT("full"), C.Frame / N, C.Worst, C.Game / N, C.Render / N, C.Card / N, C.Frames);
				}
				return true;
			}
			const bool bBlood = Turn % 2 == 1;
			if (Turn != CostTurn)
			{
				CostTurn = Turn;
				SetGore(bBlood ? 2 : 0);
				NextBurst = Now + 0.3; // the change of level takes effect in the next frame
				bStained = false;
			}
			if (bBlood && Now >= NextBurst)
			{
				if (!bStained) Spread(Current, FX);
				bStained = true;
				NextBurst = Now + 0.5;
				Burst(FX);
			}
			// Not the change itself.
			if (Elapsed - Turn * CostTurnSeconds >= 0.8)
			{
				FCost& C = Costs[bBlood ? 1 : 0];
				++C.Frames;
				C.Frame += Delta * 1000.0;
				C.Worst = FMath::Max(C.Worst, Delta * 1000.0);
				C.Game += FPlatformTime::ToMilliseconds(GGameThreadTime);
				C.Render += FPlatformTime::ToMilliseconds(GRenderThreadTime);
				C.Card += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0));
			}
			return false;
		}

		void Begin(UWorld* Current, UVDSCrashFXSubsystem* FX)
		{
			Pictures = 0;
			CountFrom = StepStart;
			Frames = 0;
			WorstMs = 0.0;
			MostDrops = 0;
			HitAt = 0.0;
			bFullBurst = false;
			bStained = false;
			Looks = 0;
			if (Step == 1)
			{
				SetGore(2);
				const FVector Forward = FVector::CrossProduct(View.Side, FVector::UpVector);
				for (int32 Cell = 0; Cell < 16; ++Cell)
				{
					const FVector At = View.Spot + View.Side * ((Cell % 4 - 1.5f) * 110.0f) + Forward * ((Cell / 4 - 1.5f) * 110.0f);
					FX->AddBloodMark(EVDSBloodMark::Splat, At, At + View.Side, 50.0f, 1.0f, Cell);
				}
			}
			else if (Step == 2)
			{
				FX->ClearBlood();
				SetGore(1);
				Burst(FX);
			}
			else if (Step <= 4)
			{
				SetGore(2);
				Drive(Current, Step == 3 ? 14.0f : 27.0f);
			}
			else if (Step >= 6)
			{
				if (UVDSInjurySubsystem* Injury = Current->GetSubsystem<UVDSInjurySubsystem>()) Injury->ResetAll();
				FX->ClearAllFX();
				Park(Current);
				// From behind the car, over the road that the blood goes on.
				const AVDSDestructibleVehicle* Car = PlayerCar(Current);
				APlayerController* PC = Current->GetFirstPlayerController();
				if (Car && Car->ChassisBox && PC && View.Camera.IsValid())
				{
					const FTransform Box = Car->ChassisBox->GetComponentTransform();
					const FVector Back = -Box.GetUnitAxis(EAxis::X).GetSafeNormal2D();
					const FVector Rear = Box.GetLocation() + Back * Car->ChassisBox->GetScaledBoxExtent().X;
					FHitResult Hit;
					View.Spot = Rear + Back * 320.0;
					if (UVDSCrashFXSubsystem::TraceScenery(*Current, View.Spot + FVector(0.0, 0.0, 50.0), View.Spot - FVector(0.0, 0.0, 500.0), Hit))
					{
						View.Spot = Hit.ImpactPoint;
					}
					View.Side = FVector::CrossProduct(FVector::UpVector, Back);
					const FVector Eye = Rear + Back * 800.0 + FVector(0.0, 0.0, 200.0);
					View.Camera->SetActorLocationAndRotation(Eye, (Rear - Eye).Rotation());
					PC->SetViewTarget(View.Camera.Get());
				}
				else
				{
					UE_LOG(LogTemp, Warning, TEXT("[VDSGoreTest] No car of the player's or no camera for the cost."));
				}
			}
			else
			{
				SetGore(2);
				FX->ClearBlood();
				Park(Current);
			}
		}

		void Picture()
		{
			++Pictures;
			FScreenshotRequest::RequestScreenshot(FString::Printf(TEXT("VDS_GORE_%d_%d.png"), Step, Pictures), false, false);
		}

		void LogStep(UWorld* Current, const UVDSCrashFXSubsystem* FX, double Seconds) const
		{
			int32 Drops = 0, Marks = 0;
			FX->GetBloodCounts(Drops, Marks);
			const UVDSInjurySubsystem* Injury = Current->GetSubsystem<UVDSInjurySubsystem>();
			UE_LOG(LogTemp, Display, TEXT("[VDSGoreTest] Step %d: %.2f ms a frame, worst %.2f ms, %d frames; %d drops at most, %d marks, %d decals"),
				Step, Seconds * 1000.0 / FMath::Max(Frames, 1), WorstMs, Frames, MostDrops, Marks, Injury ? Injury->GetDecalCount() : 0);
		}

		/** False when the test is over. */
		bool Tick()
		{
			UWorld* Current = World.Get();
			UVDSCrashFXSubsystem* FX = Current && !Current->bIsTearingDown ? Current->GetSubsystem<UVDSCrashFXSubsystem>() : nullptr;
			const double Now = FPlatformTime::Seconds();
			if (QuitAt > 0.0)
			{
				if (Now < QuitAt)
				{
					return true;
				}
				FPlatformMisc::RequestExit(false);
				return false;
			}
			if (!FX)
			{
				SetRoad(OldRoad);
				QuitAt = bQuit ? Now + 5.0 : 0.0;
				return bQuit;
			}
			const float Delta = static_cast<float>(Now - LastTime);
			LastTime = Now;
			if (!bReady)
			{
				SteadyFrames = Delta < 0.25f ? SteadyFrames + 1 : 0;
				if (SteadyFrames < 10 && Now - WaitStart < 60.0)
				{
					return true;
				}
				bReady = true;
				Step = 1;
				StepStart = Now;
				Begin(Current, FX);
				return true;
			}
			++Frames;
			WorstMs = FMath::Max(WorstMs, Delta * 1000.0);
			int32 Drops = 0, Marks = 0;
			FX->GetBloodCounts(Drops, Marks);
			MostDrops = FMath::Max(MostDrops, Drops);
			const double Elapsed = Now - StepStart;
			bool bDone = false;
			if (Step == 1)
			{
				if (Pictures < 1 && Elapsed >= 1.0) Picture();
				bDone = Elapsed >= 2.0;
			}
			else if (Step == 2)
			{
				if (!bFullBurst && Elapsed >= 2.0)
				{
					// Low is logged apart from Full.
					LogStep(Current, FX, Elapsed);
					CountFrom = Now;
					Frames = 0;
					WorstMs = 0.0;
					MostDrops = 0;
					bFullBurst = true;
					SetGore(2);
					Burst(FX);
				}
				static constexpr double Times[] = { 0.15, 1.5, 2.15, 3.5 };
				if (Pictures < 4 && Elapsed >= Times[Pictures]) Picture();
				bDone = Elapsed >= 4.0;
			}
			else if (Step == 5)
			{
				// After the car has settled.
				if (!bStained && Elapsed >= 0.5)
				{
					bStained = true;
					Stain(Current);
				}
				if (Pictures < 1 && Elapsed >= 1.5) Picture();
				bDone = Elapsed >= 2.5;
			}
			else if (Step == 6)
			{
				bDone = Compare(Current, FX, Elapsed, Now, Delta);
			}
			else
			{
				if (HitAt <= 0.0 && Target.IsValid() && !Target->IsStanding())
				{
					HitAt = Now;
				}
				// The pool has had time to spread by the fourth. The body may have moved on since the first look.
				static constexpr double Times[] = { 0.1, 0.5, 4.0, 8.0, 9.5 };
				static constexpr double LookTimes[] = { 3.0, 7.0, 8.5 };
				if (HitAt > 0.0 && Looks < 3 && Now - HitAt >= LookTimes[Looks])
				{
					++Looks;
					if (Looks < 3)
					{
						LookAtBody(Current);
					}
					else
					{
						// Before the car is moved, which is no part of what blood costs.
						LogStep(Current, FX, Now - CountFrom);
						LookAtPool(Current);
					}
				}
				if (HitAt > 0.0 && Pictures < 5 && Now - HitAt >= Times[Pictures]) Picture();
				bDone = HitAt > 0.0 ? Now - HitAt >= 10.0 : Elapsed >= 6.0;
				if (bDone && HitAt <= 0.0)
				{
					UE_LOG(LogTemp, Warning, TEXT("[VDSGoreTest] Step %d: the car struck nobody."), Step);
				}
			}
			if (!bDone)
			{
				return true;
			}
			if (Looks < 3) LogStep(Current, FX, Now - CountFrom);
			if (Step < LastStep)
			{
				++Step;
				StepStart = Now;
				Begin(Current, FX);
				return true;
			}
			UE_LOG(LogTemp, Display, TEXT("[VDSGoreTest] Finished"));
			APlayerController* PC = Current->GetFirstPlayerController();
			if (PC && View.OldView.IsValid()) PC->SetViewTarget(View.OldView.Get());
			if (View.Camera.IsValid()) View.Camera->Destroy();
			if (UVDSInjurySubsystem* Injury = Current->GetSubsystem<UVDSInjurySubsystem>())
			{
				Injury->ResetAll();
			}
			if (AVDSDestructibleVehicle* Car = PlayerCar(Current))
			{
				Car->SetStagingFrozen(false);
			}
			FX->ClearAllFX();
			SetGore(OldGore);
			SetRoad(OldRoad);
			if (bQuit)
			{
				// The pictures are written in the background.
				QuitAt = Now + 3.0;
				return true;
			}
			return false;
		}
	};

	void RunVDSGoreTest(const TArray<FString>& Args, UWorld* World)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (!PC || GVDSAutoHeld > 0)
		{
			UE_LOG(LogTemp, Warning, TEXT("VDS.GoreTest needs a running game with a player, and no other test running."));
			return;
		}
		TSharedRef<FVDSGoreTest> Test = MakeShared<FVDSGoreTest>();
		Test->World = World;
		Test->bQuit = Args.Contains(TEXT("quit"));
		Test->OldGore = UVDSInjurySubsystem::GoreLevel();
		Test->LastTime = FPlatformTime::Seconds();
		Test->WaitStart = Test->LastTime;
		// Hardly anyone walks beside the motorway, so the test is done on the city road. It is built with the layout,
		// which may still be the motorway's if the setting has only just been changed.
		Test->OldRoad = FVDSGoreTest::SetRoad(0);
		const bool bRebuild = Test->OldRoad != INDEX_NONE;
		if (bRebuild) PC->ConsoleCommand(TEXT("ke * EnterStagingMode True"));
		// The game starts on the staging screen, without a car to drive.
		if (bRebuild || !FVDSGoreTest::PlayerCar(World)) PC->ConsoleCommand(TEXT("ke * LaunchDrivingMode"));
		Test->View = SetUpVDSTestCamera(World, PC);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float) { return Test->Tick(); }));
	}

	FAutoConsoleCommandWithWorldAndArgs GVDSGoreTestCommand(
		TEXT("VDS.GoreTest"),
		TEXT("VDS.GoreTest [quit] shows the blood shapes, bursts and two people struck, with pictures and frame times, then times one view with gore off and full in turn."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunVDSGoreTest));

	FAutoConsoleCommandWithWorldAndArgs GVDSRecordAudioCommand(
		TEXT("VDS.RecordAudio"),
		TEXT("VDS.RecordAudio <seconds> <name> records the game's sound to a WAV file under Saved/."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RecordVDSAudio));
}

const FLinearColor UVDSCrashFXSubsystem::GlassColour(0.85f, 0.95f, 1.0f);

AVDSCrashFXActor::AVDSCrashFXActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork; // after the camera has moved

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);

	SparksMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SparksMesh"));
	SparksMesh->SetupAttachment(Root);
	SparksMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SparksMesh->SetCastShadow(false);
	SparksMesh->bVisibleInRayTracing = false;
	SparksMesh->bUseAsyncCooking = false;

	SmokeMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SmokeMesh"));
	SmokeMesh->SetupAttachment(Root);
	SmokeMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SmokeMesh->SetCastShadow(false);
	SmokeMesh->bVisibleInRayTracing = false;
	SmokeMesh->bUseAsyncCooking = false;

	SkidMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("SkidMesh"));
	SkidMesh->SetupAttachment(Root);
	SkidMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SkidMesh->SetCastShadow(false);
	SkidMesh->bVisibleInRayTracing = false;
	SkidMesh->bUseAsyncCooking = false;

	PuddleMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("PuddleMesh"));
	PuddleMesh->SetupAttachment(Root);
	PuddleMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PuddleMesh->SetCastShadow(false);
	PuddleMesh->bVisibleInRayTracing = false;
	PuddleMesh->bUseAsyncCooking = false;

	FireMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("FireMesh"));
	FireMesh->SetupAttachment(Root);
	FireMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FireMesh->SetCastShadow(false);
	FireMesh->bVisibleInRayTracing = false;
	FireMesh->bUseAsyncCooking = false;

	BloodMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("BloodMesh"));
	BloodMesh->SetupAttachment(Root);
	BloodMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BloodMesh->SetCastShadow(false);
	BloodMesh->bVisibleInRayTracing = false;
	BloodMesh->bUseAsyncCooking = false;

	ScorchMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("ScorchMesh"));
	ScorchMesh->SetupAttachment(Root);
	ScorchMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ScorchMesh->SetCastShadow(false);
	ScorchMesh->bVisibleInRayTracing = false;
	ScorchMesh->bUseAsyncCooking = false;

	BitsMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("BitsMesh"));
	BitsMesh->SetupAttachment(Root);
	BitsMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BitsMesh->SetCastShadow(false);
	BitsMesh->bVisibleInRayTracing = false;
	BitsMesh->bUseAsyncCooking = false;

	for (int32 Block = 0; Block < LitterBlocks; ++Block)
	{
		const FName LitterName(*FString::Printf(TEXT("LitterMesh_%d"), Block));
		UProceduralMeshComponent* Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(LitterName);
		Mesh->SetupAttachment(Root);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCastShadow(false);
		Mesh->bVisibleInRayTracing = false;
		Mesh->bUseAsyncCooking = false;
		LitterMeshes.Add(Mesh);
	}

	// The three are separate meshes, which would otherwise be drawn in no fixed order.
	// Marks lie on the ground, so everything else is drawn over them.
	SkidMesh->TranslucencySortPriority = -4;
	ScorchMesh->TranslucencySortPriority = -3;
	BloodMesh->TranslucencySortPriority = -2;
	PuddleMesh->TranslucencySortPriority = -1;
	SmokeMesh->TranslucencySortPriority = 0;
	FireMesh->TranslucencySortPriority = 1;

	BlastMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("BlastMesh"));
	BlastMesh->SetupAttachment(Root);
	BlastMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BlastMesh->SetCastShadow(false);
	BlastMesh->bVisibleInRayTracing = false;
	BlastMesh->bUseAsyncCooking = false;
	BlastMesh->TranslucencySortPriority = 2;

	DrawnFX = CreateDefaultSubobject<UVDSDrawnFX>(TEXT("DrawnFX"));
	DrawnFX->SetupAttachment(Root);

	// Nothing else is overridden, so the level's own post-process settings stand. These two are switched on by
	// HoldExposure, only around a flash or an explosion.
	ExposureSpeeds = CreateDefaultSubobject<UPostProcessComponent>(TEXT("ExposureSpeeds"));
	ExposureSpeeds->SetupAttachment(Root);
	ExposureSpeeds->bUnbound = true;
	ExposureSpeeds->Settings.bOverride_AutoExposureSpeedUp = false;
	ExposureSpeeds->Settings.AutoExposureSpeedUp = 0.8f; // adapting to a brighter scene
	ExposureSpeeds->Settings.bOverride_AutoExposureSpeedDown = false;
	ExposureSpeeds->Settings.AutoExposureSpeedDown = 3.0f; // and back to a darker one

	for (int32 i = 0; i <= FlashLights; ++i)
	{
		const bool bFlash = i < FlashLights;
		const FName LightName(*FString::Printf(TEXT("FXLight_%d"), i));
		UPointLightComponent* Light = CreateDefaultSubobject<UPointLightComponent>(LightName);
		Light->SetupAttachment(Root);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetCastShadows(false);
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetAttenuationRadius(bFlash ? 1800.0f : 1100.0f);
		Light->SetLightColor(bFlash ? FLinearColor(1.0f, 0.72f, 0.42f) : FLinearColor(1.0f, 0.45f, 0.12f));
		Light->SetIntensity(0.0f);
		Light->SetVisibility(false);
		Lights.Add(Light);
	}
}

void AVDSCrashFXActor::BeginPlay()
{
	Super::BeginPlay();
	ApplyMaterials();
	if (UWorld* World = GetWorld())
	{
		LastRealSeconds = World->GetRealTimeSeconds();
	}
}

void AVDSCrashFXActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	FinishVDSRecording(GetWorld()); // the level may end before the time is up
	StopLoopVoices();
	// The pitch is set on the audio device, which outlives the level.
	UGameplayStatics::SetGlobalPitchModulation(this, 1.0f, 0.0f);
	GVDSAutoScale = 1.0f;
	Super::EndPlay(EndPlayReason);
}

void AVDSCrashFXActor::ApplyMaterials()
{
	if (bMaterialsApplied)
	{
		return;
	}
	bMaterialsApplied = true;
	DrawnFX->LoadMaterial();
	const TCHAR* Fallback = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	SparkMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_SparkStreak.M_VDS_SparkStreak"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	bSparkStreak = SparkMat != nullptr;
	if (!SparkMat)
	{
		SparkMat = LoadFXMat(TEXT("/Game/Materials/M_VDS_Spark.M_VDS_Spark"), Fallback);
	}
	SmokeMat  = LoadFXMat(TEXT("/Game/Materials/M_VDS_Smoke.M_VDS_Smoke"), Fallback);
	SkidMat   = LoadFXMat(TEXT("/Game/Materials/M_VDS_SkidMark.M_VDS_SkidMark"), Fallback);
	// Without it there are no scorch marks.
	ScorchMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_Scorch.M_VDS_Scorch"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	PuddleMat = LoadFXMat(TEXT("/Game/Materials/M_VDS_FluidPuddle.M_VDS_FluidPuddle"), Fallback);
	FireMat   = LoadFXMat(TEXT("/Game/Materials/M_VDS_Fire.M_VDS_Fire"), Fallback);
	WetMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_WetPatch.M_VDS_WetPatch"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	const bool bWetPatch = WetMat != nullptr;
	if (!WetMat)
	{
		WetMat = PuddleMat;
	}
	// Flipbook materials read two frames from UV0 and UV1 and the blend from UV2.x. Without them the plain ones are used.
	if (UMaterialInterface* Flip = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_SmokeFlip.M_VDS_SmokeFlip"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		SmokeMat = Flip;
		bSmokeFlipbook = true;
	}
	if (UMaterialInterface* Flip = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_FlameFlip.M_VDS_FlameFlip"), nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		FireMat = Flip;
		bFireFlipbook = true;
	}
	// Without it an explosion is made of fireballs instead.
	BlastMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_ExplosionFlip.M_VDS_ExplosionFlip"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	bBlastFlipbook = BlastMat != nullptr;
	// Smoke and flames in one mesh, sorted together. Without this material they stay apart, flames in front.
	UMaterialInterface* Both = CVarVDSFXOneSmokeMesh.GetValueOnGameThread() != 0
		? LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_SmokeFlameFlip.M_VDS_SmokeFlameFlip"), nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
	if (Both)
	{
		if (bSmokeFlipbook)
		{
			SmokeApartMat = SmokeMat;
		}
		SmokeMat = Both;
		bSmokeFlipbook = true;
		bSmokeWithFlames = true;
	}
	static bool bWarned = false;
	if (!bWarned)
	{
		bWarned = true;
		if (!bSparkStreak) UE_LOG(LogTemp, Warning, TEXT("VDS FX: M_VDS_SparkStreak is missing, so the sparks are the thin kind."));
		if (!bSmokeFlipbook) UE_LOG(LogTemp, Warning, TEXT("VDS FX: M_VDS_SmokeFlip is missing, so the smoke is the plain kind."));
		if (!bFireFlipbook && !bSmokeWithFlames) UE_LOG(LogTemp, Warning, TEXT("VDS FX: M_VDS_FlameFlip is missing, so the fire is the plain kind."));
		if (!bWetPatch) UE_LOG(LogTemp, Warning, TEXT("VDS FX: M_VDS_WetPatch is missing, so puddles are the soft kind."));
		if (!ScorchMat) UE_LOG(LogTemp, Warning, TEXT("VDS FX: M_VDS_Scorch is missing, so nothing is scorched."));
		if (!bBlastFlipbook) UE_LOG(LogTemp, Warning, TEXT("VDS FX: M_VDS_ExplosionFlip is missing, so explosions are made of fireballs."));
	}
	BitsMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_CrashBits.M_VDS_CrashBits"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	bBitsGlint = BitsMat != nullptr; // only this material reads the glint from vertex alpha
	if (!BitsMat)
	{
		BitsMat = LoadFXMat(TEXT("/Game/Materials/M_VDS_VertexColorPBR.M_VDS_VertexColorPBR"), Fallback);
	}
	if (SparksMesh && SparkMat)  SparksMesh->SetMaterial(0, SparkMat);
	if (SmokeMesh && SmokeMat)   SmokeMesh->SetMaterial(0, SmokeMat);
	if (SkidMesh && SkidMat)     SkidMesh->SetMaterial(0, SkidMat);
	if (PuddleMesh && WetMat)    PuddleMesh->SetMaterial(0, WetMat);
	if (ScorchMesh && ScorchMat) ScorchMesh->SetMaterial(0, ScorchMat);
	if (FireMesh && FireMat)     FireMesh->SetMaterial(0, FireMat);
	if (BlastMesh && BlastMat)   BlastMesh->SetMaterial(0, BlastMat);
}

void AVDSCrashFXActor::AddSpark(const FVector& Pos, const FVector& Vel, const FLinearColor& Color, float Lifetime, float GroundZ)
{
	ApplyMaterials();
	TrimVDSPool(Sparks, MaxSparks, MaxSparks / 8);
	FSparkParticle P;
	P.Pos = Pos;
	P.Vel = Vel;
	P.Color = Color;
	P.Age = 0.0f;
	P.Lifetime = FMath::Max(0.08f, Lifetime);
	P.GroundZ = GroundZ;
	Sparks.Add(P);
}

bool AVDSCrashFXActor::HasRoomForTrafficSmoke() const
{
	return Smoke.Num() * 3 <= ScaleVDSCount(MaxSmoke);
}

void AVDSCrashFXActor::AddSmoke(const FVector& Pos, const FVector& Vel, const FLinearColor& Tint, float StartSizeCm, float EndSizeCm, float Lifetime, float Share)
{
	if (!TakeVDSPuff(Share))
	{
		return;
	}
	ApplyMaterials();
	TrimVDSPool(Smoke, MaxSmoke, MaxSmoke / 8);
	FSmokeParticle P;
	P.Pos = Pos;
	P.Vel = Vel;
	P.Tint = Tint;
	P.StartSizeCm = StartSizeCm;
	P.EndSizeCm = EndSizeCm;
	P.Age = 0.0f;
	P.Lifetime = FMath::Max(0.25f, Lifetime);
	P.Rotation = FMath::FRandRange(0.0f, 2.0f * PI);
	P.StartFrame = FMath::RandRange(0, VDSSmokeFlipColumns * VDSSmokeFlipRows - 1);
	P.bMirror = FMath::RandBool();
	Smoke.Add(P);
}

void AVDSCrashFXActor::AddBit(const FVector& Pos, const FVector& Vel, const FLinearColor& Color, float SizeCm, float GroundZ)
{
	ApplyMaterials();
	// A full pool makes room from what lies still before it drops anything.
	if (Bits.Num() >= ScaleVDSCount(MaxBits))
	{
		MoveRestingToLitter(0.0f);
	}
	TrimVDSPool(Bits, MaxBits, MaxBits / 8);
	FBitParticle B;
	B.Pos = Pos;
	B.Vel = Vel;
	B.Color = Color;
	B.SizeCm = SizeCm;
	B.GroundZ = GroundZ;
	B.Rotation = FRotator(FMath::FRandRange(-180.0f, 180.0f), FMath::FRandRange(-180.0f, 180.0f), FMath::FRandRange(-180.0f, 180.0f));
	B.Spin = FRotator(FMath::FRandRange(-720.0f, 720.0f), FMath::FRandRange(-360.0f, 360.0f), FMath::FRandRange(-720.0f, 720.0f));
	B.bGlass = Color.Equals(UVDSCrashFXSubsystem::GlassColour);
	B.bGlint = B.bGlass && FMath::FRand() < 0.5f;
	Bits.Add(B);
	bBitsDirty = true;
}

void AVDSCrashFXActor::AddSkid(const FVector& StartWorld, const FVector& EndWorld, float WidthCm, float Alpha)
{
	ApplyMaterials();
	if (FVector::DistSquared(StartWorld, EndWorld) < 64.0f)
	{
		return;
	}
	FSkidSegment Seg;
	// Just above the contact, so that marks stay on ramps and slopes, and above the painted lines at 1.7 cm.
	Seg.Start = StartWorld + FVector(0.0f, 0.0f, 2.0f);
	Seg.End = EndWorld + FVector(0.0f, 0.0f, 2.0f);
	const FVector Dir = (Seg.End - Seg.Start).GetSafeNormal2D();
	if (Dir.IsNearlyZero())
	{
		return;
	}
	Seg.EndSide = FVector(-Dir.Y, Dir.X, 0.0f) * (WidthCm * 0.5f);
	Seg.StartSide = Seg.EndSide;
	Seg.Alpha = FMath::Clamp(Alpha, 0.05f, 1.0f);

	// Carry on the strip that ends where this one starts, so that there is no gap at the corner.
	// Far enough back for fifty cars leaving four strips each.
	const int32 Recent = FMath::Min(Skids.Num(), 256);
	for (int32 Back = 0; Back < Recent; ++Back)
	{
		const FSkidSegment& Prev = Skids[(LastSkidIndex - Back + Skids.Num()) % Skids.Num()];
		if (FVector::DistSquared(Prev.End, Seg.Start) < 144.0f && FVector::DotProduct(Prev.EndSide, Seg.EndSide) > 0.0)
		{
			Seg.Start = Prev.End;
			Seg.StartSide = Prev.EndSide;
			Seg.StartV = Prev.EndV;
			break;
		}
	}
	Seg.EndV = Seg.StartV + static_cast<float>(FVector::Dist(Seg.Start, Seg.End)) * 0.01f;

	if (Skids.Num() < MaxSkids)
	{
		LastSkidIndex = Skids.Add(Seg);
	}
	else
	{
		Skids[SkidWriteIndex] = Seg;
		LastSkidIndex = SkidWriteIndex;
		SkidWriteIndex = (SkidWriteIndex + 1) % MaxSkids;
	}
	bSkidsDirty = true;
}

uint32 AVDSCrashFXActor::AddScorch(const FVector& Point, const FVector& Normal, float HalfCm)
{
	ApplyMaterials();
	// Not on a wall.
	if (!ScorchMat || Normal.Z < 0.5)
	{
		return 0;
	}
	// Smaller on a slope, so that it does not hang over a ramp's sides.
	if (Normal.Z < 0.99)
	{
		HalfCm = FMath::Min(HalfCm, 150.0f);
	}
	for (const FScorchMark& Other : Scorches)
	{
		if (Other.HalfCm >= HalfCm && FVector::DistSquared(Other.Center, Point) < FMath::Square(150.0))
		{
			return 0;
		}
	}
	FScorchMark Mark;
	// Clear of the painted lines, whose tops are at 1.7 cm. What lies over what among the marks is set by their
	// sort priorities, as none of them writes depth.
	Mark.Center = Point + Normal * 2.2;
	Mark.Normal = Normal;
	Mark.HalfCm = HalfCm;
	Mark.Yaw = FMath::FRandRange(0.0f, 2.0f * PI);
	Mark.Frame = FMath::RandRange(0, VDSSmokeFlipColumns * VDSSmokeFlipRows - 1);
	Mark.bMirror = FMath::RandBool();
	Mark.Id = ++LastScorchId;
	if (Scorches.Num() < MaxScorches)
	{
		Scorches.Add(Mark);
	}
	else
	{
		Scorches[ScorchWriteIndex] = Mark;
		ScorchWriteIndex = (ScorchWriteIndex + 1) % MaxScorches;
	}
	bScorchDirty = true;
	bScorchFading = true;
	return Mark.Id;
}

bool AVDSCrashFXActor::GrowScorch(uint32 Id, float HalfCm)
{
	for (FScorchMark& Mark : Scorches)
	{
		if (Mark.Id == Id)
		{
			if (Mark.Normal.Z < 0.99)
			{
				HalfCm = FMath::Min(HalfCm, 150.0f);
			}
			if (HalfCm >= Mark.HalfCm + 1.0f)
			{
				Mark.HalfCm = HalfCm;
				bScorchDirty = true;
			}
			return true;
		}
	}
	return false;
}

void AVDSCrashFXActor::AddAftermath(const FVector& Centre, float RadiusCm, bool bOnGround)
{
	// A blast near a column that still rises starts that one again, so that a chain does not pile smoke on smoke.
	const FVector Foot = Centre + FVector(0.0, 0.0, 60.0);
	FSmokeColumn* Near = SmokeColumns.FindByPredicate([&Foot](const FSmokeColumn& Column)
	{
		return FVector::DistSquared(Column.Pos, Foot) < FMath::Square(600.0);
	});
	if (Near)
	{
		Near->Pos = Foot;
		Near->Age = 0.0f;
	}
	else
	{
		if (SmokeColumns.Num() >= MaxSmokeColumns)
		{
			int32 Oldest = 0;
			for (int32 i = 1; i < SmokeColumns.Num(); ++i)
			{
				if (SmokeColumns[i].Age > SmokeColumns[Oldest].Age)
				{
					Oldest = i;
				}
			}
			SmokeColumns.RemoveAt(Oldest);
		}
		FSmokeColumn Column;
		Column.Pos = Foot;
		SmokeColumns.Add(Column);
	}
	if (!bOnGround)
	{
		return;
	}
	FHitResult Hit;
	if (FindGround(Centre, FVector::UpVector, Hit) && IsOpenGround(Hit))
	{
		AddScorch(Hit.ImpactPoint, Hit.ImpactNormal, RadiusCm * 0.45f);
	}
	const int32 Count = FMath::RandRange(3, 5);
	for (int32 i = 0; i < Count; ++i)
	{
		const float Angle = FMath::FRandRange(0.0f, 2.0f * PI);
		const float Out = FMath::Sqrt(FMath::FRand()) * RadiusCm * 0.5f;
		const FVector At = Centre + FVector(FMath::Cos(Angle) * Out, FMath::Sin(Angle) * Out, 100.0f);
		// From a metre up, for ground that rises. Nothing there, or well above or below the ground under the
		// blast, such as on top of a barrier's collision box: no fire.
		if (!FindGround(At, FVector::UpVector, Hit) || FMath::Abs(Hit.ImpactPoint.Z - Centre.Z) > 50.0)
		{
			continue;
		}
		if (BurnPatches.Num() >= MaxBurnPatches)
		{
			BurnPatches.RemoveAt(0);
		}
		FBurnPatch Patch;
		Patch.Pos = Hit.ImpactPoint;
		Patch.Lifetime = FMath::FRandRange(3.0f, 7.0f);
		Patch.NextFlame = FMath::FRandRange(0.0f, 0.1f);
		BurnPatches.Add(Patch);
	}
}

void AVDSCrashFXActor::UpdateAftermath(float Dt)
{
	if (bScorchFading)
	{
		bScorchFading = false;
		for (FScorchMark& Mark : Scorches)
		{
			if (Mark.Age < 0.3f)
			{
				Mark.Age += Dt;
				bScorchDirty = true;
				bScorchFading = true;
			}
		}
	}
	if (BurnPatches.Num() > 0)
	{
		// They give way to the fires of cars before the pool is full.
		const int32 FlameRoom = ScaleVDSCount(MaxFire) * 3 / 4;
		for (FBurnPatch& Patch : BurnPatches)
		{
			Patch.Age += Dt;
			Patch.NextFlame -= Dt;
			if (Patch.NextFlame > 0.0f)
			{
				continue;
			}
			// Ten a second, each living half a second: about five at a time.
			Patch.NextFlame += 0.1f;
			// Smaller over the last second and a half.
			const float Size = FMath::Clamp((Patch.Lifetime - Patch.Age) / 1.5f, 0.35f, 1.0f);
			const FVector At = Patch.Pos + FVector(FMath::FRandRange(-14.0f, 14.0f), FMath::FRandRange(-14.0f, 14.0f), 14.0f * Size);
			const FVector Rise(FMath::FRandRange(-8.0f, 8.0f), FMath::FRandRange(-8.0f, 8.0f), 30.0f);
			if (Fire.Num() < FlameRoom && AddFire(At, Rise, 24.0f * Size, 44.0f * Size, FMath::FRandRange(0.45f, 0.55f)))
			{
				Fire.Last().bPatch = true;
			}
		}
		BurnPatches.RemoveAll([](const FBurnPatch& Patch) { return Patch.Age >= Patch.Lifetime; });
	}
	if (SmokeColumns.Num() > 0)
	{
		for (FSmokeColumn& Column : SmokeColumns)
		{
			Column.Age += Dt;
			Column.NextPuff -= Dt;
			if (Column.NextPuff > 0.0f)
			{
				continue;
			}
			Column.NextPuff += 0.25f;
			// Leaves the pool to crashes and fires while it is more than half in use.
			if (Smoke.Num() * 2 > ScaleVDSCount(MaxSmoke))
			{
				continue;
			}
			const float Opacity = FMath::Lerp(1.0f, 0.45f, FMath::Clamp(Column.Age / 7.0f, 0.0f, 1.0f));
			AddSmoke(Column.Pos + FVector(FMath::FRandRange(-35.0f, 35.0f), FMath::FRandRange(-35.0f, 35.0f), 0.0f),
				FVector(FMath::FRandRange(-20.0f, 20.0f), FMath::FRandRange(-20.0f, 20.0f), 150.0f),
				FLinearColor(0.07f, 0.07f, 0.08f, Opacity), 120.0f, 450.0f, 3.5f);
		}
		SmokeColumns.RemoveAll([](const FSmokeColumn& Column) { return Column.Age >= 7.0f; });
	}
}

void AVDSCrashFXActor::RebuildScorchMesh()
{
	if (!ScorchMesh)
	{
		return;
	}
	FVDSQuadBatch& Batch = GetVDSScratchBatch();
	const FVector2D Plain[4] = { FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, 1), FVector2D(0, 1) };
	for (const FScorchMark& Mark : Scorches)
	{
		// One faint patch over the whole mark and five smaller ones within it, darkest where they overlap. A
		// single patch is so even that it passes for a shadow.
		const float Shown = FMath::Clamp(Mark.Age / 0.3f, 0.0f, 1.0f);
		for (int32 i = 0; i < 6; ++i)
		{
			const int32 Lobe = i - 1;
			const bool bWhole = i == 0;
			const float Half = Mark.HalfCm * (bWhole ? 1.0f : 0.72f - 0.07f * Lobe);
			const float Out = bWhole ? 0.0f : Mark.HalfCm * (0.08f + 0.09f * Lobe);
			const float Bearing = Mark.Yaw + 2.4f * Lobe;
			const float Turn = bWhole ? Mark.Yaw : Mark.Yaw * 3.0f + 1.7f * Lobe;
			// Each turned its own way, and lying on the slope of the ground.
			const FVector Away = FVector::VectorPlaneProject(FVector(FMath::Cos(Bearing), FMath::Sin(Bearing), 0.0f), Mark.Normal);
			const FVector Along = FVector::VectorPlaneProject(FVector(FMath::Cos(Turn), FMath::Sin(Turn), 0.0f), Mark.Normal).GetSafeNormal();
			const FVector Centre = Mark.Center + Away * Out;
			const FVector X = Along * Half;
			const FVector Y = FVector::CrossProduct(Mark.Normal, Along) * Half;
			const FLinearColor Colour(0.0f, 0.0f, 0.0f, (bWhole ? 0.45f : 0.42f) * Shown);
			Batch.Add(Centre - X - Y, Centre + X - Y, Centre + X + Y, Centre - X + Y,
				Mark.Normal, FProcMeshTangent(Along, false), Colour, Colour);
			// The whole patch for its round fall-off, and one cell of the smoke sheet for its ragged edge.
			FVector2D Cell[4];
			GetVDSFlipUVs((Mark.Frame + i * 11) % (VDSSmokeFlipColumns * VDSSmokeFlipRows), VDSSmokeFlipColumns, VDSSmokeFlipRows, Mark.bMirror, Cell);
			Batch.AddUVs(Plain, Cell, 0.0f);
		}
	}
	SubmitVDSQuads(ScorchMesh, Batch, ScorchQuads, ScorchMat);
}

void AVDSCrashFXActor::AddFluidPuddle(const FVector& WorldPos, const FLinearColor& Tint, float MaxRadiusCm)
{
	// On the road under the car, which may be a bridge or a ramp.
	FHitResult Hit;
	if (!FindGround(WorldPos, FVector::UpVector, Hit) || !IsOpenGround(Hit))
	{
		return;
	}
	ApplyMaterials();
	FFluidPuddle P;
	P.Center = Hit.ImpactPoint + Hit.ImpactNormal * 1.9;
	P.Normal = Hit.ImpactNormal;
	P.Tint = Tint;
	P.CurrentRadiusCm = 28.0f;
	P.MaxRadiusCm = FMath::Max(45.0f, MaxRadiusCm);
	P.Yaw = FMath::FRandRange(0.0f, 2.0f * PI);
	P.Frame = FMath::RandRange(0, VDSSmokeFlipColumns * VDSSmokeFlipRows - 1);
	P.bMirror = FMath::RandBool();

	if (Puddles.Num() < MaxPuddles)
	{
		Puddles.Add(P);
	}
	else
	{
		Puddles[PuddleWriteIndex] = P;
		PuddleWriteIndex = (PuddleWriteIndex + 1) % MaxPuddles;
	}
	bPuddlesDirty = true;
}

bool AVDSCrashFXActor::AddFire(const FVector& Pos, const FVector& Vel, float StartSizeCm, float EndSizeCm, float Lifetime)
{
	if (!TakeVDSPuff())
	{
		return false;
	}
	ApplyMaterials();
	TrimVDSPool(Fire, MaxFire, 1);
	FFireParticle F;
	F.Pos = Pos;
	F.Vel = Vel;
	F.StartSizeCm = StartSizeCm;
	F.EndSizeCm = EndSizeCm;
	F.Age = 0.0f;
	F.Lifetime = FMath::Max(0.18f, Lifetime);
	F.Rotation = FMath::DegreesToRadians(FMath::FRandRange(-12.0f, 12.0f)); // flames stay more or less upright
	F.StartFrame = FMath::RandRange(0, VDSFireFlipColumns * VDSFireFlipRows - 1);
	F.bMirror = FMath::RandBool();
	Fire.Add(F);
	return true;
}

void AVDSCrashFXActor::AddFireball(const FVector& Pos, const FVector& Vel, float StartSizeCm, float EndSizeCm, float Lifetime)
{
	if (AddFire(Pos, Vel, StartSizeCm, EndSizeCm, Lifetime))
	{
		Fire.Last().Drag = 3.0f;
	}
}

void AVDSCrashFXActor::HoldExposure(float DeltaSeconds)
{
	// A flash, an explosion sheet or the fireballs that stand in for it.
	bool bBlazing = Blasts.Num() > 0
		|| Fire.ContainsByPredicate([](const FFireParticle& F) { return F.Drag > 0.0f; });
	for (const float Left : FlashLeft)
	{
		bBlazing |= Left > 0.0f;
	}
	ExposureLeft = bBlazing ? VDSExposureUpSeconds + VDSExposureDownSeconds : FMath::Max(ExposureLeft - DeltaSeconds, 0.0f);
	if (ExposureSpeeds)
	{
		// Slow to darken while it burns and just after, then quick to brighten again, then the level's own.
		ExposureSpeeds->Settings.bOverride_AutoExposureSpeedUp = ExposureLeft > VDSExposureDownSeconds;
		ExposureSpeeds->Settings.bOverride_AutoExposureSpeedDown = ExposureLeft > 0.0f;
	}
}

bool AVDSCrashFXActor::HasRoomForFlame(const FVector& Pos) const
{
	int32 Near = 0;
	for (const FFireParticle& F : Fire)
	{
		// Fireballs, which slow, are not a fire's flames.
		if (F.Drag <= 0.0f && !F.bPatch && FVector::DistSquared(F.Pos, Pos) < FMath::Square(200.0))
		{
			++Near;
		}
	}
	return Near < MaxFlamesAFire;
}

bool AVDSCrashFXActor::AddBlast(const FVector& Pos, float RadiusCm, double GroundZ)
{
	ApplyMaterials();
	DrawnFX->AddExplosion(Pos, RadiusCm);
	if (DrawnFX->DrawsSmoke())
	{
		return true;
	}
	if (!bBlastFlipbook)
	{
		return false;
	}
	const int32 Count = VDS::ThinnedCount(BlastsPerExplosion, GetVDSFXScale());
	const float FirstAngle = FMath::FRandRange(-PI, PI);
	for (int32 i = 0; i < Count; ++i)
	{
		TrimVDSPool(Blasts, MaxBlasts, 1);
		const bool bMiddle = i == 0;
		FBlastParticle P;
		// Low, so that it sits on the ground, and not all at one height. The material hides where the ground cuts it.
		P.Origin = Pos + FVector(0.0f, 0.0f, 20.0f + RadiusCm * (0.12f + FMath::FRandRange(0.0f, 0.12f)));
		P.GroundZ = GroundZ;
		if (i == 1 || i == 2)
		{
			// The first two thrown run along the ground, roughly opposite ways.
			const float Angle = i == 1 ? FirstAngle : FirstAngle + PI + FMath::FRandRange(-0.35f, 0.35f);
			P.Dir = FVector(FMath::Cos(Angle), FMath::Sin(Angle), FMath::FRandRange(0.0f, 0.15f));
		}
		else if (!bMiddle)
		{
			P.Dir = FVector(FMath::FRandRange(-1.0f, 1.0f), FMath::FRandRange(-1.0f, 1.0f), FMath::FRandRange(0.0f, 0.8f));
		}
		P.RadiusCm = RadiusCm;
		P.SizeScale = bMiddle ? 1.0f : FMath::FRandRange(0.7f, 1.1f);
		P.Lifetime = FMath::FRandRange(1.2f, 1.8f);
		P.Roll = FMath::FRandRange(-PI, PI);
		P.bMirror = FMath::RandBool();
		Blasts.Add(P);
	}
	return true;
}

void AVDSCrashFXActor::Flash(const FVector& Pos, float Scale, float Seconds)
{
	if (Lights.Num() <= FlashLights || VDSCrashSkip::Is(VDSCrashSkip::Flash))
	{
		return;
	}
	// The one with the least time left.
	int32 Index = 0;
	for (int32 i = 1; i < FlashLights; ++i)
	{
		if (FlashLeft[i] < FlashLeft[Index]) Index = i;
	}
	if (UPointLightComponent* Light = Lights[Index])
	{
		FlashLeft[Index] = Seconds;
		FlashSeconds[Index] = Seconds;
		FlashScale[Index] = Scale;
		Light->SetWorldLocation(Pos + FVector(0.0f, 0.0f, VDSFlashLiftCm));
		Light->SetIntensity(VDSFlashCandelas * Scale);
		Light->SetVisibility(true);
	}
}

float AVDSCrashFXActor::TraceGroundZ(const FVector& Pos, const FVector& Normal) const
{
	float GroundZ = 0.0f;
	FindGroundZ(Pos, Normal, GroundZ);
	return GroundZ;
}

bool AVDSCrashFXActor::FindGroundZ(const FVector& Pos, const FVector& Normal, float& OutZ) const
{
	FHitResult Hit;
	if (!FindGround(Pos, Normal, Hit))
	{
		return false;
	}
	OutZ = static_cast<float>(Hit.ImpactPoint.Z);
	return true;
}

bool AVDSCrashFXActor::FindGround(const FVector& Pos, const FVector& Normal, FHitResult& OutHit, bool bBlood) const
{
	if (const UWorld* World = GetWorld())
	{
		const UVDSCrashFXSubsystem* FX = bBlood ? World->GetSubsystem<UVDSCrashFXSubsystem>() : nullptr;
		// Start just off the surface, then further out if that is still inside the barrier or wall.
		for (const float Offset : { 6.0f, 46.0f })
		{
			const FVector Start = Pos + Normal * Offset;
			const FVector End = Start - FVector(0.0f, 0.0f, 2500.0f);
			if (!(FX ? FX->TraceBlood(Start, End, OutHit) : UVDSCrashFXSubsystem::TraceScenery(*World, Start, End, OutHit)))
			{
				break;
			}
			if (!OutHit.bStartPenetrating)
			{
				return true;
			}
		}
	}
	return false;
}

bool AVDSCrashFXActor::IsOpenGround(const FHitResult& Ground, bool bBlood, double ReachCm) const
{
	const UWorld* World = GetWorld();
	const UVDSCrashFXSubsystem* FX = World && bBlood ? World->GetSubsystem<UVDSCrashFXSubsystem>() : nullptr;
	const FVector Normal = Ground.ImpactNormal;
	for (const FVector& Side : { FVector(ReachCm, 0.0, 0.0), FVector(-ReachCm, 0.0, 0.0), FVector(0.0, ReachCm, 0.0), FVector(0.0, -ReachCm, 0.0) })
	{
		// Along the surface. A wall or a kerb there is no edge, so anything that is hit will do.
		const FVector At = Ground.ImpactPoint + FVector::VectorPlaneProject(Side, Normal);
		FHitResult Hit;
		if (!World || !(FX ? FX->TraceBlood(At + Normal * 30.0, At - Normal * 25.0, Hit)
			: UVDSCrashFXSubsystem::TraceScenery(*World, At + Normal * 30.0, At - Normal * 25.0, Hit)))
		{
			return false;
		}
	}
	return true;
}

int32 AVDSCrashFXActor::TraceBurstGround(const FVector& Pos, const FVector& Normal, FVector (&OutPoints)[5], bool bSides)
{
	constexpr int32 MaxTracesAFrame = 40;
	constexpr double SideCm = 150.0;
	if (BurstTraceFrame != GFrameCounter)
	{
		BurstTraceFrame = GFrameCounter;
		BurstTraces = 0;
	}
	const float CentreZ = TraceGroundZ(Pos, Normal);
	OutPoints[0] = FVector(Pos.X, Pos.Y, CentreZ);
	++BurstTraces;
	// Too far off to matter, or out of traces for this frame: the centre alone. Every burst gets that one.
	if (!bSides || BurstTraces + 4 > MaxTracesAFrame)
	{
		return 1;
	}
	BurstTraces += 4;
	const FVector Sides[4] = { FVector(SideCm, 0.0, 0.0), FVector(-SideCm, 0.0, 0.0), FVector(0.0, SideCm, 0.0), FVector(0.0, -SideCm, 0.0) };
	for (int32 i = 0; i < 4; ++i)
	{
		const FVector Side = Pos + Sides[i];
		float SideZ = CentreZ;
		// From a metre up, so that ground rising towards this side is found from above.
		FindGroundZ(Side + FVector(0.0, 0.0, 100.0), FVector::UpVector, SideZ);
		OutPoints[i + 1] = FVector(Side.X, Side.Y, SideZ);
	}
	return 5;
}

void AVDSCrashFXActor::AddLoopReport(const UObject* Source, EVDSSound Kind, const FVector& Pos, float Volume, float Pitch, bool bDoppler, uint32 Shot)
{
	if (!Source || Volume <= 0.0f)
	{
		return;
	}
	FLoopReport Report;
	Report.Owner = Source;
	Report.Kind = Kind;
	Report.Pos = Pos;
	Report.Volume = Volume;
	Report.Pitch = Pitch;
	Report.bDoppler = bDoppler;
	Report.Shot = Shot;
	// The latest report of a noise wins.
	for (FLoopReport& Existing : LoopReports)
	{
		if (Existing.Owner == Report.Owner && Existing.Kind == Kind)
		{
			Existing = Report;
			return;
		}
	}
	LoopReports.Add(Report);
}

void AVDSCrashFXActor::AddBloodMark(EVDSBloodMark Kind, const FVector& Start, const FVector& End, float RadiusCm, float Alpha, int32 Cell)
{
	ApplyMaterials();
	const FVector Delta = End - Start;
	const bool bSmear = Kind == EVDSBloodMark::Smear || Kind == EVDSBloodMark::TyrePrint;
	FBloodMark Mark;
	Mark.Kind = Kind;
	Mark.Center = bSmear ? (Start + End) * 0.5 : Start;
	// The ground under it, from a little above, as the height given may come from nearby. Beyond the frame's
	// traces, or over nothing, it lies flat at that height. A pool always has its traces, as there are few and the
	// height given may be that of a body held up.
	const bool bPool = Kind == EVDSBloodMark::Pool;
	// On top of a barrier or at an edge, a large one would hang out over nothing. A shape asked for by number is a test's.
	const bool bMayHang = RadiusCm > VDSBloodOnEdgeCm && !bSmear && Cell < 0;
	if (BloodTraceFrame != GFrameCounter)
	{
		BloodTraceFrame = GFrameCounter;
		BloodTraces = 0;
	}
	FHitResult Hit;
	if (bPool || BloodTraces < MaxBloodTraces)
	{
		++BloodTraces;
		if (FindGround(Mark.Center + FVector(0.0f, 0.0f, 30.0f), FVector::UpVector, Hit, true))
		{
			if (Kind == EVDSBloodMark::TyrePrint && Mark.Center.Z - Hit.ImpactPoint.Z > 20.0)
			{
				return; // the wheel is in the air
			}
			Mark.Center = Hit.ImpactPoint;
			Mark.Normal = Hit.ImpactNormal;
			if (bMayHang)
			{
				BloodTraces += 4;
				constexpr float SmallReachCm = 60.0f;
				const float Stretch = Kind == EVDSBloodMark::Thrown ? 1.8f : 1.0f; // as it is drawn
				const float ReachCm = RadiusCm * Stretch;
				if (IsOpenGround(Hit, true, FMath::Min(ReachCm, SmallReachCm)))
				{
					if (ReachCm > SmallReachCm && !IsOpenGround(Hit, true, ReachCm)) RadiusCm = SmallReachCm / Stretch;
				}
				else
				{
					// From on top of a barrier, a pool runs down to the lower side.
					FHitResult Lowest;
					bool bLower = false; // bBlockingHit is not set by TraceBlood
					for (const FVector& Side : { FVector(80.0, 0.0, 0.0), FVector(-80.0, 0.0, 0.0), FVector(0.0, 80.0, 0.0), FVector(0.0, -80.0, 0.0) })
					{
						FHitResult Below;
						if (bPool && FindGround(Hit.ImpactPoint + Side + FVector(0.0, 0.0, 30.0), FVector::UpVector, Below, true)
							&& Hit.ImpactPoint.Z - Below.ImpactPoint.Z > 25.0 && Hit.ImpactPoint.Z - Below.ImpactPoint.Z < 250.0
							&& (!bLower || Below.ImpactPoint.Z < Lowest.ImpactPoint.Z))
						{
							Lowest = Below;
							bLower = true;
						}
					}
					if (bLower)
					{
						Mark.Center = Lowest.ImpactPoint;
						Mark.Normal = Lowest.ImpactNormal;
					}
					else
					{
						RadiusCm = VDSBloodOnEdgeCm;
					}
				}
			}
		}
		else if (bPool)
		{
			return; // over nothing
		}
	}
	else if (bMayHang)
	{
		RadiusCm = VDSBloodOnEdgeCm;
	}
	Mark.Center += Mark.Normal * (bPool ? 2.1 : 2.0);

	FVector Along = FVector::VectorPlaneProject(Delta, Mark.Normal);
	if (Along.IsNearlyZero())
	{
		const float Yaw = FMath::FRandRange(0.0f, 2.0f * PI);
		Along = FVector::VectorPlaneProject(FVector(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.0f), Mark.Normal);
	}
	Mark.Along = Along.GetSafeNormal();
	Mark.HalfLengthExtraCm = bSmear ? static_cast<float>(Delta.Size()) * 0.5f : 0.0f;
	Mark.MaxRadiusCm = RadiusCm;
	Mark.CurrentRadiusCm = bPool ? FMath::Min(6.0f, RadiusCm) : RadiusCm;
	Mark.Alpha = FMath::Clamp(Alpha, 0.0f, 1.0f);
	switch (Kind)
	{
	case EVDSBloodMark::Pool:   Mark.Cell = 12 + FMath::RandRange(0, 1); break;
	case EVDSBloodMark::Splat:  Mark.Cell = FMath::RandRange(0, 3); break;
	case EVDSBloodMark::Thrown: Mark.Cell = 4 + FMath::RandRange(0, 7); break;
	case EVDSBloodMark::Smear:
	case EVDSBloodMark::TyrePrint: Mark.Cell = 14 + FMath::RandRange(0, 1); break;
	}
	if (Cell >= 0) Mark.Cell = Cell;
	Mark.bMirror = FMath::RandBool();

	auto AddToRing = [&Mark](TArray<FBloodMark>& Ring, int32& WriteIndex, int32 Limit)
	{
		if (Ring.Num() < Limit)
		{
			Ring.Reserve(Limit);
			Ring.Add(Mark);
			return;
		}
		// Drops push out older drops before they push out a pool.
		for (int32 Try = 0; Try < 32 && Ring[WriteIndex].Kind == EVDSBloodMark::Pool; ++Try)
		{
			WriteIndex = (WriteIndex + 1) % Limit;
		}
		Ring[WriteIndex] = Mark;
		WriteIndex = (WriteIndex + 1) % Limit;
	};
	// Apart, so that a line of cars through a pool can't push out the pool.
	if (Kind == EVDSBloodMark::TyrePrint)
	{
		AddToRing(TyrePrints, TyrePrintWriteIndex, MaxTyrePrints);
	}
	else
	{
		AddToRing(BloodMarks, BloodWriteIndex, MaxBloodMarks);
	}
	bBloodDirty = true;
}

void AVDSCrashFXActor::AddBloodDrop(const FVector& Pos, const FVector& Vel, float SizeCm, float GroundZ)
{
	if (BloodDrops.Num() >= ScaleVDSCount(MaxBloodDrops))
	{
		return;
	}
	ApplyMaterials();
	BloodDrops.Reserve(MaxBloodDrops);
	FBitParticle B;
	B.Pos = Pos;
	B.Vel = Vel;
	B.Color = VDSBloodDropColour;
	B.SizeCm = SizeCm;
	B.GroundZ = GroundZ;
	B.bBlood = true;
	BloodDrops.Add(B);
	bBitsDirty = true;
}

void AVDSCrashFXActor::UpdateBloodDrops(float Dt)
{
	// Those that go are closed up over in place, in order.
	int32 Kept = 0;
	for (int32 i = 0; i < BloodDrops.Num(); ++i)
	{
		FBitParticle& B = BloodDrops[i];
		bBitsDirty = true;
		B.Age += Dt;
		B.Vel *= 1.0f - FMath::Min(Dt * 0.8f, 0.5f);
		B.Vel.Z -= 980.0f * Dt;
		B.Pos += B.Vel * Dt;
		if (B.Pos.Z <= B.GroundZ + 0.6f && B.Vel.Z <= 0.0f)
		{
			const bool bClot = B.SizeCm >= VDSBloodClotCm;
			if (bClot || ++BloodLandings % 3 == 0)
			{
				const FVector Ground(B.Pos.X, B.Pos.Y, B.GroundZ);
				const FVector Level(B.Vel.X, B.Vel.Y, 0.0f);
				// Flatter than about 60 degrees from the road, it is thrown on; steeper, it makes a round splat.
				const bool bThrown = Level.Size() > -B.Vel.Z * 0.6;
				AddBloodMark(bThrown ? EVDSBloodMark::Thrown : EVDSBloodMark::Splat, Ground,
					bThrown ? Ground + Level : Ground, bClot ? B.SizeCm * 12.0f : FMath::FRandRange(4.0f, 11.0f));
			}
			continue;
		}
		if (B.Age >= VDSBloodDropSeconds)
		{
			continue;
		}
		if (Kept != i)
		{
			BloodDrops[Kept] = B;
		}
		++Kept;
	}
	BloodDrops.SetNum(Kept, EAllowShrinking::No);
}

void AVDSCrashFXActor::GetBloodPools(TArray<FVector4>& Out) const
{
	Out.Reset();
	for (const FBloodMark& Mark : BloodMarks)
	{
		if (Mark.Kind == EVDSBloodMark::Pool && Mark.CurrentRadiusCm >= 20.0f)
		{
			Out.Add(FVector4(Mark.Center, Mark.CurrentRadiusCm));
		}
	}
}

void AVDSCrashFXActor::ClearBlood()
{
	BloodMarks.Reset();
	BloodWriteIndex = 0;
	TyrePrints.Reset();
	TyrePrintWriteIndex = 0;
	bBloodDirty = false;
	BloodQuads = 0;
	if (BloodMesh) BloodMesh->ClearAllMeshSections();
	if (BloodDrops.Num() > 0)
	{
		BloodDrops.Reset();
		bBitsDirty = true;
	}
	BloodLandings = 0;
	Smoke.RemoveAll([](const FSmokeParticle& P) { return P.Tint.Equals(VDSBloodMistColour); });
}

bool AVDSCrashFXActor::IsPointOnPuddle(const FVector& WorldPos) const
{
	for (const FFluidPuddle& P : Puddles)
	{
		// In three dimensions: a road under a bridge is not wet from above.
		// The ragged patch covers about 0.6 of the quad's half-width.
		if (FVector::DistSquared(WorldPos, P.Center) <= FMath::Square(P.CurrentRadiusCm * 0.6f))
		{
			return true;
		}
	}
	return false;
}

void AVDSCrashFXActor::ClearAll()
{
	Sparks.Reset();
	Smoke.Reset();
	Skids.Reset();
	Scorches.Reset();
	BurnPatches.Reset();
	SmokeColumns.Reset();
	ScorchWriteIndex = 0;
	ScorchQuads = 0;
	bScorchDirty = false;
	bScorchFading = false;
	if (ScorchMesh) ScorchMesh->ClearAllMeshSections();
	Puddles.Reset();
	Fire.Reset();
	Bits.Reset();
	for (int32 Block = 0; Block < LitterBlocks; ++Block)
	{
		Litter[Block].Reset();
		LitterQuads[Block] = 0;
		if (LitterMeshes.IsValidIndex(Block) && LitterMeshes[Block]) LitterMeshes[Block]->ClearAllMeshSections();
	}
	LitterBlock = 0;
	LitterAccum = 0.0f;
	LitterTracesLeft = LitterTracesPerFrame;
	LitterTraceFrame = 0;
	Blasts.Reset();
	ExposureLeft = 0.0f;
	if (ExposureSpeeds)
	{
		ExposureSpeeds->Settings.bOverride_AutoExposureSpeedUp = false;
		ExposureSpeeds->Settings.bOverride_AutoExposureSpeedDown = false;
	}
	LoopReports.Reset();
	StopLoopVoices();
	for (int32 i = 0; i < FlashLights; ++i)
	{
		FlashLeft[i] = 0.0f;
	}
	for (UPointLightComponent* Light : Lights)
	{
		if (Light) Light->SetVisibility(false);
	}
	SparkQuads = 0;
	SmokeQuads = 0;
	FireQuads = 0;
	BitQuads = 0;
	BlastQuads = 0;
	SkidQuads = 0;
	PuddleQuads = 0;
	bBitsDirty = false;
	LastSkidIndex = INDEX_NONE;
	SkidWriteIndex = 0;
	PuddleWriteIndex = 0;
	bSkidsDirty = false;
	bPuddlesDirty = false;
	if (SparksMesh) SparksMesh->ClearAllMeshSections();
	if (SmokeMesh) SmokeMesh->ClearAllMeshSections();
	if (SkidMesh) SkidMesh->ClearAllMeshSections();
	if (PuddleMesh) PuddleMesh->ClearAllMeshSections();
	if (FireMesh) FireMesh->ClearAllMeshSections();
	if (BitsMesh) BitsMesh->ClearAllMeshSections();
	if (BlastMesh) BlastMesh->ClearAllMeshSections();
	DrawnFX->Clear();
	ClearBlood();
}

void AVDSCrashFXActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const double TickStart = FPlatformTime::Seconds();
	ON_SCOPE_EXIT { GVDSTickSeconds += FPlatformTime::Seconds() - TickStart; };
	// Keeps time down to ten frames a second.
	const float Dt = FMath::Clamp(DeltaSeconds, 0.0f, 0.1f);
	UpdateWarmup(); // this tick group runs after the camera has moved

	// Update sparks with gravity, drag and a bounce off the ground.
	for (FSparkParticle& P : Sparks)
	{
		P.Age += Dt;
		P.Vel *= 1.0f - FMath::Min(Dt * 1.2f, 0.5f);
		P.Vel.Z -= 980.0f * Dt;
		P.Pos += P.Vel * Dt;
		if (P.Pos.Z < P.GroundZ + 1.0f)
		{
			P.Pos.Z = P.GroundZ + 1.0f;
			P.Vel.Z = FMath::Abs(P.Vel.Z) * 0.42f;
			P.Vel.X *= 0.78f;
			P.Vel.Y *= 0.78f;
		}
	}
	// RemoveAll keeps the order, so the first is always the oldest.
	Sparks.RemoveAll([](const FSparkParticle& P) { return P.Age >= P.Lifetime; });

	// Update smoke/steam puffs with gentle rise & drag.
	for (FSmokeParticle& P : Smoke)
	{
		P.Age += Dt;
		P.Vel *= (1.0f - FMath::Clamp(Dt * 1.6f, 0.0f, 0.4f));
		P.Vel.Z += 110.0f * Dt;
		P.Pos += P.Vel * Dt;
	}
	Smoke.RemoveAll([](const FSmokeParticle& P) { return P.Age >= P.Lifetime; });

	for (FBitParticle& B : Bits)
	{
		B.Age += Dt;
		if (B.bResting)
		{
			B.RestAge += Dt;
			bBitsDirty |= B.bGlass && B.RestAge < 0.3f + Dt; // while its light goes out
			continue;
		}
		bBitsDirty = true;
		B.Vel *= 1.0f - FMath::Min(Dt * 0.8f, 0.5f);
		B.Vel.Z -= 980.0f * Dt;
		B.Pos += B.Vel * Dt;
		B.Rotation += B.Spin * Dt;
		if (B.Pos.Z <= B.GroundZ + 0.6f && B.Vel.Z <= 0.0f)
		{
			B.Pos.Z = B.GroundZ + 0.6f;
			++B.Bounces;
			if (B.Bounces >= 2 || B.Vel.Z > -80.0f)
			{
				B.bResting = true;
				// Not quite flat, so that glass sparkles as the camera moves, and lifted so that no corner goes
				// below the height a flat one lies at.
				B.Rotation = FRotator(FMath::FRandRange(-12.0f, 12.0f), B.Rotation.Yaw, FMath::FRandRange(-12.0f, 12.0f));
				B.Pos.Z += FMath::Abs(B.Rotation.RotateVector(FVector(B.SizeCm, 0.0f, 0.0f)).Z)
					+ FMath::Abs(B.Rotation.RotateVector(FVector(0.0f, B.SizeCm * 0.6f, 0.0f)).Z);
			}
			else
			{
				B.Vel.Z *= -0.3f;
				B.Vel.X *= 0.6f;
				B.Vel.Y *= 0.6f;
				B.Spin = B.Spin * 0.6f;
			}
		}
	}
	if (Bits.RemoveAll([](const FBitParticle& B) { return !B.bResting && B.Age >= VDSBitLifeSeconds; }) > 0)
	{
		bBitsDirty = true;
	}
	UpdateBloodDrops(Dt);
	SettleLitter(Dt); // before the flying ones are rebuilt, so that a piece is never drawn twice or not at all

	// Smoothly spread reflective oil/coolant puddles until settled.
	for (FFluidPuddle& P : Puddles)
	{
		if (P.CurrentRadiusCm < P.MaxRadiusCm)
		{
			P.CurrentRadiusCm = FMath::Min(P.MaxRadiusCm, P.CurrentRadiusCm + 42.0f * Dt);
			bPuddlesDirty = true;
		}
	}

	for (FBloodMark& Mark : BloodMarks)
	{
		// A pool spreads fast at first and then slowly.
		if (Mark.CurrentRadiusCm < Mark.MaxRadiusCm)
		{
			Mark.CurrentRadiusCm = FMath::Min(Mark.MaxRadiusCm, Mark.CurrentRadiusCm + FMath::Max(30.0f - 0.5f * Mark.CurrentRadiusCm, 5.0f) * Dt);
			bBloodDirty = true;
		}
	}

	UpdateAftermath(Dt);

	// Update rising additive engine-bay fire tongues.
	for (FFireParticle& F : Fire)
	{
		F.Age += Dt;
		F.Vel *= 1.0f - FMath::Min(Dt * F.Drag, 0.5f);
		F.Vel.Z += 180.0f * Dt;
		F.Pos += F.Vel * Dt;
	}
	Fire.RemoveAll([](const FFireParticle& F) { return F.Age >= F.Lifetime; });

	for (FBlastParticle& P : Blasts)
	{
		P.Age += Dt;
	}
	Blasts.RemoveAll([](const FBlastParticle& P) { return P.Age >= P.Lifetime; });

	{
		SCOPE_CYCLE_COUNTER(STAT_VDSParticleRebuild);
		RebuildSparksMesh();
		RebuildSmokeMesh();
		RebuildFireMesh();
		RebuildBlastMesh();
		DrawDrawnEffects(Dt);
		// Fragments that all lie still need no update.
		if (bBitsDirty)
		{
			RebuildBitsMesh();
			bBitsDirty = false;
		}
	}
	HoldExposure(Dt); // before the lights, which count the flashes down
	UpdateLights(Dt);
	if (UWorld* World = GetWorld())
	{
		const double Now = World->GetRealTimeSeconds();
		const float FrameSeconds = static_cast<float>(Now - LastRealSeconds);
		UpdateLoopVoices(FMath::Clamp(FrameSeconds, 0.0f, 0.1f), DeltaSeconds);
		LastRealSeconds = Now;
		if (CVarVDSFXAuto.GetValueOnGameThread() == 0 || GVDSAutoHeld > 0)
		{
			Governor.Reset();
		}
		else
		{
			Governor.Update(FrameSeconds, GEngine ? GEngine->GetMaxFPS() : 0.0f);
		}
		GVDSAutoScale = Governor.Factor();
		SET_FLOAT_STAT(STAT_VDSAutoFactor, GVDSAutoScale);
		if (UVDSCrashFXSubsystem* FX = World->GetSubsystem<UVDSCrashFXSubsystem>())
		{
			FX->UpdatePendingSounds();
		}
	}
	UpdateSoundSpeed();
	// Ground marks change slowly, and each rebuild re-creates the whole mesh.
	GroundFXAccum += DeltaSeconds;
	if (GroundFXAccum >= 0.07f)
	{
		GroundFXAccum = 0.0f;
		if (bSkidsDirty)
		{
			RebuildSkidsMesh();
			bSkidsDirty = false;
		}
		if (bScorchDirty)
		{
			RebuildScorchMesh();
			bScorchDirty = false;
		}
		if (bPuddlesDirty)
		{
			RebuildPuddlesMesh();
			bPuddlesDirty = false;
		}
		if (bBloodDirty)
		{
			RebuildBloodMesh();
			bBloodDirty = false;
		}
	}
}

void AVDSCrashFXActor::RebuildSparksMesh()
{
	if (!SparksMesh)
	{
		return;
	}

	FVector CamLoc = FVector::ZeroVector;
	FRotator CamRot = FRotator::ZeroRotator;
	GetVDSViewPoint(GetWorld(), CamLoc, CamRot);

	const UWorld* World = GetWorld();
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	const float FovDegrees = PC && PC->PlayerCameraManager ? PC->PlayerCameraManager->GetFOVAngle() : 90.0f;
	// The size of a pixel, for each cm of distance, in a picture 1920 by 1080.
	const float PixelPerCm = FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(FovDegrees, 10.0f, 170.0f) * 0.5f)) / 960.0f;

	FVDSQuadBatch& Batch = GetVDSScratchBatch();
	const bool bDrawn = DrawnFX->GetStyle() != VDS::CrashStyle::Realistic;
	for (const FSparkParticle& P : Sparks)
	{
		if (bDrawn) break;
		const float AgeFrac = P.Age / P.Lifetime;
		const float LifeFrac = 1.0f - AgeFrac;
		const FVector VelDir = P.Vel.GetSafeNormal();
		// As long as the spark travels while a camera's shutter is open for 1/45 s, or 1/30 s drawn thin.
		const float TailLen = bSparkStreak ? FMath::Clamp(static_cast<float>(P.Vel.Size()) / 45.0f, 3.0f, 80.0f)
			: FMath::Clamp(static_cast<float>(P.Vel.Size()) / 30.0f, 6.0f, 130.0f);
		const FVector Head = P.Pos;
		const FVector Tail = P.Pos - (VelDir.IsNearlyZero() ? FVector::UpVector : VelDir) * TailLen;
		const FVector ToCam = (CamLoc - P.Pos).GetSafeNormal();
		FVector Side = FVector::CrossProduct(VelDir, ToCam).GetSafeNormal();
		if (Side.IsNearlyZero()) Side = FVector::RightVector;
		// Temporal anti-aliasing averages away a line only a pixel wide, however bright: the streak material
		// gets 3 pixels at the head and 2 at the tail, each for its own distance. The old one keeps 1.2. A spark is
		// a speck under a millimetre across, so close to the camera it stays nearly as thin.
		const float Pixel = static_cast<float>(FVector::Dist(CamLoc, Head)) * PixelPerCm;
		const float TailPixel = static_cast<float>(FVector::Dist(CamLoc, Tail)) * PixelPerCm;
		const FVector TailSide = Side * (bSparkStreak ? FMath::Max(0.03f, TailPixel) : FMath::Max(0.03f, 0.6f * TailPixel));
		Side *= bSparkStreak ? FMath::Max(0.06f, 1.5f * Pixel) : FMath::Max(0.06f, 0.6f * Pixel);
		// Right at the lens it would still be a bar across the picture.
		const float Near = FMath::Clamp((static_cast<float>(FMath::PointDistToSegment(CamLoc, Head, Tail)) - 20.0f) / 40.0f, 0.0f, 1.0f);
		if (Near <= 0.0f) continue;

		// Cools from white through orange to a dull red.
		const FLinearColor Hot = (AgeFrac < 0.2f)
			? FMath::Lerp(FLinearColor(1.0f, 0.95f, 0.82f), P.Color, AgeFrac / 0.2f)
			: FMath::Lerp(P.Color, FLinearColor(0.45f, 0.05f, 0.01f), (AgeFrac - 0.2f) / 0.8f);
		// The streak material fades by alpha alone, after a full first 40%. The old one fades its colour too.
		const float Glow = bSparkStreak ? 0.5f : 0.4f + 0.6f * LifeFrac;
		const float Fade = Near * (bSparkStreak ? FMath::Clamp(LifeFrac / 0.6f, 0.0f, 1.0f) : LifeFrac);
		const FLinearColor Col(Hot.R * Glow, Hot.G * Glow, Hot.B * Glow, Fade);
		const FLinearColor TailCol(Hot.R * Glow * 0.5f, Hot.G * Glow * 0.25f, 0.02f, 0.0f);

		Batch.Add(Head + Side, Head - Side, Tail - TailSide, Tail + TailSide, ToCam, FProcMeshTangent(1, 0, 0), Col, TailCol);
		Batch.AddPlainUVs();
	}

	SubmitVDSQuads(SparksMesh, Batch, SparkQuads, SparkMat);
}

void AVDSCrashFXActor::RebuildSmokeMesh()
{
	if (!SmokeMesh)
	{
		return;
	}

	FVector CamLoc = FVector::ZeroVector;
	FRotator CamRot = FRotator::ZeroRotator;
	GetVDSViewPoint(GetWorld(), CamLoc, CamRot);
	const FVector Right = FRotationMatrix(CamRot).GetUnitAxis(EAxis::Y);
	const FVector Up = FRotationMatrix(CamRot).GetUnitAxis(EAxis::Z);
	const FVector Facing = -FRotationMatrix(CamRot).GetUnitAxis(EAxis::X);
	const FVDSFlameView FlameView(CamLoc, CamRot);

	// Far to near, so that the puffs blend over each other properly. With the combined material the flames
	// are sorted in among them, numbered after the smoke.
	SortOrder.Reset();
	SortDistanceSq.Reset();
	const bool bDrawn = DrawnFX->DrawsSmoke();
	for (int32 i = 0; i < Smoke.Num(); ++i)
	{
		// Only the mist of blood stays realistic in a drawn style.
		if (!bDrawn || Smoke[i].Tint.Equals(VDSBloodMistColour)) SortOrder.Add(i);
		SortDistanceSq.Add(FVector::DistSquared(CamLoc, Smoke[i].Pos));
	}
	const int32 SmokeNum = Smoke.Num();
	FlameIndices.Reset();
	for (int32 i = 0; bSmokeWithFlames && !bDrawn && i < Fire.Num(); ++i)
	{
		const FFireParticle& F = Fire[i];
		// Fireballs stay in the fire mesh.
		if (F.Drag > 0.0f) continue;
		// By its middle, which is above the place it stands on.
		const float Size = FMath::Lerp(F.StartSizeCm, F.EndSizeCm, FMath::Sqrt(F.Age / F.Lifetime));
		FlameIndices.Add(i);
		SortOrder.Add(SortDistanceSq.Num());
		SortDistanceSq.Add(FVector::DistSquared(CamLoc, F.Pos + FVector(0.0f, 0.0f, Size * 0.5f)));
	}
	SortOrder.Sort([this](int32 A, int32 B) { return SortDistanceSq[A] > SortDistanceSq[B]; });

	FVDSQuadBatch& Batch = GetVDSScratchBatch();
	for (const int32 Index : SortOrder)
	{
		if (Index >= SmokeNum)
		{
			AddVDSFlameQuad(Batch, Fire[FlameIndices[Index - SmokeNum]], FlameView, 1.0f);
			continue;
		}
		const FSmokeParticle& P = Smoke[Index];
		const float T = P.Age / P.Lifetime;
		const float HalfSize = FMath::Lerp(P.StartSizeCm, P.EndSizeCm, FMath::Sqrt(T)) * 0.5f;
		const float FadeIn = FMath::Clamp(T * 5.0f, 0.0f, 1.0f);
		const float FadeOut = FMath::Pow(1.0f - T, 1.4f);
		const float Near = NearVDSFade(FMath::Sqrt(SortDistanceSq[Index]), HalfSize * 2.0f);
		if (Near <= 0.0f)
		{
			continue;
		}
		const float Alpha = P.Tint.A * FadeIn * FadeOut * Near;
		const FLinearColor Col(P.Tint.R, P.Tint.G, P.Tint.B, Alpha);

		const float Cos = FMath::Cos(P.Rotation);
		const float Sin = FMath::Sin(P.Rotation);
		const FVector Across = (Right * Cos + Up * Sin) * HalfSize;
		const FVector Upward = (Up * Cos - Right * Sin) * HalfSize;
		Batch.Add(P.Pos - Across - Upward, P.Pos + Across - Upward, P.Pos + Across + Upward, P.Pos - Across + Upward,
			Facing, FProcMeshTangent(Right, false), Col, Col);

		if (bSmokeFlipbook)
		{
			FVector2D UVsA[4];
			FVector2D UVsB[4];
			const float Blend = GetVDSFlipBlend(P.StartFrame, P.Age, VDSSmokeFlipColumns, VDSSmokeFlipRows, P.bMirror, UVsA, UVsB);
			Batch.AddUVs(UVsA, UVsB, Blend);
		}
		else
		{
			Batch.AddPlainUVs();
		}
	}

	SubmitVDSQuads(SmokeMesh, Batch, SmokeQuads, SmokeMat);
}

void AVDSCrashFXActor::RebuildBitsMesh()
{
	if (!BitsMesh)
	{
		return;
	}

	FVDSQuadBatch& Batch = GetVDSScratchBatch();
	for (const FBitParticle& B : Bits)
	{
		float Alpha = 1.0f;
		if (B.bResting)
		{
			Alpha = VDSRestingAlpha(B.bGlint && bBitsGlint);
			if (B.bGlass && bBitsGlint)
			{
				// Its light goes out over a moment.
				Alpha = FMath::Lerp(VDSGlassAlpha, Alpha, FMath::Clamp(B.RestAge / 0.3f, 0.0f, 1.0f));
			}
		}
		else if (B.bGlass && bBitsGlint)
		{
			// All glass in the air is a little bright, or it would pass for dirt, and some of it flashes as it turns.
			const float Turn = static_cast<float>(FMath::DegreesToRadians(B.Rotation.Pitch + B.Rotation.Roll));
			Alpha = VDSGlassAlpha * (B.bGlint ? 1.0f - FMath::Square(FMath::Sin(Turn)) : 1.0f);
		}
		AddVDSBitQuad(Batch, B, Alpha);
	}

	if (BloodDrops.Num() > 0)
	{
		FVector CamLoc = FVector::ZeroVector;
		FRotator CamRot = FRotator::ZeroRotator;
		GetVDSViewPoint(GetWorld(), CamLoc, CamRot);
		for (const FBitParticle& B : BloodDrops)
		{
			// Drawn out along the way it flies, and turned to the camera.
			const float Speed = static_cast<float>(B.Vel.Size());
			const FVector Dir = Speed > 1.0f ? B.Vel / Speed : FVector::UpVector;
			const FVector ToCam = (CamLoc - B.Pos).GetSafeNormal();
			FVector Side = FVector::CrossProduct(ToCam, Dir).GetSafeNormal();
			if (Side.IsNearlyZero()) Side = FVector::RightVector;
			const FVector Along = Dir * (B.SizeCm * FMath::Clamp(1.0f + Speed / 200.0f, 1.0f, 5.0f));
			Side *= B.SizeCm * 0.6f;
			Batch.Add(B.Pos - Along - Side, B.Pos - Along + Side, B.Pos + Along + Side, B.Pos + Along - Side,
				(ToCam + FVector::UpVector).GetSafeNormal(), FProcMeshTangent(1, 0, 0), B.Color, B.Color);
			Batch.AddPlainUVs();
		}
	}

	SubmitVDSQuads(BitsMesh, Batch, BitQuads, BitsMat);
}

void AVDSCrashFXActor::SettleLitter(float Dt)
{
	LitterAccum += Dt;
	if (LitterAccum >= 0.25f)
	{
		LitterAccum = 0.0f;
		MoveRestingToLitter(0.5f);
	}
}

void AVDSCrashFXActor::MoveRestingToLitter(float MinRestSeconds)
{
	// The four-times-a-second pass and a full pool share one frame's traces.
	if (LitterTraceFrame != GFrameCounter)
	{
		LitterTraceFrame = GFrameCounter;
		LitterTracesLeft = LitterTracesPerFrame;
	}
	if (LitterTracesLeft <= 0)
	{
		return;
	}
	uint32 Changed = 0;
	bool bRemoved = false;
	// Those that go are closed up over in place, in order.
	int32 Kept = 0;
	for (int32 i = 0; i < Bits.Num(); ++i)
	{
		FBitParticle& B = Bits[i];
		if (LitterTracesLeft <= 0 || !B.bResting || B.RestAge < MinRestSeconds)
		{
			if (Kept != i)
			{
				Bits[Kept] = B;
			}
			++Kept;
			continue;
		}
		--LitterTracesLeft;
		bRemoved = true;
		// The ground it landed at was sampled near the impact, and it may have flown well past that: look
		// straight under it. With nothing there it is dropped.
		float GroundZ = 0.0f;
		if (!FindGroundZ(B.Pos, FVector::UpVector, GroundZ))
		{
			continue;
		}
		B.Pos.Z += GroundZ - B.GroundZ;
		B.GroundZ = GroundZ;
		if (Litter[LitterBlock].Num() >= LitterBlockPieces)
		{
			LitterBlock = (LitterBlock + 1) % LitterBlocks;
			Litter[LitterBlock].Reset();
		}
		Litter[LitterBlock].Add(B);
		Changed |= 1u << LitterBlock;
	}
	if (!bRemoved)
	{
		return;
	}
	Bits.SetNum(Kept);
	bBitsDirty = true;
	for (int32 Block = 0; Block < LitterBlocks; ++Block)
	{
		if (Changed & (1u << Block))
		{
			RebuildLitterBlock(Block);
		}
	}
}

void AVDSCrashFXActor::RebuildLitterBlock(int32 Block)
{
	UProceduralMeshComponent* Mesh = LitterMeshes.IsValidIndex(Block) ? LitterMeshes[Block].Get() : nullptr;
	if (!Mesh)
	{
		return;
	}
	FVDSQuadBatch& Batch = GetVDSScratchBatch();
	for (const FBitParticle& B : Litter[Block])
	{
		AddVDSBitQuad(Batch, B, VDSRestingAlpha(B.bGlint && bBitsGlint));
	}
	SubmitVDSQuads(Mesh, Batch, LitterQuads[Block], BitsMat);
	// Unreal measures this to the edge of the block's bounds.
	Mesh->SetCullDistance(VDSLitterDrawCm);
}

void AVDSCrashFXActor::UpdateLights(float DeltaSeconds)
{
	if (Lights.Num() <= FlashLights)
	{
		return;
	}
	for (int32 i = 0; i < FlashLights; ++i)
	{
		if (!Lights[i])
		{
			continue;
		}
		if (FlashLeft[i] <= 0.0f)
		{
			if (Lights[i]->IsVisible())
			{
				Lights[i]->SetVisibility(false);
			}
			continue;
		}
		// A flash falls off evenly; a longer glow with the square of what is left. Counted down only after it is
		// set, so that the first frame shows all of it, however long the frame.
		const float Left = FlashLeft[i] / FlashSeconds[i];
		Lights[i]->SetIntensity(VDSFlashCandelas * FlashScale[i] * (FlashSeconds[i] > VDSFlashSeconds ? Left * Left : Left));
		FlashLeft[i] -= DeltaSeconds;
	}

	UPointLightComponent* FireLight = Lights[FlashLights];
	UWorld* World = GetWorld();
	if (!FireLight || !World)
	{
		return;
	}
	FVector CamLoc = FVector::ZeroVector;
	FRotator CamRot = FRotator::ZeroRotator;
	GetVDSViewPoint(World, CamLoc, CamRot);
	const FFireParticle* Nearest = nullptr;
	double NearestSq = FMath::Square(8000.0);
	for (const FFireParticle& F : Fire)
	{
		const double DistSq = FVector::DistSquared(CamLoc, F.Pos);
		if (!F.bPatch && DistSq < NearestSq)
		{
			NearestSq = DistSq;
			Nearest = &F;
		}
	}
	if (!Nearest)
	{
		FireLight->SetVisibility(false);
		return;
	}
	const FVector Target = Nearest->Pos + FVector(0.0f, 0.0f, 80.0f);
	FireLight->SetWorldLocation(FireLight->IsVisible()
		? FMath::VInterpTo(FireLight->GetComponentLocation(), Target, DeltaSeconds, 6.0f)
		: Target);
	const float Flicker = FMath::PerlinNoise1D(static_cast<float>(World->GetTimeSeconds()) * 9.0f);
	// It casts no shadow, so a burning car against the player's own would light the dashboard and bonnet through the
	// bodywork, and white, from that close. From 4 m in it dims with the cube of the distance, which keeps what it
	// lights in between about as bright.
	const float Near = FMath::Min(static_cast<float>(FVector::Dist(CamLoc, FireLight->GetComponentLocation())) / VDSFireLightFullCm, 1.0f);
	FireLight->SetIntensity(VDSFireCandelas * Near * Near * Near * (1.0f + 0.3f * Flicker));
	FireLight->SetVisibility(true);
}

void AVDSCrashFXActor::UpdateLoopVoices(float RealDeltaSeconds, float GameDeltaSeconds)
{
	SCOPE_CYCLE_COUNTER(STAT_VDSVoiceUpdate);
	UWorld* World = GetWorld();
	UVDSCrashFXSubsystem* FX = World ? World->GetSubsystem<UVDSCrashFXSubsystem>() : nullptr;
	if (!FX || (LoopReports.Num() == 0 && LoopComps.Num() == 0))
	{
		return;
	}

	// The loudest noises at the camera get the voices.
	LoopReports.RemoveAll([FX](const FLoopReport& R) { return !R.Owner.IsValid() || !FX->GetSound(R.Kind); });
	FVector CamLoc = FVector::ZeroVector;
	FRotator CamRot = FRotator::ZeroRotator;
	GetVDSViewPoint(World, CamLoc, CamRot);
	for (FLoopReport& R : LoopReports)
	{
		R.Loudness = VDS::VoiceBudget::LoudnessAt(R.Volume, static_cast<float>(FVector::Dist(CamLoc, R.Pos)));
	}
	LoopReports.Sort([](const FLoopReport& A, const FLoopReport& B) { return A.Loudness > B.Loudness; });
	if (LoopReports.Num() > MaxLoopVoices)
	{
		// The loudest, except that a noise with a voice keeps it until another is clearly louder.
		TArray<float, TInlineAllocator<64>> Loudness;
		TArray<bool, TInlineAllocator<64>> bHasVoice;
		TArray<bool, TInlineAllocator<64>> bChosen;
		TArray<VDS::LoopClass, TInlineAllocator<64>> Classes;
		for (const FLoopReport& R : LoopReports)
		{
			bool bHeld = false;
			for (const FLoopVoice& Voice : Voices)
			{
				bHeld |= Voice.bInUse && Voice.bKept && Voice.Owner == R.Owner && Voice.Kind == R.Kind;
			}
			Loudness.Add(R.Loudness);
			bHasVoice.Add(bHeld);
			Classes.Add(VDSLoopClass(R.Kind));
		}
		bChosen.SetNumZeroed(LoopReports.Num());
		VDS::SelectLoopVoicesByClass(Loudness.GetData(), bHasVoice.GetData(), Classes.GetData(), LoopReports.Num(), MaxLoopVoices, bChosen.GetData());
		for (int32 r = LoopReports.Num() - 1; r >= 0; --r)
		{
			if (!bChosen[r])
			{
				LoopReports.RemoveAt(r);
			}
		}
	}

	if (LoopComps.Num() == 0)
	{
		if (LoopReports.Num() == 0)
		{
			return;
		}
		for (int32 i = 0; i < MaxLoopVoices; ++i)
		{
			UAudioComponent* Comp = NewObject<UAudioComponent>(this);
			Comp->bAutoActivate = false;
			Comp->bAutoDestroy = false;
			Comp->AttenuationSettings = FX->GetLoopAttenuation();
			Comp->SetupAttachment(GetRootComponent());
			Comp->RegisterComponent();
			LoopComps.Add(Comp);
		}
	}

	int32 ReportOfVoice[MaxLoopVoices];
	bool bReportTaken[MaxLoopVoices] = {};
	// A noise keeps the voice it already has.
	for (int32 v = 0; v < MaxLoopVoices; ++v)
	{
		ReportOfVoice[v] = INDEX_NONE;
		for (int32 r = 0; Voices[v].bInUse && r < LoopReports.Num(); ++r)
		{
			if (!bReportTaken[r] && LoopReports[r].Owner == Voices[v].Owner && LoopReports[r].Kind == Voices[v].Kind)
			{
				ReportOfVoice[v] = r;
				bReportTaken[r] = true;
				break;
			}
		}
	}
	// New noises take free voices or, with none free, the quietest of those fading out.
	for (int32 r = 0; r < LoopReports.Num(); ++r)
	{
		if (bReportTaken[r])
		{
			continue;
		}
		int32 Best = INDEX_NONE;
		for (int32 v = 0; v < MaxLoopVoices; ++v)
		{
			if (ReportOfVoice[v] != INDEX_NONE || !LoopComps[v])
			{
				continue;
			}
			if (!Voices[v].bInUse)
			{
				Best = v;
				break;
			}
			if (Best == INDEX_NONE || Voices[v].Volume < Voices[Best].Volume)
			{
				Best = v;
			}
		}
		if (Best == INDEX_NONE)
		{
			break;
		}
		FLoopVoice& Voice = Voices[Best];
		if (Voice.bInUse)
		{
			LoopComps[Best]->Stop();
		}
		Voice.bInUse = true;
		Voice.Owner = LoopReports[r].Owner;
		Voice.Kind = LoopReports[r].Kind;
		Voice.Volume = 0.0f;
		Voice.bKept = false;
		Voice.Shot = 0;
		LoopComps[Best]->SetSound(FX->GetSound(LoopReports[r].Kind));
		ReportOfVoice[Best] = r;
		bReportTaken[r] = true;
	}

	for (int32 v = 0; v < MaxLoopVoices; ++v)
	{
		FLoopVoice& Voice = Voices[v];
		UAudioComponent* Comp = LoopComps[v];
		if (!Voice.bInUse || !Comp)
		{
			continue;
		}
		const bool bWasKept = Voice.bKept;
		Voice.bKept = ReportOfVoice[v] != INDEX_NONE;
		if (ReportOfVoice[v] != INDEX_NONE)
		{
			const FLoopReport& R = LoopReports[ReportOfVoice[v]];
			// A voice newly taken, or back after a gap, knows nothing of where its source was.
			if (!bWasKept)
			{
				Voice.Doppler.Reset();
			}
			float Shift = 1.0f;
			if (R.bDoppler)
			{
				// Where it is now, as the camera is: the report was made before this frame's movement, and on an
				// uneven frame that lag would sound like a change of speed.
				const AActor* Mover = Cast<AActor>(R.Owner.Get());
				const FVector SourcePos = Mover ? Mover->GetActorLocation() : R.Pos;
				const VDS::ListenPoint SourceM{ SourcePos.X * 0.01, SourcePos.Y * 0.01, SourcePos.Z * 0.01 };
				const VDS::ListenPoint ListenerM{ CamLoc.X * 0.01, CamLoc.Y * 0.01, CamLoc.Z * 0.01 };
				Shift = Voice.Doppler.Update(GameDeltaSeconds, SourceM, ListenerM);
			}
			const bool bNewShot = R.Shot != 0 && R.Shot != Voice.Shot;
			const float Setting = VDSEffectsVolume();
			if (bNewShot)
			{
				// A one-off sound keeps its attack: no ramp.
				Voice.Shot = R.Shot;
				Voice.Volume = R.Volume;
				Comp->Stop();
				Comp->SetSound(FX->PickSound(R.Kind));
			}
			else
			{
				Voice.Volume += (R.Volume - Voice.Volume) * FMath::Min(1.0f, RealDeltaSeconds / 0.08f);
			}
			Comp->SetWorldLocation(R.Pos);
			Comp->SetPitchMultiplier(R.Pitch * Shift);
			Comp->SetVolumeMultiplier(FMath::Max(Voice.Volume * Setting, 0.001f));
			if (R.Shot != 0 ? bNewShot && Setting > 0.0f : !Comp->IsPlaying()) Comp->Play();
		}
		else
		{
			// The same time from any volume. A fixed step would end a quiet voice in a frame or two.
			if (bWasKept)
			{
				Voice.FadeRate = Voice.Volume / VDSLoopFadeSeconds;
			}
			Voice.Volume -= Voice.FadeRate * RealDeltaSeconds;
			if (Voice.Volume <= 0.001f)
			{
				Comp->Stop();
				Voice.bInUse = false;
				Voice.Owner.Reset();
			}
			else
			{
				Comp->SetVolumeMultiplier(FMath::Max(Voice.Volume * VDSEffectsVolume(), 0.001f));
			}
		}
	}
	LoopReports.Reset();
}

void AVDSCrashFXActor::StopLoopVoices()
{
	for (UAudioComponent* Comp : LoopComps)
	{
		if (Comp) Comp->Stop();
	}
	for (FLoopVoice& Voice : Voices)
	{
		Voice = FLoopVoice();
	}
}

void AVDSCrashFXActor::UpdateWarmup()
{
	constexpr int32 DrawnFrames = 10;
	if (bWarmedUp)
	{
		return;
	}
	UWorld* World = GetWorld();
	UVDSCrashFXSubsystem* FX = World ? World->GetSubsystem<UVDSCrashFXSubsystem>() : nullptr;
	if (!FX || IsRunningDedicatedServer() || !FApp::CanEverRender() || FParse::Param(FCommandLine::Get(), TEXT("nullrhi")))
	{
		bWarmedUp = true;
		return;
	}

	const double Now = FPlatformTime::Seconds();
	if (!WarmupMesh)
	{
		WarmupMesh = NewObject<UProceduralMeshComponent>(this);
		WarmupMesh->SetupAttachment(GetRootComponent());
		WarmupMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		// Shadows as a piece of debris casts them, so that the shadow pass is drawn too.
		WarmupMesh->SetCastShadow(true);
		WarmupMesh->bVisibleInRayTracing = false;
		WarmupMesh->bUseAsyncCooking = false;
		// The shadow pass leaves out what is tiny on screen: these bounds are a centimetre across.
		WarmupMesh->SetBoundsScale(20.0f);
		WarmupMesh->RegisterComponent();

		// Two quads of no area a centimetre apart: there are bounds, and nothing to see.
		FVDSQuadBatch& Batch = GetVDSScratchBatch();
		for (int32 i = 0; i < 2; ++i)
		{
			const FVector At(static_cast<double>(i), 0.0, 0.0);
			Batch.Add(At, At, At, At, FVector::UpVector, FProcMeshTangent(1, 0, 0), FLinearColor::Transparent, FLinearColor::Transparent);
			Batch.AddPlainUVs();
		}
		TArray<int32> Tris;
		for (int32 i = 0; i < 2; ++i)
		{
			const int32 Base = i * 4;
			Tris.Add(Base); Tris.Add(Base + 2); Tris.Add(Base + 1);
			Tris.Add(Base); Tris.Add(Base + 3); Tris.Add(Base + 2);
		}

		// Only what is loaded already is drawn. Blood stains are decals, which can't be drawn here.
		UMaterialInterface* const Materials[] = { SparkMat.Get(), SmokeMat.Get(), SmokeApartMat.Get(), FireMat.Get(), BlastMat.Get(), DrawnFX->GetDrawnMaterial(),
			BitsMat.Get(), SkidMat.Get(), ScorchMat.Get(), PuddleMat.Get(), WetMat.Get(), FX->GetCrackedGlassMaterial(), FX->GetAlloyMaterial(),
			FX->GetRubberMaterial(), FX->GetVertexColorMaterial(), FX->GetBloodMarkMaterial() };
		int32 Section = 0;
		for (UMaterialInterface* Material : Materials)
		{
			if (Material)
			{
				WarmupMesh->CreateMeshSection_LinearColor(Section, Batch.Verts, Tris, Batch.Normals, Batch.UV0, Batch.UV1, Batch.UV2, Batch.UV3, Batch.Colors, Batch.Tangents, false, false);
				WarmupMesh->SetMaterial(Section, Material);
				++Section;
			}
		}
		WarmupFrames = 0;
		WarmupLongestSeconds = 0.0;
	}
	else
	{
		++WarmupFrames;
		WarmupLongestSeconds = FMath::Max(WarmupLongestSeconds, Now - WarmupLastSeconds);
	}
	WarmupLastSeconds = Now;

	if (WarmupFrames >= DrawnFrames)
	{
		WarmupMesh->DestroyComponent();
		WarmupMesh = nullptr;
		bWarmedUp = true;
		UE_LOG(LogTemp, Log, TEXT("VDS FX: drew the crash materials once over %d frames, the longest %.0f ms."), DrawnFrames, WarmupLongestSeconds * 1000.0);
		return;
	}

	FVector CamLoc = FVector::ZeroVector;
	FRotator CamRot = FRotator::ZeroRotator;
	GetVDSViewPoint(World, CamLoc, CamRot);
	WarmupMesh->SetWorldLocation(CamLoc + CamRot.Vector() * 300.0);
}

void AVDSCrashFXActor::RestartWarmup()
{
	if (WarmupMesh)
	{
		WarmupMesh->DestroyComponent();
		WarmupMesh = nullptr;
	}
	bWarmedUp = false;
}

void AVDSCrashFXActor::UpdateSoundSpeed()
{
	UWorld* World = GetWorld();
	const AWorldSettings* Settings = World ? World->GetWorldSettings() : nullptr;
	if (!Settings)
	{
		return;
	}
	// Slow motion lowers and slows the sound, though not as far as the picture.
	const float Dilation = Settings->GetEffectiveTimeDilation();
	if (FMath::Abs(Dilation - LastDilation) > 0.01f)
	{
		LastDilation = Dilation;
		UGameplayStatics::SetGlobalPitchModulation(World, GetVDSSoundSpeed(Dilation), 0.08f);
	}
}

void AVDSCrashFXActor::RebuildSkidsMesh()
{
	if (!SkidMesh)
	{
		return;
	}

	FVDSQuadBatch& Batch = GetVDSScratchBatch();
	for (const FSkidSegment& Seg : Skids)
	{
		const FVector Dir = (Seg.End - Seg.Start).GetSafeNormal2D();
		if (Dir.IsNearlyZero()) continue;
		const FLinearColor Col(0.015f, 0.015f, 0.018f, Seg.Alpha);
		Batch.Add(Seg.Start - Seg.StartSide, Seg.Start + Seg.StartSide, Seg.End + Seg.EndSide, Seg.End - Seg.EndSide,
			FVector::UpVector, FProcMeshTangent(Dir, false), Col, Col);
		// Across the mark, then along it in metres.
		const FVector2D UVs[4] = { FVector2D(0.0f, Seg.StartV), FVector2D(1.0f, Seg.StartV), FVector2D(1.0f, Seg.EndV), FVector2D(0.0f, Seg.EndV) };
		Batch.AddUVs(UVs, UVs, 0.0f);
	}

	SubmitVDSQuads(SkidMesh, Batch, SkidQuads, SkidMat);
}

void AVDSCrashFXActor::RebuildPuddlesMesh()
{
	if (!PuddleMesh)
	{
		return;
	}

	FVDSQuadBatch& Batch = GetVDSScratchBatch();
	const FVector2D Plain[4] = { FVector2D(0, 0), FVector2D(1, 0), FVector2D(1, 1), FVector2D(0, 1) };
	for (const FFluidPuddle& P : Puddles)
	{
		const float R = P.CurrentRadiusCm;
		const FVector Along = FVector::VectorPlaneProject(FVector(FMath::Cos(P.Yaw), FMath::Sin(P.Yaw), 0.0f), P.Normal).GetSafeNormal();
		const FVector X = Along * R;
		const FVector Y = FVector::CrossProduct(P.Normal, Along) * R;
		Batch.Add(P.Center - X - Y, P.Center + X - Y, P.Center + X + Y, P.Center - X + Y,
			P.Normal, FProcMeshTangent(Along, false), P.Tint, P.Tint);
		// The whole patch in UV0, and in UV1 one cell of the smoke sheet, which the old material does not read.
		FVector2D Cell[4];
		GetVDSFlipUVs(P.Frame, VDSSmokeFlipColumns, VDSSmokeFlipRows, P.bMirror, Cell);
		Batch.AddUVs(Plain, Cell, 0.0f);
	}

	SubmitVDSQuads(PuddleMesh, Batch, PuddleQuads, WetMat);
}

void AVDSCrashFXActor::RebuildBloodMesh()
{
	if (!BloodMesh)
	{
		return;
	}

	const UVDSCrashFXSubsystem* FX = GetWorld() ? GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>() : nullptr;
	UMaterialInterface* SheetMat = FX ? FX->GetBloodMarkMaterial() : nullptr;
	FVDSQuadBatch& Batch = GetVDSScratchBatch();
	const int32 Marks = BloodMarks.Num();
	for (int32 Index = 0; Index < Marks + TyrePrints.Num(); ++Index)
	{
		const FBloodMark& Mark = Index < Marks ? BloodMarks[Index] : TyrePrints[Index - Marks];
		const float R = Mark.CurrentRadiusCm;
		const float Length = Mark.Kind == EVDSBloodMark::Thrown ? R * 1.8f : R + Mark.HalfLengthExtraCm;
		const FVector X = Mark.Along * Length;
		const FVector Y = FVector::CrossProduct(Mark.Normal, Mark.Along) * R;
		// The new material takes its colour from the sheet and only alpha from here.
		const FLinearColor Blood(0.09f, 0.002f, 0.002f, SheetMat ? Mark.Alpha : 0.92f * Mark.Alpha);
		Batch.Add(Mark.Center - X - Y, Mark.Center + X - Y, Mark.Center + X + Y, Mark.Center - X + Y,
			Mark.Normal, FProcMeshTangent(Mark.Along, false), Blood, Blood);
		if (!SheetMat)
		{
			Batch.AddPlainUVs();
			continue;
		}
		FVector2D UVs[4];
		GetVDSFlipUVs(Mark.Cell, VDSBloodColumns, VDSBloodRows, false, UVs);
		// Mirrored across only, so that thrown drops and smears keep their direction.
		if (Mark.bMirror)
		{
			Swap(UVs[0], UVs[3]);
			Swap(UVs[1], UVs[2]);
		}
		Batch.AddUVs(UVs, UVs, 0.0f);
	}

	SubmitVDSQuads(BloodMesh, Batch, BloodQuads, SheetMat ? SheetMat : PuddleMat.Get());
}

void AVDSCrashFXActor::RebuildFireMesh()
{
	if (!FireMesh)
	{
		return;
	}

	FVector CamLoc = FVector::ZeroVector;
	FRotator CamRot = FRotator::ZeroRotator;
	GetVDSViewPoint(GetWorld(), CamLoc, CamRot);
	const FVDSFlameView View(CamLoc, CamRot);
	const FVector Up = FRotationMatrix(CamRot).GetUnitAxis(EAxis::Z);

	// Far to near, as the flames are translucent and cover one another. With the combined material only the
	// fireballs are drawn here, and the flames with the smoke.
	SortOrder.Reset();
	SortDistanceSq.Reset();
	for (int32 i = 0; i < Fire.Num(); ++i)
	{
		SortDistanceSq.Add(FVector::DistSquared(CamLoc, Fire[i].Pos));
		if (!DrawnFX->DrawsSmoke() && (!bSmokeWithFlames || Fire[i].Drag > 0.0f))
		{
			SortOrder.Add(i);
		}
	}
	SortOrder.Sort([this](int32 A, int32 B) { return SortDistanceSq[A] > SortDistanceSq[B]; });

	FVDSQuadBatch& Batch = GetVDSScratchBatch();
	for (const int32 Index : SortOrder)
	{
		const FFireParticle& F = Fire[Index];
		if (bFireFlipbook)
		{
			AddVDSFlameQuad(Batch, F, View, 0.0f);
			continue;
		}
		const float T = F.Age / F.Lifetime;
		// Fireballs stand in for a missing explosion sheet, at a third of the brightness.
		const float Brightness = F.Drag > 0.0f ? 1.0f / 3.0f : 1.0f;
		const float Cos = FMath::Cos(F.Rotation);
		const float Sin = FMath::Sin(F.Rotation);
		// Shift hot yellow-white -> vivid orange -> deep ember as flame climbs.
		const FLinearColor HotCol(1.0f, 0.92f, 0.35f, 1.0f);
		const FLinearColor MidCol(1.0f, 0.38f, 0.04f, 0.85f);
		const FLinearColor EmberCol(0.55f, 0.08f, 0.01f, 0.0f);
		FLinearColor Col = (T < 0.4f)
			? FMath::Lerp(HotCol, MidCol, T / 0.4f)
			: FMath::Lerp(MidCol, EmberCol, (T - 0.4f) / 0.6f);
		Col.R *= Brightness;
		Col.G *= Brightness;
		Col.B *= Brightness;
		const float HalfSize = FMath::Lerp(F.StartSizeCm, F.EndSizeCm, FMath::Sqrt(T)) * 0.5f;
		Col *= NearVDSFade(FVector::Dist(CamLoc, F.Pos), HalfSize * 2.0f);
		const FVector Across = (View.Right * Cos + Up * Sin) * HalfSize;
		const FVector Upward = (Up * Cos - View.Right * Sin) * HalfSize;
		Batch.Add(F.Pos - Across - Upward, F.Pos + Across - Upward, F.Pos + Across + Upward, F.Pos - Across + Upward,
			View.Facing, FProcMeshTangent(View.Right, false), Col, Col);
		Batch.AddPlainUVs();
	}

	SubmitVDSQuads(FireMesh, Batch, FireQuads, FireMat);
}

void AVDSCrashFXActor::DrawDrawnEffects(float DeltaSeconds)
{
	DrawnFX->Puffs.clear();
	DrawnFX->Sparks.clear();
	FVector CamLoc = FVector::ZeroVector;
	FRotator CamRot = FRotator::ZeroRotator;
	GetVDSViewPoint(GetWorld(), CamLoc, CamRot);
	const auto ToCore = [](const FVector& Place)
	{
		return VDS::Vec3(static_cast<float>(Place.X), static_cast<float>(Place.Y), static_cast<float>(Place.Z));
	};

	if (DrawnFX->DrawsSmoke())
	{
		SortOrder.Reset();
		SortDistanceSq.Reset();
		const int32 SmokeNum = Smoke.Num();
		for (const FSmokeParticle& P : Smoke) SortDistanceSq.Add(FVector::DistSquared(CamLoc, P.Pos));
		for (const FFireParticle& F : Fire) SortDistanceSq.Add(FVector::DistSquared(CamLoc, F.Pos));
		for (int32 i = 0; i < SortDistanceSq.Num(); ++i)
		{
			if (i >= SmokeNum || !Smoke[i].Tint.Equals(VDSBloodMistColour)) SortOrder.Add(i);
		}
		SortOrder.Sort([this](int32 A, int32 B) { return SortDistanceSq[A] > SortDistanceSq[B]; });
		for (const int32 Index : SortOrder)
		{
			VDS::DrawnPuff Puff;
			if (Index < SmokeNum)
			{
				const FSmokeParticle& P = Smoke[Index];
				Puff.Age = P.Age / P.Lifetime;
				Puff.RadiusCm = FMath::Lerp(P.StartSizeCm, P.EndSizeCm, FMath::Sqrt(Puff.Age)) * 0.5f;
				Puff.Place = ToCore(P.Pos);
				Puff.Alpha = P.Tint.A;
				Puff.Light = FMath::Clamp((P.Tint.GetLuminance() - 0.08f) / 0.5f, 0.0f, 1.0f);
				Puff.Seed = FMath::Frac(P.Rotation * 3.7f);
			}
			else
			{
				const FFireParticle& F = Fire[Index - SmokeNum];
				Puff.Age = F.Age / F.Lifetime;
				Puff.RadiusCm = FMath::Lerp(F.StartSizeCm, F.EndSizeCm, FMath::Sqrt(Puff.Age)) * 0.5f;
				Puff.Place = ToCore(F.Pos);
				Puff.Seed = FMath::Frac(F.Rotation * 53.0f);
				Puff.bFlame = true;
			}
			DrawnFX->Puffs.push_back(Puff);
		}
	}
	if (DrawnFX->GetStyle() != VDS::CrashStyle::Realistic)
	{
		for (const FSparkParticle& P : Sparks)
		{
			VDS::DrawnSpark Spark;
			Spark.Head = ToCore(P.Pos);
			Spark.Tail = ToCore(P.Pos - P.Vel.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector) * FMath::Clamp(P.Vel.Size() / 20.0, 8.0, 160.0));
			Spark.Age = P.Age / P.Lifetime;
			Spark.Seed = FMath::Frac(P.Lifetime * 91.0f);
			DrawnFX->Sparks.push_back(Spark);
		}
	}
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	DrawnFX->Draw(DeltaSeconds, CamLoc, CamRot, PC && PC->PlayerCameraManager ? PC->PlayerCameraManager->GetFOVAngle() : 90.0f);
}

void AVDSCrashFXActor::RebuildBlastMesh()
{
	if (!BlastMesh)
	{
		return;
	}

	FVector CamLoc = FVector::ZeroVector;
	FRotator CamRot = FRotator::ZeroRotator;
	GetVDSViewPoint(GetWorld(), CamLoc, CamRot);
	const FVector Right = FRotationMatrix(CamRot).GetUnitAxis(EAxis::Y);
	const FVector Up = FRotationMatrix(CamRot).GetUnitAxis(EAxis::Z);
	const FVector Forward = FRotationMatrix(CamRot).GetUnitAxis(EAxis::X);
	const FVector Facing = -Forward;

	// Thrown out fast and slowing, and rising a little.
	const auto Centre = [](const FBlastParticle& P)
	{
		const double Out = P.RadiusCm * (0.15 + 0.5 * (1.0 - FMath::Exp(-3.0 * P.Age)));
		return P.Origin + P.Dir * Out + FVector(0.0, 0.0, P.RadiusCm * 0.22 * (P.Age / P.Lifetime));
	};

	SortOrder.Reset();
	SortDistanceSq.Reset();
	for (int32 i = 0; i < Blasts.Num(); ++i)
	{
		SortOrder.Add(i);
		SortDistanceSq.Add(FVector::DistSquared(CamLoc, Centre(Blasts[i])));
	}
	SortOrder.Sort([this](int32 A, int32 B) { return SortDistanceSq[A] > SortDistanceSq[B]; });

	constexpr int32 LastFrame = VDSBlastFlipColumns * VDSBlastFlipRows - 1;
	FVDSQuadBatch& Batch = GetVDSScratchBatch();
	for (const int32 Index : SortOrder)
	{
		const FBlastParticle& P = Blasts[Index];
		const float T = FMath::Clamp(P.Age / P.Lifetime, 0.0f, 1.0f);
		const float HalfSize = P.RadiusCm * P.SizeScale * (1.1f + 0.9f * FMath::Sqrt(T)) * 0.5f;
		const FVector Middle = Centre(P);
		// One that the camera is in or next to would fill the screen: fade it from 4 m ahead, gone at 1 m.
		const float Near = FMath::Clamp((static_cast<float>(FVector::DotProduct(Middle - CamLoc, Forward)) - 100.0f) / 300.0f, 0.0f, 1.0f);
		if (Near <= 0.0f)
		{
			continue;
		}
		const float Cos = FMath::Cos(P.Roll);
		const float Sin = FMath::Sin(P.Roll);
		const FVector Across = (Right * Cos + Up * Sin) * HalfSize;
		const FVector Upward = (Up * Cos - Right * Sin) * HalfSize;
		// The sheet's last frames still have smoke in them: fade it out rather than cut it off.
		const FLinearColor Col(1.0f, 1.0f, 1.0f, FMath::Clamp((1.0f - T) * 5.0f, 0.0f, 1.0f) * Near);
		Batch.Add(Middle - Across - Upward, Middle + Across - Upward, Middle + Across + Upward, Middle - Across + Upward,
			Facing, FProcMeshTangent(Right, false), Col, Col);

		// Once through, never round to the start again.
		const float Frame = T * static_cast<float>(LastFrame);
		const int32 Whole = FMath::Min(FMath::FloorToInt32(Frame), LastFrame);
		FVector2D UVsA[4];
		FVector2D UVsB[4];
		GetVDSFlipUVs(Whole, VDSBlastFlipColumns, VDSBlastFlipRows, P.bMirror, UVsA);
		GetVDSFlipUVs(FMath::Min(Whole + 1, LastFrame), VDSBlastFlipColumns, VDSBlastFlipRows, P.bMirror, UVsB);
		Batch.AddUVs(UVsA, UVsB, FMath::Clamp(Frame - static_cast<float>(Whole), 0.0f, 1.0f));
		// UV2.y is each corner's height above the ground in metres here. Kept small, as UVs are stored in half
		// precision: anything well above the fade is the same to the material.
		const int32 First = Batch.UV2.Num() - 4;
		for (int32 k = 0; k < 4; ++k)
		{
			Batch.UV2[First + k].Y = FMath::Clamp((Batch.Verts[Batch.Verts.Num() - 4 + k].Z - P.GroundZ) * 0.01, -100.0, 100.0);
		}
	}

	SubmitVDSQuads(BlastMesh, Batch, BlastQuads, BlastMat);
}

bool UVDSCrashFXSubsystem::TraceScenery(const UWorld& World, const FVector& Start, const FVector& End, FHitResult& OutHit)
{
	// By object type, as the hulls that people touch on cars are world-dynamic. Such a trace ignores what a
	// component blocks, so that is checked here: the wheels run on what blocks visibility.
	TArray<FHitResult> Hits;
	World.LineTraceMultiByObjectType(Hits, Start, End, FCollisionObjectQueryParams(ECC_WorldStatic));
	for (const FHitResult& Hit : Hits)
	{
		const UPrimitiveComponent* Component = Hit.GetComponent();
		if (Component && Component->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Block)
		{
			OutHit = Hit;
			return true;
		}
	}
	return false;
}

bool UVDSCrashFXSubsystem::TraceBlood(const FVector& Start, const FVector& End, FHitResult& OutHit) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	// People, cars and loose pieces are of other object types.
	TArray<FHitResult> Hits;
	World->LineTraceMultiByObjectType(Hits, Start, End, FCollisionObjectQueryParams(ECC_WorldStatic));
	for (const FHitResult& Hit : Hits)
	{
		const UPrimitiveComponent* Component = Hit.GetComponent();
		if (!Component)
		{
			continue;
		}
		if (Component->GetCollisionResponseToChannel(ECC_Visibility) != ECR_Block)
		{
			if (Component->GetCollisionResponseToChannel(ECC_VDSPerson) != ECR_Block)
			{
				continue;
			}
			if (Component->ComponentHasTag(VDSFootwayTag))
			{
				// The arena draws a footway no further than 4.2 m past the carriageway, and none across a joining road.
				const bool bNear = Hit.ImpactPoint.Y < 0.0;
				const double Past = bNear ? -Hit.ImpactPoint.Y - VDS::Road::HalfW : Hit.ImpactPoint.Y - VDS::Road::FarMaxY;
				if (Past > 420.0 || (bNear && Hit.ImpactPoint.X > FootwayGapMinX && Hit.ImpactPoint.X < FootwayGapMaxX))
				{
					continue;
				}
			}
		}
		OutHit = Hit;
		return true;
	}
	return false;
}

AVDSCrashFXActor* UVDSCrashFXSubsystem::GetOrCreateFXActor()
{
	if (FXActor.IsValid())
	{
		return FXActor.Get();
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	FXActor = World->SpawnActor<AVDSCrashFXActor>(FVector::ZeroVector, FRotator::ZeroRotator, Params);
	return FXActor.Get();
}

void UVDSCrashFXSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (InWorld.IsGameWorld())
	{
		PreloadAssets();
		GetOrCreateFXActor();
		AddLimiter(InWorld);
	}
}

void UVDSCrashFXSubsystem::Deinitialize()
{
	// The effect sits on the audio device, which outlives the level.
	if (Limiter)
	{
		UAudioMixerBlueprintLibrary::RemoveMasterSubmixEffect(this, Limiter);
		Limiter = nullptr;
	}
	Super::Deinitialize();
}

void UVDSCrashFXSubsystem::AddLimiter(const UWorld& World)
{
	if (Limiter)
	{
		return;
	}
	USubmixEffectDynamicsProcessorPreset* Preset = NewObject<USubmixEffectDynamicsProcessorPreset>(this);
	// Set before it is added: in a game, SetSettings would be lost when the effect starts.
	FSubmixEffectDynamicsProcessorSettings& Settings = Preset->Settings;
	Settings.DynamicsProcessorType = ESubmixEffectDynamicsProcessorType::Limiter;
	Settings.PeakMode = ESubmixEffectDynamicsPeakMode::Peak;
	Settings.LinkMode = ESubmixEffectDynamicsChannelLinkMode::Peak;
	Settings.ThresholdDb = -6.0f; // the first instant of a blow gets a few dB past it
	Settings.KneeBandwidthDb = 0.0f;
	Settings.LookAheadMsec = 3.0f;
	Settings.AttackTimeMsec = 1.0f;
	Settings.ReleaseTimeMsec = 150.0f;
	Settings.bAnalogMode = false;
	Limiter = Preset;
	UAudioMixerBlueprintLibrary::AddMasterSubmixEffect(&World, Preset);
}

void UVDSCrashFXSubsystem::PreloadAssets()
{
	if (bAssetsPreloaded)
	{
		return;
	}
	bAssetsPreloaded = true;
	EnsureAudioLoaded();

	const TCHAR* Fallback = TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial");
	CrackedGlassMat   = LoadFXMat(TEXT("/Game/Materials/M_VDS_CrackedGlass.M_VDS_CrackedGlass"), Fallback);
	AlloyMat          = LoadFXMat(TEXT("/Game/Materials/M_VDS_Alloy.M_VDS_Alloy"), Fallback);
	RubberMat         = LoadFXMat(TEXT("/Game/Materials/M_VDS_Rubber.M_VDS_Rubber"), Fallback);
	VertexColorPBRMat = LoadFXMat(TEXT("/Game/Materials/M_VDS_VertexColorPBR.M_VDS_VertexColorPBR"), Fallback);
}

void UVDSCrashFXSubsystem::EnsureBloodLoaded()
{
	if (bBloodLoaded || !UVDSInjurySubsystem::IsGoreEnabled())
	{
		return;
	}
	bBloodLoaded = true;
	BloodMarkMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_BloodMark.M_VDS_BloodMark"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	BloodStainMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_BloodStain.M_VDS_BloodStain"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!BloodMarkMat || !BloodStainMat)
	{
		UE_LOG(LogTemp, Warning, TEXT("VDS FX: the blood materials are missing, so blood is plain. Run tools/assets/crash_fx/import_crash_fx.py."));
	}
	if (!BloodStainMat)
	{
		BloodStainMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Materials/M_VDS_BloodDecal.M_VDS_BloodDecal"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	}
	if (FXActor.IsValid())
	{
		FXActor->RestartWarmup();
	}
}

bool UVDSCrashFXSubsystem::IsTestRunning()
{
	return GVDSAutoHeld > 0;
}

float UVDSCrashFXSubsystem::EffectsScale()
{
	return GetVDSUserScale();
}

void UVDSCrashFXSubsystem::EnsureAudioLoaded()
{
	if (bAudioLoaded)
	{
		return;
	}
	bAudioLoaded = true;
	LoadSoundBanks();
	CreateSoundSettings();
}

void UVDSCrashFXSubsystem::LoadSoundBanks()
{
	struct FBankName
	{
		const TCHAR* Name;
		const TCHAR* Single; // the one asset used before there were banks
	};
	// In the order of EVDSSound.
	static const FBankName Names[] =
	{
		{ TEXT("CrashLight"), TEXT("Crash_Light") },
		{ TEXT("CrashMedium"), TEXT("Crash_Medium") },
		{ TEXT("CrashHeavy"), TEXT("Crash_Heavy") },
		{ TEXT("Crunch"), nullptr },
		{ TEXT("DebrisTail"), nullptr },
		{ TEXT("LowBoom"), nullptr },
		{ TEXT("GlassBreak"), TEXT("Glass_Shatter") },
		{ TEXT("GlassTinkle"), nullptr },
		{ TEXT("PanelDrop"), nullptr },
		{ TEXT("WheelDrop"), nullptr },
		{ TEXT("TyreBlowout"), TEXT("Tyre_Blowout") },
		{ TEXT("Explosion"), TEXT("Shockwave_Boom") },
		{ TEXT("TyreScreech"), TEXT("Tyre_Screech") },
		{ TEXT("MetalScrape"), TEXT("Metal_Scrape") },
		{ TEXT("FireLoop"), TEXT("Fire_Loop") },
		{ TEXT("EngineIdle"), nullptr },
		{ TEXT("EngineLow"), TEXT("Engine_Loop") },
		{ TEXT("EngineHigh"), nullptr },
		{ TEXT("TruckIdle"), nullptr },
		{ TEXT("TruckHigh"), nullptr },
		{ TEXT("RoadNoise"), nullptr },
		{ TEXT("ScenicHit"), nullptr },
		{ TEXT("Groan"), nullptr },
		{ TEXT("WindLoop"), nullptr },
		{ TEXT("CrashRumble"), nullptr },
		{ TEXT("SteamHiss"), nullptr },
		{ TEXT("HotMetal"), nullptr },
		{ TEXT("HornStuck"), nullptr },
		{ TEXT("BodyHit"), nullptr },
	};
	static_assert(UE_ARRAY_COUNT(Names) == static_cast<int32>(EVDSSound::Count), "One name for each EVDSSound");

	auto TryLoad = [](const FString& Asset)
	{
		const FString Path = FString::Printf(TEXT("/Game/Audio/%s.%s"), *Asset, *Asset);
		return LoadObject<USoundBase>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	};

	Banks.SetNum(static_cast<int32>(EVDSSound::Count));
	for (int32 i = 0; i < Banks.Num(); ++i)
	{
		FVDSSoundBank& Bank = Banks[i];
		for (int32 Variant = 1; Variant <= 8; ++Variant)
		{
			USoundBase* Sound = TryLoad(FString::Printf(TEXT("SFX_%s_%02d"), Names[i].Name, Variant));
			if (!Sound)
			{
				break;
			}
			Bank.Sounds.Add(Sound);
		}
		if (Bank.Sounds.Num() == 0 && Names[i].Single)
		{
			if (USoundBase* Sound = TryLoad(FString::Printf(TEXT("SFX_%s"), Names[i].Single)))
			{
				Bank.Sounds.Add(Sound);
			}
		}
		if (Bank.Sounds.Num() == 0)
		{
			UE_LOG(LogTemp, Log, TEXT("VDS audio: nothing installed for %s"), Names[i].Name);
		}
	}

	// In the order of EVDSUICue.
	static const TCHAR* const CueNames[] =
	{
		TEXT("CountdownTick"), TEXT("BlastReady"), TEXT("TargetHit"), TEXT("ResultNone"),
		TEXT("ResultBronze"), TEXT("ResultSilver"), TEXT("ResultGold"), TEXT("ResultPlatinum"),
		TEXT("MenuMove"), TEXT("MenuSelect"), TEXT("MenuBack"), TEXT("ScoreTick"), TEXT("MedalLand"), TEXT("AimWon"),
	};
	static_assert(UE_ARRAY_COUNT(CueNames) == static_cast<int32>(EVDSUICue::Count), "One name for each EVDSUICue");
	UICues.Reset();
	for (const TCHAR* CueName : CueNames)
	{
		UICues.Add(TryLoad(FString::Printf(TEXT("UI_%s"), CueName)));
	}
}

void UVDSCrashFXSubsystem::CreateSoundSettings()
{
	auto MakeAttenuation = [this](float InnerCm, float FalloffCm, float LowPassStartCm, float LowPassEndCm)
	{
		USoundAttenuation* Asset = NewObject<USoundAttenuation>(this);
		FSoundAttenuationSettings& Settings = Asset->Attenuation;
		Settings.bAttenuate = true;
		Settings.bSpatialize = true;
		Settings.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
		Settings.AttenuationShape = EAttenuationShape::Sphere;
		Settings.AttenuationShapeExtents = FVector(InnerCm, 0.0f, 0.0f);
		Settings.FalloffDistance = FalloffCm;
		Settings.dBAttenuationAtMax = -60.0f;
		// The air takes the high notes first.
		Settings.bAttenuateWithLPF = true;
		Settings.LPFRadiusMin = LowPassStartCm;
		Settings.LPFRadiusMax = LowPassEndCm;
		Settings.LPFFrequencyAtMin = 20000.0f;
		Settings.LPFFrequencyAtMax = 1800.0f;
		return Asset;
	};
	ImpactAttenuation = MakeAttenuation(800.0f, 30000.0f, 3000.0f, 25000.0f);
	SmallAttenuation = MakeAttenuation(300.0f, 7000.0f, 1500.0f, 7000.0f);
	LoopAttenuation = MakeAttenuation(900.0f, 14000.0f, 2000.0f, 14000.0f);
	// The player's own loops must not swing from side to side as the camera turns round the car.
	LoopAttenuation->Attenuation.NonSpatializedRadiusStart = 700.0f;
	LoopAttenuation->Attenuation.NonSpatializedRadiusEnd = 300.0f;

	auto MakeConcurrency = [this](int32 MaxVoices)
	{
		USoundConcurrency* Asset = NewObject<USoundConcurrency>(this);
		Asset->Concurrency.MaxCount = MaxVoices;
		Asset->Concurrency.ResolutionRule = EMaxConcurrentResolutionRule::StopQuietest;
		return Asset;
	};
	ImpactConcurrency = MakeConcurrency(14);
	SmallConcurrency = MakeConcurrency(10);
	// Its own, or as the quietest of the small sounds the groan would be the first to be dropped.
	GroanConcurrency = MakeConcurrency(2);
}

USoundBase* UVDSCrashFXSubsystem::GetSound(EVDSSound Kind) const
{
	const int32 Index = static_cast<int32>(Kind);
	return Banks.IsValidIndex(Index) && Banks[Index].Sounds.Num() > 0 ? Banks[Index].Sounds[0].Get() : nullptr;
}

USoundBase* UVDSCrashFXSubsystem::PickSound(EVDSSound Kind)
{
	EnsureAudioLoaded();
	const int32 Index = static_cast<int32>(Kind);
	if (!Banks.IsValidIndex(Index) || Banks[Index].Sounds.Num() == 0)
	{
		return nullptr;
	}
	FVDSSoundBank& Bank = Banks[Index];
	const int32 Num = Bank.Sounds.Num();
	int32 Pick = 0;
	if (Num > 1)
	{
		// Never the same one twice running.
		if (Bank.LastPick == INDEX_NONE)
		{
			Pick = FMath::RandRange(0, Num - 1);
		}
		else
		{
			Pick = FMath::RandRange(0, Num - 2);
			if (Pick >= Bank.LastPick) ++Pick;
		}
	}
	Bank.LastPick = Pick;
	return Bank.Sounds[Pick];
}

void UVDSCrashFXSubsystem::PlayPicked(USoundBase* Sound, const FVector& WorldPos, float Volume, float Pitch, bool bSmall, bool bGroan)
{
	UWorld* World = GetWorld();
	if (!World || !Sound) return;
	// Glass, debris and the like do not carry far: where the rumble stands in for them they take no voice.
	if (bSmall && !bGroan && GetSound(EVDSSound::CrashRumble) && VDS::IsFarCrash(DistanceToListener(WorldPos)))
	{
		return;
	}
	const float Heard = Volume * VDSEffectsVolume();
	if (Heard <= 0.0f) return;
	UGameplayStatics::PlaySoundAtLocation(World, Sound, WorldPos, FRotator::ZeroRotator, Heard, Pitch, 0.0f,
		bSmall ? SmallAttenuation.Get() : ImpactAttenuation.Get(),
		bGroan ? GroanConcurrency.Get() : (bSmall ? SmallConcurrency.Get() : ImpactConcurrency.Get()));
}

void UVDSCrashFXSubsystem::PlayLater(USoundBase* Sound, const FVector& WorldPos, float Volume, float Pitch, bool bSmall, float DelaySeconds, bool bGroan)
{
	UWorld* World = GetWorld();
	if (!World || !Sound) return;
	if (DelaySeconds <= 0.0f)
	{
		PlayPicked(Sound, WorldPos, Volume, Pitch, bSmall, bGroan);
		return;
	}
	// The effects actor counts these down.
	if (!GetOrCreateFXActor()) return;
	if (PendingSounds.Num() == 0)
	{
		PendingSeconds = World->GetAudioTimeSeconds();
	}
	FPendingSound& Pending = PendingSounds.AddDefaulted_GetRef();
	Pending.Sound = Sound;
	Pending.Pos = WorldPos;
	Pending.Volume = Volume;
	Pending.Pitch = Pitch;
	Pending.DelayLeft = DelaySeconds;
	Pending.Generation = SoundGeneration;
	Pending.bSmall = bSmall;
	Pending.bGroan = bGroan;
}

void UVDSCrashFXSubsystem::UpdatePendingSounds()
{
	UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown || World->IsPaused() || PendingSounds.Num() == 0)
	{
		return;
	}
	// The audio clock is real time that stands still while the game is paused.
	const double Now = World->GetAudioTimeSeconds();
	const AWorldSettings* Settings = World->GetWorldSettings();
	const float Speed = Settings ? GetVDSSoundSpeed(Settings->GetEffectiveTimeDilation()) : 1.0f;
	const float Step = FMath::Max(static_cast<float>(Now - PendingSeconds), 0.0f) * Speed;
	PendingSeconds = Now;
	for (int32 i = 0; i < PendingSounds.Num(); ++i)
	{
		FPendingSound& Pending = PendingSounds[i];
		Pending.DelayLeft -= Step;
		if (Pending.DelayLeft <= 0.0f)
		{
			if (Pending.Generation == SoundGeneration)
			{
				PlayPicked(Pending.Sound.Get(), Pending.Pos, Pending.Volume, Pending.Pitch, Pending.bSmall, Pending.bGroan);
			}
			PendingSounds.RemoveAt(i--);
		}
	}
}

float UVDSCrashFXSubsystem::DistanceToListener(const FVector& WorldPos) const
{
	FVector CamLoc;
	FVector Forward;
	return GetView(CamLoc, Forward) ? static_cast<float>(FVector::Dist(CamLoc, WorldPos)) : 0.0f;
}

bool UVDSCrashFXSubsystem::GetView(FVector& OutLocation, FVector& OutForward) const
{
	if (ViewFrame != GFrameCounter)
	{
		ViewFrame = GFrameCounter;
		const UWorld* World = GetWorld();
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		bViewFound = PC != nullptr;
		if (PC)
		{
			FRotator CamRot;
			PC->GetPlayerViewPoint(ViewLocation, CamRot);
			ViewForward = CamRot.Vector();
		}
	}
	OutLocation = ViewLocation;
	OutForward = ViewForward;
	return bViewFound;
}

float UVDSCrashFXSubsystem::ShareAt(const FVector& WorldPos) const
{
	FVector CamLoc;
	FVector Forward;
	if (bFullEffects || !GetView(CamLoc, Forward))
	{
		return 1.0f;
	}
	const FVector To = WorldPos - CamLoc;
	return VDS::EffectShare(static_cast<float>(To.Size()), static_cast<float>(FVector::DotProduct(To, Forward)));
}

void UVDSCrashFXSubsystem::SpawnSparkBurst(const FVector& WorldPos, const FVector& ImpactNormal, const FVector& BaseVel, int32 Count, float SpeedScale)
{
	AVDSCrashFXActor* Actor = GetOrCreateFXActor();
	if (!Actor) return;

	const int32 Spawned = VDS::ThinnedCount(Count, ShareAt(WorldPos) * GetVDSFXScale());
	if (Spawned <= 0) return;
	const FVector Norm = ImpactNormal.IsNearlyZero() ? FVector::UpVector : ImpactNormal.GetSafeNormal();
	EmitSparks(*Actor, WorldPos, Norm, BaseVel, Count, Spawned, SpeedScale, Actor->TraceGroundZ(WorldPos, Norm));
}

void UVDSCrashFXSubsystem::SpawnRubSparks(const FVector& WorldPos, const FVector& ImpactNormal, const FVector& Slide, const FVector& OtherVel, int32 Count)
{
	AVDSCrashFXActor* Actor = GetOrCreateFXActor();
	if (!Actor) return;
	const int32 Spawned = VDS::ThinnedCount(Count, ShareAt(WorldPos) * GetVDSFXScale());
	if (Spawned <= 0) return;
	const FVector Norm = ImpactNormal.IsNearlyZero() ? FVector::UpVector : ImpactNormal.GetSafeNormal();
	EmitSparks(*Actor, WorldPos, Norm, Slide, Count, Spawned, 1.0f, Actor->TraceGroundZ(WorldPos, Norm), OtherVel);
}

void UVDSCrashFXSubsystem::SpawnScrapeSparks(const FVector& OnGround, const FVector& Normal, const FVector& CarVel, int32 Count)
{
	AVDSCrashFXActor* Actor = GetOrCreateFXActor();
	if (!Actor) return;
	const int32 Spawned = VDS::ThinnedCount(Count, ShareAt(OnGround) * GetVDSFXScale());
	if (Spawned <= 0) return;
	const FVector Norm = Normal.IsNearlyZero() ? FVector::UpVector : Normal.GetSafeNormal();
	EmitSparks(*Actor, OnGround, Norm, CarVel, Count, Spawned, 0.65f, static_cast<float>(OnGround.Z));
}

void UVDSCrashFXSubsystem::EmitSparks(AVDSCrashFXActor& Actor, const FVector& WorldPos, const FVector& Norm, const FVector& BaseVel,
	int32 Count, int32 Spawned, float SpeedScale, float GroundZ, const FVector& OtherVel)
{
	const FVector Along = FVector::VectorPlaneProject(BaseVel, Norm);
	for (int32 i = 0; i < Spawned; ++i)
	{
		// Torn off by the rubbing, so they fly on along the surface the way the metal slid, each slower than it, and
		// only a little off it.
		const FVector RandDir = FMath::VRandCone(Norm + FVector(0.0f, 0.0f, 0.35f), FMath::DegreesToRadians(72.0f));
		const FVector Vel = OtherVel + Along * FMath::FRandRange(0.25f, 0.75f) + RandDir * (FMath::FRandRange(120.0f, 600.0f) * SpeedScale);
		const FLinearColor Col = (i % 3 == 0)
			? FLinearColor(1.0f, 0.72f, 0.30f, 1.0f)
			: FLinearColor(1.0f, 0.50f, 0.10f, 1.0f);
		// A heavy burst leaves a few embers that skitter on.
		const bool bLong = Count >= 10 && i % 8 == 0;
		const float Life = bLong ? FMath::FRandRange(1.0f, 1.8f) : FMath::FRandRange(0.22f, 0.62f);
		Actor.AddSpark(WorldPos + Norm * 6.0f, Vel, Col, Life, GroundZ);
	}
}

void UVDSCrashFXSubsystem::SpawnBits(const FVector& Pos, const FVector& BaseVel, const FVector& Normal, int32 Count,
	const FLinearColor& Colour, float SizeMin, float SizeMax, float SpreadCmS, float ClumpShare)
{
	AVDSCrashFXActor* Actor = GetOrCreateFXActor();
	if (!Actor) return;

	const FVector Norm = Normal.IsNearlyZero() ? FVector::UpVector : Normal.GetSafeNormal();
	const int32 Spawned = VDS::ThinnedCount(Count, ShareAt(Pos) * GetVDSFXScale());
	if (Spawned <= 0) return;
	FVector Ground[5];
	const bool bSides = bFullEffects || VDS::TracesLanding(DistanceToListener(Pos));
	const int32 GroundCount = Actor->TraceBurstGround(Pos, Norm, Ground, bSides);
	for (int32 i = 0; i < Spawned; ++i)
	{
		const FVector Dir = FMath::VRandCone(Norm + FVector(0.0f, 0.0f, 0.35f), FMath::DegreesToRadians(75.0f));
		const bool bClump = ClumpShare > 0.0f && FMath::FRand() < ClumpShare;
		const FVector Vel = BaseVel * FMath::FRandRange(0.35f, 0.8f) + Dir * (FMath::FRandRange(0.3f, 1.0f) * SpreadCmS * (bClump ? 1.3f : 1.0f));
		const FVector Start = Pos + FMath::VRand() * 12.0f;
		// Roughly where it will come down, with the drag that Tick applies, to pick the nearest ground.
		const double Height = FMath::Max(Start.Z - Ground[0].Z, 0.0);
		const double FallSeconds = (Vel.Z + FMath::Sqrt(Vel.Z * Vel.Z + 2.0 * 980.0 * Height)) / 980.0;
		const double Reach = (1.0 - FMath::Exp(-0.8 * FallSeconds)) / 0.8;
		const FVector Landing = Start + Vel * Reach;
		int32 Nearest = 0;
		for (int32 g = 1; g < GroundCount; ++g)
		{
			if (FVector::DistSquared2D(Ground[g], Landing) < FVector::DistSquared2D(Ground[Nearest], Landing))
			{
				Nearest = g;
			}
		}
		Actor->AddBit(Start, Vel, Colour, FMath::FRandRange(SizeMin, SizeMax) * (bClump ? 2.0f : 1.0f), static_cast<float>(Ground[Nearest].Z));
	}
}

void UVDSCrashFXSubsystem::SpawnGlassBurst(const FVector& Pos, const FVector& BaseVel, int32 Count)
{
	SpawnBits(Pos, BaseVel, FVector::UpVector, Count, GlassColour, 1.2f, 3.6f, 260.0f, 1.0f / 4.0f);
}

void UVDSCrashFXSubsystem::FlashAt(const FVector& WorldPos, float Scale)
{
	if (AVDSCrashFXActor* Actor = GetOrCreateFXActor())
	{
		Actor->Flash(WorldPos, Scale);
	}
}

void UVDSCrashFXSubsystem::SpawnExplosion(const FVector& Pos, float RadiusCm)
{
	AVDSCrashFXActor* Actor = GetOrCreateFXActor();
	UWorld* World = GetWorld();
	if (!Actor || !World) return;

	// An explosion is seen from far off, so it is made in full at any distance.
	const TGuardValue<bool> Full(bFullEffects, true);
	const float Radius = FMath::Max(100.0f, RadiusCm);
	float GroundZ = static_cast<float>(Pos.Z);
	const bool bFound = Actor->FindGroundZ(Pos, FVector::UpVector, GroundZ);
	// One that goes off at drum or bonnet height still burns from the ground up.
	const bool bOnGround = bFound && Pos.Z - GroundZ < 200.0;
	const float BaseZ = bOnGround ? GroundZ : static_cast<float>(Pos.Z);
	if (!Actor->AddBlast(FVector(Pos.X, Pos.Y, BaseZ), Radius, bFound ? GroundZ : -1.0e6))
	{
		for (int32 i = 0; i < 16; ++i)
		{
			FVector Dir = FMath::VRand();
			Dir.Z = FMath::Abs(Dir.Z);
			Actor->AddFireball(Pos + Dir * (Radius * 0.12f) + FVector(0.0f, 0.0f, 40.0f), Dir * (Radius * 1.6f),
				Radius * 0.35f, Radius * 0.9f, FMath::FRandRange(0.5f, 0.95f));
		}
	}
	for (int32 i = 0; i < 12; ++i)
	{
		const float Angle = 2.0f * PI * static_cast<float>(i) / 12.0f;
		const FVector Out(FMath::Cos(Angle), FMath::Sin(Angle), 0.0f);
		Actor->AddSmoke(Pos + Out * (Radius * 0.25f) + FVector(0.0f, 0.0f, 20.0f), Out * (Radius * 2.2f),
			FLinearColor(0.42f, 0.36f, 0.30f, 0.6f), 70.0f, Radius * 0.55f, FMath::FRandRange(1.2f, 2.2f));
	}
	const FVector Above = Pos + FVector(0.0f, 0.0f, 40.0f);
	SpawnSparkBurst(Above, FVector::UpVector, FVector::ZeroVector, 24, 2.5f);
	SpawnBits(Above, FVector::ZeroVector, FVector::UpVector, 70, FLinearColor(0.03f, 0.028f, 0.025f), 2.5f, 8.0f, Radius * 1.5f);
	// The glow of the fireball on the road first, then the flash, so that the flash does not take the glow's light.
	// Flash() raises the light by VDSFlashLiftCm.
	Actor->Flash(FVector(Pos.X, Pos.Y, BaseZ + Radius * 0.35f - VDSFlashLiftCm), 0.6f, 0.9f);
	Actor->Flash(Above, 4.0f);
	Actor->AddAftermath(FVector(Pos.X, Pos.Y, BaseZ), Radius, bOnGround);

	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		if (AVDSDestructibleVehicle* Vehicle = Cast<AVDSDestructibleVehicle>(PC->GetPawn()))
		{
			const float Near = 1.0f - static_cast<float>(FVector::Dist(Vehicle->GetActorLocation(), Pos)) / (Radius * 6.0f);
			if (Near > 0.0f)
			{
				Vehicle->AddCameraShake(24.0f * Near);
			}
		}
	}
}

void UVDSCrashFXSubsystem::SpawnSmokePuff(const FVector& WorldPos, const FVector& InitialVel, const FLinearColor& Tint, float StartSizeCm, float EndSizeCm, float Lifetime)
{
	if (AVDSCrashFXActor* Actor = GetOrCreateFXActor())
	{
		// The great clouds of fires and blasts are seen from far off; small puffs are not.
		const float Share = EndSizeCm >= 200.0f ? 1.0f : ShareAt(WorldPos);
		if (Share > 0.0f)
		{
			Actor->AddSmoke(WorldPos, InitialVel, Tint, StartSizeCm, EndSizeCm, Lifetime, Share);
		}
	}
}

uint32 UVDSCrashFXSubsystem::SpawnScorch(const FVector& Above, float HalfCm)
{
	AVDSCrashFXActor* Actor = GetOrCreateFXActor();
	FHitResult Hit;
	if (!Actor || !Actor->FindGround(Above, FVector::UpVector, Hit) || Above.Z - Hit.ImpactPoint.Z > 200.0
		|| !Actor->IsOpenGround(Hit))
	{
		return 0;
	}
	return Actor->AddScorch(Hit.ImpactPoint, Hit.ImpactNormal, HalfCm);
}

bool UVDSCrashFXSubsystem::GrowScorch(uint32 Id, float HalfCm)
{
	return FXActor.IsValid() && FXActor->GrowScorch(Id, HalfCm);
}

void UVDSCrashFXSubsystem::SpawnTrafficSmoke(const FVector& WorldPos)
{
	const UWorld* World = GetWorld();
	AVDSCrashFXActor* Actor = GetOrCreateFXActor();
	if (!World || !Actor || !Actor->HasRoomForTrafficSmoke()) return;
	const double Now = World->GetTimeSeconds();
	if (Now - TrafficSmokeStart >= 0.12 || Now < TrafficSmokeStart)
	{
		TrafficSmokeStart = Now;
		TrafficSmokePuffs = 0;
	}
	if (TrafficSmokePuffs >= 4) return;
	++TrafficSmokePuffs;
	SpawnSmokePuff(WorldPos, FVector(0.0f, 0.0f, 65.0f), FLinearColor(0.84f, 0.84f, 0.86f, 0.42f), 26.0f, 115.0f, 0.95f);
}

void UVDSCrashFXSubsystem::AddSkidSegment(const FVector& StartWorld, const FVector& EndWorld, float WidthCm, float Alpha)
{
	if (AVDSCrashFXActor* Actor = GetOrCreateFXActor())
	{
		Actor->AddSkid(StartWorld, EndWorld, WidthCm, Alpha);
	}
}

void UVDSCrashFXSubsystem::SpawnFluidPuddle(const FVector& WorldPos, const FLinearColor& Tint, float MaxRadiusCm)
{
	if (AVDSCrashFXActor* Actor = GetOrCreateFXActor())
	{
		Actor->AddFluidPuddle(WorldPos, Tint, MaxRadiusCm);
	}
}

void UVDSCrashFXSubsystem::SpawnBloodBurst(const FVector& Pos, const FVector& Dir, const FVector& BaseVel, float Amount01, float SpeedScale, bool bClots)
{
	const int32 Level = UVDSInjurySubsystem::GoreLevel();
	AVDSCrashFXActor* Actor = Level > 0 ? GetOrCreateFXActor() : nullptr;
	if (!Actor) return;
	EnsureBloodLoaded();

	const float Amount = FMath::Clamp(Amount01, 0.0f, 1.0f);
	const float Count = Level >= 2 ? FMath::Lerp(12.0f, 60.0f, Amount) : FMath::Lerp(6.0f, 24.0f, Amount);
	const int32 Spawned = VDS::ThinnedCount(FMath::RoundToInt32(Count), ShareAt(Pos) * GetVDSFXScale());
	if (Spawned <= 0) return;
	const FVector Along = (Dir.GetSafeNormal() + FVector(0.0f, 0.0f, 0.4f)).GetSafeNormal();
	FHitResult Ground;
	const float GroundZ = Actor->FindGround(Pos, FVector::UpVector, Ground, true) ? static_cast<float>(Ground.ImpactPoint.Z) : 0.0f;
	for (int32 i = 0; i < Spawned; ++i)
	{
		const FVector Out = FMath::VRandCone(Along, FMath::DegreesToRadians(50.0f));
		const FVector Vel = BaseVel * FMath::FRandRange(0.4f, 0.9f) + Out * (FMath::FRandRange(150.0f, 600.0f) * SpeedScale);
		Actor->AddBloodDrop(Pos + FMath::VRand() * 8.0f, Vel, FMath::FRandRange(0.6f, 1.6f), GroundZ);
	}
	// A few clots, which mark the road where it can be seen from the car.
	const float ClotCount = !bClots ? 0.0f : FMath::Lerp(1.0f, Level >= 2 ? 9.0f : 3.0f, Amount);
	const int32 Clots = VDS::ThinnedCount(FMath::RoundToInt32(ClotCount), ShareAt(Pos) * GetVDSFXScale());
	for (int32 i = 0; i < Clots; ++i)
	{
		const FVector Out = FMath::VRandCone(Along, FMath::DegreesToRadians(40.0f));
		const FVector Vel = BaseVel * FMath::FRandRange(0.3f, 0.8f) + Out * (FMath::FRandRange(120.0f, 400.0f) * SpeedScale);
		Actor->AddBloodDrop(Pos, Vel, FMath::FRandRange(VDSBloodClotCm, 3.4f), GroundZ);
	}
	const int32 Puffs = FMath::RandRange(2, 4);
	for (int32 i = 0; i < Puffs; ++i)
	{
		SpawnSmokePuff(Pos + FMath::VRand() * 15.0f, Along * (120.0f * SpeedScale) + BaseVel * 0.2f, VDSBloodMistColour, 12.0f, 70.0f, 0.45f);
	}
}

void UVDSCrashFXSubsystem::SpawnBloodDrip(const FVector& Pos, const FVector& Vel, float GroundZ)
{
	if (!UVDSInjurySubsystem::IsGoreEnabled()) return;
	if (AVDSCrashFXActor* Actor = GetOrCreateFXActor())
	{
		Actor->AddBloodDrop(Pos, Vel, FMath::FRandRange(0.6f, 1.4f), GroundZ);
	}
}

void UVDSCrashFXSubsystem::GetBloodCounts(int32& OutDrops, int32& OutMarks) const
{
	OutDrops = FXActor.IsValid() ? FXActor->GetBloodDropCount() : 0;
	OutMarks = FXActor.IsValid() ? FXActor->GetBloodMarkCount() : 0;
}

void UVDSCrashFXSubsystem::AddBloodMark(EVDSBloodMark Kind, const FVector& Start, const FVector& End, float RadiusCm, float Alpha, int32 Cell)
{
	if (!UVDSInjurySubsystem::IsGoreEnabled()) return;
	EnsureBloodLoaded();
	if (AVDSCrashFXActor* Actor = GetOrCreateFXActor())
	{
		Actor->AddBloodMark(Kind, Start, End, RadiusCm, Alpha, Cell);
	}
}

void UVDSCrashFXSubsystem::GetBloodPools(TArray<FVector4>& Out) const
{
	Out.Reset();
	if (FXActor.IsValid())
	{
		FXActor->GetBloodPools(Out);
	}
}

void UVDSCrashFXSubsystem::PlayBodyHit(const FVector& WorldPos, float SpeedMps)
{
	const float Volume = FMath::Clamp(0.3f + SpeedMps * 0.05f, 0.3f, 1.0f);
	PlayPicked(PickSound(EVDSSound::BodyHit), WorldPos, Volume, FMath::FRandRange(0.9f, 1.1f), true);
}

void UVDSCrashFXSubsystem::ClearBlood()
{
	if (FXActor.IsValid())
	{
		FXActor->ClearBlood();
	}
}

void UVDSCrashFXSubsystem::SpawnFirePuff(const FVector& WorldPos, const FVector& InitialVel, float StartSizeCm, float EndSizeCm, float Lifetime)
{
	if (AVDSCrashFXActor* Actor = GetOrCreateFXActor())
	{
		if (Actor->HasRoomForFlame(WorldPos))
		{
			Actor->AddFire(WorldPos, InitialVel, StartSizeCm, EndSizeCm, Lifetime);
		}
	}
}

bool UVDSCrashFXSubsystem::IsPointOnFluidPuddle(const FVector& WorldPos) const
{
	return FXActor.IsValid() && FXActor->IsPointOnPuddle(WorldPos);
}

void UVDSCrashFXSubsystem::PlayTyreBlowoutSound(const FVector& WorldPos)
{
	PlayPicked(PickSound(EVDSSound::TyreBlowout), WorldPos, 1.05f, FMath::FRandRange(0.92f, 1.12f), false);
}

void UVDSCrashFXSubsystem::RaiseDrawnImpact(const FVector& WorldPos, float ImpactDeltaVMps)
{
	if (FXActor.IsValid() && FXActor->DrawnFX)
	{
		FXActor->DrawnFX->RaiseImpact(WorldPos, ImpactDeltaVMps);
	}
}

void UVDSCrashFXSubsystem::PlayCrashSound(const FVector& WorldPos, float ImpactDeltaVMps, bool bScenery)
{
	UWorld* World = GetWorld();
	if (!World) return;
	EnsureAudioLoaded();

	const VDS::CrashMix Mix = VDS::PlanHeardCrash(ImpactDeltaVMps, DistanceToListener(WorldPos), GetSound(EVDSSound::CrashRumble) != nullptr);
	// The first layer is the body of the crash, which stands for the whole of it.
	const float Loudness = VDS::VoiceBudget::LoudnessAt(Mix.Layers[0].Volume, DistanceToListener(WorldPos));
	if (!CrashBudget.Accept(World->GetRealTimeSeconds(), Loudness))
	{
		return;
	}
	if (AVDSCrashFXActor* Actor = GetOrCreateFXActor())
	{
		Actor->DrawnFX->AddImpact(WorldPos, ImpactDeltaVMps);
	}

	for (int32 i = 0; i < Mix.Count; ++i)
	{
		const VDS::CrashLayer& Layer = Mix.Layers[i];
		EVDSSound Kind = EVDSSound::CrashLight;
		bool bSmall = false;
		switch (Layer.Kind)
		{
		case VDS::CrashLayerKind::Body:
			Kind = Mix.Tier == VDS::CrashTier::Heavy ? EVDSSound::CrashHeavy
				: (Mix.Tier == VDS::CrashTier::Medium ? EVDSSound::CrashMedium : EVDSSound::CrashLight);
			// A barrier or wall gives a duller knock than another car's body.
			if (bScenery && GetSound(EVDSSound::ScenicHit))
			{
				Kind = EVDSSound::ScenicHit;
			}
			break;
		case VDS::CrashLayerKind::Crunch:     Kind = EVDSSound::Crunch; break;
		case VDS::CrashLayerKind::DebrisTail: Kind = EVDSSound::DebrisTail; bSmall = true; break;
		case VDS::CrashLayerKind::LowBoom:    Kind = EVDSSound::LowBoom; break;
		case VDS::CrashLayerKind::Rumble:     Kind = EVDSSound::CrashRumble; break;
		}
		PlayLater(PickSound(Kind), WorldPos, Layer.Volume, FMath::FRandRange(0.94f, 1.06f), bSmall, Layer.DelaySeconds);
	}

	// A groan too far off to hear must not use up the only one there is.
	const float GroanRange = SmallAttenuation
		? static_cast<float>(SmallAttenuation->Attenuation.AttenuationShapeExtents.X) + SmallAttenuation->Attenuation.FalloffDistance
		: 0.0f;
	float GroanDelay = 0.0f;
	if (GetSound(EVDSSound::Groan) && DistanceToListener(WorldPos) < GroanRange
		&& Groans.Accept(World->GetRealTimeSeconds(), Mix.Tier, FMath::FRand(), GroanDelay))
	{
		PlayLater(PickSound(EVDSSound::Groan), WorldPos, 0.45f, FMath::FRandRange(0.92f, 1.08f), true, GroanDelay, true);
	}
}

void UVDSCrashFXSubsystem::PlayGlassShatterSound(const FVector& WorldPos)
{
	UWorld* World = GetWorld();
	if (!World) return;

	// Panes that break together and close together make one sound.
	const double Now = World->GetRealTimeSeconds();
	RecentGlass.RemoveAll([Now](const TPair<double, FVector>& Glass) { return Now - Glass.Key >= 0.09 || Glass.Key > Now; });
	for (const TPair<double, FVector>& Glass : RecentGlass)
	{
		if (FVector::DistSquared(Glass.Value, WorldPos) < FMath::Square(1000.0))
		{
			return;
		}
	}
	RecentGlass.Emplace(Now, WorldPos);

	PlayPicked(PickSound(EVDSSound::GlassBreak), WorldPos, 0.85f, FMath::FRandRange(0.92f, 1.14f), true);
	PlayLater(PickSound(EVDSSound::GlassTinkle), WorldPos, 0.6f, FMath::FRandRange(0.94f, 1.06f), true, FMath::FRandRange(0.15f, 0.35f));
}

void UVDSCrashFXSubsystem::PlayShockwaveSound(const FVector& WorldPos)
{
	PlayPicked(PickSound(EVDSSound::Explosion), WorldPos, 1.2f, FMath::FRandRange(0.92f, 1.06f), false);
	// The drum that blows up calls only this.
	SpawnExplosion(WorldPos, 700.0f);
}

void UVDSCrashFXSubsystem::PlayPartLanding(const FVector& WorldPos, float DeltaVMps, bool bWheel)
{
	const float Volume = FMath::Clamp(0.25f + DeltaVMps * 0.12f, 0.25f, 1.0f);
	PlayPicked(PickSound(bWheel ? EVDSSound::WheelDrop : EVDSSound::PanelDrop), WorldPos, Volume, FMath::FRandRange(0.92f, 1.08f), true);
}

void UVDSCrashFXSubsystem::ReportLoop(const UObject* Owner, EVDSSound Kind, const FVector& Pos, float Volume, float Pitch,
	bool bDoppler, uint32 Shot)
{
	if (AVDSCrashFXActor* Actor = GetOrCreateFXActor())
	{
		Actor->AddLoopReport(Owner, Kind, Pos, Volume, Pitch, bDoppler, Shot);
	}
}

bool UVDSCrashFXSubsystem::TryStartHorn(const FVector& Pos, float DeltaVMps, bool bFront, VDS::HornBlast& Out)
{
	// One too far off to be heard must not use up the only horn.
	if (DistanceToListener(Pos) > 10000.0f)
	{
		return false;
	}
	const UWorld* World = GetWorld();
	return World && Horns.Accept(World->GetTimeSeconds(), DeltaVMps, bFront, FMath::FRand(), FMath::FRand(), FMath::FRand(), Out);
}

bool UVDSCrashFXSubsystem::ClaimMetalTicks(const UObject* Car, const FVector& Pos)
{
	const UWorld* World = GetWorld();
	return World && Car && TickingCars.Claim(World->GetTimeSeconds(), Car->GetUniqueID(), DistanceToListener(Pos));
}

void UVDSCrashFXSubsystem::PlayUICue(EVDSUICue Cue)
{
	UWorld* World = GetWorld();
	if (!World) return;
	EnsureAudioLoaded();
	const int32 Index = static_cast<int32>(Cue);
	if (UICues.IsValidIndex(Index) && UICues[Index])
	{
		// Over 0.64, the default setting squared, so that the cues are as loud as before at that setting.
		const float Volume = VDSInterfaceVolume() / 0.64f;
		if (Volume > 0.0f) UGameplayStatics::PlaySound2D(World, UICues[Index], Volume);
	}
}

void UVDSCrashFXSubsystem::ClearAllFX()
{
	++SoundGeneration;
	PendingSounds.Reset();
	CrashBudget.Reset();
	Groans.Reset();
	Horns.Reset();
	TickingCars.Reset();
	RecentGlass.Reset();
	TrafficSmokeStart = 0.0;
	TrafficSmokePuffs = 0;
	if (FXActor.IsValid())
	{
		FXActor->ClearAll();
	}
}
