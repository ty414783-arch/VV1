#include "VVNevadaSand.h"

#include "ChaosVehicleWheel.h"
#include "ChaosWheeledVehicleMovementComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Nevada/VVNevadaRoadGeometry.h"
#include "Nevada/VVNevadaWorld.h"
#include "VVFloridaGeo.h"
#include "VVTundraPawn.h"

namespace
{
	float SoftnessAt(const AVVNevadaWorld& Region, const FVector& Point, VVNevadaData::FSample& Ground)
	{
		const FVector2D XY(Point.X, Point.Y);
		if (!Region.TrySample(XY, Ground) || Ground.Water || Ground.Biome == 7 || Ground.Biome == 9)
			return 0.f;
		VVNevadaData::FRoadSample Road;
		if (Region.TryRoad(XY, 210.0, Road, Point.Z)
			&& Road.DistanceCm <= Road.HalfWidthCm + VVNevadaMesh::ShoulderWidthCm
			&& FMath::Abs(Road.DeckCm - Point.Z) < 110.0)
		{
			return 0.f;
		}
		if (Ground.Biome == 8) return 1.f;
		if (Ground.Biome != 2 || Ground.GroundCm > 6200.) return .14f;
		const float Deposit = VVFloridaGeo::ValueNoise2D(Point.X / 4200., Point.Y / 4200.);
		return FMath::Lerp(.13f, .38f, FMath::SmoothStep(.3f, .86f, Deposit));
	}

	FTransform HiddenGrain()
	{
		return FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector);
	}
}

