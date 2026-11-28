#include "VVFloridaWildlife.h"

#include "Animation/AnimSequence.h"
#include "Animation/AnimationAsset.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Kismet/GameplayStatics.h"
#include "VVFloridaGeo.h"

AVVFloridaWildlife::AVVFloridaWildlife()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.0f;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("WildlifeRoot"));
}

static USkeletalMesh* LoadFirstSkeletalMesh(const TArray<const TCHAR*>& Paths)
{
	for (const TCHAR* P : Paths)
	{
		if (USkeletalMesh* M = LoadObject<USkeletalMesh>(nullptr, P))
		{
			return M;
		}
	}
	return nullptr;
}

static UAnimSequence* LoadFirstAnimSeq(const TArray<const TCHAR*>& Paths)
{
	for (const TCHAR* P : Paths)
	{
		if (UAnimSequence* A = LoadObject<UAnimSequence>(nullptr, P))
		{
			return A;
		}
	}
	return nullptr;
}

void AVVFloridaWildlife::BeginPlay()
{
	Super::BeginPlay();
	SpawnAlligators();
	SpawnHerons();
}

void AVVFloridaWildlife::SpawnAlligators()
{
	USkeletalMesh* GatorSKM = LoadFirstSkeletalMesh({
		TEXT("/Game/VV/Florida/Wildlife/SKM_VV_Alligator/SKM_VV_Alligator/SkeletalMeshes/SKM_VV_Alligator.SKM_VV_Alligator"),
		TEXT("/Game/VV/Florida/Wildlife/SKM_VV_Alligator/SKM_VV_Alligator.SKM_VV_Alligator"),
	});
	UAnimSequence* SwimAnim = LoadFirstAnimSeq({
		TEXT("/Game/VV/Florida/Wildlife/SKM_VV_Alligator/SKM_VV_Alligator/SkeletalMeshes/SKM_VV_Alligator_Anim.SKM_VV_Alligator_Anim"),
		TEXT("/Game/VV/Florida/Wildlife/SKM_VV_Alligator/AS_Alligator_Swim.AS_Alligator_Swim"),
	});
	if (!GatorSKM)
	{
		UE_LOG(LogTemp, Warning, TEXT("VVWildlife: SKM_VV_Alligator not found"));
		return;
	}

	// Curated wetlands & roadside swamp canals visible right from spawn, Tamiami Trail, Big Cypress & Lake Okeechobee!
	const FVector2D Sites[] = {
		{   6800.f,  -2400.f },  // Visible right near player spawn west slough!
		{  15500.f,   2700.f },  // East swamp slough near spawn road!
		{  45000.f,  -6200.f },  // Tamiami Trail canal west
		{  46000.f,  12500.f },  // Tamiami Trail east slough
		{ -38000.f,  -5500.f },  // South wetlands west
		{ -85000.f, -145000.f }, // Big Cypress Swamp pond
		{ -145000.f,-185000.f }, // Big Cypress Gravel Trail waterhole
		{  95000.f, -195000.f }, // West cypress preserve
		{  180000.f,  18000.f }, // Central Everglades glade
		{ -240000.f, -45000.f }, // South sawgrass river
		{  495000.f, -85000.f }, // Alligator Alley canal!
		{  745000.f,  35000.f }, // South shore of Lake Okeechobee!
		{ -480000.f,  12000.f }, // Southern Everglades brackish creek
		{  310000.f, -220000.f },// Deep Big Cypress strand
	};

	const int32 Num = UE_ARRAY_COUNT(Sites);
	for (int32 i = 0; i < Num; ++i)
	{
		USkeletalMeshComponent* Comp = NewObject<USkeletalMeshComponent>(this);
		Comp->SetupAttachment(RootComponent);
		Comp->SetSkeletalMesh(GatorSKM);
		Comp->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Comp->SetCollisionResponseToAllChannels(ECR_Overlap);
		Comp->SetGenerateOverlapEvents(false);
		Comp->SetCastShadow(true);
		Comp->bPerBoneMotionBlur = false;
		Comp->RegisterComponent();

		const float Scl = 0.88f + 0.34f * ((i * 7) % 5) / 4.f;
		Comp->SetWorldScale3D(FVector(Scl));
		if (SwimAnim)
		{
			Comp->PlayAnimation(SwimAnim, true);
			Comp->SetPlayRate(0.85f + 0.35f * ((i * 3) % 4) / 3.f);
			Comp->SetPosition(FMath::FRandRange(0.f, SwimAnim->GetPlayLength()), false);
		}

		FVVGatorAgent Agent;
		Agent.Mesh = Comp;
		Agent.PatrolCenter = Sites[i];
		Agent.PatrolRx = 1800.f + (i % 3) * 900.f;
		Agent.PatrolRy = 1300.f + ((i + 1) % 3) * 800.f;
		Agent.Phase = i * 1.15f;
		Agent.AngularSpeed = ((i % 2 == 0) ? 1.f : -1.f) * (0.036f + 0.012f * (i % 3));
		Agent.Scale = Scl;
		Gators.Add(Agent);
	}
	UE_LOG(LogTemp, Display, TEXT("VVWildlife: Spawned %d animated alligators (anim=%s)"), Gators.Num(), SwimAnim ? *SwimAnim->GetName() : TEXT("None"));
}

