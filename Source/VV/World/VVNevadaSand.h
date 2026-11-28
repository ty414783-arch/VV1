// Stores local loose sand response for a vehicle. Distances are in Unreal centimetres.
// The terrain mesh remains fixed; this state drives per-wheel sink and airborne grains.
#pragma once

#include "CoreMinimal.h"

struct FVVLooseSand
{
	struct FWheel
	{
		FVector2D Rut = FVector2D::ZeroVector;
		float Sink = 0.f;
		float AppliedSink = 0.f;
		float AppliedSoftness = 0.f;
		float Spray = 0.f;
		float Dust = 0.f;
	};

	struct FGrain
	{
		FVector Position = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		float Age = 0.f;
		float Life = 0.f;
		float Size = 0.f;
	};

	static constexpr int32 GrainCount = 192;
	FWheel Wheels[4];
	TArray<FGrain> Grains;
	TArray<FTransform> GrainTransforms;
	int32 NextGrain = 0;
	float Traction = 1.f;
};