void AVVTundraPawn::UpdateNevadaSand(float DeltaSeconds)
{
	const AVVNevadaWorld* Region = AVVNevadaWorld::FindActive(GetWorld());
	UChaosWheeledVehicleMovementComponent* Movement = Cast<UChaosWheeledVehicleMovementComponent>(GetVehicleMovement());
	if (!Region || !Movement || !GetMesh()) return;

	const FVector Velocity = GetVelocity().GetSafeNormal2D() * GetVelocity().Size2D();
	const float Speed = Velocity.Size2D();
	const float Throttle = bExternalInput ? FMath::Abs(ExternalThrottle) : FMath::Abs(CurrentThrottle);
	const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
	const FVector Side = GetActorRightVector().GetSafeNormal2D();
	float Drag = 0.f;
	float GripLoss = 0.f;
	for (int32 I = 0; I < 4 && I < Movement->GetNumWheels(); ++I)
	{
		FVVLooseSand::FWheel& S = Sand.Wheels[I];
		const FWheelStatus& Wheel = Movement->GetWheelState(I);
		const bool bTouching = IsOccupied() && !bWheelDetached[I] && Wheel.bInContact;
		VVNevadaData::FSample Ground;
		const float Soft = bTouching ? SoftnessAt(*Region, Wheel.ContactPoint, Ground) : 0.f;
		const FVector2D Patch(Wheel.ContactPoint.X, Wheel.ContactPoint.Y);
		const float Slip = FMath::Clamp(FMath::Abs(Wheel.SlipMagnitude) / 190.f, 0.f, 1.f);
		const bool bDriven = I >= 2;
		const bool bSameRut = FVector2D::DistSquared(S.Rut, Patch) < FMath::Square(85.0);
		const float Bite = bDriven ? FMath::Max(Slip, Wheel.bIsSlipping ? .7f : 0.f) : 0.f;
		const float Dig = bTouching && bSameRut && Speed < 475.f ? Throttle * Bite : 0.f;
		const float MaxSink = bDriven ? 16.f : 9.f;
		const float Depth = Soft * (bDriven ? 4.f : 3.f);
		S.Sink = FMath::Clamp(S.Sink + DeltaSeconds * Dig * 15.f * FMath::Square(Soft), 0.f, MaxSink * Soft);
		S.Sink = FMath::FInterpTo(S.Sink, Depth, DeltaSeconds, bSameRut && Dig > .15f ? .7f : 5.f);
		if (!bSameRut || Soft == 0.f) S.Rut = Patch;
		const float Grip = Soft * (.56f + .34f * S.Sink / MaxSink);
		GripLoss += Grip;
		Drag += Soft * (510.f + 270.f * S.Sink);

		if (Movement->Wheels.IsValidIndex(I) && Movement->Wheels[I]
			&& (FMath::Abs(S.AppliedSink - S.Sink) > .17f || FMath::Abs(S.AppliedSoftness - Grip) > .018f
				|| (Soft == 0.f && (S.AppliedSoftness > 0.f || S.AppliedSink > 0.f))))
		{
			const UChaosVehicleWheel* Original = Movement->Wheels[I]->GetClass()->GetDefaultObject<UChaosVehicleWheel>();
			Movement->SetWheelRadius(I, FMath::Max(15.f, Original->WheelRadius - S.Sink));
			Movement->SetWheelFrictionMultiplier(I, Original->FrictionForceMultiplier * (1.f - Grip));
			S.AppliedSink = S.Sink;
			S.AppliedSoftness = Grip;
		}
		if (Soft < .10f || (Speed < 50.f && Throttle < .10f)) continue;
		const float Load = Soft * FMath::Clamp(Speed / 1350.f + .88f * Bite * Throttle, 0.f, 1.35f);
		const FVector Contact(Patch, Ground.GroundCm + 3.4);
		if (!SandGrains)
		{
			SandGrains = NewObject<UInstancedStaticMeshComponent>(this, TEXT("NevadaSandGrains"));
			SandGrains->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
			if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr,
				TEXT("/Game/VV/Materials/M_VV_NevadaSandGrain.M_VV_NevadaSandGrain")))
				SandGrains->SetMaterial(0, Material);
			SandGrains->SetCastShadow(false);
			SandGrains->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			SandGrains->SetCanEverAffectNavigation(false);
			SandGrains->bAffectDistanceFieldLighting = false;
			SandGrains->RegisterComponent();
			Sand.Grains.SetNum(FVVLooseSand::GrainCount);
			Sand.GrainTransforms.Init(HiddenGrain(), FVVLooseSand::GrainCount);
			SandGrains->AddInstances(Sand.GrainTransforms, false, true);
		}
		S.Spray += Load * DeltaSeconds * 86.f;
		while (S.Spray >= 1.f)
		{
			S.Spray -= 1.f;
			FVVLooseSand::FGrain& Grain = Sand.Grains[Sand.NextGrain++ % FVVLooseSand::GrainCount];
			const float Direction = FVector::DotProduct(Velocity, Forward) < -20.f || CurrentThrottle < -.1f ? -1.f : 1.f;
			Grain = {Contact + Side * FMath::FRandRange(-12.f, 12.f),
				Velocity * .34 - Forward * FMath::FRandRange(95.f, 335.f) * Direction
					+ Side * FMath::FRandRange(-100.f, 100.f) + FVector(0, 0, FMath::FRandRange(65.f, 278.f)),
				0.f, FMath::FRandRange(.25f, .72f), FMath::FRandRange(.006f, .019f)};
		}
		S.Dust += Load * DeltaSeconds * 13.f;
		if (S.Dust >= 1.f)
		{
			S.Dust -= 1.f;
			const FLinearColor Tint = Ground.Color * 1.4f;
			SpawnSmokePuff(Contact, Velocity * .19 - Forward * 95.0 + FVector(0, 0, 49), 1.1f, .21f, 1.64f,
				FMath::Clamp(Load * .48f, .08f, .56f), Tint);
		}
	}
	Sand.Traction = FMath::Clamp(1.f - GripLoss * .35f, .11f, 1.f);
	if (Drag > 0.0f && Speed > 1.f)
		GetMesh()->AddForce(-Velocity.GetSafeNormal2D() * Drag * 100.f * FMath::Min(1.f, Speed / 155.f));

	if (!SandGrains) return;
	bool bHasLiveGrains = false;
	for (int32 I = 0; I < Sand.Grains.Num(); ++I)
	{
		FVVLooseSand::FGrain& Grain = Sand.Grains[I];
		if (Grain.Age >= Grain.Life) continue;
		bHasLiveGrains = true;
		Grain.Age += DeltaSeconds;
		Grain.Velocity.Z -= 980.f * DeltaSeconds;
		Grain.Position += Grain.Velocity * DeltaSeconds;
		VVNevadaData::FSample Surface;
		if (Grain.Velocity.Z < 0.0 && Region->TrySample(FVector2D(Grain.Position.X, Grain.Position.Y), Surface)
			&& Grain.Position.Z < Surface.GroundCm + .5)
		{
			Grain.Position.Z = Surface.GroundCm + .5;
			Grain.Velocity *= FVector(.50, .50, -.19);
			if (Grain.Velocity.Z < 28.0) Grain.Age = Grain.Life;
		}
		Sand.GrainTransforms[I] = Grain.Age < Grain.Life
			? FTransform(Grain.Velocity.Rotation().Quaternion(), Grain.Position, FVector(Grain.Size * 1.26, Grain.Size, Grain.Size * .67))
			: HiddenGrain();
	}
	if (bHasLiveGrains) SandGrains->BatchUpdateInstancesTransforms(0, Sand.GrainTransforms, true, true, true);
}