void AVVFloridaWildlife::SpawnHerons()
{
	USkeletalMesh* HeronSKM = LoadFirstSkeletalMesh({
		TEXT("/Game/VV/Florida/Wildlife/SKM_VV_Heron/SKM_VV_Heron/SkeletalMeshes/SKM_VV_Heron.SKM_VV_Heron"),
		TEXT("/Game/VV/Florida/Wildlife/SKM_VV_Heron/SKM_VV_Heron.SKM_VV_Heron"),
	});
	UAnimSequence* FlyAnim = LoadFirstAnimSeq({
		TEXT("/Game/VV/Florida/Wildlife/SKM_VV_Heron/SKM_VV_Heron/SkeletalMeshes/SKM_VV_Heron_Anim.SKM_VV_Heron_Anim"),
		TEXT("/Game/VV/Florida/Wildlife/SKM_VV_Heron/AS_Heron_Fly.AS_Heron_Fly"),
	});
	if (!HeronSKM)
	{
		return;
	}

	const FVector2D Zones[] = {
		{   9500.f,   1600.f },
		{  44000.f,  -5500.f },
		{ -65000.f, -120000.f },
		{  95000.f,  295000.f }, // Atlantic beach
		{  80000.f, -310000.f }, // Gulf coast
		{ -650000.f, -65000.f }, // Florida Keys bridges
		{  920000.f,  15000.f }, // Lake Okeechobee
		{  240000.f, -45000.f }, // Central glades
		{  480000.f,  95000.f }, // Alligator Alley east
		{ -350000.f,  45000.f },
	};

	for (int32 i = 0; i < UE_ARRAY_COUNT(Zones); ++i)
	{
		USkeletalMeshComponent* Comp = NewObject<USkeletalMeshComponent>(this);
		Comp->SetupAttachment(RootComponent);
		Comp->SetSkeletalMesh(HeronSKM);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCastShadow(true);
		Comp->RegisterComponent();
		Comp->SetWorldScale3D(FVector(1.45f));
		if (FlyAnim)
		{
			Comp->PlayAnimation(FlyAnim, true);
			Comp->SetPlayRate(0.75f + 0.30f * (i % 3) / 2.f);
			Comp->SetPosition(FMath::FRandRange(0.f, FlyAnim->GetPlayLength()), false);
		}

		FVVHeronAgent H;
		H.Mesh = Comp;
		H.Center = Zones[i];
		H.OrbitRadius = (i < 2) ? 3800.f : (6500.f + (i % 4) * 3200.f);
		H.BaseAltitude = (i < 2) ? 980.f : (1850.f + (i % 5) * 420.f);
		H.Phase = i * 0.9f;
		H.AngularSpeed = ((i % 2 == 0) ? 1.f : -1.f) * (0.11f + 0.02f * (i % 3));
		Herons.Add(H);
	}
	UE_LOG(LogTemp, Display, TEXT("VVWildlife: Spawned %d animated herons (anim=%s)"), Herons.Num(), FlyAnim ? *FlyAnim->GetName() : TEXT("None"));
}

