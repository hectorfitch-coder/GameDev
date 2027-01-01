// Fictional property-damage & chain-reaction scoring engine.
// Explicitly models NO human injury or fatality metrics.
#pragma once

#include "DeformationMath.h"
#include <cstdint>
#include <unordered_map>

namespace VDS
{
	struct CollisionScoreEvent
	{
		uint32_t VehicleId = 0;
		double BasePropertyValue = 0.0;
		float AddedDamageRatio = 0.0f;
		uint32_t DetachedPartsCount = 0;
		uint32_t ShatteredGlassCount = 0;
		uint32_t DebrisPiecesCount = 0;
		float TimeSeconds = 0.0f;
	};

	struct DamageSummary
	{
		double TotalPropertyDamage = 0.0;   // Fictional property damage total (credits/GBP)
		double ChainBonusScore = 0.0;       // Bonus awarded for cascading multi-vehicle collisions
		double TotalScore = 0.0;
		uint32_t VehiclesDamaged = 0;
		uint32_t TotalCollisionEvents = 0;
		uint32_t TotalDetachedParts = 0;
		uint32_t TotalShatteredGlass = 0;
		uint32_t TotalDebrisPieces = 0;
		uint32_t CurrentCombo = 0;
		uint32_t PeakCombo = 0;
	};

	class VDS_CORE_API ChainReactionScorer
	{
	public:
		explicit ChainReactionScorer(float InComboWindowSeconds = 2.5f);

		void RecordEvent(const CollisionScoreEvent& Event);
		void Reset();

		const DamageSummary& GetSummary() const { return Summary; }
		float GetComboWindowSeconds() const { return ComboWindowSeconds; }
		/** A new vehicle has come that may have the id of one taken away. The totals stay. */
		void ForgetVehicle(uint32_t VehicleId) { VehicleDamageMap.erase(VehicleId); }

	private:
		float ComboWindowSeconds = 2.5f;
		float LastEventTime = -1e9f;
		DamageSummary Summary;
		std::unordered_map<uint32_t, float> VehicleDamageMap;
	};
}
