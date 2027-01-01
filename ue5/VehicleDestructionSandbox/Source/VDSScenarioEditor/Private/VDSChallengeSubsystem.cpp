#include "VDSChallengeSubsystem.h"
#include "VDSCrashFXSubsystem.h"
#include "VDSCrashProp.h"
#include "VDSDestructibleVehicle.h"
#include "VDSHighwayArena.h"
#include "VDSPlayerSettings.h"
#include "VDSSandboxPlayerController.h"
#include "VDSScoringSubsystem.h"
#include "Components/BoxComponent.h"
#include "Core/JobRules.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
	constexpr float FactsIntervalSec = 0.2f;
	constexpr float TouchGapCm = 40.0f * 2.0f; // each box grows by 40 cm
	constexpr float ContactGapCm = 10.0f;      // contact too light to damage either car
	constexpr float HitGapCm = 40.0f;          // they may have sprung apart already when damage is reported
	constexpr float BlastUpCmPerSec = 600.0f;
	constexpr float BlastAlongCmPerSec = 700.0f;
	constexpr float BlastSteerDeg = 60.0f;

	VDS::Vec3 ToCore(const FVector& V)
	{
		return VDS::Vec3(static_cast<float>(V.X), static_cast<float>(V.Y), static_cast<float>(V.Z));
	}

	VDS::OrientedBox GetBodyBox(const AVDSDestructibleVehicle& Vehicle)
	{
		FTransform Transform;
		FVector Half;
		Vehicle.GetStrikeBox(Transform, Half);
		VDS::OrientedBox Box;
		Box.Centre = ToCore(Transform.GetLocation());
		Box.Axis[0] = ToCore(Transform.GetUnitAxis(EAxis::X));
		Box.Axis[1] = ToCore(Transform.GetUnitAxis(EAxis::Y));
		Box.Axis[2] = ToCore(Transform.GetUnitAxis(EAxis::Z));
		Box.Half = ToCore(Half);
		return Box;
	}

	/** "mode:layout=", the start of an entry in the saved best scores and aims. */
	FString JobKey(VDS::ChallengeMode Mode, int32 Layout)
	{
		return FString::Printf(TEXT("%d:%d="), static_cast<int32>(Mode), Layout);
	}

	/** VDS::BoxesWithin, ruling out vehicles too far apart before building the second box. */
	bool BodyWithin(const VDS::OrientedBox& A, const AVDSDestructibleVehicle& Vehicle, float Gap)
	{
		FTransform Transform;
		FVector Half;
		Vehicle.GetStrikeBox(Transform, Half);
		// Spheres round both boxes, with more than enough for the gap.
		const double Reach = FVector(A.Half.x, A.Half.y, A.Half.z).Size() + Half.Size() + 2.0 * Gap;
		const FVector Centre(A.Centre.x, A.Centre.y, A.Centre.z);
		if (FVector::DistSquared(Centre, Transform.GetLocation()) > Reach * Reach) return false;
		return VDS::BoxesWithin(A, GetBodyBox(Vehicle), Gap);
	}
}

void UVDSChallengeSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (UVDSScoringSubsystem* Scoring = Collection.InitializeDependency<UVDSScoringSubsystem>())
	{
		Scoring->OnScoreEvent.AddUObject(this, &UVDSChallengeSubsystem::HandleScoreEvent);
	}
	AVDSCrashProp::OnDrumsSetOff.AddUObject(this, &UVDSChallengeSubsystem::HandleDrumsSetOff);
}

void UVDSChallengeSubsystem::Deinitialize()
{
	if (UVDSScoringSubsystem* Scoring = GetWorld()->GetSubsystem<UVDSScoringSubsystem>())
	{
		Scoring->OnScoreEvent.RemoveAll(this);
	}
	AVDSCrashProp::OnDrumsSetOff.RemoveAll(this);
	Super::Deinitialize();
}

TStatId UVDSChallengeSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UVDSChallengeSubsystem, STATGROUP_Tickables);
}

