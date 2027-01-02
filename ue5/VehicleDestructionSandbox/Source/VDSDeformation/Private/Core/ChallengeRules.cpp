#include "Core/ChallengeRules.h"
#include "Core/BotAim.h"
#include "Core/TrafficLayout.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace VDS
{
	namespace
	{
		struct MedalRow
		{
			ChallengeMode Mode;
			int Layout;
			double Medals[4];
		};

		// Provisional, not fitted: judged from one to three runs each, and scaled by the number of vehicles where there
		// were none. Replace with the output of tools/playtest/fit_medals.py after 20 runs per driver.
		const MedalRow MedalTable[] = {
			{ ChallengeMode::PileUp, 0, { 450000.0, 620000.0, 800000.0, 1000000.0 } },
			{ ChallengeMode::PileUp, 1, { 450000.0, 620000.0, 800000.0, 1000000.0 } },
			{ ChallengeMode::PileUp, 2, { 200000.0, 300000.0, 400000.0, 550000.0 } },
			{ ChallengeMode::PileUp, 3, { 300000.0, 450000.0, 600000.0, 800000.0 } },
			{ ChallengeMode::PileUp, 4, { 80000.0, 130000.0, 190000.0, 280000.0 } },
			{ ChallengeMode::PileUp, 5, { 200000.0, 350000.0, 550000.0, 850000.0 } },
			{ ChallengeMode::PileUp, 6, { 300000.0, 600000.0, 1000000.0, 1600000.0 } },
			{ ChallengeMode::RushHour, 0, { 450000.0, 650000.0, 850000.0, 1100000.0 } },
			{ ChallengeMode::RushHour, 1, { 450000.0, 650000.0, 850000.0, 1100000.0 } },
			{ ChallengeMode::Roadblock, 0, { 300000.0, 500000.0, 750000.0, 1000000.0 } },
			{ ChallengeMode::Roadblock, 1, { 300000.0, 500000.0, 750000.0, 1000000.0 } },
			{ ChallengeMode::SetPiece, 2, { 100000.0, 150000.0, 220000.0, 300000.0 } },
			{ ChallengeMode::SetPiece, 3, { 350000.0, 500000.0, 650000.0, 850000.0 } },
		};

		constexpr double PartValue = 850.0;  // as ChainReactionScorer
		constexpr double GlassValue = 320.0;
		constexpr float QuietRatio = 0.001f; // less than this is resting contact, not a crash
		constexpr float LoopJumpCm = 2000.0f;

		constexpr float MovingCmPerSec = 200.0f;
		constexpr float SetOffCmPerSec = 500.0f; // over this, the player has driven off
		constexpr float StandingCmPerSec = 100.0f;
		constexpr float InboundRangeCm = 15000.0f;
		constexpr float RollingRangeCm = 6000.0f; // a moving wreck with nothing this close ahead is left to roll
		constexpr float PathMarginCm = 20.0f;
		constexpr float FallenZCm = -300.0f;
		constexpr float ClosedWithinCm = 6000.0f; // of the junction, either way along the road
		constexpr float LaneMiddleHalfCm = 60.0f;

		/** Half the box's width along a unit axis. */
		float Reach(const OrientedBox& Box, const Vec3& Axis)
		{
			return Box.Half.x * std::fabs(Dot(Box.Axis[0], Axis))
				+ Box.Half.y * std::fabs(Dot(Box.Axis[1], Axis))
				+ Box.Half.z * std::fabs(Dot(Box.Axis[2], Axis));
		}
	}

	namespace
	{
		/** Whether the box, seen from above at whatever tilt, overlaps a rectangle on the road. */
		bool CoversGround(const OrientedBox& Box, float MinX, float MaxX, float MinY, float MaxY)
		{
			const float Half[3] = { Box.Half.x, Box.Half.y, Box.Half.z };
			const float Dx = Box.Centre.x - (MinX + MaxX) * 0.5f;
			const float Dy = Box.Centre.y - (MinY + MaxY) * 0.5f;
			const auto Separates = [&](float X, float Y)
			{
				float Wide = std::fabs(X) * (MaxX - MinX) * 0.5f + std::fabs(Y) * (MaxY - MinY) * 0.5f;
				for (int i = 0; i < 3; ++i) Wide += Half[i] * std::fabs(Box.Axis[i].x * X + Box.Axis[i].y * Y);
				return std::fabs(Dx * X + Dy * Y) >= Wide;
			};
			// Separating axis test: the rectangle's sides and the edges of the box's shadow.
			if (Separates(1.0f, 0.0f) || Separates(0.0f, 1.0f)) return false;
			for (const Vec3& Axis : Box.Axis)
			{
				if (Axis.x * Axis.x + Axis.y * Axis.y > 1e-6f && Separates(-Axis.y, Axis.x)) return false;
			}
			return true;
		}
	}

	bool IsRoadClosed(const ChallengeVehicle* Vehicles, size_t Count, float JunctionX)
	{
		for (const float LaneY : Road::LaneY)
		{
			const bool bShut = std::any_of(Vehicles, Vehicles + Count, [=](const ChallengeVehicle& V)
			{
				return V.bWreck && V.Box.Centre.z >= FallenZCm && LengthSq(V.Velocity) <= MovingCmPerSec * MovingCmPerSec
					&& CoversGround(V.Box, JunctionX - ClosedWithinCm, JunctionX + ClosedWithinCm,
						LaneY - LaneMiddleHalfCm, LaneY + LaneMiddleHalfCm);
			});
			if (!bShut) return false;
		}
		return true;
	}

	bool ModeSupportsLayout(ChallengeMode Mode, int Layout)
	{
		if (Layout < 0 || Layout >= ChallengeLayoutCount) return false;
		switch (Mode)
		{
		case ChallengeMode::RushHour:
		case ChallengeMode::Roadblock: return Layout <= 1;
		case ChallengeMode::SetPiece: return Layout == 2 || Layout == 3;
		default: return true;
		}
	}

	ChallengeSpec GetChallengeSpec(ChallengeMode Mode, int Layout)
	{
		ChallengeSpec Out;
		Out.Mode = Mode;
		Out.Layout = Layout;
		switch (Mode)
		{
		case ChallengeMode::PileUp:
			Out.MaxBlastsPerRun = 2;
			Out.BlastWreckBonus = 25000.0; // a first guess, to be tuned
			break;
		case ChallengeMode::RushHour:
			Out.WrecksPerBlast = 4;
			Out.MaxBlastsPerRun = -1;
			Out.DriveSeconds = 90.0f;
			Out.ChainSeconds = 6.0f; // a first guess, to be tuned
			break;
		case ChallengeMode::Roadblock:
			Out.MaxBlastsPerRun = 2;
			// First guesses, to be tuned.
			Out.EscapesAllowed = 8;
			Out.EscapeGraceSeconds = 6.0f;
			break;
		case ChallengeMode::SetPiece:
			Out.Budget = 10;
			break;
		default:
			break;
		}
		for (const MedalRow& Row : MedalTable)
		{
			if (Row.Mode != Mode || Row.Layout != Layout) continue;
			for (int i = 0; i < 4; ++i) Out.Medals[i] = Row.Medals[i];
		}
		// 40% of bronze, to the nearest 5,000.
		if (Mode == ChallengeMode::PileUp) Out.TargetBonus = std::round(Out.Medals[0] * 0.4 / 5000.0) * 5000.0;
		return Out;
	}

	int MedalForScore(const ChallengeSpec& Spec, double Score)
	{
		int Medal = 0;
		while (Medal < 4 && Spec.Medals[Medal] > 0.0 && Score >= Spec.Medals[Medal]) ++Medal;
		return Medal;
	}

	float GetWreckRatio(VehicleCategory Category)
	{
		constexpr int Count = static_cast<int>(VehicleCategory::Lorry) + 1;
		static const std::vector<float> Ratios = []
		{
			std::vector<float> Out;
			for (int c = 0; c < Count; ++c)
			{
				const VehicleSpec Hit = GetVehicleSpec(static_cast<VehicleCategory>(c));
				const Vec3 Size = Hit.DimensionsMeters;
				const Vec3 Points[3] = { { 0.0f, -Size.y * 0.1f, Size.z * 0.5f }, { 0.0f, -Size.y * 0.1f, -Size.z * 0.5f }, { Size.x * 0.5f, 0.0f, Size.z * 0.11f } };
				const Vec3 Pushes[3] = { { 0.0f, 0.0f, -1.0f }, { 0.0f, 0.0f, 1.0f }, { -1.0f, 0.0f, 0.0f } };
				const float CarKg = GetVehicleSpec(VehicleCategory::Car).MassKg;
				// The game gives 1.3 times the real push.
				const float PushNs = 1.3f * CarKg * Hit.MassKg / (CarKg + Hit.MassKg) * (60.0f / 3.6f);
				constexpr int Contacts = 2; // as the game reports a crash, in more than one push
				float Sum = 0.0f;
				for (int Face = 0; Face < 3; ++Face)
				{
					DeformationLattice Lattice(static_cast<VehicleCategory>(c), 7, 4, 11);
					for (int i = 0; i < Contacts; ++i)
					{
						ImpactEvent Event;
						Event.LocalPoint = Points[Face];
						Event.LocalDirection = Pushes[Face];
						Event.ImpulseNs = PushNs / Contacts;
						Event.ContactRadius = 1.15f;
						Event.TimeSeconds = 1.0f + 0.02f * static_cast<float>(i);
						Lattice.ApplyImpact(Event);
					}
					Sum += Lattice.GetTotalDamageRatio();
				}
				Out.push_back(std::clamp(Sum / 3.0f, 0.0001f, 0.05f));
			}
			return Out;
		}();
		const int Index = static_cast<int>(Category);
		return Index >= 0 && Index < Count ? Ratios[static_cast<size_t>(Index)] : 0.05f;
	}

	int SetPieceCost(int Brush)
	{
		static const int Costs[8] = { 1, 1, 2, 4, 5, 2, 1, 3 };
		return (Brush >= 0 && Brush < 8) ? Costs[Brush] : 0;
	}

	bool BoxesWithin(const OrientedBox& A, const OrientedBox& B, float Gap)
	{
		const Vec3 Between = B.Centre - A.Centre;
		const float HalfA[3] = { A.Half.x + Gap * 0.5f, A.Half.y + Gap * 0.5f, A.Half.z + Gap * 0.5f };
		const float HalfB[3] = { B.Half.x + Gap * 0.5f, B.Half.y + Gap * 0.5f, B.Half.z + Gap * 0.5f };
		auto Separates = [&](const Vec3& Axis)
		{
			float Reach = 0.0f;
			for (int i = 0; i < 3; ++i)
			{
				Reach += HalfA[i] * std::fabs(Dot(A.Axis[i], Axis)) + HalfB[i] * std::fabs(Dot(B.Axis[i], Axis));
			}
			return std::fabs(Dot(Between, Axis)) > Reach;
		};

		// Separating axis test: the face normals of both boxes and the crosses of their edges.
		for (int i = 0; i < 3; ++i)
		{
			if (Separates(A.Axis[i]) || Separates(B.Axis[i])) return false;
			for (int j = 0; j < 3; ++j)
			{
				const Vec3& U = A.Axis[i];
				const Vec3& V = B.Axis[j];
				const Vec3 Cross(U.y * V.z - U.z * V.y, U.z * V.x - U.x * V.z, U.x * V.y - U.y * V.x);
				if (LengthSq(Cross) > 1e-6f && Separates(Cross)) return false;
			}
		}
		return true;
	}

	bool IsInPath(const ChallengeVehicle& Mover, const OrientedBox& Target, float RangeCm)
	{
		const Vec3 Flat(Mover.Velocity.x, Mover.Velocity.y, 0.0f);
		if (LengthSq(Flat) < 1.0f) return false;
		const Vec3 To = Target.Centre - Mover.Box.Centre;
		// Most targets are too far off to be both in range and in line. The half sizes added up are never less than a box's reach.
		const float Furthest = RangeCm + Mover.Box.Half.x + Mover.Box.Half.y + Mover.Box.Half.z
			+ Target.Half.x + Target.Half.y + Target.Half.z + PathMarginCm;
		if (To.x * To.x + To.y * To.y > Furthest * Furthest) return false;
		const Vec3 Ahead = Normalized(Flat);
		const Vec3 Side(-Ahead.y, Ahead.x, 0.0f);
		const float Along = Dot(To, Ahead);
		return Along > 0.0f && Along <= RangeCm
			&& std::fabs(Dot(To, Side)) <= Reach(Mover.Box, Side) + Reach(Target, Side) + PathMarginCm;
	}

	ChallengeFacts GetChallengeFacts(const ChallengeVehicle* Vehicles, size_t Count)
	{
		ChallengeFacts Facts;
		Facts.bMovingTrafficLeft = false;
		for (size_t i = 0; i < Count; ++i)
		{
			const ChallengeVehicle& Mover = Vehicles[i];
			if (Mover.Box.Centre.z < FallenZCm || LengthSq(Mover.Velocity) <= MovingCmPerSec * MovingCmPerSec) continue;
			if (!Mover.bWreck)
			{
				if (Mover.bPlayer) continue;
				Facts.bMovingTrafficLeft = true;
			}
			// Once a fact is known there is nothing more to look for.
			if (Mover.bWreck ? Facts.bDamagedMoving : Facts.bTrafficInbound) continue;
			for (size_t j = 0; j < Count; ++j)
			{
				const ChallengeVehicle& Other = Vehicles[j];
				if (i == j || Other.Box.Centre.z < FallenZCm) continue;
				if (Mover.bWreck)
				{
					Facts.bDamagedMoving |= IsInPath(Mover, Other.Box, RollingRangeCm);
				}
				else if (Other.bWreck)
				{
					Facts.bTrafficInbound |= IsInPath(Mover, Other.Box, InboundRangeCm);
				}
			}
		}
		return Facts;
	}

	Vec3 ContactDirection(const OrientedBox& A, const OrientedBox& B)
	{
		const Vec3 Between = B.Centre - A.Centre;
		Vec3 Best(1.0f, 0.0f, 0.0f);
		float Widest = -1e9f;
		for (const OrientedBox* Box : { &A, &B })
		{
			for (int i = 0; i < 3; ++i)
			{
				Vec3 Axis(Box->Axis[i].x, Box->Axis[i].y, 0.0f);
				const float Length = std::sqrt(Dot(Axis, Axis));
				if (Length < 0.5f) continue; // up or down
				Axis = Axis * (1.0f / Length);
				const float Along = Dot(Between, Axis);
				const float Gap = std::fabs(Along) - Reach(A, Axis) - Reach(B, Axis);
				if (Gap <= Widest) continue;
				Widest = Gap;
				Best = Along < 0.0f ? Axis * -1.0f : Axis;
			}
		}
		return Best;
	}

	void ChallengeRun::Start(const ChallengeSpec& InSpec)
	{
		Reset();
		Spec = InSpec;
		State = ChallengeState::Ready;
	}

	void ChallengeRun::Reset()
	{
		*this = ChallengeRun();
	}

	void ChallengeRun::RecordDamage(const ChallengeDamage& Damage)
	{
		if (!IsRunning()) return;
		if (Damage.AddedRatio <= 0.0f && Damage.Parts == 0 && Damage.Glass == 0) return;
		if (Damage.AddedRatio > QuietRatio || Damage.Parts > 0 || Damage.Glass > 0) QuietSeconds = 0.0f;

		if (!bDriven && (Damage.bTouchedByPlayer || Damage.bIsPlayer)) bStruck = true;
		// The player's own damage, from a barrier or a hard landing, involves nobody.
		if (Damage.bTouchedByPlayer && !Damage.bIsPlayer) SetInvolved();
		Vehicle& Hit = Vehicles[Damage.VehicleId];
		if (Damage.bIsPlayer) return;

		const float Added = std::max(0.0f, Damage.AddedRatio);
		const float Before = Hit.Ratio;
		Hit.Ratio = std::min(1.0f, Hit.Ratio + Added);
		const float WreckAt = Damage.WreckRatio > 0.0f ? Damage.WreckRatio : Spec.WreckRatio;
		if (!bInvolved) return;
		if (!IsChainLive())
		{
			// Wrecked for nothing: it shows that there is a crash, but can't be counted later.
			Hit.InvolvedRatio += Added;
			if (Hit.InvolvedRatio < WreckAt && Damage.Parts == 0) return;
			Hit.bWrecked = true;
			State = ChallengeState::Live;
			return;
		}

		if (Spec.Mode == ChallengeMode::SetPiece && Damage.bTouchedByPlayer && !Hit.bTouched)
		{
			// Only what the chain reaches counts, so take back what it had already scored.
			DamageValue -= Hit.Value;
			if (Hit.bCounted) --Wrecks;
			Hit.Value = 0.0;
			Hit.bCounted = false;
			Hit.bTouched = true;
		}
		if (!Hit.bTouched)
		{
			const double Value = Damage.BaseValue * static_cast<double>(Hit.Ratio - Before)
				+ static_cast<double>(Damage.Parts) * PartValue + static_cast<double>(Damage.Glass) * GlassValue;
			Hit.Value += Value;
			DamageValue += Value;
		}

		Hit.InvolvedRatio += Added;
		if (Hit.bWrecked || (Hit.InvolvedRatio < WreckAt && Damage.Parts == 0)) return;
		Hit.bWrecked = true;
		// Even a vehicle that does not count shows that there is a crash.
		State = ChallengeState::Live;
		if (Hit.bTouched) return;
		Hit.bCounted = true;
		++Wrecks;
		if (Damage.VehicleId == TargetId && Spec.TargetBonus > 0.0) bTargetWrecked = true;
		if (LastBlastAt >= 0.0f && Elapsed - LastBlastAt <= Spec.BlastWindowSeconds)
		{
			++BlastCaught;
			BestBlast = std::max(BestBlast, ++LastBlastCaught);
		}
		const bool bMoreAllowed = Spec.MaxBlastsPerRun < 0 || BlastsUsed + BlastsHeld < Spec.MaxBlastsPerRun;
		if (bMoreAllowed && BlastsHeld < Spec.MaxBlastsHeld && Wrecks % Spec.WrecksPerBlast == 0)
		{
			++BlastsHeld;
		}
	}

	void ChallengeRun::SetTarget(uint32_t VehicleId)
	{
		if (!bTargetWrecked) TargetId = VehicleId;
	}

	void ChallengeRun::NoteInput(float Throttle, bool bBoost)
	{
		if (!IsRunning() || (std::fabs(Throttle) <= DrivenInput && !bBoost)) return;
		bDriven = true;
		LastInputAt = Elapsed;
	}

	void ChallengeRun::NotePosition(const Vec3& Position)
	{
		if (!IsRunning()) return;
		if (!bStartKnown)
		{
			StartPosition = Position;
			bStartKnown = true;
			return;
		}
		const float X = Position.x - StartPosition.x;
		const float Y = Position.y - StartPosition.y;
		if (!bStruck && X * X + Y * Y > DrivenMoveCm * DrivenMoveCm) bDriven = true;
	}

	void ChallengeRun::NoteVelocity(const Vec3& Velocity, float DeltaSeconds)
	{
		if (!IsRunning()) return;
		const float Speed = std::sqrt(Velocity.x * Velocity.x + Velocity.y * Velocity.y);
		const bool bOwnBlast = LastBlastAt >= 0.0f && Elapsed - LastBlastAt < 0.5f;
		if (LastSpeed >= 0.0f && !bOwnBlast && Speed - LastSpeed > ShoveCmPerSec + EngineCmPerSec2 * DeltaSeconds) ShovedAt = Elapsed;
		LastSpeed = Speed;
		if (Speed > SetOffCmPerSec) bSetOff = true;
		StoodSeconds = bSetOff && Speed < StandingCmPerSec ? StoodSeconds + DeltaSeconds : 0.0f;
	}

	void ChallengeRun::NoteFreshCar()
	{
		Contacts.clear();
		LastSpeed = -1.0f;
		ShovedAt = -1000.0f;
		FreshAt = Elapsed;
		bSetOff = false;
		StoodSeconds = 0.0f;
		++FreshCars;
	}

	void ChallengeRun::SetInvolved()
	{
		if (!IsRunning()) return;
		if (!bDriven)
		{
			bStruck = true;
			return;
		}
		if (!bInvolved) KeepChain();
		bInvolved = true;
	}

	ContactVerdict ChallengeRun::NoteContact(uint32_t VehicleId, const Vec3& PlayerVelocity, const Vec3& VehicleVelocity, const Vec3& Towards)
	{
		ContactVerdict Out;
		if (!IsRunning()) return Out;
		const auto Added = Contacts.try_emplace(VehicleId);
		Contact& Met = Added.first->second;
		const bool bNew = Added.second || Elapsed - Met.TouchedAt > ContactGapSeconds;
		Met.TouchedAt = Elapsed;
		if (!bNew)
		{
			if (Elapsed <= Met.ShovingUntil) ShovedAt = Elapsed;
			return Out;
		}

		const float Own = Dot(PlayerVelocity, Towards);
		const float Theirs = -Dot(VehicleVelocity, Towards);
		const bool bTheirs = Theirs >= OwnHitCmPerSec && Theirs > Own;
		const bool bDriving = bDriven && Elapsed - LastInputAt <= OwnHitInputSeconds && Elapsed - ShovedAt > ShovedSeconds;
		if (bTheirs) ShovedAt = Elapsed;
		Met.ShovingUntil = bTheirs ? Elapsed + PushSeconds : -1.0f;
		const float Speed = std::sqrt(PlayerVelocity.x * PlayerVelocity.x + PlayerVelocity.y * PlayerVelocity.y);
		const bool bOwn = bTheirs ? Speed >= OwnPathCmPerSec : Own >= OwnHitCmPerSec && Own + Theirs >= OwnHitCmPerSec;
		Out = { true, !Met.bHit && bDriving && bOwn, bDriving, Met.bHit, Own, Theirs, Speed };
		if (!Out.bCounted) return Out;
		Met.bHit = true;
		KeepChain();
		return Out;
	}

	void ChallengeRun::TrackRoadVehicle(uint32_t VehicleId, float PastJunctionCm, bool bYielded)
	{
		if (Spec.Mode != ChallengeMode::Roadblock || !IsRunning()) return;
		const bool bShort = PastJunctionCm < 0.0f;
		const auto Added = RoadVehicles.try_emplace(VehicleId);
		RoadVehicle& Tracked = Added.first->second;
		// Back far short of the junction after passing it: gone round the loop, so a new vehicle.
		const bool bGoneRound = Tracked.bPastJunction && PastJunctionCm < -LoopJumpCm;
		if (bGoneRound) Tracked = RoadVehicle();
		if (Added.second || bGoneRound || State == ChallengeState::Ready) Tracked.bCanEscape = bShort;
		Tracked.bPastJunction |= !bShort;
		if (!Tracked.bPassed && PastJunctionCm > RoadblockLinePastJunctionCm)
		{
			Tracked.bPassed = true;
			if (Tracked.bCanEscape) VehiclePassed(VehicleId, bYielded);
		}
	}

	void ChallengeRun::VehiclePassed(uint32_t VehicleId, bool bYielded)
	{
		if (Spec.Mode != ChallengeMode::Roadblock || State != ChallengeState::Live
			|| GetEscapeCountdown() > 0.0f || IsWreck(VehicleId, bYielded)) return;
		QuietSeconds = 0.0f;
		if (++Escapes >= Spec.EscapesAllowed) Finish(ChallengeEnd::Escapes);
	}

	bool ChallengeRun::TryBlast()
	{
		if (State != ChallengeState::Live || bFinalSettle || BlastsHeld <= 0) return false;
		--BlastsHeld;
		++BlastsUsed;
		LastBlastAt = Elapsed;
		LastBlastCaught = 0;
		KeepChain();
		QuietSeconds = 0.0f;
		return true;
	}

	void ChallengeRun::Tick(float DeltaSeconds, const ChallengeFacts& Facts)
	{
		if (!IsRunning() || DeltaSeconds <= 0.0f) return;
		Elapsed += DeltaSeconds;
		QuietSeconds += DeltaSeconds;
		if (Spec.ChainSeconds > 0.0f)
		{
			ChainSpell = IsChainLive() ? ChainSpell + DeltaSeconds : 0.0f;
			BestChainSeconds = std::max(BestChainSeconds, ChainSpell);
		}
		const bool bSettled = QuietSeconds >= Spec.SettleSeconds && !Facts.bDamagedMoving && !Facts.bTrafficInbound;

		if (Spec.DriveSeconds > 0.0f)
		{
			if (bFinalSettle)
			{
				FinalElapsed += DeltaSeconds;
				if (bSettled || FinalElapsed >= Spec.FinalSettleSeconds) Finish(ChallengeEnd::TimeUp);
			}
			else if (Elapsed >= Spec.DriveSeconds)
			{
				if (State == ChallengeState::Ready)
				{
					Finish(ChallengeEnd::NoCrash);
					return;
				}
				bFinalChain = IsChainLive();
				bFinalSettle = true;
				bFinalBlastPending = true;
				QuietSeconds = 0.0f;
			}
			return;
		}

		if (State == ChallengeState::Ready)
		{
			if (Elapsed >= Spec.CommitSeconds) Finish(ChallengeEnd::NoCrash);
			return;
		}
		LiveElapsed += DeltaSeconds;
		// Traffic that queues or creeps past can look inbound for ever. At 70 km/h it covers the whole range in this time.
		const bool bQuiet = QuietSeconds >= Spec.QuietEndSeconds && StoodSeconds >= Spec.QuietEndSeconds && !Facts.bDamagedMoving;
		if (Spec.Mode == ChallengeMode::Roadblock)
		{
			// Traffic still to come keeps the run open; once none is left the crash is allowed to finish.
			if (bQuiet || (!Facts.bMovingTrafficLeft && bSettled)) Finish(ChallengeEnd::NoTraffic);
		}
		else if (bSettled || bQuiet)
		{
			Finish(ChallengeEnd::Settled);
		}
		if (State == ChallengeState::Live && LiveElapsed >= Spec.LiveCapSeconds) Finish(ChallengeEnd::Cap);
	}

	bool ChallengeRun::ConsumeFinalBlast()
	{
		const bool bFire = bFinalBlastPending;
		bFinalBlastPending = false;
		return bFire;
	}

	void ChallengeRun::Finish(ChallengeEnd Reason)
	{
		State = ChallengeState::Finished;
		EndReason = Reason;
		if (Spec.Mode == ChallengeMode::Roadblock && Reason != ChallengeEnd::NoCrash)
		{
			EndBonus = Spec.EscapeBonus * static_cast<double>(std::max(0, Spec.EscapesAllowed - Escapes));
		}
	}

	bool ChallengeRun::IsWreck(uint32_t VehicleId, bool bYielded) const
	{
		const auto Found = Vehicles.find(VehicleId);
		return Found != Vehicles.end() && (bYielded || Found->second.bWrecked);
	}

	double ChallengeRun::GetScore() const
	{
		if (EndReason == ChallengeEnd::NoCrash) return 0.0;
		return DamageValue + static_cast<double>(Wrecks) * Spec.WreckBonus + GetBlastBonus() + GetTargetBonus() + EndBonus;
	}

	float ChallengeRun::GetEscapeCountdown() const
	{
		return State == ChallengeState::Live ? std::max(0.0f, Spec.EscapeGraceSeconds - LiveElapsed) : 0.0f;
	}

	float ChallengeRun::GetTimeLeft() const
	{
		const float Left = Spec.DriveSeconds > 0.0f ? Spec.DriveSeconds - Elapsed
			: State == ChallengeState::Live ? Spec.LiveCapSeconds - LiveElapsed
			: Spec.CommitSeconds - Elapsed;
		return std::max(0.0f, Left);
	}

	ChallengeMedal ChallengeRun::GetMedal() const
	{
		if (EndReason == ChallengeEnd::NoCrash) return ChallengeMedal::None;
		return static_cast<ChallengeMedal>(MedalForScore(Spec, GetScore()));
	}

	double ChallengeRun::GetToNextMedal() const
	{
		const int Next = static_cast<int>(GetMedal());
		return Next < 4 ? std::max(0.0, Spec.Medals[Next] - GetScore()) : 0.0;
	}

	bool IsMarkLeftBehind(float PlayerX, float PlayerY, float PlayerHeadingDeg, float MarkX, float MarkY, int Layout)
	{
		if (Layout == Layouts::TBone || Layout == Layouts::SlipRoad) return false;
		const float Heading = PlayerHeadingDeg * 3.14159265f / 180.0f;
		return (MarkX - PlayerX) * std::cos(Heading) + (MarkY - PlayerY) * std::sin(Heading) < -1000.0f;
	}

	uint32_t PickTarget(const TargetCandidate* Vehicles, size_t Count, float PlayerX, float PlayerY,
		float PlayerHeadingDeg, int Layout, int Attempt)
	{
		static constexpr float DegToRad = 3.14159265f / 180.0f;
		static constexpr float CarHalfWidthCm = 100.0f;
		const float ForwardX = std::cos(PlayerHeadingDeg * DegToRad);
		const float ForwardY = std::sin(PlayerHeadingDeg * DegToRad);
		const bool bJunction = Layout == Layouts::TBone || Layout == Layouts::SlipRoad;
		// On a slip road or side road the player has no lane among the traffic yet.
		const bool bHasLane = std::fabs(PlayerY) <= Road::HalfW;
		const bool bAllParked = std::all_of(Vehicles, Vehicles + Count, [](const TargetCandidate& V) { return V.bParked; });

		std::vector<const TargetCandidate*> Fit;
		std::vector<const TargetCandidate*> Brief; // fit, but here and gone
		const TargetCandidate* Nearest[2] = {}; // in another lane, in the player's
		float NearestSquared[2] = {};
		for (size_t i = 0; i < Count; ++i)
		{
			const TargetCandidate& V = Vehicles[i];
			if (V.Id == 0 || V.bDamaged || (V.bParked && !bAllParked)) continue;

			// A parked vehicle across its lane, between it and the player, puts it out of reach.
			const bool bBlocked = std::any_of(Vehicles, Vehicles + Count, [&V, PlayerX](const TargetCandidate& Wall)
			{
				if (!Wall.bParked || (Wall.X - PlayerX) * (V.X - Wall.X) <= 0.0f) return false;
				const float HalfY = std::fabs(std::sin(Wall.HeadingDeg * DegToRad)) * Wall.HalfLengthCm
					+ std::fabs(std::cos(Wall.HeadingDeg * DegToRad)) * Wall.HalfWidthCm;
				return std::fabs(Wall.Y - V.Y) < HalfY + CarHalfWidthCm;
			});
			if (bBlocked) continue;

			const float Dx = V.X - PlayerX;
			const float Dy = V.Y - PlayerY;
			const bool bOwnLane = bHasLane && std::fabs(V.Y) <= Road::HalfW && NearLaneIndex(V.Y) == NearLaneIndex(PlayerY);
			bool bAhead = Dx * ForwardX + Dy * ForwardY > 0.0f;
			bool bInReach = true;
			bool bBrief = false;
			if (bJunction && !V.bParked)
			{
				// Ahead means still short of where its way crosses the player's, which is due in about the player's time.
				const float PlayerCm = ForwardY > 0.01f ? Dy / ForwardY : -1.0f;
				const float ToCrossCm = (PlayerX + PlayerCm * ForwardX - V.X) * (std::cos(V.HeadingDeg * DegToRad) < 0.0f ? -1.0f : 1.0f);
				bAhead = PlayerCm > 0.0f && ToCrossCm > 0.0f;
				const float Share = bAhead && V.SpeedMps > 0.1f ? (ToCrossCm / (V.SpeedMps * 100.0f)) / PlayerSecondsTo(PlayerCm) : 0.0f;
				bInReach = Share >= 0.6f && Share <= 1.6f;
			}
			else if (!bJunction)
			{
				// Along the road: one that takes over 10 s to catch is marked only when none is nearer.
				const float Along = std::cos((V.HeadingDeg - PlayerHeadingDeg) * DegToRad);
				bInReach = SecondsToCatch(Dx * ForwardX + Dy * ForwardY, V.SpeedMps * 100.0f * Along, 0.92f) <= 10.0f;
				// Oncoming: it must not be past the player before there is time to get going and reach it.
				bBrief = !V.bParked && Along < -0.5f && Dx * ForwardX + Dy * ForwardY < V.SpeedMps * 100.0f * 5.0f;
			}
			if (!bAhead) continue;

			const int Own = bOwnLane ? 1 : 0;
			const float Squared = Dx * Dx + Dy * Dy;
			if (!Nearest[Own] || Squared < NearestSquared[Own])
			{
				Nearest[Own] = &V;
				NearestSquared[Own] = Squared;
			}
			if (bInReach && !bOwnLane) (bBrief ? Brief : Fit).push_back(&V);
		}

		if (Fit.empty()) Fit = Brief;
		if (!Fit.empty())
		{
			// By place, which stays the same from one restart to the next, unlike the ids.
			std::sort(Fit.begin(), Fit.end(), [](const TargetCandidate* A, const TargetCandidate* B)
			{
				return A->X != B->X ? A->X < B->X : A->Y != B->Y ? A->Y < B->Y : A->Id < B->Id;
			});
			return Fit[static_cast<size_t>(std::max(0, Attempt)) % Fit.size()]->Id;
		}
		return Nearest[0] ? Nearest[0]->Id : Nearest[1] ? Nearest[1]->Id : 0;
	}
}
