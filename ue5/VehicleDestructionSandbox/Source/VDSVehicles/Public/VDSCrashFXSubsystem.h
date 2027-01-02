#pragma once

#include "CoreMinimal.h"
#include "Core/CrashFeedback.h"
#include "GameFramework/Actor.h"
#include "Subsystems/WorldSubsystem.h"
#include "VDSCrashFXSubsystem.generated.h"

struct FHitResult;
class UAudioComponent;
class UMaterialInterface;
class UPointLightComponent;
class UPostProcessComponent;
class UProceduralMeshComponent;
class UVDSDrawnFX;
class USoundAttenuation;
class USoundBase;
class USoundConcurrency;
class USoundEffectSubmixPreset;

/** The sounds of the game. Each is a bank of numbered variants, /Game/Audio/SFX_<Name>_01 and up. */
enum class EVDSSound : uint8
{
	CrashLight,
	CrashMedium,
	CrashHeavy,
	Crunch,
	DebrisTail,
	LowBoom,
	GlassBreak,
	GlassTinkle,
	PanelDrop,
	WheelDrop,
	TyreBlowout,
	Explosion,
	TyreScreech,
	MetalScrape,
	FireLoop,
	EngineIdle,
	EngineLow,
	EngineHigh,
	TruckIdle,
	TruckHigh,
	RoadNoise,
	ScenicHit,
	Groan,
	WindLoop,
	CrashRumble,
	SteamHiss,
	HotMetal,
	HornStuck,
	BodyHit,
	Count
};

/** What a mark of blood on the road is, which picks its shape from the blood sheet. */
/** On the colliders under the footways, which are wider than what is drawn. */
inline const TCHAR* const VDSFootwayTag = TEXT("VDSFootway");

enum class EVDSBloodMark : uint8
{
	/** Round, and grows. */
	Pool,
	Splat,
	/** Longer the way it was thrown, from Start towards End. */
	Thrown,
	/** From Start to End. */
	Smear,
	/** A smear left by a wheel. */
	TyrePrint,
};

/** Interface sounds, /Game/Audio/UI_<Name>. */
enum class EVDSUICue : uint8
{
	CountdownTick,
	BlastReady,
	TargetHit,
	ResultNone,
	ResultBronze,
	ResultSilver,
	ResultGold,
	ResultPlatinum,
	MenuMove,
	MenuSelect,
	MenuBack,
	/** Plays often, so it is quiet. */
	ScoreTick,
	MedalLand,
	AimWon,
	Count
};

USTRUCT()
struct FVDSSoundBank
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<TObjectPtr<USoundBase>> Sounds;

	int32 LastPick = INDEX_NONE;
};

/**
 * Lightweight world actor owned by UVDSCrashFXSubsystem that renders pooled
 * velocity-stretched sparks, camera-facing smoke/steam/tyre-smoke puffs, small
 * fragments, fire and persistent ground marks, one ProceduralMeshComponent section each.
 * It also plays the loops of traffic and lights flashes and fires.
 * Zero Niagara/external plugin dependency; fast on SM5 (-dx11), SM6, and WebGPU.
 */
UCLASS()
class VDSVEHICLES_API AVDSCrashFXActor : public AActor
{
	GENERATED_BODY()

public:
	AVDSCrashFXActor();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UProceduralMeshComponent> SparksMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UProceduralMeshComponent> SmokeMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UProceduralMeshComponent> SkidMesh;