const TCHAR* UVDSChallengeSubsystem::GetModeName(VDS::ChallengeMode InMode)
{
	switch (InMode)
	{
	case VDS::ChallengeMode::PileUp: return TEXT("Pile-Up");
	case VDS::ChallengeMode::RushHour: return TEXT("Rush Hour");
	case VDS::ChallengeMode::Roadblock: return TEXT("Roadblock");
	case VDS::ChallengeMode::SetPiece: return TEXT("Set Piece");
	default: return TEXT("Free play");
	}
}

FString UVDSChallengeSubsystem::GetModeGoal(const VDS::ChallengeSpec& Spec)
{
	switch (Spec.Mode)
	{
	case VDS::ChallengeMode::PileUp: return TEXT("Goal: the most damage from one crash");
	case VDS::ChallengeMode::RushHour: return FString::Printf(TEXT("Goal: the most damage in %.0f s"), Spec.DriveSeconds);
	case VDS::ChallengeMode::Roadblock: return FString::Printf(TEXT("Goal: block the road before %d vehicles get past"), Spec.EscapesAllowed);
	case VDS::ChallengeMode::SetPiece: return TEXT("Goal: the most damage from a chain you start. Vehicles you touch don't score");
	default: return FString();
	}
}

int32 UVDSChallengeSubsystem::GetLayoutIndex(EVDSCrashPreset Preset)
{
	return AVDSSandboxPlayerController::PresetOrder().Find(Preset);
}

EVDSCrashPreset UVDSChallengeSubsystem::GetSupportedPreset(VDS::ChallengeMode InMode, EVDSCrashPreset Preset)
{
	if (VDS::ModeSupportsLayout(InMode, GetLayoutIndex(Preset))) return Preset;
	const TConstArrayView<EVDSCrashPreset> Presets = AVDSSandboxPlayerController::PresetOrder();
	for (int32 i = 0; i < Presets.Num(); ++i)
	{
		if (VDS::ModeSupportsLayout(InMode, i)) return Presets[i];
	}
	return Preset;
}

void UVDSChallengeSubsystem::SetMode(VDS::ChallengeMode InMode)
{
	Mode = InMode;
	ClearRun();
}

void UVDSChallengeSubsystem::BeginRun(AVDSHighwayArena* InArena)
{
	ClearRun();
	Arena = InArena;
	if (!IsModeActive() || !InArena) return;
	const int32 Layout = GetLayoutIndex(InArena->ActivePreset);
	if (!VDS::ModeSupportsLayout(Mode, Layout)) return;
	VDS::ChallengeSpec Spec = VDS::GetChallengeSpec(Mode, Layout);
#if !UE_BUILD_SHIPPING
	// For tuning: how long crashes go on scoring in Rush Hour after the player's last hit or blast.
	if (Spec.ChainSeconds > 0.0f) FParse::Value(FCommandLine::Get(), TEXT("VDSChainSeconds="), Spec.ChainSeconds);
#endif
	Run.Start(Spec);
	bStandardSettings = InArena->IsAtStandardSettings();
	// Set Piece is all about what the player places.
	bLayoutAsShipped = Mode == VDS::ChallengeMode::SetPiece || !InArena->IsLayoutEdited();
	if (Mode == VDS::ChallengeMode::SetPiece) InArena->HoldTraffic();

	const AVDSDestructibleVehicle* Player = InArena->GetPlayerVehicle();
	if (Run.GetSpec().TargetBonus > 0.0 && Player)
	{
		RunStartYawDeg = static_cast<float>(Player->GetActorRotation().Yaw);
		MarkAttempt = FixedAttempt.IsSet() ? FixedAttempt.GetValue() : Attempts[Layout]++;
		MarkVehicle(*InArena);
	}
}

