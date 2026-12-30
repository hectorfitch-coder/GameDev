// Benchmarks 10, 25, 50, and 100-vehicle highway chain-reaction scenarios over 300 frames (5s @ 60 Hz).
#include "Core/TrafficLODSimulator.h"

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <vector>

namespace
{
	double Percentile(std::vector<double> Values, double P)
	{
		if (Values.empty()) return 0.0;
		std::sort(Values.begin(), Values.end());
		const size_t Idx = static_cast<size_t>(std::clamp(P, 0.0, 1.0) * static_cast<double>(Values.size() - 1));
		return Values[Idx];
	}
}

int main()
{
	const uint32_t Counts[4] = { 10, 25, 50, 100 };
	const int Frames = 300; // 5.0 seconds at 60 Hz
	const float Dt = 1.0f / 60.0f;
	const uint32_t SampleVerts = 2500;

	std::cout << "| Vehicles | Avg Frame (ms) | P95 Frame (ms) | Max Frame (ms) | Total Deform (ms) | Total Vert Eval (ms) | Peak Tier0 | Damaged | Detached Parts | Shattered Glass | Debris | Peak Combo | Fictional Property Damage | Est. Core Mem (KB) |\n";
	std::cout << "|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|\n";

	for (uint32_t Count : Counts)
	{
		VDS::TrafficLODSimulator Sim(SampleVerts);
		Sim.LoadScenario(VDS::CreateDefaultHighwayScenario(Count));

		std::vector<double> FrameTimes;
		FrameTimes.reserve(Frames);
		double SumDeformMs = 0.0;
		double SumVertMs = 0.0;

		for (int f = 0; f < Frames; ++f)
		{
			const VDS::StepMetrics M = Sim.Step(Dt);
			FrameTimes.push_back(M.TotalStepMs);
			SumDeformMs += M.DeformationMs;
			SumVertMs += M.VertexEvalMs;
		}

		const double AvgMs = std::accumulate(FrameTimes.begin(), FrameTimes.end(), 0.0) / static_cast<double>(Frames);
		const double P95Ms = Percentile(FrameTimes, 0.95);
		const double MaxMs = *std::max_element(FrameTimes.begin(), FrameTimes.end());
		const auto& D = Sim.GetDamageSummary();
		const double MemKB = static_cast<double>(Sim.EstimateTotalMemoryBytes()) / 1024.0;

		std::cout << std::fixed
		          << "| " << Count
		          << " | " << std::setprecision(3) << AvgMs
		          << " | " << std::setprecision(3) << P95Ms
		          << " | " << std::setprecision(3) << MaxMs
		          << " | " << std::setprecision(3) << SumDeformMs
		          << " | " << std::setprecision(3) << SumVertMs
		          << " | " << Sim.GetPeakTier0Count()
		          << " | " << D.VehiclesDamaged
		          << " | " << D.TotalDetachedParts
		          << " | " << D.TotalShatteredGlass
		          << " | " << D.TotalDebrisPieces
		          << " | " << D.PeakCombo
		          << " | " << std::setprecision(0) << D.TotalPropertyDamage
		          << " | " << std::setprecision(1) << MemKB
		          << " |\n";
	}
	return 0;
}