	/** Scorch marks left by explosions and burning cars. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UProceduralMeshComponent> ScorchMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UProceduralMeshComponent> PuddleMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UProceduralMeshComponent> FireMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UProceduralMeshComponent> BloodMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UProceduralMeshComponent> BitsMesh;

	/** Fragments that have come to rest, in blocks that are rebuilt only when they change. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TArray<TObjectPtr<UProceduralMeshComponent>> LitterMeshes;

	/** The sheet explosion, drawn apart from the flames. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UProceduralMeshComponent> BlastMesh;

	/** Marker, spray paint or chalk in place of the realistic effects: see vds.CrashStyle. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UVDSDrawnFX> DrawnFX;

	/** Changes only how fast exposure adapts, so that flashes darken the picture less. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TObjectPtr<UPostProcessComponent> ExposureSpeeds;

	/** Two for flashes, then one for the nearest fire. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "VDS|FX")
	TArray<TObjectPtr<UPointLightComponent>> Lights;

	/** Blood on the ground under Start. Kept apart from puddles so cars do not skid on it. Cell -1 picks one. */
	void AddBloodMark(EVDSBloodMark Kind, const FVector& Start, const FVector& End, float RadiusCm, float Alpha = 1.0f, int32 Cell = -1);
	/** A drop in the air. Left out when there are enough, so that it never pushes anything else out. */
	void AddBloodDrop(const FVector& Pos, const FVector& Vel, float SizeCm, float GroundZ);
	/** Drops, marks and mist. */
	void ClearBlood();
	/** The middles of the pools that a tyre picks blood up from, each with its radius in W. */
	void GetBloodPools(TArray<FVector4>& Out) const;
	int32 GetBloodDropCount() const { return BloodDrops.Num(); }
	int32 GetBloodMarkCount() const { return BloodMarks.Num() + TyrePrints.Num(); }
	/** Draws the materials unseen again, as one has been loaded since. */
	void RestartWarmup();

	void AddSpark(const FVector& Pos, const FVector& Vel, const FLinearColor& Color, float Lifetime, float GroundZ = 0.0f);
	void AddBit(const FVector& Pos, const FVector& Vel, const FLinearColor& Color, float SizeCm, float GroundZ);
	/** A ball of flame that slows as it spreads. */
	void AddFireball(const FVector& Pos, const FVector& Vel, float StartSizeCm, float EndSizeCm, float Lifetime);
	/** The billboards of one explosion. False if the explosion sheet is not installed. */
	bool AddBlast(const FVector& Pos, float RadiusCm, double GroundZ);
	/** False once a fire burning here already has all the flames it may. */
	bool HasRoomForFlame(const FVector& Pos) const;
	void Flash(const FVector& Pos, float Scale, float Seconds = 0.12f);
	/** The height of the road or other scenery below a point struck, whose surface faces Normal. */
	float TraceGroundZ(const FVector& Pos, const FVector& Normal) const;
	/** The same, saying whether anything was found. */
	bool FindGroundZ(const FVector& Pos, const FVector& Normal, float& OutZ) const;
	/** A scorch mark on ground already found. Returns its number, or 0 if none was added. */
	uint32 AddScorch(const FVector& Point, const FVector& Normal, float HalfCm);
	/** Widens a mark. False once it is gone. */
	bool GrowScorch(uint32 Id, float HalfCm);
	/** What stays after an explosion: a column of smoke, and on the ground a scorch mark and small fires. */
	void AddAftermath(const FVector& Centre, float RadiusCm, bool bOnGround);
	/** The static scenery below a point whose surface faces Normal. */
	bool FindGround(const FVector& Pos, const FVector& Normal, FHitResult& OutHit, bool bBlood = false) const;
	/** Whether the ground goes on for 60 cm to every side, so that a mark there would not hang over an edge. */
	bool IsOpenGround(const FHitResult& Ground, bool bBlood = false, double ReachCm = 60.0) const;
	/** The ground below a burst and at four points round it. Returns how many were filled in, 1 or 5. */
	int32 TraceBurstGround(const FVector& Pos, const FVector& Normal, FVector (&OutPoints)[5], bool bSides);
	void AddLoopReport(const UObject* Source, EVDSSound Kind, const FVector& Pos, float Volume, float Pitch, bool bDoppler, uint32 Shot);
	/** Traffic may add smoke only while no more than a third of the puffs are in use. */
	bool HasRoomForTrafficSmoke() const;
	void AddSmoke(const FVector& Pos, const FVector& Vel, const FLinearColor& Tint, float StartSizeCm, float EndSizeCm, float Lifetime, float Share = 1.0f);
	void AddSkid(const FVector& StartWorld, const FVector& EndWorld, float WidthCm, float Alpha);
	void AddFluidPuddle(const FVector& WorldPos, const FLinearColor& Tint, float MaxRadiusCm);
	/** False if this puff was left out to save effects cost. */
	bool AddFire(const FVector& Pos, const FVector& Vel, float StartSizeCm, float EndSizeCm, float Lifetime);
	bool IsPointOnPuddle(const FVector& WorldPos) const;
	void ClearAll();

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

private:
	struct FSparkParticle
	{
		FVector Pos = FVector::ZeroVector;
		FVector Vel = FVector::ZeroVector;
		FLinearColor Color = FLinearColor(1.0f, 0.72f, 0.18f, 1.0f);
		float Age = 0.0f;
		float Lifetime = 0.4f;
		float GroundZ = 0.0f;
	};