void UVDSChallengeSubsystem::MarkVehicle(const AVDSHighwayArena& InArena)
{
	TArray<VDS::TargetCandidate, TInlineAllocator<160>> Candidates;
	for (const AVDSDestructibleVehicle* Vehicle : InArena.GetVehicles())
	{
		if (!IsValid(Vehicle) || Vehicle == InArena.GetPlayerVehicle()) continue;
		const FVector Location = Vehicle->GetActorLocation();
		VDS::TargetCandidate& Entry = Candidates.AddDefaulted_GetRef();
		Entry.Id = Vehicle->GetUniqueID();
		Entry.X = static_cast<float>(Location.X);
		Entry.Y = static_cast<float>(Location.Y);
		Entry.HeadingDeg = static_cast<float>(Vehicle->GetActorRotation().Yaw);
		Entry.SpeedMps = Vehicle->TargetCruiseSpeedMps;
		Entry.bParked = Vehicle->TargetCruiseSpeedMps <= 0.1f;
		FTransform BodyTransform;
		FVector BodyHalf;
		Vehicle->GetStrikeBox(BodyTransform, BodyHalf);
		Entry.HalfLengthCm = static_cast<float>(BodyHalf.X);
		Entry.HalfWidthCm = static_cast<float>(BodyHalf.Y);
		Entry.bDamaged = Vehicle->GetDamagePercent() > 0.0f || Vehicle->bYieldedToPhysics
			|| Run.IsWreck(Entry.Id, Vehicle->bYieldedToPhysics);
	}
	// Ahead means ahead of where the player is now, which matters when marking again.
	const AVDSDestructibleVehicle* Player = InArena.GetPlayerVehicle();
	if (!Player) return;
	const FVector From = Player->GetActorLocation();
	const uint32 Id = VDS::PickTarget(Candidates.GetData(), static_cast<size_t>(Candidates.Num()),
		static_cast<float>(From.X), static_cast<float>(From.Y), RunStartYawDeg, Run.GetSpec().Layout, MarkAttempt);

	Marked = nullptr;
	for (AVDSDestructibleVehicle* Vehicle : InArena.GetVehicles())
	{
		if (IsValid(Vehicle) && Vehicle->GetUniqueID() == Id) Marked = Vehicle;
	}
	Run.SetTarget(Id);
}

const AVDSDestructibleVehicle* UVDSChallengeSubsystem::GetMarkedVehicle() const
{
	return Marked.Get();
}

void UVDSChallengeSubsystem::ClearRun()
{
	Run.Reset();
	if (Arena.IsValid()) Arena->ReleaseHeldTraffic();
	Marked = nullptr;
	Facts = VDS::ChallengeFacts();
	FactsWait = 0.0f;
	bStandardSettings = true;
	bLayoutAsShipped = true;
	bNewBest = false;
	bResultRecorded = false;
	AimsMet = 0;
	bDrumsSetOff = false;
	CuedBlasts = 0;
	CuedSecond = 0;
	LastVelocities.Reset();
	bCuedTarget = false;
}

void UVDSChallengeSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const AVDSHighwayArena* Current = Arena.Get();
	if (!Current || Run.GetState() == VDS::ChallengeState::Idle) return;

	if (Run.IsRunning())
	{
		bStandardSettings &= Current->IsAtStandardSettings();
		FactsWait -= DeltaTime;
		if (FactsWait <= 0.0f)
		{
			FactsWait = FactsIntervalSec;
			UpdateFacts(*Current);
			UpdateRoadblockLine(*Current);
		}
		if (const AVDSDestructibleVehicle* Player = Current->GetPlayerVehicle())
		{
			Run.NoteInput(Player->ThrottleInput, Player->bBoost);
			Run.NotePosition(ToCore(Player->GetActorLocation()));
		}
		CheckContact(*Current);
		// After the contacts, so that the jolt of a hit does not pass for a shove before it.
		if (const AVDSDestructibleVehicle* Player = Current->GetPlayerVehicle(); Player && Player->ChassisBox)
		{
			Run.NoteVelocity(ToCore(Player->ChassisBox->GetPhysicsLinearVelocity()), DeltaTime);
		}
		if (Run.GetSpec().ChainSeconds > 0.0f)
		{
			LastVelocities.Reset();
			for (const AVDSDestructibleVehicle* Vehicle : Current->GetVehicles())
			{
				if (IsValid(Vehicle) && Vehicle->ChassisBox) LastVelocities.Add(Vehicle->GetUniqueID(), Vehicle->ChassisBox->GetPhysicsLinearVelocity());
			}
		}
		// Mark another if it is taken away before it is wrecked, or, before the player is involved, is damaged or, off
		// the junctions, is left behind.
		const AVDSDestructibleVehicle* Target = Marked.Get();
		const AVDSDestructibleVehicle* Driver = Current->GetPlayerVehicle();
		const bool bLeftBehind = Target && Driver && VDS::IsMarkLeftBehind(
			static_cast<float>(Driver->GetActorLocation().X), static_cast<float>(Driver->GetActorLocation().Y), RunStartYawDeg,
			static_cast<float>(Target->GetActorLocation().X), static_cast<float>(Target->GetActorLocation().Y), Run.GetSpec().Layout);
		if (Run.GetTarget() != 0 && !Run.IsTargetWrecked()
			&& (!Target || (!Run.IsInvolved() && (Target->GetDamagePercent() > 0.0f || Target->bYieldedToPhysics || bLeftBehind))))
		{
			MarkVehicle(*Current);
		}
		Run.Tick(DeltaTime, Facts);
		if (Run.ConsumeFinalBlast()) FireBlast();
		PlayCues();
	}
	if (Run.IsInvolved() && Arena.IsValid()) Arena->ReleaseHeldTraffic();
	if (Run.GetState() == VDS::ChallengeState::Finished && !bResultRecorded) RecordResult();
}

