#include "VDSScoringSubsystem.h"

void UVDSScoringSubsystem::RecordCollisionDamage(
	int32 VehicleId,
	double BasePropertyValue,
	float AddedDamageRatio,
	int32 DetachedPartsCount,
	int32 ShatteredGlassCount,
	int32 DebrisPiecesCount,
	float TimeSeconds)
{
	VDS::CollisionScoreEvent Event;
	Event.VehicleId = static_cast<uint32_t>(FMath::Max(0, VehicleId));
	Event.BasePropertyValue = BasePropertyValue;
	Event.AddedDamageRatio = AddedDamageRatio;
	Event.DetachedPartsCount = static_cast<uint32_t>(FMath::Max(0, DetachedPartsCount));
	Event.ShatteredGlassCount = static_cast<uint32_t>(FMath::Max(0, ShatteredGlassCount));
	Event.DebrisPiecesCount = static_cast<uint32_t>(FMath::Max(0, DebrisPiecesCount));
	Event.TimeSeconds = TimeSeconds;

	Scorer.RecordEvent(Event);
	OnScoreEvent.Broadcast(Event);
	OnTelemetryUpdated.Broadcast(GetDamageTelemetry());
}

void UVDSScoringSubsystem::ResetScoring()
{
	Scorer.Reset();
	OnTelemetryUpdated.Broadcast(GetDamageTelemetry());
}

FVDSDamageTelemetry UVDSScoringSubsystem::GetDamageTelemetry() const
{
	const VDS::DamageSummary& S = Scorer.GetSummary();
	FVDSDamageTelemetry Out;
	Out.TotalPropertyDamage = S.TotalPropertyDamage;
	Out.ChainBonusScore = S.ChainBonusScore;
	Out.VehiclesDamaged = static_cast<int32>(S.VehiclesDamaged);
	Out.DetachedParts = static_cast<int32>(S.TotalDetachedParts);
	Out.ShatteredGlassPanes = static_cast<int32>(S.TotalShatteredGlass);
	Out.CurrentCombo = static_cast<int32>(S.CurrentCombo);
	Out.PeakCombo = static_cast<int32>(S.PeakCombo);
	return Out;
}
