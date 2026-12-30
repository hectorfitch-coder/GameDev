#include "Core/ChainReactionScorer.h"

#include <algorithm>

namespace VDS
{
	ChainReactionScorer::ChainReactionScorer(float InComboWindowSeconds)
		: ComboWindowSeconds(InComboWindowSeconds > 0.1f ? InComboWindowSeconds : 2.5f)
	{
	}

	void ChainReactionScorer::RecordEvent(const CollisionScoreEvent& Event)
	{
		if (Event.AddedDamageRatio <= 0.0f &&
		    Event.DetachedPartsCount == 0 &&
		    Event.ShatteredGlassCount == 0 &&
		    Event.DebrisPiecesCount == 0)
		{
			return;
		}

		// Combo continues while impacts happen inside the cascade window.
		if (Event.TimeSeconds - LastEventTime <= ComboWindowSeconds)
		{
			++Summary.CurrentCombo;
		}
		else
		{
			Summary.CurrentCombo = 1;
		}
		LastEventTime = Event.TimeSeconds;
		Summary.PeakCombo = std::max(Summary.PeakCombo, Summary.CurrentCombo);

		const bool bNewVehicleDamaged = (VehicleDamageMap.find(Event.VehicleId) == VehicleDamageMap.end());
		float& VehDamage = VehicleDamageMap[Event.VehicleId];
		const float PrevVehDamage = VehDamage;
		VehDamage = std::min(1.0f, VehDamage + Event.AddedDamageRatio);
		const float AppliedDelta = VehDamage - PrevVehDamage;

		if (bNewVehicleDamaged)
		{
			++Summary.VehiclesDamaged;
		}

		const double StructuralCost = Event.BasePropertyValue * static_cast<double>(AppliedDelta);
		const double PartCost = static_cast<double>(Event.DetachedPartsCount) * 850.0;
		const double GlassCost = static_cast<double>(Event.ShatteredGlassCount) * 320.0;
		const double EventDamage = StructuralCost + PartCost + GlassCost;

		Summary.TotalPropertyDamage += EventDamage;
		Summary.TotalCollisionEvents += 1;
		Summary.TotalDetachedParts += Event.DetachedPartsCount;
		Summary.TotalShatteredGlass += Event.ShatteredGlassCount;
		Summary.TotalDebrisPieces += Event.DebrisPiecesCount;

		// Chain-reaction bonus scales gently with cascade length and multi-vehicle involvement.
		if (Summary.CurrentCombo > 1)
		{
			const double Multiplier = std::min(4.0, 0.15 * static_cast<double>(Summary.CurrentCombo - 1));
			Summary.ChainBonusScore += EventDamage * Multiplier;
		}
		Summary.TotalScore = Summary.TotalPropertyDamage + Summary.ChainBonusScore;
	}

	void ChainReactionScorer::Reset()
	{
		LastEventTime = -1e9f;
		Summary = DamageSummary{};
		VehicleDamageMap.clear();
	}
}
