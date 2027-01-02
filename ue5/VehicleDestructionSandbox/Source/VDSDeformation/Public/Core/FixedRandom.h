#pragma once

#include <cstdint>

namespace VDS
{
	/** A fixed sequence of numbers from 0 to 1. */
	struct FixedRandom
	{
		uint32_t State;
		float Next()
		{
			State = State * 1664525u + 1013904223u;
			return static_cast<float>(State >> 8) / 16777216.0f;
		}
		float Between(float Min, float Max) { return Min + (Max - Min) * Next(); }
	};
}