	struct FSmokeParticle
	{
		FVector Pos = FVector::ZeroVector;
		FVector Vel = FVector::ZeroVector;
		FLinearColor Tint = FLinearColor(0.8f, 0.8f, 0.8f, 0.6f);
		float StartSizeCm = 35.0f;
		float EndSizeCm = 180.0f;
		float Age = 0.0f;
		float Lifetime = 1.6f;
		float Rotation = 0.0f;
		int32 StartFrame = 0;
		bool bMirror = false;
	};

	struct FSkidSegment
	{
		FVector Start = FVector::ZeroVector;
		FVector End = FVector::ZeroVector;
		FVector StartSide = FVector::ZeroVector;
		FVector EndSide = FVector::ZeroVector;
		float StartV = 0.0f; // metres along the strip
		float EndV = 0.0f;
		float Alpha = 0.75f;
	};

	struct FFluidPuddle
	{
		FVector Center = FVector::ZeroVector;
		FVector Normal = FVector::UpVector;
		FLinearColor Tint = FLinearColor(0.015f, 0.015f, 0.02f, 0.88f);
		float CurrentRadiusCm = 28.0f;
		float MaxRadiusCm = 145.0f;
		/** Its own turn and cell of the smoke sheet, which ragged its edge. */
		float Yaw = 0.0f; // radians
		int32 Frame = 0;
		bool bMirror = false;
	};

	struct FBloodMark
	{
		FVector Center = FVector::ZeroVector;
		FVector Normal = FVector::UpVector;
		/** In the ground's plane. */
		FVector Along = FVector::ForwardVector;
		float HalfLengthExtraCm = 0.0f;
		float CurrentRadiusCm = 6.0f;
		float MaxRadiusCm = 20.0f;
		float Alpha = 1.0f;
		int32 Cell = 0;
		EVDSBloodMark Kind = EVDSBloodMark::Splat;
		bool bMirror = false;
	};

	struct FFireParticle
	{
		FVector Pos = FVector::ZeroVector;
		FVector Vel = FVector::ZeroVector;
		float StartSizeCm = 34.0f;
		float EndSizeCm = 95.0f;
		float Age = 0.0f;
		float Lifetime = 0.55f;
		float Drag = 0.0f;
		float Rotation = 0.0f;
		int32 StartFrame = 0;
		bool bMirror = false;
		/** From a small fire on the road, which gets no light and does not count against a burning car. */
		bool bPatch = false;
	};

	struct FScorchMark
	{
		FVector Center = FVector::ZeroVector;
		FVector Normal = FVector::UpVector;
		float HalfCm = 40.0f;
		float Yaw = 0.0f; // radians
		float Age = 0.0f; // counts only while it fades in
		int32 Frame = 0;
		bool bMirror = false;
		uint32 Id = 0;
	};

	/** A small fire left burning on the road. */
	struct FBurnPatch
	{
		FVector Pos = FVector::ZeroVector;
		float Age = 0.0f;
		float Lifetime = 5.0f;
		float NextFlame = 0.0f;
	};

	/** The smoke that goes on rising where something exploded. */
	struct FSmokeColumn
	{
		FVector Pos = FVector::ZeroVector;
		float Age = 0.0f;
		float NextPuff = 0.0f;
	};

	/** One billboard of an explosion, playing the sheet once. */
	struct FBlastParticle
	{
		FVector Origin = FVector::ZeroVector;
		/** Which way it is thrown. Zero for the middle one. */
		FVector Dir = FVector::ZeroVector;
		float RadiusCm = 700.0f;
		/** The height of the ground under it, where the material hides it. */
		double GroundZ = 0.0;
		float SizeScale = 1.0f;
		float Age = 0.0f;
		float Lifetime = 1.5f;
		float Roll = 0.0f;
		bool bMirror = false;
	};

	struct FBitParticle
	{
		FVector Pos = FVector::ZeroVector;
		FVector Vel = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
		FRotator Spin = FRotator::ZeroRotator; // degrees a second
		FLinearColor Color = FLinearColor::White;
		float SizeCm = 2.0f;
		float GroundZ = 0.0f;
		float Age = 0.0f;
		/** Since it came to rest. */
		float RestAge = 0.0f;
		int32 Bounces = 0;
		bool bResting = false;
		bool bGlass = false;
		/** Glass that catches the light as it tumbles. */
		bool bGlint = false;
		/** A drop of blood, which is drawn along its flight and does not bounce. */
		bool bBlood = false;
	};

