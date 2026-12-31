// Works out which triangles of a vehicle body belong to each part that can break off.
// Pure C++17 (no Unreal Engine headers).
#pragma once

#include "DeformationLattice.h"
#include <cstdint>
#include <vector>

namespace VDS
{
	constexpr uint8_t NoPart = 0xFF;

	/**
	 * Returns one DetachablePartId (or NoPart) for each triangle.
	 *
	 * Panels that are modelled as separate pieces are taken whole, so they break off along their real edges.
	 * Where the body is one welded shell, the part's region is cut out of it. Wheels are separate meshes and are never returned.
	 *
	 * @param Positions   Undamaged vertices in metres (X = right, Y = up, Z = forward), centred on the body's width.
	 * @param Indices     Three per triangle, for all mesh sections together.
	 * @param HalfWidth   Half the body width in metres.
	 */
	VDS_CORE_API std::vector<uint8_t> ClassifyVehicleParts(
		VehicleCategory Category,
		const std::vector<Vec3>& Positions,
		const std::vector<uint32_t>& Indices,
		float HalfWidth);
}