void UVDSChallengeSubsystem::HandleScoreEvent(const VDS::CollisionScoreEvent& Event)
{
	const AVDSHighwayArena* Current = Arena.Get();
	if (!Current || !Run.IsRunning()) return;

	// This may be the first wreck, so note where everyone is at this moment.
	if (Run.GetState() == VDS::ChallengeState::Ready) UpdateRoadblockLine(*Current);

	for (const AVDSDestructibleVehicle* Vehicle : Current->GetVehicles())
	{
		if (!IsValid(Vehicle) || Vehicle->GetUniqueID() != Event.VehicleId) continue;
		const AVDSDestructibleVehicle* Player = Current->GetPlayerVehicle();
		VDS::ChallengeDamage Damage;
		Damage.VehicleId = Event.VehicleId;
		Damage.bIsPlayer = Vehicle == Player;
		Damage.bTouchedByPlayer = !Damage.bIsPlayer && Player
			&& BodyWithin(GetBodyBox(*Player), *Vehicle, TouchGapCm);
		Damage.BaseValue = Event.BasePropertyValue;
		Damage.AddedRatio = Event.AddedDamageRatio;
		Damage.Parts = Event.DetachedPartsCount;
		Damage.Glass = Event.ShatteredGlassCount;
		Damage.TimeSeconds = Event.TimeSeconds;
		Damage.WreckRatio = VDS::GetWreckRatio(static_cast<VDS::VehicleCategory>(static_cast<uint8>(Vehicle->VehicleCategory)));
		// The throttle may have been opened only this frame.
		if (Player) Run.NoteInput(Player->ThrottleInput, Player->bBoost);
		if (Damage.bTouchedByPlayer && Run.GetSpec().ChainSeconds > 0.0f)
		{
			const VDS::OrientedBox PlayerBox = GetBodyBox(*Player);
			if (BodyWithin(PlayerBox, *Vehicle, HitGapCm)) NoteContact(PlayerBox, *Player, *Vehicle);
		}
		Run.RecordDamage(Damage);
		return;
	}
}

void UVDSChallengeSubsystem::HandleDrumsSetOff(const UWorld* World, const AActor* HitBy)
{
	const AVDSHighwayArena* Current = Arena.Get();
	const AVDSDestructibleVehicle* Player = Current ? Current->GetPlayerVehicle() : nullptr;
	if (World == GetWorld() && Player && HitBy == Player)
	{
		Run.NoteInput(Player->ThrottleInput, Player->bBoost);
		Run.SetInvolved();
		if (Run.IsInvolved()) Run.KeepChain();
	}
	// Whoever set them off: the player's own first hit may be told of after this.
	if (World == GetWorld() && Run.IsRunning()) bDrumsSetOff = true;
}