	struct FLoopReport
	{
		TWeakObjectPtr<const UObject> Owner;
		EVDSSound Kind = EVDSSound::TyreScreech;
		FVector Pos = FVector::ZeroVector;
		float Volume = 0.0f;
		float Pitch = 1.0f;
		float Loudness = 0.0f;
		/** False for the player's own car, which gets no Doppler shift. */
		bool bDoppler = true;
		/** 0 for a loop. Otherwise a one-off sound, played once for each new number. */
		uint32 Shot = 0;
	};

	struct FLoopVoice
	{
		TWeakObjectPtr<const UObject> Owner;
		EVDSSound Kind = EVDSSound::TyreScreech;
		float Volume = 0.0f;
		/** Volume lost a second while fading out. */
		float FadeRate = 0.0f;
		bool bInUse = false;
		/** Still chosen at the last update, not fading out. */
		bool bKept = false;
		/** The last one-off sound this voice played. */
		uint32 Shot = 0;
		VDS::DopplerTrack Doppler;
	};

	void ApplyMaterials();
	void RebuildSparksMesh();
	void RebuildSmokeMesh();
	void RebuildSkidsMesh();
	void RebuildScorchMesh();
	/** Fades marks in and feeds the small fires and smoke columns. */
	void UpdateAftermath(float Dt);
	void RebuildPuddlesMesh();
	void RebuildFireMesh();
	void RebuildBloodMesh();
	/** Flies the drops of blood, and leaves a mark where some of them land. */
	void UpdateBloodDrops(float Dt);
	void RebuildBitsMesh();
	/** Moves what has lain still for half a second to the litter, four times a second at most. */
	void SettleLitter(float Dt);
	/** Moves resting fragments, as far as this frame's traces go, and rebuilds the blocks they join. */
	void MoveRestingToLitter(float MinRestSeconds);
	void RebuildLitterBlock(int32 Block);
	void RebuildBlastMesh();
	/** Hands the smoke, flames and sparks to the drawn effects, which draw them if the player chose that. */
	void DrawDrawnEffects(float DeltaSeconds);
	/** Overrides the exposure speeds around flashes and explosions only. */
	void HoldExposure(float DeltaSeconds);
	void UpdateLights(float DeltaSeconds);
	void UpdateLoopVoices(float RealDeltaSeconds, float GameDeltaSeconds);
	void UpdateSoundSpeed();
	void StopLoopVoices();
	/**
	 * Draws every material a crash can bring in, unseen, for the first frames: a pipeline state made at first
	 * use would otherwise freeze the first crash.
	 */
	void UpdateWarmup();

	static constexpr int32 MaxBloodMarks = 256;
	static constexpr int32 MaxTyrePrints = 96;
	static constexpr int32 MaxBloodDrops = 220;
	/** Traces a frame for the ground under new marks. */
	static constexpr int32 MaxBloodTraces = 8;

	static constexpr int32 MaxSparks = 600;
	static constexpr int32 MaxSmoke = 200;
	static constexpr int32 MaxSkids = 500;
	static constexpr int32 MaxScorches = 24;
	static constexpr int32 MaxBurnPatches = 12;
	static constexpr int32 MaxSmokeColumns = 3;
	static constexpr int32 MaxPuddles = 180;
	static constexpr int32 MaxFire = 160;
	static constexpr int32 MaxBits = 700;
	static constexpr int32 LitterBlocks = 8;
	static constexpr int32 LitterBlockPieces = 256;
	static constexpr int32 LitterTracesPerFrame = 32;
	static constexpr int32 MaxBlasts = 42;
	static constexpr int32 BlastsPerExplosion = 7;
	static constexpr int32 MaxFlamesAFire = 18;
	static constexpr int32 MaxLoopVoices = 8;
	static constexpr int32 FlashLights = 3;

