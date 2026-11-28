#include "VVTundraWheels.h"

UVVTundraFrontWheel::UVVTundraFrontWheel()
{
	AxleType = EAxleType::Front;
	WheelRadius = 37.0f;
	WheelWidth = 28.5f;
	WheelMass = 21.f;

	// Speed-governed 36-deg steering lock: crisp low-speed turn-in without high-speed twitchiness
	MaxSteerAngle = 36.f;
	bAffectedBySteering = true;
	bAffectedByBrake = true;
	bAffectedByHandbrake = false;
	bAffectedByEngine = true;
	bABSEnabled = true;
	bTractionControlEnabled = true;

	CorneringStiffness = 2250.f;
	FrictionForceMultiplier = 3.10f;
	SideSlipModifier = 1.0f;
	SlipThreshold = 24.f;
	SkidThreshold = 24.f;
	MaxWheelspinRotation = 95.f;

	MaxBrakeTorque = 6200.f;
	MaxHandBrakeTorque = 0.f;

	// Spherecast + plush near-critically damped supercar suspension -> zero seam hopping!
	SuspensionAxis = FVector(0.f, 0.f, -1.f);
	SuspensionForceOffset = FVector(0.f, 0.f, 2.f);
	SuspensionMaxRaise = 11.f;
	SuspensionMaxDrop = 14.f;
	SpringRate = 275.f;
	SpringPreload = 85.f;
	SuspensionDampingRatio = 0.88f;
	WheelLoadRatio = 0.50f;
	SuspensionSmoothing = 6;
	RollbarScaling = 0.86f;
	SweepShape = ESweepShape::Spherecast;
	SweepType = ESweepType::SimpleSweep;
}

UVVTundraRearWheel::UVVTundraRearWheel()
{
	AxleType = EAxleType::Rear;
	WheelRadius = 37.5f;
	WheelWidth = 30.5f;
	WheelMass = 23.f;

	MaxSteerAngle = 0.f;
	bAffectedBySteering = false;
	bAffectedByBrake = true;
	bAffectedByHandbrake = true;
	bAffectedByEngine = true;
	bABSEnabled = true;
	bTractionControlEnabled = true;

	// Higher rear lateral grip than front -> rock-solid high-speed stability (no spinouts!),
	// while Spacebar handbrake (9600 Nm) still kicks out smooth controllable drifts on demand!
	CorneringStiffness = 2950.f;
	FrictionForceMultiplier = 3.70f;
	SideSlipModifier = 1.05f;
	SlipThreshold = 26.f;
	SkidThreshold = 22.f;
	MaxWheelspinRotation = 105.f;

	MaxBrakeTorque = 4600.f;
	MaxHandBrakeTorque = 9600.f;

	SuspensionAxis = FVector(0.f, 0.f, -1.f);
	SuspensionForceOffset = FVector(0.f, 0.f, 2.f);
	SuspensionMaxRaise = 11.f;
	SuspensionMaxDrop = 14.f;
	SpringRate = 295.f;
	SpringPreload = 90.f;
	SuspensionDampingRatio = 0.90f;
	WheelLoadRatio = 0.50f;
	SuspensionSmoothing = 6;
	RollbarScaling = 0.88f;
	SweepShape = ESweepShape::Spherecast;
	SweepType = ESweepType::SimpleSweep;
}
