#include "VDSChallengeSubsystem.h"
#include "VDSCrashProp.h"
#include "VDSDestructibleVehicle.h"
#include "VDSHighwayArena.h"
#include "VDSPlayerSettings.h"
#include "VDSSandboxPlayerController.h"
#include "VDSScoringSubsystem.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"

namespace
{
	constexpr float FactsIntervalSec = 0.2f;
	constexpr float MovingCmPerSec = 200.0f;
	constexpr double InboundRangeCm = 15000.0;
	constexpr double InboundHalfWidthCm = 300.0;
	constexpr float TouchGapCm = 40.0f * 2.0f; // each box grows by 40 cm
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
}

void UVDSChallengeSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	if (UVDSScoringSubsystem* Scoring = Collection.InitializeDependency<UVDSScoringSubsystem>())
	{
		Scoring->OnScoreEvent.AddUObject(this, &UVDSChallengeSubsystem::HandleScoreEvent);
	}
}

void UVDSChallengeSubsystem::Deinitialize()
{
	if (UVDSScoringSubsystem* Scoring = GetWorld()->GetSubsystem<UVDSScoringSubsystem>())
	{
		Scoring->OnScoreEvent.RemoveAll(this);
	}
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
	Run.Start(VDS::GetChallengeSpec(Mode, Layout));
	// Set Piece is all about what the player places.
	bLayoutAsShipped = Mode == VDS::ChallengeMode::SetPiece || !InArena->IsLayoutEdited();
}

void UVDSChallengeSubsystem::ClearRun()
{
	Run.Reset();
	Facts = VDS::ChallengeFacts();
	PastLine.Reset();
	FactsWait = 0.0f;
	bStandardSpeed = true;
	bLayoutAsShipped = true;
	bNewBest = false;
	bResultRecorded = false;
}

void UVDSChallengeSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const AVDSHighwayArena* Current = Arena.Get();
	if (!Current || Run.GetState() == VDS::ChallengeState::Idle) return;

	if (Run.IsRunning())
	{
		bStandardSpeed &= FMath::IsNearlyEqual(Current->StagedTrafficSpeedMps, AVDSHighwayArena::DefaultTrafficSpeedMps, 0.1f);
		FactsWait -= DeltaTime;
		if (FactsWait <= 0.0f)
		{
			FactsWait = FactsIntervalSec;
			UpdateFacts(*Current);
			UpdateRoadblockLine(*Current);
		}
		Run.Tick(DeltaTime, Facts);
		if (Run.ConsumeFinalBlast()) FireBlast();
	}
	if (Run.GetState() == VDS::ChallengeState::Finished && !bResultRecorded) RecordResult();
}

void UVDSChallengeSubsystem::HandleScoreEvent(const VDS::CollisionScoreEvent& Event)
{
	const AVDSHighwayArena* Current = Arena.Get();
	if (!Current || !Run.IsRunning()) return;

	for (const AVDSDestructibleVehicle* Vehicle : Current->GetVehicles())
	{
		if (!IsValid(Vehicle) || Vehicle->GetUniqueID() != Event.VehicleId) continue;
		const AVDSDestructibleVehicle* Player = Current->GetPlayerVehicle();
		VDS::ChallengeDamage Damage;
		Damage.VehicleId = Event.VehicleId;
		Damage.bIsPlayer = Vehicle == Player;
		Damage.bTouchedByPlayer = !Damage.bIsPlayer && Player
			&& VDS::BoxesWithin(GetBodyBox(*Player), GetBodyBox(*Vehicle), TouchGapCm);
		Damage.BaseValue = Event.BasePropertyValue;
		Damage.AddedRatio = Event.AddedDamageRatio;
		Damage.Parts = Event.DetachedPartsCount;
		Damage.Glass = Event.ShatteredGlassCount;
		Damage.TimeSeconds = Event.TimeSeconds;
		Run.RecordDamage(Damage);
		return;
	}
}

