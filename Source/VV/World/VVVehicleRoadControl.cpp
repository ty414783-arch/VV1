#include "VVTundraPawn.h"
#include "Nevada/VVNevadaWorld.h"

float AVVTundraPawn::ForwardThrottle(float Pedal, float SpeedCms) const
{
	const float Condition = FMath::GetMappedRangeValueClamped(FVector2f(.05f, .75f),
		FVector2f(.60f, 1.f), StructuralIntegrity);
	const float Limit = SpeedLimitCms * Condition;
	const float Fade = FMath::SmoothStep(Limit - 135.f, Limit + 150.f, SpeedCms);
	return FMath::Clamp(Pedal, 0.f, 1.f) * (1.f - Fade);
}

bool AVVTundraPawn::IsOrdinaryRoadContact(AActor* Other, const FHitResult& Hit, float Impulse) const
{
	if (Hit.ImpactNormal.Z > .86f && Impulse < 320000.f) return true;
	if (!Cast<AVVNevadaWorld>(Other) || Hit.ImpactNormal.Z < .82f || Impulse > 850000.f) return false;
	const FVector Velocity = GetVelocity();
	return Velocity.Z > -360.f && FMath::Abs(FVector::DotProduct(Velocity, Hit.ImpactNormal)) < 480.f;
}