void UVDSChallengeSubsystem::CheckContact(const AVDSHighwayArena& InArena)
{
	const AVDSDestructibleVehicle* Player = InArena.GetPlayerVehicle();
	const bool bChain = Run.GetSpec().ChainSeconds > 0.0f;
	if (!Player || (Run.IsInvolved() && !bChain)) return;
	const VDS::OrientedBox PlayerBox = GetBodyBox(*Player);
	if (!Run.IsInvolved() && InArena.TouchesSetPiece(PlayerBox, ContactGapCm))
	{
		Run.SetInvolved();
		return;
	}
	for (const AVDSDestructibleVehicle* Vehicle : InArena.GetVehicles())
	{
		if (IsValid(Vehicle) && Vehicle != Player && BodyWithin(PlayerBox, *Vehicle, ContactGapCm))
		{
			Run.SetInvolved();
			if (!bChain) return;
			NoteContact(PlayerBox, *Player, *Vehicle);
		}
	}
}

void UVDSChallengeSubsystem::NoteContact(const VDS::OrientedBox& PlayerBox, const AVDSDestructibleVehicle& Player, const AVDSDestructibleVehicle& Vehicle)
{
	const auto Before = [this](const AVDSDestructibleVehicle& Of)
	{
		const FVector* Last = LastVelocities.Find(Of.GetUniqueID());
		return ToCore(Last ? *Last : Of.ChassisBox ? Of.ChassisBox->GetPhysicsLinearVelocity() : FVector::ZeroVector);
	};
	// By now they may be some way into each other, so see which faces were to meet from where they were a frame ago.
	const float Frame = GetWorld()->GetDeltaSeconds();
	VDS::OrientedBox From = PlayerBox;
	VDS::OrientedBox To = GetBodyBox(Vehicle);
	From.Centre -= Before(Player) * Frame;
	To.Centre -= Before(Vehicle) * Frame;
	const VDS::ContactVerdict Verdict = Run.NoteContact(Vehicle.GetUniqueID(), Before(Player), Before(Vehicle), VDS::ContactDirection(From, To));
	static const bool bLog = FCString::Strifind(FCommandLine::Get(), TEXT("-VDSModeBot=")) != nullptr;
	if (bLog && Verdict.bNew)
	{
		UE_LOG(LogTemp, Display, TEXT("[VDSModeBot] Contact at %.2f s with %s: %s; own %.1f, theirs %.1f, speed %.1f m/s, driving %d, hit before %d, yielded %d, fresh cars %d"),
			Run.GetElapsed(), *Vehicle.GetName(), Verdict.bCounted ? TEXT("counted") : TEXT("not counted"), Verdict.Own / 100.0f, Verdict.Theirs / 100.0f,
			Verdict.Speed / 100.0f, Verdict.bDriving ? 1 : 0, Verdict.bHitBefore ? 1 : 0, Vehicle.bYieldedToPhysics ? 1 : 0, Run.GetFreshCars());
	}
}

UVDSChallengeSubsystem::FArenaVehicles UVDSChallengeSubsystem::GetRuleVehicles(const AVDSHighwayArena& InArena) const
{
	const AVDSDestructibleVehicle* Player = InArena.GetPlayerVehicle();
	FArenaVehicles Vehicles;
	for (const AVDSDestructibleVehicle* Vehicle : InArena.GetVehicles())
	{
		if (!IsValid(Vehicle) || !Vehicle->ChassisBox) continue;
		VDS::ChallengeVehicle& Entry = Vehicles.AddDefaulted_GetRef();
		Entry.Box = GetBodyBox(*Vehicle);
		Entry.Velocity = ToCore(Vehicle->ChassisBox->GetPhysicsLinearVelocity());
		Entry.bPlayer = Vehicle == Player;
		Entry.bWreck = Entry.bPlayer ? Vehicle->GetDamagePercent() > 0.0f : Run.IsWreck(Vehicle->GetUniqueID(), Vehicle->bYieldedToPhysics);
	}
	return Vehicles;
}