	TArray<FSparkParticle> Sparks;
	TArray<FSmokeParticle> Smoke;
	TArray<FSkidSegment> Skids;
	TArray<FScorchMark> Scorches;
	TArray<FBurnPatch> BurnPatches;
	TArray<FSmokeColumn> SmokeColumns;
	int32 ScorchWriteIndex = 0;
	int32 ScorchQuads = 0;
	/** Never reset, so that a number from before ClearAll matches nothing. */
	uint32 LastScorchId = 0;
	bool bScorchDirty = false;
	bool bScorchFading = false;
	TArray<FFluidPuddle> Puddles;
	TArray<FFireParticle> Fire;
	TArray<FBloodMark> BloodMarks;
	TArray<FBloodMark> TyrePrints;
	int32 TyrePrintWriteIndex = 0;
	/** Apart from Bits, so that blood is never in the litter and never takes a fragment's place. */
	TArray<FBitParticle> BloodDrops;
	uint64 BloodTraceFrame = 0;
	int32 BloodTraces = 0;
	int32 BloodLandings = 0;
	TArray<FBitParticle> Bits;
	TArray<FBitParticle> Litter[LitterBlocks];
	int32 LitterQuads[LitterBlocks] = {};
	/** The block being filled. The next one round is the oldest. */
	int32 LitterBlock = 0;
	float LitterAccum = 0.0f;
	int32 LitterTracesLeft = LitterTracesPerFrame;
	/** The frame those belong to. */
	uint64 LitterTraceFrame = 0;
	TArray<FBlastParticle> Blasts;
	// Kept between frames, so that sorting far to near allocates nothing.
	TArray<int32> SortOrder;
	TArray<double> SortDistanceSq;
	/** Which flames are sorted in with the smoke. */
	TArray<int32> FlameIndices;
	TArray<FLoopReport> LoopReports;
	FLoopVoice Voices[MaxLoopVoices];
	float FlashLeft[FlashLights] = {};
	float FlashScale[FlashLights] = {};
	float FlashSeconds[FlashLights] = {};
	double LastRealSeconds = 0.0;
	float LastDilation = 1.0f;
	// Quads that each pooled mesh section was created with.
	int32 SparkQuads = 0;
	int32 SmokeQuads = 0;
	int32 FireQuads = 0;
	int32 BitQuads = 0;
	int32 BlastQuads = 0;
	int32 SkidQuads = 0;
	int32 PuddleQuads = 0;
	int32 BloodQuads = 0;
	int32 LastSkidIndex = INDEX_NONE;
	bool bBitsDirty = false;
	/** Lowers the automatic effects factor while frames are slow. */
	VDS::FxGovernor Governor;
	uint64 BurstTraceFrame = 0;
	int32 BurstTraces = 0;
	bool bSmokeFlipbook = false;
	bool bFireFlipbook = false;
	/** Flames are drawn in the smoke mesh, by the combined material. */
	bool bSmokeWithFlames = false;
	bool bBlastFlipbook = false;
	bool bBitsGlint = false;
	bool bSparkStreak = false;
	/** Seconds for which either exposure speed is still overridden. */
	float ExposureLeft = 0.0f;
	int32 BloodWriteIndex = 0;
	bool bBloodDirty = false;
	int32 SkidWriteIndex = 0;
	int32 PuddleWriteIndex = 0;
	bool bSkidsDirty = false;
	bool bPuddlesDirty = false;
	float GroundFXAccum = 0.0f;
	bool bMaterialsApplied = false;
	/** Made once at the start and destroyed when each material has been drawn: see UpdateWarmup. */
	UPROPERTY()
	TObjectPtr<UProceduralMeshComponent> WarmupMesh;

	/** The smoke flipbook of its own, where the combined material has taken its place. */
	UPROPERTY()
	TObjectPtr<UMaterialInterface> SmokeApartMat;

	double WarmupLastSeconds = 0.0;
	double WarmupLongestSeconds = 0.0;
	int32 WarmupFrames = 0;
	bool bWarmedUp = false;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> SparkMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> SmokeMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> SkidMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> ScorchMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> PuddleMat;

	/** Oil and coolant. PuddleMat, which blood keeps, while it has not been imported. */
	UPROPERTY()
	TObjectPtr<UMaterialInterface> WetMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> FireMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> BitsMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> BlastMat;

	UPROPERTY()
	TArray<TObjectPtr<UAudioComponent>> LoopComps;
};

/**
 * World subsystem coordinating pooled crash sparks, smoke/steam/tyre smoke,
 * persistent asphalt skid marks, and throttled 3D crash audio.
 */
