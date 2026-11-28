#pragma once

#include "CoreMinimal.h"
#include "ChaosVehicleWheel.h"
#include "VVTundraWheels.generated.h"

/**
 * Front wheel of the VV pickup.
 *
 * SpringRate is N/m at the corner: 2.6 t body, 60/40 weight split, ~1.4 Hz ride
 * frequency front, damping ratio 0.38 keeps a single overshoot on a curb.
 * 31 degrees of steering matches the measured lock-to-lock of the truck model.
 */
UCLASS()
class VV_API UVVTundraFrontWheel : public UChaosVehicleWheel
{
	GENERATED_BODY()

public:
	UVVTundraFrontWheel();
};

/** Rear wheel: softer spring, more droop, handbrake and drive torque enabled. */
UCLASS()
class VV_API UVVTundraRearWheel : public UChaosVehicleWheel
{
	GENERATED_BODY()

public:
	UVVTundraRearWheel();
};