void AVVFloridaWildlife::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	const FVector PlayerPos = (PC && PC->GetPawn()) ? PC->GetPawn()->GetActorLocation() : FVector::ZeroVector;

	for (FVVGatorAgent& G : Gators)
	{
		if (!G.Mesh) continue;
		// Figure-8 natural swimming path through wetland sloughs
		G.Phase += G.AngularSpeed * DeltaSeconds;
		const float P1 = G.Phase;
		const float P2 = P1 + 0.04f * FMath::Sign(G.AngularSpeed);
		auto SamplePt = [&](float Ph) -> FVector2D
		{
			return FVector2D(
				G.PatrolCenter.X + G.PatrolRx * FMath::Cos(Ph),
				G.PatrolCenter.Y + G.PatrolRy * FMath::Sin(Ph) * (0.75f + 0.25f * FMath::Cos(Ph * 2.f))
			);
		};
		FVector2D PosXY = SamplePt(P1);
		const FVector2D NextXY = SamplePt(P2);

		// Keep gator off paved road surfaces!
		VVFloridaGeo::FBiomeSample Bio;
		VVFloridaGeo::FRoadQuery Rd;
		const float GndZ = VVFloridaGeo::SampleGroundZ(PosXY.X, PosXY.Y, &Bio, &Rd);
		float Z = GndZ + 6.f;
		const bool bInWater = (GndZ < VVFloridaGeo::SwampWaterZ - 4.f);
		if (bInWater)
		{
			Z = VVFloridaGeo::SwampWaterZ - 11.f; // Eyes, dorsal scutes & undulating tail above murky water!
		}
		// Startle burst speed if car/player gets within 18m
		if (FVector2D::Distance(PosXY, FVector2D(PlayerPos.X, PlayerPos.Y)) < 1800.f)
		{
			G.Phase += G.AngularSpeed * DeltaSeconds * 1.4f;
		}
		G.Mesh->SetPlayRate(bInWater ? 1.0f : 0.25f); // Slower breathing sway when basking on bank

		const FVector2D Dir = (NextXY - PosXY).GetSafeNormal();
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));
		G.Mesh->SetWorldLocationAndRotation(FVector(PosXY.X, PosXY.Y, Z), FRotator(0.f, Yaw, 0.f));
	}

	for (FVVHeronAgent& H : Herons)
	{
		if (!H.Mesh) continue;
		H.Phase += H.AngularSpeed * DeltaSeconds;
		const float X = H.Center.X + H.OrbitRadius * FMath::Cos(H.Phase);
		const float Y = H.Center.Y + H.OrbitRadius * FMath::Sin(H.Phase) * 0.78f;
		const float Z = H.BaseAltitude + 220.f * FMath::Sin(H.Phase * 2.f);
		const float Xn = H.Center.X + H.OrbitRadius * FMath::Cos(H.Phase + 0.05f * FMath::Sign(H.AngularSpeed));
		const float Yn = H.Center.Y + H.OrbitRadius * FMath::Sin(H.Phase + 0.05f * FMath::Sign(H.AngularSpeed)) * 0.78f;
		const FVector2D Dir = FVector2D(Xn - X, Yn - Y).GetSafeNormal();
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));
		const float Bank = -FMath::Sign(H.AngularSpeed) * 18.f;
		H.Mesh->SetWorldLocationAndRotation(FVector(X, Y, Z), FRotator(4.f * FMath::Sin(H.Phase * 3.f), Yaw, Bank));
	}
}