UCLASS()
class VDSVEHICLES_API UVDSCrashFXSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** The colour of broken glass. Fragments of exactly this colour glint. */
	static const FLinearColor GlassColour;

	/** The first static scenery from Start to End that cars run on. The boxes that only people walk on don't count. */
	static bool TraceScenery(const UWorld& World, const FVector& Start, const FVector& End, FHitResult& OutHit);
	/** As TraceScenery, and also what only people stand on: footways and bridge decks, where they are drawn. */
	bool TraceBlood(const FVector& Start, const FVector& End, FHitResult& OutHit) const;
	/** Where the near footway is not drawn, for a side or slip road. Equal ends for none. */
	void SetFootwayGap(double MinX, double MaxX) { FootwayGapMinX = MinX; FootwayGapMaxX = MaxX; }

	UFUNCTION(BlueprintCallable, Category = "VDS|FX")
	void SpawnSparkBurst(
		const FVector& WorldPos,
		const FVector& ImpactNormal,
		const FVector& BaseVel,
		int32 Count = 24,
		float SpeedScale = 1.0f);

	/** Sparks where two things rub: Slide is how the first moves over the other, and OtherVel how that one moves. */
	void SpawnRubSparks(const FVector& WorldPos, const FVector& ImpactNormal, const FVector& Slide, const FVector& OtherVel, int32 Count);

	UFUNCTION(BlueprintCallable, Category = "VDS|FX")
	void SpawnSmokePuff(
		const FVector& WorldPos,
		const FVector& InitialVel,
		const FLinearColor& Tint,
		float StartSizeCm = 38.0f,
		float EndSizeCm = 175.0f,
		float Lifetime = 1.4f);

	/** A scorch mark on static ground no more than 2 m below. Returns its number, or 0 if none was made. */
	uint32 SpawnScorch(const FVector& Above, float HalfCm);
	/** Widens a mark. False once it is gone. */
	bool GrowScorch(uint32 Id, float HalfCm);

	/** A puff from a sliding traffic car. All traffic shares 4 every 0.12 s, and none while smoke is plentiful. */
	void SpawnTrafficSmoke(const FVector& WorldPos);

	UFUNCTION(BlueprintCallable, Category = "VDS|FX")
	void AddSkidSegment(
		const FVector& StartWorld,
		const FVector& EndWorld,
		float WidthCm = 26.0f,
		float Alpha = 0.78f);

	UFUNCTION(BlueprintCallable, Category = "VDS|FX")
	void SpawnFluidPuddle(
		const FVector& WorldPos,
		const FLinearColor& Tint,
		float MaxRadiusCm = 145.0f);

	UFUNCTION(BlueprintCallable, Category = "VDS|FX")
	void SpawnFirePuff(
		const FVector& WorldPos,
		const FVector& InitialVel,
		float StartSizeCm = 34.0f,
		float EndSizeCm = 95.0f,
		float Lifetime = 0.55f);

	UFUNCTION(BlueprintPure, Category = "VDS|FX")
	bool IsPointOnFluidPuddle(const FVector& WorldPos) const;

	/** Shows a harder contact in the drawn burst that is already up, as the sound and effect limits leave most out. */
	void RaiseDrawnImpact(const FVector& WorldPos, float ImpactDeltaVMps);

	UFUNCTION(BlueprintCallable, Category = "VDS|Audio")
	void PlayCrashSound(const FVector& WorldPos, float ImpactDeltaVMps, bool bScenery = false);

	UFUNCTION(BlueprintCallable, Category = "VDS|Audio")
	void PlayGlassShatterSound(const FVector& WorldPos);

	UFUNCTION(BlueprintCallable, Category = "VDS|Audio")
	void PlayShockwaveSound(const FVector& WorldPos);

	UFUNCTION(BlueprintCallable, Category = "VDS|Audio")
	void PlayTyreBlowoutSound(const FVector& WorldPos);

	/** A loose panel or wheel hitting something. */
	void PlayPartLanding(const FVector& WorldPos, float DeltaVMps, bool bWheel);

	/**
	 * A noise played on a lent voice. Call it every tick while it lasts. bDoppler is false for the player's own car.
	 * A Shot other than 0 marks a one-off sound, which starts once for each new number.
	 */
	void ReportLoop(const UObject* Owner, EVDSSound Kind, const FVector& Pos, float Volume, float Pitch,
		bool bDoppler = true, uint32 Shot = 0);

	/** How far this is from the camera, 0 if there is none. */
	float DistanceToListener(const FVector& WorldPos) const;

	/** Whether this blow leaves a car's horn stuck: see VDS::HornRule. */
	bool TryStartHorn(const FVector& Pos, float DeltaVMps, bool bFront, VDS::HornBlast& Out);

	/** Whether this car, not the player's, is one of the two nearest the camera with cooling metal. */
	bool ClaimMetalTicks(const UObject* Car, const FVector& Pos);

	void PlayUICue(EVDSUICue Cue);

	/** Small flat fragments that fly, bounce and lie on the ground for a while. */
	void SpawnBits(const FVector& Pos, const FVector& BaseVel, const FVector& Normal, int32 Count, const FLinearColor& Colour,
		float SizeMin, float SizeMax, float SpreadCmS, float ClumpShare = 0.0f);

	/** Sparks where metal meets the ground: OnGround is on it, and they go along with the car. Nothing is traced. */
	void SpawnScrapeSparks(const FVector& OnGround, const FVector& Normal, const FVector& CarVel, int32 Count);

	/** The fragments of a broken window: small ones, and a few larger clumps that fly further. */
	void SpawnGlassBurst(const FVector& Pos, const FVector& BaseVel, int32 Count);

	/** A short light where something struck or blew up. */
	void FlashAt(const FVector& WorldPos, float Scale = 1.0f);

	/** Fireball, dust, sparks, fragments, light and camera shake. The sound is PlayShockwaveSound. */
	void SpawnExplosion(const FVector& Pos, float RadiusCm);

	/** Plays delayed crash layers that are due. The effects actor calls this every tick, which stops while paused. */
	void UpdatePendingSounds();

	/** The first variant of a bank, for loops. Null if none is installed. */
	USoundBase* GetSound(EVDSSound Kind) const;
	/** One of the variants of a bank, never the same twice running. Null if none is installed. */
	USoundBase* PickSound(EVDSSound Kind);
	USoundAttenuation* GetLoopAttenuation() const { return LoopAttenuation; }

	/** Drops thrown along Dir from a wound, and a red mist. Amount01 is how bad. */
	void SpawnBloodBurst(const FVector& Pos, const FVector& Dir, const FVector& BaseVel, float Amount01, float SpeedScale = 1.0f, bool bClots = true);
	/** One drop falling from something bleeding. */
	void SpawnBloodDrip(const FVector& Pos, const FVector& Vel, float GroundZ);
	void AddBloodMark(EVDSBloodMark Kind, const FVector& Start, const FVector& End, float RadiusCm, float Alpha = 1.0f, int32 Cell = -1);
	void ClearBlood();
	/** Drops in the air and marks on the ground, for the gore test. */
	void GetBloodCounts(int32& OutDrops, int32& OutMarks) const;
	void GetBloodPools(TArray<FVector4>& Out) const;

	/** Loads the blood materials, the first time gore is on. Off never loads them. */
	void EnsureBloodLoaded();
	UMaterialInterface* GetBloodMarkMaterial() const { return BloodMarkMat; }
	/** The decal for blood on cars, walls and people. Null if none is installed. */
	UMaterialInterface* GetBloodStainMaterial() { EnsureBloodLoaded(); return BloodStainMat; }
	UMaterialInterface* GetLoadedBloodStainMaterial() const { return BloodStainMat; }
	/** VDS.FXScale, held to its range. */
	static float EffectsScale();
	/** VDS.FXTest or VDS.GoreTest is under way. */
	static bool IsTestRunning();

	/** A body struck, by a car or by what it lands on. */
	void PlayBodyHit(const FVector& WorldPos, float SpeedMps);

	UFUNCTION(BlueprintCallable, Category = "VDS|FX")
	void ClearAllFX();

	UFUNCTION(BlueprintCallable, Category = "VDS|FX")
	void PreloadAssets();

	UMaterialInterface* GetCrackedGlassMaterial() const { return CrackedGlassMat; }
	UMaterialInterface* GetAlloyMaterial() const { return AlloyMat; }
	UMaterialInterface* GetRubberMaterial() const { return RubberMat; }
	UMaterialInterface* GetVertexColorMaterial() const { return VertexColorPBRMat; }
	USoundBase* GetEngineLoopSound() const { return GetSound(EVDSSound::EngineLow); }
	USoundBase* GetTyreScreechSound() const { return GetSound(EVDSSound::TyreScreech); }
	USoundBase* GetMetalScrapeSound() const { return GetSound(EVDSSound::MetalScrape); }
	USoundBase* GetFireLoopSound() const { return GetSound(EVDSSound::FireLoop); }