void UVDSChallengeSubsystem::UpdateFacts(const AVDSHighwayArena& InArena)
{
	const FArenaVehicles Vehicles = GetRuleVehicles(InArena);
	Facts = VDS::GetChallengeFacts(Vehicles.GetData(), static_cast<size_t>(Vehicles.Num()));
}

void UVDSChallengeSubsystem::UpdateRoadblockLine(const AVDSHighwayArena& InArena)
{
	if (Mode != VDS::ChallengeMode::Roadblock) return;
	const double JunctionX = InArena.GetRoadblockLineX() - VDS::RoadblockLinePastJunctionCm;
	for (const AVDSDestructibleVehicle* Vehicle : InArena.GetVehicles())
	{
		if (!IsValid(Vehicle) || Vehicle == InArena.GetPlayerVehicle()) continue;
		const FVector Location = Vehicle->GetActorLocation();
		if (FMath::Abs(Location.Y) > 1000.0) continue;
		Run.TrackRoadVehicle(Vehicle->GetUniqueID(), static_cast<float>(Location.X - JunctionX), Vehicle->bYieldedToPhysics);
	}
}

bool UVDSChallengeSubsystem::TryBlast()
{
	if (!Run.TryBlast()) return false;
	FireBlast();
	return true;
}

void UVDSChallengeSubsystem::FireBlast()
{
	const AVDSHighwayArena* Current = Arena.Get();
	AVDSDestructibleVehicle* Player = Current ? Current->GetPlayerVehicle() : nullptr;
	if (!Player || !Player->ChassisBox) return;

	AVDSCrashProp::ApplyShockwave(GetWorld(), Player->GetActorLocation(), Player);
	if (!Player->ChassisBox->IsSimulatingPhysics()) return;

	const float Steer = FMath::Abs(Player->SteerInput) > 0.1f ? FMath::Clamp(Player->SteerInput, -1.0f, 1.0f) : 0.0f;
	const FVector Along = Player->GetActorForwardVector().GetSafeNormal2D().RotateAngleAxis(Steer * BlastSteerDeg, FVector::UpVector);
	const float MassScale = FMath::Clamp(FMath::Sqrt(1450.0f / FMath::Max(Player->ChassisBox->GetMass(), 1.0f)), 0.3f, 1.0f);
	const FVector Kick = Along * BlastAlongCmPerSec + FVector(0.0f, 0.0f, BlastUpCmPerSec);
	Player->ChassisBox->AddImpulse(Kick * MassScale, NAME_None, true);
}

FString UVDSChallengeSubsystem::GetMoneyText(double Pounds)
{
	FString Out = FString::Printf(TEXT("%.0f"), FMath::Max(0.0, Pounds));
	for (int32 At = Out.Len() - 3; At > 0; At -= 3) Out.InsertAt(At, TEXT(','));
	return TEXT("\u00A3") + Out;
}

const TCHAR* UVDSChallengeSubsystem::GetMedalName(int32 Medal)
{
	static const TCHAR* const Names[] = { TEXT("No medal"), TEXT("Bronze"), TEXT("Silver"), TEXT("Gold"), TEXT("Platinum") };
	return Names[FMath::Clamp(Medal, 0, 4)];
}

double UVDSChallengeSubsystem::GetBestScore(VDS::ChallengeMode InMode, int32 Layout)
{
	const FString Key = JobKey(InMode, Layout);
	for (const FString& Entry : UVDSPlayerSettings::Get()->BestScores)
	{
		if (Entry.StartsWith(Key)) return FCString::Atod(*Entry.RightChop(Key.Len()));
	}
	return 0.0;
}

int32 UVDSChallengeSubsystem::GetSavedAims(VDS::ChallengeMode InMode, int32 Layout)
{
	const FString Key = JobKey(InMode, Layout);
	for (const FString& Entry : UVDSPlayerSettings::Get()->JobAims)
	{
		if (Entry.StartsWith(Key)) return FCString::Atoi(*Entry.RightChop(Key.Len()));
	}
	return 0;
}

void UVDSChallengeSubsystem::SetTotalToBeat(int32 InJob, double Total)
{
	BeatJob = InJob;
	BeatTotal = InJob >= 0 ? Total : 0.0;
}