void UVDSChallengeSubsystem::UpdateFacts(const AVDSHighwayArena& InArena)
{
	const AVDSDestructibleVehicle* Player = InArena.GetPlayerVehicle();
	TArray<const AVDSDestructibleVehicle*, TInlineAllocator<128>> Damaged;
	TArray<const AVDSDestructibleVehicle*, TInlineAllocator<128>> Whole;
	Facts = VDS::ChallengeFacts();
	Facts.bMovingTrafficLeft = false;

	for (const AVDSDestructibleVehicle* Vehicle : InArena.GetVehicles())
	{
		if (!IsValid(Vehicle) || !Vehicle->ChassisBox) continue;
		const bool bDamaged = Run.IsDamaged(Vehicle->GetUniqueID()) || (Vehicle == Player && Vehicle->GetDamagePercent() > 0.0f);
		const bool bMoving = Vehicle->ChassisBox->GetPhysicsLinearVelocity().SizeSquared() > FMath::Square(MovingCmPerSec);
		if (bDamaged)
		{
			Damaged.Add(Vehicle);
			Facts.bDamagedMoving |= bMoving;
		}
		else if (bMoving && Vehicle != Player)
		{
			Whole.Add(Vehicle);
			Facts.bMovingTrafficLeft = true;
		}
	}

	for (const AVDSDestructibleVehicle* Vehicle : Whole)
	{
		const FVector Heading = Vehicle->ChassisBox->GetPhysicsLinearVelocity().GetSafeNormal2D();
		for (const AVDSDestructibleVehicle* Wreck : Damaged)
		{
			const FVector To = Wreck->GetActorLocation() - Vehicle->GetActorLocation();
			const double Along = FVector::DotProduct(To, Heading);
			if (Along > 0.0 && Along < InboundRangeCm && FMath::Abs(FVector::CrossProduct(Heading, To).Z) < InboundHalfWidthCm)
			{
				Facts.bTrafficInbound = true;
				return;
			}
		}
	}
}

void UVDSChallengeSubsystem::UpdateRoadblockLine(const AVDSHighwayArena& InArena)
{
	if (Mode != VDS::ChallengeMode::Roadblock) return;
	const double LineX = InArena.GetRoadblockLineX();
	for (const AVDSDestructibleVehicle* Vehicle : InArena.GetVehicles())
	{
		if (!IsValid(Vehicle) || Vehicle == InArena.GetPlayerVehicle()) continue;
		const FVector Location = Vehicle->GetActorLocation();
		const uint32 Id = Vehicle->GetUniqueID();
		if (Location.X > LineX && FMath::Abs(Location.Y) <= 1000.0)
		{
			bool bAlready = false;
			PastLine.Add(Id, &bAlready);
			if (!bAlready) Run.VehiclePassed(Id);
		}
		else if (Location.X < LineX - 2000.0)
		{
			PastLine.Remove(Id); // sent back to the start of the traffic loop
		}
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

int32 UVDSChallengeSubsystem::GetBestIndex() const
{
	return static_cast<int32>(Mode) * VDS::ChallengeLayoutCount + Run.GetSpec().Layout;
}

double UVDSChallengeSubsystem::GetBestScore() const
{
	const TArray<double>& Best = UVDSPlayerSettings::Get()->BestScores;
	return Best.IsValidIndex(GetBestIndex()) ? Best[GetBestIndex()] : 0.0;
}

void UVDSChallengeSubsystem::RecordResult()
{
	bResultRecorded = true;
	if (!bSaveBestScores || !bStandardSpeed || !bLayoutAsShipped || Run.GetScore() <= GetBestScore()) return;

	TArray<double>& Best = UVDSPlayerSettings::Get()->BestScores;
	const int32 Needed = VDS::ChallengeModeCount * VDS::ChallengeLayoutCount;
	if (Best.Num() < Needed) Best.SetNumZeroed(Needed);
	Best[GetBestIndex()] = Run.GetScore();
	bNewBest = true;
	VDSGraphics::Save();
}
