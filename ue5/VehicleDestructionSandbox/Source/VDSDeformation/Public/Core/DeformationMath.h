// Pure engine-independent math helpers for Vehicle Destruction Sandbox core.
// Zero Unreal Engine header dependencies so tests and benchmarks compile standalone.
#pragma once

#if defined(VDSDEFORMATION_API)
#define VDS_CORE_API VDSDEFORMATION_API
#else
#define VDS_CORE_API
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace VDS
{
	struct Vec3
	{
		float x = 0.0f;
		float y = 0.0f;
		float z = 0.0f;

		constexpr Vec3() = default;
		constexpr Vec3(float InX, float InY, float InZ) : x(InX), y(InY), z(InZ) {}

		constexpr Vec3 operator+(const Vec3& O) const { return { x + O.x, y + O.y, z + O.z }; }
		constexpr Vec3 operator-(const Vec3& O) const { return { x - O.x, y - O.y, z - O.z }; }
		constexpr Vec3 operator*(float S) const { return { x * S, y * S, z * S }; }
		constexpr Vec3 operator/(float S) const { return { x / S, y / S, z / S }; }

		Vec3& operator+=(const Vec3& O) { x += O.x; y += O.y; z += O.z; return *this; }
		Vec3& operator-=(const Vec3& O) { x -= O.x; y -= O.y; z -= O.z; return *this; }
		Vec3& operator*=(float S) { x *= S; y *= S; z *= S; return *this; }
	};

	inline constexpr float Dot(const Vec3& A, const Vec3& B)
	{
		return A.x * B.x + A.y * B.y + A.z * B.z;
	}

	inline float LengthSq(const Vec3& V)
	{
		return Dot(V, V);
	}

	inline float Length(const Vec3& V)
	{
		return std::sqrt(LengthSq(V));
	}

	inline Vec3 Normalized(const Vec3& V, const Vec3& Fallback = { 0.0f, 0.0f, 1.0f })
	{
		const float Len = Length(V);
		return (Len > 1e-6f) ? (V / Len) : Fallback;
	}

	inline constexpr float Clamp(float Value, float MinVal, float MaxVal)
	{
		return (Value < MinVal) ? MinVal : ((Value > MaxVal) ? MaxVal : Value);
	}

	inline constexpr float Lerp(float A, float B, float T)
	{
		return A + (B - A) * T;
	}

	inline constexpr Vec3 Lerp(const Vec3& A, const Vec3& B, float T)
	{
		return { Lerp(A.x, B.x, T), Lerp(A.y, B.y, T), Lerp(A.z, B.z, T) };
	}

	struct AABB
	{
		Vec3 Min;
		Vec3 Max;

		bool Overlaps(const AABB& Other) const
		{
			return (Min.x <= Other.Max.x && Max.x >= Other.Min.x) &&
			       (Min.y <= Other.Max.y && Max.y >= Other.Min.y) &&
			       (Min.z <= Other.Max.z && Max.z >= Other.Min.z);
		}
	};
}
