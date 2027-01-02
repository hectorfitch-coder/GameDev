// How the player's car steers, grips and brakes. Plain C++, so tools/native-bench can drive it without Unreal.
#pragma once

#include "TrafficLayout.h"

namespace VDS
{
	/** Distances in cm, angles in radians, forces in kg cm/s2. Forward is +X, right is +Y, and a right turn is positive. */
	struct CarHandlingSpec
	{
		float MassKg = 1450.0f;
		float YawInertia = 2.86e7f;   // kg cm2
		float WheelBaseCm = 288.0f;
		float GripG = 1.09f;          // the tyres' peak sideways grip in g, on a road of friction 1
		float DriveAccelCm = 1480.0f; // at full throttle on a road of friction 1; nitro and engine damage included
		float RoadFriction = 0.92f;
	};

	struct CarWheel
	{
		float X = 0.0f; // from the centre of mass
		float Y = 0.0f;
		bool bGrounded = true;
		bool bFront = false;
		bool bJammed = false;       // crushed against the body: cannot turn
		float LoadShare = 0.25f;    // of the car's weight
		float SurfaceScale = 1.0f;  // oil, or a blown tyre
	};

	struct CarMotion
	{
		float Forward = 0.0f; // of the centre of mass, cm/s
		float Right = 0.0f;
		float YawRate = 0.0f;
	};

	struct CarControls
	{
		float Throttle = 0.0f; // below zero brakes, then reverses
		float Steer = 0.0f;    // raw: keys go straight to 1
		float SteerBias = 0.0f; // the pull of bent steering
		bool bHandbrake = false;
	};

	/** What carries over from frame to frame. */
	struct CarHandlingState
	{
		float Steer = 0.0f;         // the smoothed input
		float SteerRad = 0.0f;      // where the front wheels point
		float HandbrakeSlide = 0.0f; // 1 with the handbrake on, then fades as the back tyres grip again
	};

	struct CarForces
	{
		float Forward[4] = {};
		float Right[4] = {};
		float SlipRad[4] = {};   // slip angle, for skid marks and screech
		bool bSliding[4] = {};   // jammed, or held by the handbrake
		float YawTorque = 0.0f;  // stability control, kg cm2/s2
	};

	/** Peak grip in g for a VehicleCategory. */
	VDS_CORE_API float CarGripG(int Category);
	/** Share of peak grip at a slip angle: rises to 1, then falls a little as the tyre slides. */
	VDS_CORE_API float TyreCurve(float SlipRad);
	/** The most sideways acceleration to ask for at this speed, cm/s2. */
	VDS_CORE_API float CornerAccel(float GripG, float RoadFriction, float SpeedCm);
	/** How far the front wheels turn at full steering. Less at speed, so that holding a key never asks for more than the tyres have. */
	VDS_CORE_API float MaxSteerRad(float GripG, float RoadFriction, float WheelBaseCm, float SpeedCm);
	/**
	 * The mean forces to hold for the whole frame. Works through the frame in short steps, so the car behaves the same at
	 * 20 frames a second as at 120.
	 */
	VDS_CORE_API CarForces StepCarHandling(const CarHandlingSpec& Spec, const CarWheel (&Wheels)[4], const CarMotion& Motion,
		const CarControls& Controls, CarHandlingState& State, float Seconds);
}
