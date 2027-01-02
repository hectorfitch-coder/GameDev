// Unit tests for the drawn crash effects core (zero Unreal Engine dependencies).
#include "Core/DrawnEffects.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace
{
	int gPassed = 0;
	int gFailed = 0;

	void Check(bool Condition, const char* Name)
	{
		Condition ? ++gPassed : ++gFailed;
		(Condition ? std::cout : std::cerr) << (Condition ? "[PASS] " : "[FAIL] ") << Name << "\n";
	}

	VDS::DrawnView View()
	{
		VDS::DrawnView Out;
		Out.Place = { -800.0f, 0.0f, 200.0f };
		Out.Forward = { 1.0f, 0.0f, 0.0f };
		Out.Right = { 0.0f, 1.0f, 0.0f };
		Out.Up = { 0.0f, 0.0f, 1.0f };
		return Out;
	}

	std::vector<VDS::DrawnQuad> Build(const VDS::DrawnEffects& Effects, VDS::CrashStyle Style, int Puffs = 0, int Sparks = 0)
	{
		std::vector<VDS::DrawnPuff> Smoke(static_cast<std::size_t>(Puffs));
		for (VDS::DrawnPuff& Puff : Smoke) Puff.Age = 0.4f;
		std::vector<VDS::DrawnSpark> Flying(static_cast<std::size_t>(Sparks));
		for (VDS::DrawnSpark& Spark : Flying) Spark.Head = { 0.0f, 50.0f, 50.0f };
		std::vector<VDS::DrawnQuad> Out;
		Effects.Build(Style, View(), Smoke, Flying, Out);
		return Out;
	}

	bool AllFinite(const std::vector<VDS::DrawnQuad>& Quads)
	{
		for (const VDS::DrawnQuad& Quad : Quads)
		{
			for (const VDS::Vec3& Corner : Quad.Corner)
			{
				if (!std::isfinite(Corner.x + Corner.y + Corner.z)) return false;
			}
			if (!(Quad.A > 0.0f && Quad.A <= 1.0f) || !(Quad.Seed >= 0.0f && Quad.Seed <= 1.0f)) return false;
		}
		return true;
	}
}

