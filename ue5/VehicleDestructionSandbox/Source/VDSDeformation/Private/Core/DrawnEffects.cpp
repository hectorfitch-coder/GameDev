#include "Core/DrawnEffects.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace VDS
{
	namespace
	{
		constexpr float TwoPi = 6.2831853f;

		struct Ink
		{
			float R, G, B;
		};
		// Linear values of the game's own yellow, ink, white and orange, and of the spray cans.
		constexpr Ink Black{ 0.006f, 0.007f, 0.007f };
		constexpr Ink White{ 1.0f, 1.0f, 1.0f };
		constexpr Ink Shade{ 0.62f, 0.67f, 0.72f };
		constexpr Ink Yellow{ 1.0f, 0.54f, 0.004f };
		constexpr Ink Cream{ 1.0f, 0.92f, 0.57f };
		constexpr Ink Orange{ 1.0f, 0.10f, 0.014f };
		constexpr Ink Pink{ 1.0f, 0.078f, 0.35f };
		constexpr Ink Violet{ 0.20f, 0.045f, 1.0f };
		constexpr Ink Cyan{ 0.016f, 0.74f, 1.0f };
		constexpr Ink Lime{ 0.58f, 1.0f, 0.027f };
		constexpr Ink Rose{ 1.0f, 0.028f, 0.156f };
		constexpr Ink Amber{ 1.0f, 0.32f, 0.014f };
		constexpr Ink Lemon{ 1.0f, 0.90f, 0.147f };
		constexpr Ink Soot{ 0.045f, 0.045f, 0.055f };
		constexpr Ink SootLit{ 0.13f, 0.13f, 0.15f };
		constexpr Ink Plum{ 0.035f, 0.008f, 0.09f };
		constexpr Ink PlumLit{ 0.13f, 0.02f, 0.25f };

		/** In three steps, as a pen has no greys between. */
		Ink Between(const Ink& Dark, const Ink& Light, float Part)
		{
			const float T = Part < 0.33f ? 0.0f : Part < 0.66f ? 0.5f : 1.0f;
			return { Dark.R + (Light.R - Dark.R) * T, Dark.G + (Light.G - Dark.G) * T, Dark.B + (Light.B - Dark.B) * T };
		}

		/** Whole from 9 m away to gone at 3 m, so that the gaps between drawn puffs show what the player is driving at. */
		float NearSize(float DistanceCm)
		{
			return Clamp((DistanceCm - 300.0f) / 600.0f, 0.0f, 1.0f);
		}

		/** The same number from 0 to 1 every time for a seed and a use. */
		float Pick(float Seed, int Use)
		{
			const float Value = std::sin(Seed * 127.1f + static_cast<float>(Use) * 311.7f) * 43758.547f;
			return Value - std::floor(Value);
		}

		Vec3 Cross3(const Vec3& A, const Vec3& B)
		{
			return { A.y * B.z - A.z * B.y, A.z * B.x - A.x * B.z, A.x * B.y - A.y * B.x };
		}

		class Pen
		{
		public:
			Pen(const DrawnView& InView, std::vector<DrawnQuad>& InOut) : View(InView), Out(InOut) {}

			float PixelAt(const Vec3& Place) const
			{
				return std::max(20.0f, Length(Place - View.Place)) * View.PixelPerCm;
			}

			void Card(DrawnShape Shape, const Vec3& Place, float HalfWidth, float HalfHeight, float Roll, const Ink& Colour, float Alpha, float Seed)
			{
				if (Alpha <= 0.0f) return;
				const float Cos = std::cos(Roll);
				const float Sin = std::sin(Roll);
				const Vec3 Across = (View.Right * Cos + View.Up * Sin) * HalfWidth;
				const Vec3 Upward = (View.Up * Cos - View.Right * Sin) * HalfHeight;
				DrawnQuad Quad;
				Quad.Corner[0] = Place - Across - Upward;
				Quad.Corner[1] = Place + Across - Upward;
				Quad.Corner[2] = Place + Across + Upward;
				Quad.Corner[3] = Place - Across + Upward;
				constexpr float Us[4] = { -1.0f, 1.0f, 1.0f, -1.0f };
				constexpr float Vs[4] = { -1.0f, -1.0f, 1.0f, 1.0f };
				std::copy(Us, Us + 4, Quad.U);
				std::copy(Vs, Vs + 4, Quad.V);
				Finish(Quad, Shape, Colour, Alpha, Seed);
			}

			/** A line from one point to another, facing the camera or lying on the ground. */
			void Line(const Vec3& From, const Vec3& To, float StartWidth, float EndWidth, const Ink& Colour, float Alpha, float Seed, bool bOnGround = false)
			{
				if (Alpha <= 0.0f) return;
				const Vec3 Along = To - From;
				const Vec3 Normal = bOnGround ? Vec3{ 0.0f, 0.0f, 1.0f } : View.Place - From;
				const Vec3 Side = Normalized(Cross3(Along, Normal), View.Right);
				DrawnQuad Quad;
				Quad.Corner[0] = From - Side * (StartWidth * 0.5f);
				Quad.Corner[1] = From + Side * (StartWidth * 0.5f);
				Quad.Corner[2] = To + Side * (EndWidth * 0.5f);
				Quad.Corner[3] = To - Side * (EndWidth * 0.5f);
				constexpr float Us[4] = { -1.0f, 1.0f, 1.0f, -1.0f };
				constexpr float Vs[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
				std::copy(Us, Us + 4, Quad.U);
				std::copy(Vs, Vs + 4, Quad.V);
				Finish(Quad, DrawnShape::Stroke, Colour, Alpha, Seed);
			}

		private:
			void Finish(DrawnQuad& Quad, DrawnShape Shape, const Ink& Colour, float Alpha, float Seed)
			{
				Quad.R = Colour.R;
				Quad.G = Colour.G;
				Quad.B = Colour.B;
				Quad.A = Alpha;
				Quad.Shape = Shape;
				Quad.Seed = Seed;
				Out.push_back(Quad);
			}

			const DrawnView& View;
			std::vector<DrawnQuad>& Out;
		};

		/** Handwriting, as lines in a box 0 to 2 across and 0 to 4 up. Each pair of digits is a point; a space lifts the pen. */
		const char* Strokes(char Letter)
		{
			switch (Letter)
			{
			case '0': return "0313042413110003";
			case '1': return "031410";
			case '2': return "0314230020";
			case '3': return "042412211000";
			case '4': return "140121 1310";
			case '5': return "24040213211000";
			case '6': return "140110211201";
			case '7': return "042410";
			case '8': return "1403211001231404";
			case '9': return "231403122310";
			case '.': return "1011";
			case 'k': return "0400 220120";
			case 'm': return "000212101222 2220";
			case 'h': return "0400 021220";
			case '/': return "0024";
			default: return "";
			}
		}

		constexpr float LetterStep = 2.9f;

		/** Writes from the middle of Place. Right and Up are one box unit long. */
		void Write(Pen& To, const std::string& Text, const Vec3& Place, const Vec3& Right, const Vec3& Up, float Width, const Ink& Colour,
			float Alpha, float Seed, bool bOnGround)
		{
			const Vec3 Start = Place - Right * (LetterStep * static_cast<float>(Text.size()) * 0.5f) - Up * 2.0f;
			for (std::size_t i = 0; i < Text.size(); ++i)
			{
				const Vec3 Corner = Start + Right * (LetterStep * static_cast<float>(i)) + Up * (0.5f * (Pick(Seed, static_cast<int>(i)) - 0.5f));
				bool bDown = false;
				Vec3 Last;
				for (const char* At = Strokes(Text[i]); *At;)
				{
					if (*At == ' ')
					{
						bDown = false;
						++At;
						continue;
					}
					const Vec3 Next = Corner + Right * static_cast<float>(At[0] - '0') + Up * static_cast<float>(At[1] - '0');
					if (bDown)
					{
						// A little past each end, so that the corners close.
						const Vec3 Past = Normalized(Next - Last, Right) * (Width * 0.3f);
						To.Line(Last - Past, Next + Past, Width, Width, Colour, Alpha, Seed, bOnGround);
					}
					Last = Next;
					bDown = true;
					At += 2;
				}
			}
		}

		std::string Rounded(float Value, const char* Unit)
		{
			char Text[32];
			std::snprintf(Text, sizeof(Text), "%d %s", static_cast<int>(std::lround(Value)), Unit);
			return Text;
		}

		float ImpactRadius(float DeltaVMps)
		{
			return Clamp(40.0f + 9.0f * DeltaVMps, 70.0f, 260.0f);
		}

		std::string ImpactLabel(float DeltaVMps)
		{
			return DeltaVMps >= DrawnEffects::MinLabelMps ? Rounded(DeltaVMps * 3.6f, "km/h") : std::string();
		}
	}

	void DrawnEffects::Clear()
	{
		Bursts.clear();
		Outlines.clear();
	}

	bool DrawnEffects::TakesNumber(const Vec3& Place, float Strength, const Burst* Self)
	{
		constexpr float SameCrashCm = 4000.0f;
		for (const Burst& Other : Bursts)
		{
			if (&Other != Self && !Other.Label.empty() && Other.Strength >= Strength && LengthSq(Other.Place - Place) < SameCrashCm * SameCrashCm) return false;
		}
		for (Burst& Other : Bursts)
		{
			if (&Other != Self && LengthSq(Other.Place - Place) < SameCrashCm * SameCrashCm) Other.Label.clear();
		}
		return true;
	}

	bool DrawnEffects::RaiseBurst(const Vec3& Place, float RadiusCm, const std::string& Label, float Strength, bool bExplosion)
	{
		for (Burst& Old : Bursts)
		{
			if (Old.bExplosion != bExplosion || Old.Age >= 0.35f || LengthSq(Old.Place - Place) >= 350.0f * 350.0f) continue;
			if (Strength > Old.Strength)
			{
				Old.Strength = Strength;
				Old.RadiusCm = RadiusCm;
				if (!Label.empty() && TakesNumber(Old.Place, Strength, &Old)) Old.Label = Label;
			}
			return true;
		}
		return false;
	}

	void DrawnEffects::AddBurst(const Vec3& Place, float RadiusCm, std::string Label, float Strength, bool bExplosion)
	{
		if (RaiseBurst(Place, RadiusCm, Label, Strength, bExplosion)) return;
		if (!Label.empty() && !TakesNumber(Place, Strength, nullptr)) Label.clear();
		if (static_cast<int>(Bursts.size()) >= MaxBursts)
		{
			// Explosions last longer and are seen from further off, and the number is there to be read: the oldest other hit goes.
			const auto Hit = std::find_if(Bursts.begin(), Bursts.end(), [](const Burst& Each) { return !Each.bExplosion && Each.Label.empty(); });
			Bursts.erase(Hit != Bursts.end() ? Hit : Bursts.begin());
		}
		Burst New;
		New.Place = Place;
		New.RadiusCm = RadiusCm;
		New.Strength = Strength;
		New.Seed = Pick(0.37f, static_cast<int>(++Count % 4096u));
		New.Label = std::move(Label);
		New.bExplosion = bExplosion;
		Bursts.push_back(std::move(New));
	}

	void DrawnEffects::AddImpact(const Vec3& Place, float DeltaVMps)
	{
		if (!(DeltaVMps >= MinBurstMps)) return;
		AddBurst(Place, ImpactRadius(DeltaVMps), ImpactLabel(DeltaVMps), DeltaVMps, false);
	}

	void DrawnEffects::RaiseImpact(const Vec3& Place, float DeltaVMps)
	{
		if (Bursts.empty() || !(DeltaVMps >= MinBurstMps)) return;
		RaiseBurst(Place, ImpactRadius(DeltaVMps), ImpactLabel(DeltaVMps), DeltaVMps, false);
	}

	void DrawnEffects::AddExplosion(const Vec3& Place, float RadiusCm)
	{
		AddBurst(Place, Clamp(RadiusCm * 0.8f, 200.0f, 900.0f), {}, RadiusCm, true);
	}

	bool DrawnEffects::OutlineWreck(std::uint64_t Id, const Vec3 (&Corners)[4], float SlidMetres)
	{
		auto Found = std::find_if(Outlines.begin(), Outlines.end(), [Id](const Outline& Mark) { return Mark.Id == Id; });
		if (Found != Outlines.end())
		{
			if (LengthSq(Found->Corners[0] - Corners[0]) < 30.0f * 30.0f && LengthSq(Found->Corners[2] - Corners[2]) < 30.0f * 30.0f) return false;
			Outlines.erase(Found);
		}
		if (static_cast<int>(Outlines.size()) >= MaxOutlines) Outlines.erase(Outlines.begin());
		Outline Mark;
		Mark.Id = Id;
		std::copy(Corners, Corners + 4, Mark.Corners);
		Mark.SlidMetres = SlidMetres;
		Outlines.push_back(Mark);
		return true;
	}

	void DrawnEffects::RemoveOutline(std::uint64_t Id)
	{
		Outlines.erase(std::remove_if(Outlines.begin(), Outlines.end(), [Id](const Outline& Mark) { return Mark.Id == Id; }), Outlines.end());
	}

	void DrawnEffects::Update(float Seconds)
	{
		for (Burst& Each : Bursts) Each.Age += Seconds;
		Bursts.erase(std::remove_if(Bursts.begin(), Bursts.end(),
			[](const Burst& Each) { return Each.Age >= (Each.bExplosion ? ExplosionSeconds : Each.Label.empty() ? BurstSeconds : LabelSeconds); }), Bursts.end());
	}

	void DrawnEffects::Build(CrashStyle Style, const DrawnView& View, const std::vector<DrawnPuff>& Puffs,
		const std::vector<DrawnSpark>& Sparks, std::vector<DrawnQuad>& Out) const
	{
		if (Style == CrashStyle::Realistic || Style >= CrashStyle::Count) return;
		Pen Draw(View, Out);
		const bool bMarker = Style == CrashStyle::Marker;
		const bool bSpray = Style == CrashStyle::SprayPaint;
		const bool bChalk = Style == CrashStyle::ChalkAndTape;

		if (bChalk)
		{
			for (const Outline& Mark : Outlines)
			{
				const float Seed = Pick(0.11f, static_cast<int>(Mark.Id % 997u));
				const Vec3 Middle = (Mark.Corners[0] + Mark.Corners[1] + Mark.Corners[2] + Mark.Corners[3]) * 0.25f;
				const float Width = std::max(14.0f, 3.5f * Draw.PixelAt(Middle));
				for (int i = 0; i < 4; ++i)
				{
					// Cut corners, as a hand goes round a car.
					const Vec3 A = Mark.Corners[i];
					const Vec3 B = Mark.Corners[(i + 1) % 4];
					const Vec3 C = Mark.Corners[(i + 2) % 4];
					const Vec3 Along = Normalized(B - A) * std::min(60.0f, Length(B - A) * 0.25f);
					const Vec3 Turn = Normalized(C - B) * std::min(60.0f, Length(C - B) * 0.25f);
					Draw.Line(A + Along, B - Along, Width, Width, White, 0.9f, Seed, true);
					Draw.Line(B - Along, B + Turn, Width, Width, White, 0.9f, Seed, true);
				}
				if (Mark.SlidMetres >= 3.0f)
				{
					// Beside the long side nearer the camera, to be read from there.
					const Vec3 SideA = (Mark.Corners[0] + Mark.Corners[1]) * 0.5f;
					const Vec3 SideB = (Mark.Corners[2] + Mark.Corners[3]) * 0.5f;
					const Vec3 Side = LengthSq(SideA - View.Place) < LengthSq(SideB - View.Place) ? SideA : SideB;
					const Vec3 Away = Normalized(Vec3{ View.Forward.x, View.Forward.y, 0.0f }, { 1.0f, 0.0f, 0.0f });
					const Vec3 Across = Normalized(Vec3{ View.Right.x, View.Right.y, 0.0f }, { 0.0f, 1.0f, 0.0f });
					const Vec3 Place = Side + Normalized(Side - Middle) * 190.0f;
					Write(Draw, Rounded(Mark.SlidMetres, "m"), Place, Across * 26.0f, Away * 48.0f, Width, Yellow, 0.95f, Seed, true);
				}
			}
		}

		if (DrawsSmoke(Style))
		{
			// All the outlines first and the fills last, so that a cloud has one edge round the whole of it.
			for (int Layer = 0; Layer < 3; ++Layer)
			{
				if (Layer == 0 && !bMarker) continue;
				for (const DrawnPuff& Puff : Puffs)
				{
					// Flat ink can't fade through grey without looking like smoke: it shrinks away instead.
					const float Shrink = Puff.Age < 0.65f ? 1.0f : std::sqrt(std::max(0.0f, (1.0f - Puff.Age) / 0.35f));
					const float Full = Puff.RadiusCm * (Puff.bFlame ? 0.75f : 0.62f) * Shrink * std::min(1.0f, 0.35f + Puff.Age * 9.0f);
					const float Distance = Length(Puff.Place - View.Place);
					// A burning engine is only a metre or so from the driver: its flames stay, at a size that leaves the road in view.
					// Smoke thins out near the camera: fast, as each puff is three cards deep. Only shrunk, it would be a scatter of balls.
					const float Near = Puff.bFlame ? 1.0f : NearSize(Distance - Full);
					const float Radius = Puff.bFlame ? std::min(Full, 0.12f * Distance) : Full * (0.6f + 0.4f * Near);
					if (Radius < 2.0f || Puff.Alpha < 0.04f || Near < 0.2f) continue;
					const float Alpha = Near * Near * Near * Clamp(Puff.Alpha * 8.0f, 0.0f, 1.0f) * (bSpray ? 0.9f : 1.0f);
					const float Edge = Clamp(3.5f * Draw.PixelAt(Puff.Place), 1.5f, 0.3f * Radius + 2.0f);
					const DrawnShape Shape = Puff.bFlame ? DrawnShape::Flame : DrawnShape::Disc;
					const float Tall = Puff.bFlame ? 1.5f : 1.0f;
					if (Layer == 0)
					{
						Draw.Card(Shape, Puff.Place, Radius + Edge, (Radius + Edge) * Tall, 0.0f, Black, Alpha, Puff.Seed);
					}
					else if (Layer == 1)
					{
						const Ink Under = Puff.bFlame ? (bMarker ? Orange : Rose) : (bMarker ? Between(Soot, Shade, Puff.Light) : Between(Plum, Violet, Puff.Light));
						Draw.Card(Shape, Puff.Place, Radius, Radius * Tall, 0.0f, Under, Alpha, Puff.Seed);
						// Now and then the paint runs.
						if (bSpray && !Puff.bFlame && Radius > 45.0f && Pick(Puff.Seed, 5) < 0.3f)
						{
							const Vec3 Top = Puff.Place + View.Right * (Radius * (Pick(Puff.Seed, 6) - 0.5f)) - View.Up * (Radius * 0.7f);
							Draw.Line(Top, Top - View.Up * (Radius * (0.4f + 1.3f * Puff.Age)), 0.10f * Radius, 0.07f * Radius, Violet, Alpha, Puff.Seed);
						}
					}
					else
					{
						const Ink Over = Puff.bFlame ? (bMarker ? Yellow : Lemon) : (bMarker ? Between(SootLit, White, Puff.Light) : Between(PlumLit, Pink, Puff.Light));
						const float Part = Puff.bFlame ? 0.55f : 0.82f;
						const Vec3 Lift = Puff.bFlame ? View.Up * (-0.35f * Radius) : View.Up * (0.15f * Radius) - View.Right * (0.11f * Radius);
						Draw.Card(Shape, Puff.Place + Lift, Radius * Part, Radius * Part * Tall, 0.0f, Over, Alpha, Puff.Seed);
					}
				}
			}
		}

		// Flat cards at the road would be cut off in a line. As Niagara's Camera Offset does, each burst is moved towards the
		// camera, and made smaller by as much, so that it looks the same size but stands in front of the ground.
		struct Front
		{
			Vec3 Place;
			float RadiusCm;
		};
		const auto BringForward = [&View](const Burst& Each)
		{
			const float Distance = std::max(1.0f, Length(Each.Place - View.Place));
			const float Radius = std::min(Each.RadiusCm, (Each.bExplosion ? 0.30f : 0.35f) * Distance); // never the whole picture
			// An explosion's place is on the ground, and its puffs are thrown upwards only.
			const Vec3 Lifted = Each.Place + Vec3{ 0.0f, 0.0f, (Each.bExplosion ? 0.32f : 0.6f) * Radius };
			const float Share = Clamp(1.0f - (Each.bExplosion ? 0.5f : 1.0f) * Radius / Distance, 0.5f, 1.0f);
			return Front{ View.Place + (Lifted - View.Place) * Share, Radius * Share };
		};

		// An explosion is a cluster of puffs, each with its own edge, that turn from fire to soot as they are thrown out.
		for (const Burst& Source : Bursts)
		{
			if (!Source.bExplosion || bChalk) continue;
			const Front At = BringForward(Source);
			Burst Each = Source;
			Each.Place = At.Place;
			Each.RadiusCm = At.RadiusCm;
			constexpr int Lumps = 11;
			const float T = Each.Age / ExplosionSeconds;
			const float Thrown = 1.0f - std::exp(-5.0f * T);
			// Each is finished before the next, so that the edges inside the cloud show too. The middle one comes last.
			for (int i = Lumps - 1; i >= 0; --i)
			{
				for (int Layer = bMarker ? 0 : 1; Layer < 3; ++Layer)
				{
					const float Angle = TwoPi * (static_cast<float>(i) + 1.4f * Pick(Each.Seed, 70 + i)) / static_cast<float>(Lumps - 1);
					const float Away = i == 0 ? 0.0f : 0.15f + 0.65f * Thrown * std::sqrt(Pick(Each.Seed, 90 + i));
					// Over the ground, where the lower half of a ball would be.
					const Vec3 Way = View.Right * std::cos(Angle) + View.Up * (0.05f + 0.75f * std::fabs(std::sin(Angle)));
					// They burn out and go one after another.
					const float Own = Clamp(T * (1.0f + 0.5f * Pick(Each.Seed, 110 + i)), 0.0f, 1.0f);
					const float Size = Each.RadiusCm * (0.30f + 0.18f * Pick(Each.Seed, 130 + i)) * std::min(1.0f, 0.4f + 8.0f * T)
						* (Own < 0.6f ? 1.0f : std::sqrt((1.0f - Own) / 0.4f));
					if (Size < 4.0f) continue;
					const Vec3 Place = Each.Place + Way * (Each.RadiusCm * Away) + View.Up * (Each.RadiusCm * 0.2f * T);
					const float Seed = Pick(Each.Seed, 150 + i);
					if (Layer == 0)
					{
						const float Edge = Clamp(4.0f * Draw.PixelAt(Place), 2.0f, 0.15f * Size + 2.0f);
						Draw.Card(DrawnShape::Disc, Place, Size + Edge, Size + Edge, 0.0f, Black, 1.0f, Seed);
					}
					else if (Layer == 1)
					{
						const Ink Under = Own < 0.16f ? (bMarker ? Orange : Rose) : (bMarker ? Soot : Plum);
						Draw.Card(DrawnShape::Disc, Place, Size, Size, 0.0f, Under, 1.0f, Seed);
					}
					else
					{
						const Ink Over = Own < 0.16f ? (bMarker ? Yellow : Lemon) : Own < 0.34f ? (bMarker ? Orange : Rose) : (bMarker ? SootLit : PlumLit);
						Draw.Card(DrawnShape::Disc, Place + View.Up * (0.14f * Size) - View.Right * (0.10f * Size), Size * 0.76f, Size * 0.76f, 0.0f, Over, 1.0f, Seed);
					}
				}
			}
		}

		for (const Burst& Source : Bursts)
		{
			if (Source.Age >= BurstSeconds || (Source.bExplosion && !bChalk)) continue;
			const Front At = BringForward(Source);
			Burst Each = Source;
			Each.Place = At.Place;
			Each.RadiusCm = At.RadiusCm;
			const float T = Each.Age / BurstSeconds;
			// Springs open past its size in the first tenth of a second, and then closes.
			const float Open = T < 0.18f ? 0.5f + 3.5f * T : T < 0.35f ? 1.13f - 0.76f * (T - 0.18f) : std::max(0.0f, 1.0f - std::pow((T - 0.35f) / 0.65f, 2.2f));
			const float Size = Each.RadiusCm * Open;
			if (Size < 4.0f) continue;
			const float Roll = TwoPi * Each.Seed;
			if (!bChalk)
			{
				if (bMarker)
				{
					const float Edge = Clamp(5.0f * Draw.PixelAt(Each.Place), 2.0f, 0.12f * Size + 2.0f);
					Draw.Card(DrawnShape::Star, Each.Place, Size + 2.0f * Edge, Size + 2.0f * Edge, Roll, Black, 1.0f, Each.Seed);
				}
				Draw.Card(DrawnShape::Star, Each.Place, Size, Size, Roll, bMarker ? Orange : Rose, 1.0f, Each.Seed);
				Draw.Card(DrawnShape::Star, Each.Place, Size * 0.72f, Size * 0.72f, Roll + 0.3f, bMarker ? Yellow : Amber, 1.0f, Pick(Each.Seed, 1));
				Draw.Card(DrawnShape::Star, Each.Place, Size * 0.44f, Size * 0.44f, Roll + 0.7f, bMarker ? Cream : Lemon, 1.0f, Pick(Each.Seed, 2));
			}
			const int Rays = bChalk ? 22 : 12;
			for (int i = 0; i < Rays; ++i)
			{
				const float Angle = TwoPi * (static_cast<float>(i) + 0.7f * Pick(Each.Seed, 20 + i)) / static_cast<float>(Rays);
				// Upwards only, as those below would be cut off by the road.
				const Vec3 Way = View.Right * std::cos(Angle) + View.Up * std::fabs(std::sin(Angle));
				const float Near = Each.RadiusCm * (bChalk ? 0.25f + 0.5f * T : 1.05f + 0.7f * T);
				const float Far = Near + Each.RadiusCm * (0.2f + 0.45f * Pick(Each.Seed, 50 + i)) * std::min(1.0f, 2.2f * (1.0f - T));
				const float Width = std::max(0.055f * Each.RadiusCm, (bChalk ? 6.0f : 4.0f) * Draw.PixelAt(Each.Place)) * (1.0f - 0.6f * T);
				const Ink Colour = i % 3 == 0 ? (bSpray ? Cyan : White) : (bSpray ? Lime : Yellow);
				if (bMarker)
				{
					const float Edge = 4.0f * Draw.PixelAt(Each.Place);
					Draw.Line(Each.Place + Way * (Near - Edge), Each.Place + Way * (Far + Edge), Width + 2.0f * Edge, Width * 0.3f + 2.0f * Edge, Black, 1.0f, Each.Seed);
				}
				Draw.Line(Each.Place + Way * Near, Each.Place + Way * Far, Width, Width * 0.3f, Colour, 1.0f, Pick(Each.Seed, i));
			}
		}

		// A few bold ones read better than a shower.
		const std::size_t SparkStep = 1 + Sparks.size() / MaxSparksDrawn;
		for (int Layer = bMarker ? 0 : 1; Layer < 2; ++Layer)
		{
			for (std::size_t i = 0; i < Sparks.size(); i += SparkStep)
			{
				const DrawnSpark& Spark = Sparks[i];
				// One beside the camera would cross the whole picture.
				const float Alpha = Clamp(Length(Spark.Head - View.Place) / 60.0f - 1.0f, 0.0f, 1.0f);
				const float Pixel = Draw.PixelAt(Spark.Head);
				const float Width = std::max(2.5f, 4.0f * Pixel) * (1.0f - 0.7f * Spark.Age);
				if (Layer == 0)
				{
					Draw.Line(Spark.Head, Spark.Tail, Width + 4.0f * Pixel, Width * 0.3f + 3.0f * Pixel, Black, Alpha, Spark.Seed);
				}
				else
				{
					Draw.Line(Spark.Head, Spark.Tail, Width, Width * 0.3f, bSpray ? (Spark.Seed < 0.5f ? Cyan : Lime) : (Spark.Seed < 0.35f ? White : Yellow), Alpha, Spark.Seed);
				}
			}
		}

		// One number in the picture, the hardest hit's.
		const Burst* Hardest = nullptr;
		for (const Burst& Each : Bursts)
		{
			const float Ahead = Dot(Each.Place - View.Place, View.Forward);
			if (Each.Label.empty() || Ahead < 12.0f || Ahead * View.PixelPerCm > 12.0f) continue; // behind, or beyond about 115 m
			if (!Hardest || Each.Strength > Hardest->Strength) Hardest = &Each;
		}
		for (const Burst& Source : Bursts)
		{
			if (&Source != Hardest) continue;
			const Front At = BringForward(Source);
			Burst Each = Source;
			Each.Place = At.Place;
			Each.RadiusCm = At.RadiusCm;
			const float T = Each.Age / LabelSeconds;
			// The same size on screen at any distance, as it is there to be read.
			const float Ahead = Dot(Each.Place - View.Place, View.Forward);
			if (Ahead < 12.0f) continue;
			const float Pixel = Ahead * View.PixelPerCm;
			const float Unit = 10.0f * Pixel * (T < 0.06f ? 0.5f + 10.0f * T : 1.0f);
			const float Alpha = Clamp((1.0f - T) * 4.0f, 0.0f, 1.0f);
			const Vec3 Right = (View.Right * 0.985f + View.Up * 0.17f) * Unit;
			const Vec3 Up = (View.Up * 0.985f - View.Right * 0.17f) * Unit;
			Vec3 Place = Each.Place + View.Up * (Each.RadiusCm * 1.55f + 45.0f * Pixel);
			// Kept under the top edge of a 1080-line picture.
			const Vec3 Seen = Place - View.Place;
			const float Highest = 0.85f * 540.0f * View.PixelPerCm * Dot(Seen, View.Forward) - 2.5f * Unit;
			Place = Place - View.Up * std::max(0.0f, Dot(Seen, View.Up) - Highest);
			// And inside its sides.
			const float Widest = std::max(0.0f, 0.95f * 960.0f * View.PixelPerCm * Dot(Seen, View.Forward) - 0.5f * LetterStep * Unit * static_cast<float>(Each.Label.size()));
			const float Across = Dot(Seen, View.Right);
			Place = Place + View.Right * (Clamp(Across, -Widest, Widest) - Across);
			// On a dark plate, as road signs, smoke and sky can all be behind it. As slanted as the menus' plates.
			const Vec3 Half = Right * (0.5f * LetterStep * static_cast<float>(Each.Label.size()) + 0.6f);
			const Vec3 Middle = Place - Right * 0.4f;
			Draw.Line(Middle - Half, Middle + Half, 6.4f * Unit, 6.4f * Unit, bSpray ? Plum : Black, 0.88f * Alpha, Each.Seed);
			Write(Draw, Each.Label, Place, Right, Up, 1.9f * Unit, bSpray ? Plum : Black, Alpha, Each.Seed, false);
			Write(Draw, Each.Label, Place, Right, Up, 0.9f * Unit, bSpray ? Lime : Yellow, Alpha, Each.Seed, false);
		}
	}
}