double UVDSChallengeSubsystem::GetTotalToBeat(VDS::ChallengeMode InMode, int32 Layout) const
{
	return BeatJob >= 0 && BeatJob == VDS::FindJob(InMode, Layout) ? BeatTotal : 0.0;
}

int32 UVDSChallengeSubsystem::GetAllPoints()
{
	int32 Points = 0;
	for (int32 i = 0; i < VDS::JobCount; ++i)
	{
		const VDS::Job& Job = VDS::GetJob(i);
		const VDS::ChallengeSpec Spec = VDS::GetChallengeSpec(Job.Mode, Job.Layout);
		Points += VDS::GetJobPoints(VDS::MedalForScore(Spec, GetBestScore(Job.Mode, Job.Layout)), GetSavedAims(Job.Mode, Job.Layout));
	}
	return Points;
}

void UVDSChallengeSubsystem::PlayCues()
{
	UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>();
	if (!FX) return;
	if (Run.IsTargetWrecked() && !bCuedTarget) FX->PlayUICue(EVDSUICue::TargetHit);
	bCuedTarget = Run.IsTargetWrecked();
	if (Run.GetBlastsHeld() > CuedBlasts && !Run.IsFinalSettle()) FX->PlayUICue(EVDSUICue::BlastReady);
	CuedBlasts = Run.GetBlastsHeld();

	// The last five seconds to drive, or to crash at all.
	const int32 Second = Run.IsFinalSettle() ? 0 : FMath::CeilToInt32(Run.GetTimeLeft());
	const bool bCounts = Run.GetState() == VDS::ChallengeState::Ready || Run.GetSpec().DriveSeconds > 0.0f;
	if (bCounts && Second >= 1 && Second <= 5 && Second != CuedSecond) FX->PlayUICue(EVDSUICue::CountdownTick);
	CuedSecond = Second;
}

void UVDSChallengeSubsystem::RecordResult()
{
	bResultRecorded = true;
	if (UVDSCrashFXSubsystem* FX = GetWorld()->GetSubsystem<UVDSCrashFXSubsystem>())
	{
		// No medal sound for a run that cannot win one, as the results say.
		const int32 Medal = bStandardSettings ? static_cast<int32>(Run.GetMedal()) : 0;
		FX->PlayUICue(static_cast<EVDSUICue>(static_cast<int32>(EVDSUICue::ResultNone) + Medal));
	}
	VDS::JobFacts Extra;
	const AVDSHighwayArena* Current = Arena.Get();
	if (Current)
	{
		Extra.CreditsLeft = Run.GetSpec().Budget - Current->GetPlacedCost();
		const FArenaVehicles Vehicles = GetRuleVehicles(*Current);
		Extra.bRoadClosed = VDS::IsRoadClosed(Vehicles.GetData(), static_cast<size_t>(Vehicles.Num()),
			Current->GetRoadblockLineX() - VDS::RoadblockLinePastJunctionCm);
	}
	Extra.bDrums = bDrumsSetOff;
	AimsMet = VDS::GetAimsMet(Run, Extra);
	if (!bSaveBestScores || !bStandardSettings || !bLayoutAsShipped) return;

	const FString Key = JobKey(Mode, Run.GetSpec().Layout);
	const auto SameJob = [&Key](const FString& Entry) { return Entry.StartsWith(Key); };
	const int32 SavedAims = GetSavedAims(Mode, Run.GetSpec().Layout);
	const bool bNewAims = (AimsMet & ~SavedAims) != 0;
	if (bNewAims)
	{
		TArray<FString>& Aims = UVDSPlayerSettings::Get()->JobAims;
		Aims.RemoveAll(SameJob);
		Aims.Add(Key + FString::FromInt(SavedAims | AimsMet));
	}
	if (Run.GetScore() > GetBestScore())
	{
		TArray<FString>& Best = UVDSPlayerSettings::Get()->BestScores;
		Best.RemoveAll(SameJob);
		Best.Add(Key + FString::Printf(TEXT("%.0f"), Run.GetScore()));
		bNewBest = true;
	}
	if (bNewAims || bNewBest) VDSGraphics::Save();
}
