// The drawn crash effects: marker pen, spray paint or chalk in place of the realistic smoke, fire and sparks.
// Works out flat shapes as quads. M_VDS_Drawn (tools/assets/crash_fx/build_drawn_material.py) gives them their edges.
#pragma once

#include "DeformationMath.h"
#include <cstdint>
#include <string>
#include <vector>

namespace VDS
{
	enum class CrashStyle : std::uint8_t
	{
		Realistic,
		Marker,
		SprayPaint,
		ChalkAndTape,
		Count
	};

	/** How the material shapes a quad. */
	enum class DrawnShape : std::uint8_t
	{
		Disc,
		Star,
		Stroke,
		Flame
	};

	struct DrawnQuad
	{
		/** Corners in order round the quad. U is -1 to 1 across; V is -1 to 1, or 0 to 1 from the start of a stroke. */
		Vec3 Corner[4];
		float U[4];
		float V[4];
		float R = 1.0f;
		float G = 1.0f;
		float B = 1.0f;
		float A = 1.0f;
		DrawnShape Shape = DrawnShape::Disc;
		/** 0 to 1. Gives each shape its own wobble and a star its own points. */
		float Seed = 0.0f;
	};

	struct DrawnView
	{
		Vec3 Place;
		Vec3 Right;
		Vec3 Up;
		Vec3 Forward;
		/** The width of one pixel of a 1080-line picture for each cm of distance. */
		float PixelPerCm = 0.00104f;
	};

	/** A puff of smoke or a flame, as the realistic effects move it. */
	struct DrawnPuff
	{
		Vec3 Place;
		float RadiusCm = 50.0f;
		/** 0 when new to 1 when gone. */
		float Age = 0.0f;
		float Alpha = 1.0f;
		float Seed = 0.0f;
		bool bFlame = false;
		/** How light the realistic smoke is: 0 for burning oil, 1 for tyres. */
		float Light = 1.0f;
	};

	struct DrawnSpark
	{
		Vec3 Head;
		Vec3 Tail;
		float Age = 0.0f;
		float Seed = 0.0f;
	};

	class DrawnEffects
	{
	public:
		static constexpr int MaxBursts = 12;
		static constexpr int MaxOutlines = 40;
		static constexpr int MaxSparksDrawn = 60;
		static constexpr float BurstSeconds = 0.55f;
		static constexpr float LabelSeconds = 1.6f;
		static constexpr float ExplosionSeconds = 1.8f;
		/** Softer knocks get no burst, and only harder ones a number. */
		static constexpr float MinBurstMps = 4.0f;
		static constexpr float MinLabelMps = 9.0f;

		VDS_CORE_API void Clear();
		VDS_CORE_API void AddImpact(const Vec3& Place, float DeltaVMps);
		/** A contact too soon after another to show on its own: it only makes a fresh burst nearby bigger. */
		VDS_CORE_API void RaiseImpact(const Vec3& Place, float DeltaVMps);
		VDS_CORE_API void AddExplosion(const Vec3& Place, float RadiusCm);

		/**
		 * Chalk round a wreck that has come to rest, on the ground at its corners, and how far it went from where it was
		 * struck. A wreck that moves on is drawn again where it stops. Returns false if nothing changed.
		 */
		VDS_CORE_API bool OutlineWreck(std::uint64_t Id, const Vec3 (&Corners)[4], float SlidMetres);
		VDS_CORE_API void RemoveOutline(std::uint64_t Id);

		VDS_CORE_API void Update(float Seconds);

		/** Adds everything for one frame, in the order it must be drawn. Puffs come far to near. */
		VDS_CORE_API void Build(CrashStyle Style, const DrawnView& View, const std::vector<DrawnPuff>& Puffs,
			const std::vector<DrawnSpark>& Sparks, std::vector<DrawnQuad>& Out) const;

		/** Whether this style draws smoke and fire itself. Chalk and Tape leaves them realistic. */
		static bool DrawsSmoke(CrashStyle Style) { return Style == CrashStyle::Marker || Style == CrashStyle::SprayPaint; }

		int NumBursts() const { return static_cast<int>(Bursts.size()); }
		int NumOutlines() const { return static_cast<int>(Outlines.size()); }

	private:
		struct Burst
		{
			Vec3 Place;
			float RadiusCm = 100.0f;
			float Age = 0.0f;
			float Seed = 0.0f;
			/** How hard the hit was, as the size stops growing. */
			float Strength = 0.0f;
			bool bExplosion = false;
			std::string Label;
		};
		struct Outline
		{
			std::uint64_t Id = 0;
			Vec3 Corners[4];
			float SlidMetres = 0.0f;
		};

		void AddBurst(const Vec3& Place, float RadiusCm, std::string Label, float Strength, bool bExplosion);
		/** One crash is many contacts: they share a burst, which only the hardest sets. False if there is none to share. */
		bool RaiseBurst(const Vec3& Place, float RadiusCm, const std::string& Label, float Strength, bool bExplosion);
		/** One crash shows one number, the hardest hit's. True if this hit is that, and then the others' are cleared. */
		bool TakesNumber(const Vec3& Place, float Strength, const Burst* Self);

		std::vector<Burst> Bursts;
		std::vector<Outline> Outlines;
		std::uint32_t Count = 0;
	};
}