protected:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

private:
	AVDSCrashFXActor* GetOrCreateFXActor();
	void EnsureAudioLoaded();

	UPROPERTY()
	TWeakObjectPtr<AVDSCrashFXActor> FXActor;

	void LoadSoundBanks();
	void CreateSoundSettings();
	/** Holds the whole mix below full scale, above which the engine cuts it off flat. */
	void AddLimiter(const UWorld& World);
	void PlayPicked(USoundBase* Sound, const FVector& WorldPos, float Volume, float Pitch, bool bSmall, bool bGroan = false);
	void PlayLater(USoundBase* Sound, const FVector& WorldPos, float Volume, float Pitch, bool bSmall, float DelaySeconds, bool bGroan = false);
	/** The camera, looked up once a frame. False if there is none. */
	bool GetView(FVector& OutLocation, FVector& OutForward) const;
	/** The share of a burst or puff to make here: see VDS::EffectShare. */
	float ShareAt(const FVector& WorldPos) const;
	double FootwayGapMinX = 0.0;
	double FootwayGapMaxX = 0.0;
	/** The sparks of one burst, already thinned to Spawned, over ground at this height. */
	void EmitSparks(AVDSCrashFXActor& Actor, const FVector& WorldPos, const FVector& Norm, const FVector& BaseVel, int32 Count,
		int32 Spawned, float SpeedScale, float GroundZ, const FVector& OtherVel = FVector::ZeroVector);

	mutable FVector ViewLocation = FVector::ZeroVector;
	mutable FVector ViewForward = FVector::ForwardVector;
	mutable uint64 ViewFrame = MAX_uint64;
	mutable bool bViewFound = false;
	/** Set while an explosion is made, which is never thinned by distance. */
	bool bFullEffects = false;

	/** When the present 0.12 s of traffic smoke began, and the puffs made in it. */
	double TrafficSmokeStart = 0.0;
	int32 TrafficSmokePuffs = 0;

	VDS::HornRule Horns;
	VDS::NearestPair TickingCars;

	UPROPERTY()
	TArray<FVDSSoundBank> Banks;

	UPROPERTY()
	TArray<TObjectPtr<USoundBase>> UICues;

	UPROPERTY()
	TObjectPtr<USoundAttenuation> ImpactAttenuation;

	UPROPERTY()
	TObjectPtr<USoundAttenuation> SmallAttenuation;

	UPROPERTY()
	TObjectPtr<USoundAttenuation> LoopAttenuation;

	UPROPERTY()
	TObjectPtr<USoundConcurrency> ImpactConcurrency;

	UPROPERTY()
	TObjectPtr<USoundConcurrency> SmallConcurrency;

	UPROPERTY()
	TObjectPtr<USoundConcurrency> GroanConcurrency;

	UPROPERTY()
	TObjectPtr<USoundEffectSubmixPreset> Limiter;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> CrackedGlassMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> AlloyMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> RubberMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> VertexColorPBRMat;

	/** M_VDS_BloodMark. Null leaves the marks to the puddle material. */
	UPROPERTY()
	TObjectPtr<UMaterialInterface> BloodMarkMat;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> BloodStainMat;

	bool bBloodLoaded = false;
	bool bAudioLoaded = false;
	bool bAssetsPreloaded = false;
	VDS::VoiceBudget CrashBudget;
	VDS::GroanRule Groans;
	/** Times and places of recent glass breaks. */
	TArray<TPair<double, FVector>> RecentGlass;
	/** Raised when the FX are cleared, so that sounds still waiting to play are dropped. */
	uint32 SoundGeneration = 0;

	/** A delayed crash layer, counting down in unpaused real time at the speed the sound runs. */
	struct FPendingSound
	{
		TWeakObjectPtr<USoundBase> Sound;
		FVector Pos = FVector::ZeroVector;
		float Volume = 0.0f;
		float Pitch = 1.0f;
		float DelayLeft = 0.0f;
		uint32 Generation = 0;
		bool bSmall = false;
		bool bGroan = false;
	};
	TArray<FPendingSound> PendingSounds;
	double PendingSeconds = 0.0;
};