int main()
{
	using VDS::CrashStyle;
	std::cout << "=== Drawn effects core tests ===\n";
	const CrashStyle Drawn[] = { CrashStyle::Marker, CrashStyle::SprayPaint, CrashStyle::ChalkAndTape };

	VDS::DrawnEffects Effects;
	Effects.AddImpact({}, 3.0f);
	Effects.AddImpact({}, NAN);
	Check(Effects.NumBursts() == 0, "Soft knocks and bad numbers draw nothing");
	Effects.AddImpact({}, 12.0f);
	Effects.AddImpact({ 100.0f, 0.0f, 0.0f }, 17.0f);
	Check(Effects.NumBursts() == 1, "Contacts of one crash share a burst");
	Effects.AddImpact({ 2000.0f, 0.0f, 0.0f }, 12.0f);
	Check(Effects.NumBursts() == 2, "A crash elsewhere gets its own");

	Check(Build(Effects, CrashStyle::Realistic, 5, 9).empty(), "Realistic draws nothing here");
	for (const CrashStyle Style : Drawn)
	{
		const auto Quads = Build(Effects, Style, 5, 9);
		Check(!Quads.empty() && AllFinite(Quads), "Each drawn style gives sound shapes");
	}
	Check(Build(VDS::DrawnEffects(), CrashStyle::ChalkAndTape, 5).empty(), "Chalk leaves the smoke realistic");
	Check(!Build(VDS::DrawnEffects(), CrashStyle::Marker, 5).empty(), "Marker draws the smoke");

	std::vector<VDS::DrawnPuff> Engine(1);
	Engine[0].Place = View().Place + View().Forward * 120.0f;
	Engine[0].RadiusCm = 60.0f;
	Engine[0].Age = 0.4f;
	Engine[0].bFlame = true;
	std::vector<VDS::DrawnQuad> Burning;
	VDS::DrawnEffects().Build(CrashStyle::Marker, View(), Engine, {}, Burning);
	Check(!Burning.empty(), "A burning engine shows from the driver's seat");

	VDS::DrawnEffects Repeated;
	Repeated.AddImpact({}, 20.0f);
	Repeated.Update(0.4f);
	const std::size_t One = Build(Repeated, CrashStyle::SprayPaint).size();
	Repeated.AddImpact({}, 20.0f);
	Repeated.Update(0.4f);
	Check(Build(Repeated, CrashStyle::SprayPaint).size() <= One, "A second hit in the same place takes the number over");

	// 20, a soft 5, then 12 that shares the soft one's burst: one number, and it stays the hardest's.
	VDS::DrawnEffects Mixed;
	VDS::DrawnEffects Alone;
	Mixed.AddImpact({}, 20.0f);
	Mixed.Update(0.4f);
	Mixed.AddImpact({}, 5.0f);
	Mixed.Update(0.05f);
	Mixed.AddImpact({}, 12.0f);
	Mixed.Update(0.6f);
	Alone.AddImpact({}, 20.0f);
	Alone.Update(1.05f);
	Check(Build(Mixed, CrashStyle::SprayPaint).size() == Build(Alone, CrashStyle::SprayPaint).size(), "Later, softer hits add no number");

	// Both are at the largest size, but 31 m/s is 112 km/h and has a digit more than 90.
	VDS::DrawnEffects Harder;
	Harder.AddImpact({}, 25.0f);
	const std::size_t Two = Build(Harder, CrashStyle::SprayPaint).size();
	Harder.AddImpact({}, 31.0f);
	VDS::DrawnEffects Hardest;
	Hardest.AddImpact({}, 31.0f);
	Check(Two != Build(Hardest, CrashStyle::SprayPaint).size() && Build(Harder, CrashStyle::SprayPaint).size() == Build(Hardest, CrashStyle::SprayPaint).size(), "The number is the hardest hit's");

	VDS::DrawnEffects Raised;
	Raised.RaiseImpact({}, 20.0f);
	Check(Build(Raised, CrashStyle::SprayPaint).empty(), "A left-out contact starts no burst");
	Raised.AddImpact({}, 12.0f);
	Raised.RaiseImpact({}, 31.0f);
	Check(Build(Raised, CrashStyle::SprayPaint).size() == Build(Hardest, CrashStyle::SprayPaint).size(), "But it raises the one there");

	// Two crashes far apart each keep a number, but the picture shows one.
	VDS::DrawnEffects Apart;
	Apart.AddImpact({}, 12.0f);
	Apart.AddImpact({ 0.0f, 5000.0f, 0.0f }, 31.0f);
	Apart.Update(0.65f);
	Hardest.Update(0.65f);
	Check(Build(Apart, CrashStyle::SprayPaint).size() == Build(Hardest, CrashStyle::SprayPaint).size(), "The picture shows one number");

	// A pile-up of more hits than there are bursts keeps the number of the hardest.
	VDS::DrawnEffects Pile;
	Pile.AddImpact({}, 31.0f);
	for (int i = 1; i <= 20; ++i) Pile.AddImpact({ 0.0f, 400.0f * static_cast<float>(i % 9 + 1), 200.0f * static_cast<float>(i) }, 12.0f);
	Pile.Update(0.65f);
	Check(Build(Pile, CrashStyle::SprayPaint).size() == Build(Hardest, CrashStyle::SprayPaint).size(), "A pile-up keeps the hardest number");

	// An explosion near the camera: its puffs stay low enough to be in the picture.
	VDS::DrawnEffects Blast;
	Blast.AddExplosion({}, 900.0f);
	Blast.Update(0.3f);
	float Top = 0.0f;
	for (const VDS::DrawnQuad& Quad : Build(Blast, CrashStyle::Marker))
	{
		for (const VDS::Vec3& Corner : Quad.Corner)
		{
			const VDS::Vec3 Seen = Corner - View().Place;
			Top = std::max(Top, VDS::Dot(Seen, View().Up) / (VDS::Dot(Seen, View().Forward) * View().PixelPerCm));
		}
	}
	Check(Top > 0.0f && Top < 540.0f, "A near explosion is in the picture");

	// A door hit beside the driver: the number keeps its size and stays in the picture.
	VDS::DrawnEffects Beside;
	Beside.AddImpact(View().Place + View().Forward * 25.0f - View().Right * 90.0f - View().Up * 60.0f, 31.0f);
	Beside.Update(0.65f);
	bool bInside = true;
	for (const VDS::DrawnQuad& Quad : Build(Beside, CrashStyle::SprayPaint))
	{
		for (const VDS::Vec3& Corner : Quad.Corner)
		{
			const VDS::Vec3 Seen = Corner - View().Place;
			const float Ahead = VDS::Dot(Seen, View().Forward) * View().PixelPerCm;
			bInside = bInside && std::fabs(VDS::Dot(Seen, View().Right)) < 1000.0f * Ahead && std::fabs(VDS::Dot(Seen, View().Up)) < 560.0f * Ahead;
		}
	}
	Check(bInside, "A number beside the camera stays in the picture");

	const VDS::DrawnEffects None;
	Check(Build(None, CrashStyle::SprayPaint, 0, 5).size() == 5 && Build(None, CrashStyle::SprayPaint, 0, 400).size() <= 60, "A few sparks are all drawn, and a shower is thinned");

	const VDS::Vec3 Corners[4] = { { 0, 0, 0 }, { 450, 0, 0 }, { 450, 190, 0 }, { 0, 190, 0 } };
	VDS::Vec3 Moved[4];
	for (int i = 0; i < 4; ++i) Moved[i] = Corners[i] + VDS::Vec3{ 200.0f, 0.0f, 0.0f };
	VDS::DrawnEffects Wrecks;
	Check(Wrecks.OutlineWreck(7, Corners, 31.0f) && !Wrecks.OutlineWreck(7, Corners, 31.0f), "A still wreck is outlined once");
	Check(Wrecks.OutlineWreck(7, Moved, 33.0f) && Wrecks.NumOutlines() == 1, "One that moved is outlined afresh");
	Check(Build(Wrecks, CrashStyle::Marker).empty() && !Build(Wrecks, CrashStyle::ChalkAndTape).empty(), "Only chalk shows outlines");
	for (std::uint64_t Id = 100; Id < 200; ++Id) Wrecks.OutlineWreck(Id, Corners, 1.0f);
	Check(Wrecks.NumOutlines() == VDS::DrawnEffects::MaxOutlines, "Outlines are limited");
	Wrecks.RemoveOutline(199);
	Check(Wrecks.NumOutlines() == VDS::DrawnEffects::MaxOutlines - 1, "One can be rubbed out");

	for (int i = 0; i < 60; ++i) Effects.AddExplosion({ 5000.0f * static_cast<float>(i), 0.0f, 0.0f }, 500.0f);
	Check(Effects.NumBursts() == VDS::DrawnEffects::MaxBursts, "Bursts are limited");
	Effects.Update(VDS::DrawnEffects::ExplosionSeconds);
	Check(Effects.NumBursts() == 0, "And all go");

	std::cout << "\nSummary: " << gPassed << " passed, " << gFailed << " failed.\n";
	return gFailed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
