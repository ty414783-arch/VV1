#include "VVEndlessRoad.h"

#include "Components/AudioComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/WindDirectionalSourceComponent.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "WaterSubsystem.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "Sound/SoundBase.h"
#include "VVFloridaWildlife.h"
#include "VVRenderProfile.h"
#include "World/VVWorldMacro.h"

CSV_DEFINE_CATEGORY(VVWorld, true);

namespace
{
	constexpr float ChunkSizeCm = 40000.f;       // 400 m per local collision + dense foliage cell
	constexpr int32 NearGridRadius = 2;          // (2*2+1)^2 = 25 chunks -> 2.0 km x 2.0 km ultra-smooth full-res flora + 50km macro horizon
	constexpr int32 RetainedGridRadius = NearGridRadius + 1; // Retain one ring to avoid churn at cell boundaries.
	constexpr float FloraPollDistance = 1000.f;
	constexpr float FloraLoadMargin = 4000.f;
	constexpr float FloraUnloadMargin = 6500.f;
	constexpr int32 NumRainDrops = 440;

	TAutoConsoleVariable<int32> CVarWetlandDetail(
		TEXT("vv.WetlandDetail"), 1, TEXT("Spawn the additional South Florida wetland vegetation (set before map load)."));
	TAutoConsoleVariable<int32> CVarFloraResidency(
		TEXT("vv.FloraResidency"), 1, TEXT("Keep distant foliage batches out of the renderer until inside their authored draw range."));
	TAutoConsoleVariable<int32> CVarClipBuriedWater(
		TEXT("vv.ClipBuriedWater"), 1, TEXT("Keep water triangles that can be visible above the ground (set before map load)."));
	TAutoConsoleVariable<float> CVarSunShadowDistance(
		TEXT("vv.SunShadowDistance"), 12500.f, TEXT("Cap cascaded sun shadows in cm; 0 keeps the level's original settings (set before map load)."));

	/**
	 * Vegetation cost knobs. Measured on an RTX 3060 with the horizon in view, the instanced
	 * flora is 82% of the frame time: 63.4 ms with it, 11.6 ms without, while water, terrain,
	 * Lumen, shadows, clouds, fog and Nanite together moved the frame time by less than 2 ms.
	 * So the only meaningful lever is how many plants are on screen and how much geometry each
	 * one draws, and that is exactly what these two scales control.
	 *
	 * Both are read when the flora pools are created, i.e. after AVVGameMode::StartPlay() has
	 * applied the quality preset, so VVPerf can tune them per preset.
	 */
	TAutoConsoleVariable<float> CVarFloraDensity(
		TEXT("vv.FloraDensity"), 0.55f,
		TEXT("Scale on the number of plants scattered per 400 m chunk (1 = original authoring, 0.55 = default)."));

	TAutoConsoleVariable<float> CVarFloraDistance(
		TEXT("vv.FloraDistance"), 0.5f,
		TEXT("Scale on every flora draw distance (1 = original 380..920 m ranges, 0.5 = default)."));

	TAutoConsoleVariable<float> CVarFloraLodScale(
		TEXT("vv.FloraLodScale"), 0.35f,
		TEXT("LOD distance scale for instanced flora; lower switches to cheaper LODs sooner (1 = authored)."));

	TAutoConsoleVariable<int32> CVarFloraVerge(
		TEXT("vv.FloraVerge"), 1,
		TEXT("Extra roadside grass clumps queued per grass instance inside the highway verge (was hard-coded to 2)."));

	/**
	 * Which vegetation system builds the world.
	 *
	 *   0 = the legacy flat ISM pools in this file (one component per mesh type, bounds over
	 *       the whole streamed grid). Kept because it is the known-working fallback.
	 *   1 = AVVFloraStreaming, which builds chunked HISM per species from the species table
	 *       in VVFloraSpecies.h, with real per-biome zonation and working cull distances.
	 *
	 * The legacy system is the reason a horizon view cost 63.4 ms while hiding the flora cost
	 * 11.6 ms: a component whose bounds cover 2 km can never be frustum- or occlusion-culled,
	 * so every instance of every pool was submitted every frame.
	 */
	TAutoConsoleVariable<int32> CVarFloraSystem(
		TEXT("vv.FloraSystem"), 1,
		TEXT("0 = legacy flat ISM pools, 1 = chunked HISM species streaming (default). Read at world init."));

	/** Clamp helper so a bad preset value can never explode the instance count. */
	float ScaleCount(int32 Original)
	{
		const float Scale = FMath::Clamp(CVarFloraDensity.GetValueOnGameThread(), 0.05f, 2.f);
		return Original * Scale;
	}

	/** Draw distances are clamped to a sane window: too small pops, too large is what cost 50 ms. */
	float ScaleDistance(float Original)
	{
		const float Scale = FMath::Clamp(CVarFloraDistance.GetValueOnGameThread(), 0.1f, 2.f);
		return FMath::Clamp(Original * Scale, 1200.f, 120000.f);
	}
}

AVVEndlessRoad::AVVEndlessRoad()
{
	PrimaryActorTick.bCanEverTick = true;
	WorldRoot = CreateDefaultSubobject<USceneComponent>(TEXT("WorldRoot"));
	RootComponent = WorldRoot;

	OceanMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("OceanMesh"));
	OceanMesh->SetupAttachment(RootComponent);
	OceanMesh->bUseComplexAsSimpleCollision = false;
	OceanMesh->SetCastShadow(false);

	MacroPeninsulaMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("MacroPeninsulaMesh"));
	MacroPeninsulaMesh->SetupAttachment(RootComponent);
	MacroPeninsulaMesh->bUseComplexAsSimpleCollision = false;
	MacroPeninsulaMesh->SetCastShadow(false);

	RoadAsphaltMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RoadAsphaltMesh"));
	RoadAsphaltMesh->SetupAttachment(RootComponent);
	RoadAsphaltMesh->bUseComplexAsSimpleCollision = true;
	RoadAsphaltMesh->SetCollisionProfileName(TEXT("BlockAll"));
	RoadAsphaltMesh->SetCastShadow(true);

	RoadGravelMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RoadGravelMesh"));
	RoadGravelMesh->SetupAttachment(RootComponent);
	RoadGravelMesh->bUseComplexAsSimpleCollision = true;
	RoadGravelMesh->SetCollisionProfileName(TEXT("BlockAll"));
	RoadGravelMesh->SetCastShadow(false);

	RoadMarkingsMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("RoadMarkingsMesh"));
	RoadMarkingsMesh->SetupAttachment(RootComponent);
	RoadMarkingsMesh->bUseComplexAsSimpleCollision = false;
	RoadMarkingsMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	RoadMarkingsMesh->SetCastShadow(false);

	WindSourceComp = CreateDefaultSubobject<UWindDirectionalSourceComponent>(TEXT("FloridaTropicalWind"));
	WindSourceComp->SetupAttachment(RootComponent);
	WindSourceComp->SetRelativeRotation(FRotator(0.f, 32.f, 0.f));
	WindSourceComp->Strength = 1.25f;
	WindSourceComp->Speed = 1.35f;
	WindSourceComp->MinGustAmount = 0.25f;
	WindSourceComp->MaxGustAmount = 0.88f;
}

AVVEndlessRoad* AVVEndlessRoad::FindActive(UWorld* World)
{
	if (!World) return nullptr;
	for (TActorIterator<AVVEndlessRoad> It(World); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

uint32 AVVEndlessRoad::Hash2D(int32 A, int32 B, uint32 Salt)
{
	uint32 H = static_cast<uint32>(A * 374761393) ^ static_cast<uint32>(B * 668265263) ^ (Salt * 2246822519u);
	H = (H ^ (H >> 13)) * 1274126177u;
	return H ^ (H >> 16);
}

float AVVEndlessRoad::HashFloat(int32 A, int32 B, uint32 Salt)
{
	return static_cast<float>(Hash2D(A, B, Salt) & 0xFFFF) / 65535.f;
}

void AVVEndlessRoad::InitializeWorldSync()
{
	if (bWorldInitialized)
	{
		return;
	}
	bWorldInitialized = true;

	HideLegacyStarterLevelActors();
	InitMaterialsAndMeshes();
	ConfigureOvercastFloridaAtmosphere();
	BuildHorizonPeninsulaAndOcean();
	BuildHighwayNetworkMeshes();
	InitWeatherAndAudio();

	// Synchronously build initial streamed chunks & road collision centered at (0,0) BEFORE PlayerStart trace!
	UpdateStreamedChunks(FVector::ZeroVector, FVector::ZeroVector, true);

	if (UWorld* World = GetWorld())
	{
		WildlifeActor = World->SpawnActor<AVVFloridaWildlife>();
	}
}

void AVVEndlessRoad::BeginPlay()
{
	Super::BeginPlay();
	InitializeWorldSync();
}

void AVVEndlessRoad::HideLegacyStarterLevelActors()
{
	UWorld* World = GetWorld();
	if (!World) return;

	// Disable/hide older pre-baked narrow strip road/hills/lakes/birches baked inside L_VV_EvergladesNight
	// while keeping PlayerStart, Lighting actors, Player, and Drivable SportsCar!
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		AStaticMeshActor* SMA = *It;
		if (!SMA) continue;
		const FString Name = SMA->GetName().ToLower();
		const FString MeshPath = (SMA->GetStaticMeshComponent() && SMA->GetStaticMeshComponent()->GetStaticMesh())
			? SMA->GetStaticMeshComponent()->GetStaticMesh()->GetPathName().ToLower()
			: FString();
		// Keep PlayerStart / tiny non-landscape actors only if unrelated; hide all starter road/ground/birch props
		if (Name.Contains(TEXT("road")) || Name.Contains(TEXT("ground")) || Name.Contains(TEXT("floor"))
			|| Name.Contains(TEXT("tree")) || Name.Contains(TEXT("birch")) || Name.Contains(TEXT("lake"))
			|| Name.Contains(TEXT("water")) || Name.Contains(TEXT("guardrail")) || Name.Contains(TEXT("landscape"))
			|| MeshPath.Contains(TEXT("birch")) || MeshPath.Contains(TEXT("road")) || MeshPath.Contains(TEXT("floor")))
		{
			SMA->SetActorHiddenInGame(true);
			SMA->SetActorEnableCollision(false);
		}
	}
}

void AVVEndlessRoad::InitMaterialsAndMeshes()
{
	TerrainMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/Materials/M_VV_FloridaTerrain.M_VV_FloridaTerrain"));
	OceanMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/Materials/M_VV_FloridaOcean.M_VV_FloridaOcean"));
	SwampWaterMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/Materials/M_VV_SwampWater.M_VV_SwampWater"));
	AsphaltMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/Materials/M_VV_GtaAsphalt.M_VV_GtaAsphalt"));
	GravelMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/Materials/M_VV_GravelShoulder.M_VV_GravelShoulder"));
	WhiteMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/Materials/M_VV_RoadWhite.M_VV_RoadWhite"));
	YellowMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/Materials/M_VV_RoadYellow.M_VV_RoadYellow"));
	GuardrailMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/Materials/M_VV_GuardrailMetal.M_VV_GuardrailMetal"));
	RainStreakMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/VV/Materials/M_VV_RainStreak.M_VV_RainStreak"));

	if (OceanMat) OceanMesh->SetMaterial(0, OceanMat);
	if (TerrainMat) MacroPeninsulaMesh->SetMaterial(0, TerrainMat);
	if (AsphaltMat) RoadAsphaltMesh->SetMaterial(0, AsphaltMat);
	if (GravelMat) RoadGravelMesh->SetMaterial(0, GravelMat);
	else if (TerrainMat) RoadGravelMesh->SetMaterial(0, TerrainMat);
	if (YellowMat) RoadMarkingsMesh->SetMaterial(0, YellowMat);
	if (WhiteMat) RoadMarkingsMesh->SetMaterial(1, WhiteMat);

	auto AddFloraPool = [&](const TCHAR* MeshPath, TArray<int32>& Bucket, float CullStart, float CullEnd, bool bCastShadow, float BaseScale = 1.0f)
	{
		// The new streaming system owns vegetation when vv.FloraSystem=1. This lambda is the
		// only place the legacy pools are created, so refusing here turns the old system off
		// completely without touching any of the scatter code below it.
		if (CVarFloraSystem.GetValueOnGameThread() != 0)
		{
			return;
		}
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, MeshPath);
		if (!Mesh)
		{
			UE_LOG(LogTemp, Warning, TEXT("VVFlorida: Missing foliage mesh %s"), MeshPath);
			return;
		}
		// The authored ranges ran to 920 m for the big trees, which is most of the 2 km streamed
		// grid and 82% of the measured frame time. Scale them down with the preset instead.
		const float ScaledStart = ScaleDistance(CullStart);
		const float ScaledEnd = FMath::Max(ScaleDistance(CullEnd), ScaledStart + 1200.f);
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this);
		ISM->SetupAttachment(RootComponent);
		ISM->SetStaticMesh(Mesh);
		// Per-instance LOD on the GPU in every build. This used to be packaged-only, so in
		// Play In Editor every palm and pine drew its full-detail LOD0 out to 900 m, and a
		// horizon view paid for hundreds of high-poly masked trees at once.
		ISM->bUseGpuLodSelection = true;
		// LODs have to switch over much earlier than authored: a 20 m palm at 300 m is a few
		// pixels tall, yet LOD0 is ~7k masked two-sided triangles plus a wind vertex shader.
		ISM->SetLODDistanceScale(FMath::Clamp(CVarFloraLodScale.GetValueOnGameThread(), 0.05f, 1.f));
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetCanEverAffectNavigation(false);
		ISM->SetRemoveSwap();
		ISM->SetCastShadow(bCastShadow);
		ISM->bAffectDistanceFieldLighting = false;
		ISM->WorldPositionOffsetDisableDistance = 5800; // Full wind animation within 58m, zero vertex/WPO overhead further out!
		ISM->ShadowCacheInvalidationBehavior = EShadowCacheInvalidationBehavior::Rigid;
		ISM->SetCullDistances(FMath::RoundToInt(ScaledStart), FMath::RoundToInt(ScaledEnd));
		ISM->RegisterComponent();
		const int32 Idx = FloraPools.Add(ISM);
		FloraBaseScale.Add(BaseScale);
		FloraEndDistance.Add(ScaledEnd);
		FloraMeshRadius.Add(Mesh->GetBounds().Origin.Size() + Mesh->GetBounds().SphereRadius);
		Bucket.Add(Idx);
	};

	// 1. Hyper-Realistic CC0 PBR Tall & Medium Palms (all wind-animated + 4 LODs!)
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_RoyalPalm_20m/SM_HR_RoyalPalm_20m/StaticMeshes/SM_HR_RoyalPalm_20m.SM_HR_RoyalPalm_20m"), Pool_Palms, 52000.f, 92000.f, true, 0.95f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_CoconutPalm_15m/SM_HR_CoconutPalm_15m/StaticMeshes/SM_HR_CoconutPalm_15m.SM_HR_CoconutPalm_15m"), Pool_Palms, 50000.f, 90000.f, true, 1.00f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_PalmDetailed/SM_HR_PalmDetailed/StaticMeshes/SM_HR_PalmDetailed.SM_HR_PalmDetailed"), Pool_Palms, 45000.f, 82000.f, true, 1.15f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_FanPalm_8m/SM_HR_FanPalm_8m/StaticMeshes/SM_HR_FanPalm_8m.SM_HR_FanPalm_8m"), Pool_Palms, 42000.f, 78000.f, true, 1.05f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_TreeFern_5m/SM_HR_TreeFern_5m/StaticMeshes/SM_HR_TreeFern_5m.SM_HR_TreeFern_5m"), Pool_Palms, 42000.f, 76000.f, true, 1.35f);

	// 2. Small / Juvenile Palms, Banana Palms & 5m Swamp Tree Ferns
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_YoungPalmLow/SM_HR_YoungPalmLow/StaticMeshes/SM_HR_YoungPalmLow.SM_HR_YoungPalmLow"), Pool_SmallPalms, 18000.f, 34000.f, false, 1.10f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_BananaPalm/SM_HR_BananaPalm/StaticMeshes/SM_HR_BananaPalm.SM_HR_BananaPalm"), Pool_SmallPalms, 18000.f, 34000.f, false, 1.15f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_TreeFern_5m/SM_HR_TreeFern_5m/StaticMeshes/SM_HR_TreeFern_5m.SM_HR_TreeFern_5m"), Pool_SmallPalms, 22000.f, 40000.f, false, 1.00f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_FanPalm_8m/SM_HR_FanPalm_8m/StaticMeshes/SM_HR_FanPalm_8m.SM_HR_FanPalm_8m"), Pool_SmallPalms, 18000.f, 34000.f, false, 0.55f);

	// 3. Swamp Banyans (aerial prop roots!), Buttress Swamp Giants, Wetland Cypresses & Snags
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_SwampBanyan_18m/SM_HR_SwampBanyan_18m/StaticMeshes/SM_HR_SwampBanyan_18m.SM_HR_SwampBanyan_18m"), Pool_Cypress, 48000.f, 88000.f, true, 0.72f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_ButtressSwampTree/SM_HR_ButtressSwampTree/StaticMeshes/SM_HR_ButtressSwampTree.SM_HR_ButtressSwampTree"), Pool_Cypress, 52000.f, 92000.f, true, 0.48f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_CypressColumnar/SM_HR_CypressColumnar/StaticMeshes/SM_HR_CypressColumnar.SM_HR_CypressColumnar"), Pool_Cypress, 44000.f, 80000.f, true, 1.15f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_TreeFern_5m/SM_HR_TreeFern_5m/StaticMeshes/SM_HR_TreeFern_5m.SM_HR_TreeFern_5m"), Pool_Cypress, 24000.f, 44000.f, false, 1.20f);
	AddFloraPool(TEXT("/Game/VV/Foliage/PH/dead_tree_trunk/dead_tree_trunk/StaticMeshes/dead_tree_trunk.dead_tree_trunk"), Pool_Cypress, 22000.f, 42000.f, false, 1.15f);
	AddFloraPool(TEXT("/Game/VV/Foliage/PH/dead_tree_trunk_02/dead_tree_trunk_02/StaticMeshes/dead_tree_trunk_02.dead_tree_trunk_02"), Pool_Cypress, 22000.f, 42000.f, false, 1.15f);

	AddFloraPool(TEXT("/Game/VV/Florida/Wetland/SM_VV_Cypress_Bald_A/SM_VV_Cypress_Bald_A/StaticMeshes/SM_VV_Cypress_Bald_A.SM_VV_Cypress_Bald_A"), Pool_WetlandCypress, 21000.f, 38000.f, false);
	AddFloraPool(TEXT("/Game/VV/Florida/Wetland/SM_VV_Cypress_Bald_B/SM_VV_Cypress_Bald_B/StaticMeshes/SM_VV_Cypress_Bald_B.SM_VV_Cypress_Bald_B"), Pool_WetlandCypress, 23000.f, 42000.f, false);
	AddFloraPool(TEXT("/Game/VV/Florida/Wetland/SM_VV_Sawgrass_Dense_A/SM_VV_Sawgrass_Dense_A/StaticMeshes/SM_VV_Sawgrass_Dense_A.SM_VV_Sawgrass_Dense_A"), Pool_WetlandReeds, 6500.f, 12000.f, false);
	AddFloraPool(TEXT("/Game/VV/Florida/Wetland/SM_VV_Cattail_Clump_A/SM_VV_Cattail_Clump_A/StaticMeshes/SM_VV_Cattail_Clump_A.SM_VV_Cattail_Clump_A"), Pool_WetlandReeds, 5600.f, 10000.f, false);

	// 4. Coastal & Slough Mangroves + Sprawling Swamp Root Clusters
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_SwampBanyan_18m/SM_HR_SwampBanyan_18m/StaticMeshes/SM_HR_SwampBanyan_18m.SM_HR_SwampBanyan_18m"), Pool_Mangroves, 36000.f, 68000.f, true, 0.46f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_FanPalm_8m/SM_HR_FanPalm_8m/StaticMeshes/SM_HR_FanPalm_8m.SM_HR_FanPalm_8m"), Pool_Mangroves, 34000.f, 64000.f, true, 0.85f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_SwampBushBroad/SM_HR_SwampBushBroad/StaticMeshes/SM_HR_SwampBushBroad.SM_HR_SwampBushBroad"), Pool_Mangroves, 34000.f, 64000.f, true, 1.30f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/PH/root_cluster_01/root_cluster_01_1k/StaticMeshes/root_cluster_01.root_cluster_01"), Pool_Mangroves, 18000.f, 34000.f, false, 1.35f);

	// 5. Pinelands & Broadleaf Hammock Canopies
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_PineMature/SM_HR_PineMature/StaticMeshes/SM_HR_PineMature.SM_HR_PineMature"), Pool_Pinelands, 52000.f, 92000.f, true, 1.05f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_BroadleafCanopy/SM_HR_BroadleafCanopy/StaticMeshes/SM_HR_BroadleafCanopy.SM_HR_BroadleafCanopy"), Pool_HammockTrees, 52000.f, 92000.f, true, 0.72f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_BroadleafCanopy/SM_HR_BroadleafCanopy/StaticMeshes/SM_HR_BroadleafCanopy.SM_HR_BroadleafCanopy"), Pool_HammockTrees, 38000.f, 70000.f, true, 0.95f);

	// 6. Photogrammetry Continuous Grass Carpet (ultra-dense near road & camera, smart culled past 64m so GPU flies!)
	AddFloraPool(TEXT("/Game/VV/HyperReal/PH/grass_medium_02/grass_medium_02_1k/StaticMeshes/grass_medium_02_a.grass_medium_02_a"), Pool_GrassCarpet, 3400.f, 6400.f, false, 2.25f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/PH/grass_medium_02/grass_medium_02_1k/StaticMeshes/grass_medium_02_b.grass_medium_02_b"), Pool_GrassCarpet, 3400.f, 6400.f, false, 2.25f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/PH/grass_medium_02/grass_medium_02_1k/StaticMeshes/grass_medium_02_c.grass_medium_02_c"), Pool_GrassCarpet, 3400.f, 6400.f, false, 2.15f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/PH/grass_medium_02/grass_medium_02_1k/StaticMeshes/grass_medium_02_d.grass_medium_02_d"), Pool_GrassCarpet, 3400.f, 6400.f, false, 2.15f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/PH/grass_medium_02/grass_medium_02_1k/StaticMeshes/grass_medium_02_e.grass_medium_02_e"), Pool_GrassCarpet, 3800.f, 7200.f, false, 2.05f);
	AddFloraPool(TEXT("/Game/VV/Foliage/PH/grass_medium_01/grass_medium_01/StaticMeshes/grass_medium_01_tall_a_LOD0.grass_medium_01_tall_a_LOD0"), Pool_GrassCarpet, 3800.f, 7200.f, false, 1.90f);
	AddFloraPool(TEXT("/Game/VV/Foliage/PH/grass_bermuda_01/grass_bermuda_01/StaticMeshes/grass_bermuda_01_medium_a.grass_bermuda_01_medium_a"), Pool_GrassCarpet, 3200.f, 5800.f, false, 2.20f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/PH/weed_plant_02/weed_plant_02_1k/StaticMeshes/weed_plant_02_a_LOD0.weed_plant_02_a_LOD0"), Pool_GrassCarpet, 3000.f, 5400.f, false, 2.40f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/PH/weed_plant_02/weed_plant_02_1k/StaticMeshes/weed_plant_02_b_LOD0.weed_plant_02_b_LOD0"), Pool_GrassCarpet, 3000.f, 5400.f, false, 2.40f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/PH/weed_plant_02/weed_plant_02_1k/StaticMeshes/weed_plant_02_c_LOD0.weed_plant_02_c_LOD0"), Pool_GrassCarpet, 3000.f, 5400.f, false, 2.40f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_FernClumps/SM_HR_FernClumps/StaticMeshes/SM_HR_FernClumps.SM_HR_FernClumps"), Pool_GrassCarpet, 4800.f, 9200.f, false, 1.40f);

	// 7. Tall Wetland Reeds / Sawgrass Clumps + Rich Tropical Understory
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_TallGrassClump/SM_HR_TallGrassClump/StaticMeshes/SM_HR_TallGrassClump.SM_HR_TallGrassClump"), Pool_Sawgrass, 11000.f, 21000.f, false, 1.35f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_ElephantEarClump/SM_HR_ElephantEarClump/StaticMeshes/SM_HR_ElephantEarClump.SM_HR_ElephantEarClump"), Pool_Sawgrass, 11000.f, 21000.f, false, 1.25f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_FernClumps/SM_HR_FernClumps/StaticMeshes/SM_HR_FernClumps.SM_HR_FernClumps"), Pool_Sawgrass, 8500.f, 16500.f, false, 1.50f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/PH/grass_medium_02/grass_medium_02_1k/StaticMeshes/grass_medium_02_e.grass_medium_02_e"), Pool_Sawgrass, 6500.f, 12500.f, false, 2.50f);

	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_ElephantEarClump/SM_HR_ElephantEarClump/StaticMeshes/SM_HR_ElephantEarClump.SM_HR_ElephantEarClump"), Pool_Understory, 10000.f, 19000.f, false, 1.20f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_HeliconiaClump/SM_HR_HeliconiaClump/StaticMeshes/SM_HR_HeliconiaClump.SM_HR_HeliconiaClump"), Pool_Understory, 10000.f, 19000.f, false, 1.05f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_BirdOfParadise/SM_HR_BirdOfParadise/StaticMeshes/SM_HR_BirdOfParadise.SM_HR_BirdOfParadise"), Pool_Understory, 9500.f, 18000.f, false, 1.15f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_JungleFernClump/SM_HR_JungleFernClump/StaticMeshes/SM_HR_JungleFernClump.SM_HR_JungleFernClump"), Pool_Understory, 9000.f, 17500.f, false, 1.25f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_SwampBushBroad/SM_HR_SwampBushBroad/StaticMeshes/SM_HR_SwampBushBroad.SM_HR_SwampBushBroad"), Pool_Understory, 11000.f, 21000.f, false, 1.20f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_TropicalBush2m/SM_HR_TropicalBush2m/StaticMeshes/SM_HR_TropicalBush2m.SM_HR_TropicalBush2m"), Pool_Understory, 12000.f, 23000.f, false, 1.10f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_DenseShrub/SM_HR_DenseShrub/StaticMeshes/SM_HR_DenseShrub.SM_HR_DenseShrub"), Pool_Understory, 11000.f, 21000.f, false, 1.20f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/PH/shrub_02/shrub_02_1k/StaticMeshes/shrub_02_a.shrub_02_a"), Pool_Understory, 11000.f, 21000.f, false, 1.15f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/PH/shrub_02/shrub_02_1k/StaticMeshes/shrub_02_b.shrub_02_b"), Pool_Understory, 11000.f, 21000.f, false, 1.15f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/PH/shrub_03/shrub_03_1k/StaticMeshes/shrub_03_a.shrub_03_a"), Pool_Understory, 7500.f, 14500.f, false, 1.65f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/PH/shrub_03/shrub_03_1k/StaticMeshes/shrub_03_b.shrub_03_b"), Pool_Understory, 7500.f, 14500.f, false, 1.65f);
	AddFloraPool(TEXT("/Game/VV/Florida/PH/anthurium_botany_01/anthurium_botany_01_1k/StaticMeshes/anthurium_botany_01_a.anthurium_botany_01_a"), Pool_Understory, 8000.f, 15000.f, false, 1.45f);
	AddFloraPool(TEXT("/Game/VV/Florida/PH/calathea_orbifolia_01/calathea_orbifolia_01_1k/StaticMeshes/calathea_orbifolia_01_a.calathea_orbifolia_01_a"), Pool_Understory, 8000.f, 15000.f, false, 1.45f);
	AddFloraPool(TEXT("/Game/VV/Florida/PH/shrub_04/shrub_04_1k/StaticMeshes/shrub_04.shrub_04"), Pool_Understory, 10000.f, 19000.f, false, 1.25f);
	AddFloraPool(TEXT("/Game/VV/Foliage/PH/fern_02/fern_02/StaticMeshes/fern_02_a.fern_02_a"), Pool_Understory, 8000.f, 15000.f, false, 1.40f);
	AddFloraPool(TEXT("/Game/VV/Foliage/PH/shrub_01/shrub_01/StaticMeshes/shrub_01.shrub_01"), Pool_Understory, 10000.f, 19000.f, false, 1.25f);

	// 8. Mossy Swamp Rock Clusters & Sprawling Root Clusters
	AddFloraPool(TEXT("/Game/VV/HyperReal/IS/SM_HR_MossySwampRocks/SM_HR_MossySwampRocks/StaticMeshes/SM_HR_MossySwampRocks.SM_HR_MossySwampRocks"), Pool_Rocks, 18000.f, 34000.f, false, 1.25f);
	AddFloraPool(TEXT("/Game/VV/HyperReal/PH/root_cluster_01/root_cluster_01_1k/StaticMeshes/root_cluster_01.root_cluster_01"), Pool_Rocks, 18000.f, 34000.f, false, 1.20f);
	AddFloraPool(TEXT("/Game/VV/Foliage/PH/boulder_01/boulder_01/StaticMeshes/boulder_01.boulder_01"), Pool_Rocks, 18000.f, 34000.f, false, 1.00f);
	AddFloraPool(TEXT("/Game/VV/Foliage/PH/rock_moss_set_01/rock_moss_set_01/StaticMeshes/rock_moss_set_01_rock01.rock_moss_set_01_rock01"), Pool_Rocks, 16000.f, 30000.f, false, 1.15f);

	// Solid Physics Trunk Colliders (makes every major tree/palm/cypress physically solid in crashes!)
	if (UStaticMesh* TrunkCol = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/VV/Road/SM_VV_TrunkCollider/StaticMeshes/SM_VV_TrunkCollider.SM_VV_TrunkCollider")))
	{
		TrunkColliderISM = NewObject<UInstancedStaticMeshComponent>(this);
		TrunkColliderISM->SetupAttachment(RootComponent);
		TrunkColliderISM->SetStaticMesh(TrunkCol);
		TrunkColliderISM->SetVisibility(false);
		TrunkColliderISM->bHiddenInGame = true;
		TrunkColliderISM->SetCollisionProfileName(TEXT("BlockAll"));
		TrunkColliderISM->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		TrunkColliderISM->SetCanEverAffectNavigation(false);
		TrunkColliderISM->SetRemoveSwap();
		TrunkColliderISM->RegisterComponent();
	}

	// Bridge Guardrail ISM
	if (UStaticMesh* GrMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/VV/Road/SM_VV_Guardrail/StaticMeshes/SM_VV_Guardrail.SM_VV_Guardrail")))
	{
		GuardrailISM = NewObject<UInstancedStaticMeshComponent>(this);
		GuardrailISM->SetupAttachment(RootComponent);
		GuardrailISM->SetStaticMesh(GrMesh);
		if (GuardrailMat) GuardrailISM->SetMaterial(0, GuardrailMat);
		GuardrailISM->SetCollisionProfileName(TEXT("BlockAll"));
		GuardrailISM->SetCullDistances(55000, 120000);
		GuardrailISM->RegisterComponent();
	}

	// Highway Junction & Causeway Street Lamps (PolyHaven street_lamp_01)
	if (UStaticMesh* LampMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/VV/Florida/PH/street_lamp_01/street_lamp_01_1k/StaticMeshes/street_lamp_01.street_lamp_01")))
	{
		StreetLampISM = NewObject<UInstancedStaticMeshComponent>(this);
		StreetLampISM->SetupAttachment(RootComponent);
		StreetLampISM->SetStaticMesh(LampMesh);
		StreetLampISM->SetCollisionProfileName(TEXT("BlockAll"));
		StreetLampISM->SetCullDistances(65000, 140000);
		StreetLampISM->RegisterComponent();
	}
}

void AVVEndlessRoad::ConfigureOvercastFloridaAtmosphere()
{
	UWorld* World = GetWorld();
	if (!World) return;

	// Tune overcast storm light + 50km ocean/peninsula horizon visibility!
	for (TActorIterator<ADirectionalLight> It(World); It; ++It)
	{
		if (UDirectionalLightComponent* DLC = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
		{
			DLC->SetMobility(EComponentMobility::Movable);
			const float ShadowDistance = CVarSunShadowDistance.GetValueOnGameThread();
			if (ShadowDistance > 0.f)
			{
				DLC->SetDynamicShadowDistanceMovableLight(FMath::Min(DLC->DynamicShadowDistanceMovableLight, ShadowDistance));
				DLC->SetDynamicShadowCascades(FMath::Min(DLC->DynamicShadowCascades, 2));
			}
			DLC->SetIntensity(bStormActive ? 6.8f : 11.0f);
			DLC->SetLightColor(bStormActive ? FLinearColor(0.84f, 0.90f, 0.98f) : FLinearColor(1.0f, 0.96f, 0.88f));
			DLC->SetWorldRotation(FRotator(-48.f, -38.f, 0.f));
		}
	}
	for (TActorIterator<ASkyLight> It(World); It; ++It)
	{
		if (USkyLightComponent* SLC = It->GetLightComponent())
		{
			SLC->SetIntensity(bStormActive ? 2.25f : 1.35f);
			SLC->SetLightColor(bStormActive ? FLinearColor(0.68f, 0.78f, 0.88f) : FLinearColor(0.85f, 0.92f, 1.0f));
			SLC->RecaptureSky();
		}
	}
	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		if (UExponentialHeightFogComponent* Fog = It->GetComponent())
		{
			// 50+ km view distance across peninsula & ocean while adding realistic tropical humidity haze at distance!
			Fog->SetFogDensity(bStormActive ? 0.00011f : 0.000045f);
			Fog->SetFogMaxOpacity(bStormActive ? 0.48f : 0.30f);
			Fog->SetStartDistance(bStormActive ? 4200.f : 14000.f);
			Fog->SetFogCutoffDistance(0.f);
			Fog->SetFogInscatteringColor(bStormActive ? FLinearColor(0.46f, 0.56f, 0.65f) : FLinearColor(0.60f, 0.76f, 0.94f));
		}
	}
}

void AVVEndlessRoad::SetStormActive(bool bActive)
{
	bStormActive = bActive;
	ConfigureOvercastFloridaAtmosphere();
	if (RainStreakISM)
	{
		RainStreakISM->SetVisibility(bStormActive);
	}
	if (RainLoopAudio)
	{
		RainLoopAudio->SetVolumeMultiplier(bStormActive ? 0.58f : 0.0f);
	}
	if (WindSourceComp)
	{
		WindSourceComp->Strength = bStormActive ? 1.45f : 0.78f;
		WindSourceComp->Speed = bStormActive ? 1.55f : 0.88f;
	}
}

void AVVEndlessRoad::BuildHorizonPeninsulaAndOcean()
{
	// The ocean and the peninsula silhouette are built by VVWorldMacro, which samples the
	// real coastline instead of the old 3.4 km synthetic patch. Kept as a call so this file
	// does not grow another 100 lines of vertex loops.
	VVWorldMacro::BuildOcean(OceanMesh, OceanMat);
	VVWorldMacro::BuildPeninsula(MacroPeninsulaMesh, TerrainMat);
	UE_LOG(LogTemp, Display, TEXT("VVWorld: %s"), *VVWorldMacro::GetLastBuildReport());
}

void AVVEndlessRoad::BuildHighwayNetworkMeshes()
{
	// Generate continuous, C2-smooth driveable highway ribbons for all 7 Florida corridors + markings + bridge guardrails + streetlamps!
	TArray<FVector> AspV, AspN, GrvV, GrvN, YellV, YellN, WhtV, WhtN;
	TArray<FVector2D> AspUV, GrvUV, YellUV, WhtUV;
	TArray<int32> AspT, GrvT, YellT, WhtT;
	TArray<FTransform> LampTransforms;
	TArray<FTransform> GuardrailTransforms;

	auto AddRibbon = [&](const TArray<FVector>& Centers, const TArray<FVector2D>& Tans, float HalfW, float ZOffset, bool bPaved, bool bEmitMarkings, int32 RoadId)
	{
		if (Centers.Num() < 2) return;
		auto& V = bPaved ? AspV : GrvV;
		auto& N = bPaved ? AspN : GrvN;
		auto& UV = bPaved ? AspUV : GrvUV;
		auto& T = bPaved ? AspT : GrvT;

		const int32 BaseV = V.Num();
		float DistAccum = 0.f;
		constexpr int32 Cols = 4; // Center crown + flush edges

		for (int32 i = 0; i < Centers.Num(); ++i)
		{
			if (i > 0) DistAccum += FVector2D::Distance(FVector2D(Centers[i].X, Centers[i].Y), FVector2D(Centers[i - 1].X, Centers[i - 1].Y));
			const FVector2D Tan = Tans[i];
			const FVector2D Right(-Tan.Y, Tan.X);
			const float BaseZ = Centers[i].Z + ZOffset;

			for (int32 c = 0; c <= Cols; ++c)
			{
				const float Frac = (static_cast<float>(c) / Cols) * 2.f - 1.f; // -1..+1
				const FVector2D Pt = FVector2D(Centers[i].X, Centers[i].Y) + Right * (Frac * HalfW);
				// Subtle flat edge lip drop (-1.5 cm at outer edge) + dead-flat wheel lanes!
				const float EdgeDrop = (FMath::Abs(Frac) > 0.92f) ? -3.f : 0.f;
				V.Add(FVector(Pt.X, Pt.Y, BaseZ + EdgeDrop));
				N.Add(FVector(0.f, 0.f, 1.f));
				UV.Add(FVector2D((Frac + 1.f) * 1.9f, DistAccum * 0.002f));
			}

			// Streetlamps every 280m along paved coastal highways/bridges & near 4-way intersections!
			const VVFloridaGeo::FRoadQuery QCross = VVFloridaGeo::QueryRoadNetwork(Centers[i].X + Right.X * 1400.f, Centers[i].Y + Right.Y * 1400.f);
			const float CoastIn = VVFloridaGeo::EvaluateCoastSignedDist(Centers[i].X, Centers[i].Y);
			const bool bIsBridge = (CoastIn < 1800.f);
			if (bPaved && StreetLampISM && (i % 7 == 0) && (bIsBridge || QCross.bAtIntersection || RoadId <= 1))
			{
				const float SideSign = ((i / 7) % 2 == 0) ? 1.f : -1.f;
				const FVector2D LP = FVector2D(Centers[i].X, Centers[i].Y) + Right * (SideSign * (HalfW + 145.f));
				const float LampYaw = FMath::RadiansToDegrees(FMath::Atan2(-SideSign * Right.Y, -SideSign * Right.X));
				LampTransforms.Add(FTransform(FRotator(0.f, LampYaw, 0.f), FVector(LP.X, LP.Y, BaseZ - 8.f), FVector(1.05f)));
			}

			// Guardrails strictly on water bridges/causeways (NEVER blocking dry roadside exits!)
			if (bPaved && bIsBridge && GuardrailISM && i + 1 < Centers.Num())
			{
				for (float SideSign : {-1.f, 1.f})
				{
					const FVector2D GP = FVector2D(Centers[i].X, Centers[i].Y) + Right * (SideSign * (HalfW - 22.f));
					const float GYaw = FMath::RadiansToDegrees(FMath::Atan2(Tan.Y, Tan.X)) + (SideSign < 0.f ? 180.f : 0.f);
					GuardrailTransforms.Add(FTransform(FRotator(0.f, GYaw, 0.f), FVector(GP.X, GP.Y, BaseZ + 4.f), FVector(1.f, 1.f, 1.f)));
				}
			}

			// Centerline double-yellow & white edge lines (skip right inside intersections!)
			if (bPaved && bEmitMarkings && i + 1 < Centers.Num())
			{
				const FVector2D P0(Centers[i].X, Centers[i].Y);
				const FVector2D P1(Centers[i + 1].X, Centers[i + 1].Y);
				const FVector2D NextR(-Tans[i + 1].Y, Tans[i + 1].X);
				const float Z0 = BaseZ + 1.25f;
				const float Z1 = Centers[i + 1].Z + ZOffset + 1.25f;

				auto EmitStrip = [&](TArray<FVector>& MV, TArray<FVector>& MN, TArray<FVector2D>& MUV, TArray<int32>& MT, float LatOff, float W)
				{
					const int32 MB = MV.Num();
					MV.Add(FVector(P0 + Right * (LatOff - W), Z0));
					MV.Add(FVector(P0 + Right * (LatOff + W), Z0));
					MV.Add(FVector(P1 + NextR * (LatOff + W), Z1));
					MV.Add(FVector(P1 + NextR * (LatOff - W), Z1));
					MN.Append({FVector(0,0,1), FVector(0,0,1), FVector(0,0,1), FVector(0,0,1)});
					MUV.Append({FVector2D(0,0), FVector2D(1,0), FVector2D(1,1), FVector2D(0,1)});
					MT.Append({MB, MB+1, MB+2, MB, MB+2, MB+3});
				};
				// Skip markings when crossing another highway center box!
				const bool bNearX = (RoadId != 1 && FMath::Abs(P0.X - 42000.f) < 620.f)
					|| (RoadId != 2 && FMath::Abs(P0.X - 480000.f) < 620.f);
				if (!bNearX)
				{
					EmitStrip(YellV, YellN, YellUV, YellT, -13.f, 5.5f);
					EmitStrip(YellV, YellN, YellUV, YellT,  13.f, 5.5f);
					EmitStrip(WhtV, WhtN, WhtUV, WhtT, -HalfW + 36.f, 7.0f);
					EmitStrip(WhtV, WhtN, WhtUV, WhtT,  HalfW - 36.f, 7.0f);
				}
			}
		}
		for (int32 i = 0; i < Centers.Num() - 1; ++i)
		{
			const int32 R0 = BaseV + i * (Cols + 1);
			const int32 R1 = BaseV + (i + 1) * (Cols + 1);
			for (int32 c = 0; c < Cols; ++c)
			{
				const int32 i00 = R0 + c;
				const int32 i01 = R0 + c + 1;
				const int32 i10 = R1 + c;
				const int32 i11 = R1 + c + 1;
				T.Add(i00); T.Add(i01); T.Add(i11);
				T.Add(i00); T.Add(i11); T.Add(i10);
			}
		}
	};

	auto SampleRoadZ = [](float X, float Y) -> float
	{
		const float CoastIn = VVFloridaGeo::EvaluateCoastSignedDist(X, Y);
		const float Macro = 225.f + 15.f * VVFloridaGeo::SmoothStep01((X / VVFloridaGeo::Km - 3.5f) / 6.0f);
		if (CoastIn < 15000.f)
		{
			const float T = VVFloridaGeo::SmoothStep01((25000.f - CoastIn) / 55000.f);
			return FMath::Lerp(Macro, 380.f, T);
		}
		return Macro;
	};

	// Road 0: Main Spine US-27 + Keys Overseas Highway (-12.2 km to +16.4 km)
	{
		TArray<FVector> Pts; TArray<FVector2D> Tans;
		for (float X = -1220000.f; X <= 1640000.f; X += 4000.f)
		{
			const float Y = VVFloridaGeo::GetMainSpineY(X);
			const float dY = (VVFloridaGeo::GetMainSpineY(X + 500.f) - VVFloridaGeo::GetMainSpineY(X - 500.f)) / 1000.f;
			Pts.Add(FVector(X, Y, SampleRoadZ(X, Y)));
			Tans.Add(FVector2D(1.f, dY).GetSafeNormal());
		}
		AddRibbon(Pts, Tans, 470.f, 0.f, true, true, 0);
	}

	// Road 1: US-41 Tamiami Trail East-West crossing at X = +420 m (+0.3 cm micro-offset prevents intersection Z-fighting)
	{
		TArray<FVector> Pts; TArray<FVector2D> Tans;
		for (float Y = -435000.f; Y <= 435000.f; Y += 4000.f)
		{
			const float S = VVFloridaGeo::SmoothStep01(FMath::Abs(Y) / 110000.f);
			const float X = 42000.f + 16000.f * FMath::Sin(Y * 0.000008f) * S;
			const float dX = 16000.f * 0.000008f * FMath::Cos(Y * 0.000008f) * S;
			Pts.Add(FVector(X, Y, SampleRoadZ(X, Y)));
			Tans.Add(FVector2D(dX, 1.f).GetSafeNormal());
		}
		AddRibbon(Pts, Tans, 450.f, 0.35f, true, true, 1);
	}

	// Road 2: I-75 Alligator Alley cross-state at X = +4.8 km
	{
		TArray<FVector> Pts; TArray<FVector2D> Tans;
		for (float Y = -475000.f; Y <= 475000.f; Y += 5000.f)
		{
			Pts.Add(FVector(480000.f, Y, SampleRoadZ(480000.f, Y)));
			Tans.Add(FVector2D(0.f, 1.f));
		}
		AddRibbon(Pts, Tans, 480.f, 0.35f, true, true, 2);
	}

	// Road 3 & 4: Atlantic & Gulf Coastal Scenic Highways (-1.8 km .. +11.5 km)
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const float Sign = (Side == 0) ? 1.f : -1.f;
		TArray<FVector> Pts; TArray<FVector2D> Tans;
		for (float X = -180000.f; X <= 1150000.f; X += 5000.f)
		{
			const float Y = Sign * (355000.f + 35000.f * VVFloridaGeo::SmoothStep01((X + 150000.f) / 800000.f)) + 18000.f * FMath::Sin(X * 0.0000045f);
			Pts.Add(FVector(X, Y, SampleRoadZ(X, Y)));
			Tans.Add(FVector2D(1.f, 0.f));
		}
		AddRibbon(Pts, Tans, 430.f, 0.15f, true, true, 3 + Side);
	}

	// Road 5: Lake Okeechobee Scenic Dike Loop
	{
		const FVector2D C(940000.f, 30000.f);
		constexpr float R = 222000.f;
		TArray<FVector> Pts; TArray<FVector2D> Tans;
		for (int32 k = 0; k <= 120; ++k)
		{
			const float A = (k / 120.f) * UE_TWO_PI;
			const float X = C.X + R * FMath::Cos(A);
			const float Y = C.Y + R * FMath::Sin(A);
			Pts.Add(FVector(X, Y, 240.f));
			Tans.Add(FVector2D(-FMath::Sin(A), FMath::Cos(A)));
		}
		AddRibbon(Pts, Tans, 420.f, 0.50f, true, true, 5);
	}

	// Road 6: Big Cypress Gravel Swamp Trail loop connecting South-West wetlands cleanly up to Tamiami Trail
	{
		const FVector2D C(-135000.f, -165000.f);
		TArray<FVector> Pts; TArray<FVector2D> Tans;
		for (int32 k = 0; k <= 80; ++k)
		{
			const float A = (k / 80.f) * UE_TWO_PI;
			const float X = C.X + 177000.f * FMath::Cos(A);
			const float Y = C.Y + 120000.f * FMath::Sin(A);
			const VVFloridaGeo::FRoadQuery Q = VVFloridaGeo::QueryRoadNetwork(X, Y);
			const float Ramp = VVFloridaGeo::SmoothStep01((100000.f - FMath::Abs(X - 42000.f)) / 75000.f);
			Pts.Add(FVector(X, Y, FMath::Lerp(165.f, 224.f, Ramp)));
			Tans.Add(FVector2D(-1.77f * FMath::Sin(A), 1.20f * FMath::Cos(A)).GetSafeNormal());
			(void)Q;
		}
		AddRibbon(Pts, Tans, 340.f, -0.3f, false, false, 6);
	}

	RoadAsphaltMesh->CreateMeshSection(0, AspV, AspT, AspN, AspUV, TArray<FColor>(), TArray<FProcMeshTangent>(), true);
	if (GrvV.Num() > 0)
	{
		RoadGravelMesh->CreateMeshSection(0, GrvV, GrvT, GrvN, GrvUV, TArray<FColor>(), TArray<FProcMeshTangent>(), true);
	}
	if (YellV.Num() > 0)
	{
		RoadMarkingsMesh->CreateMeshSection(0, YellV, YellT, YellN, YellUV, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
	}
	if (WhtV.Num() > 0)
	{
		RoadMarkingsMesh->CreateMeshSection(1, WhtV, WhtT, WhtN, WhtUV, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
	}
	if (GuardrailISM && GuardrailTransforms.Num() > 0)
	{
		GuardrailISM->AddInstances(GuardrailTransforms, false, false);
	}
	if (StreetLampISM && LampTransforms.Num() > 0)
	{
		StreetLampISM->AddInstances(LampTransforms, false, false);
	}
	UE_LOG(LogTemp, Display, TEXT("VVFlorida: Built highway network (%d verts, %d lamps, %d bridge rails)"), AspV.Num(), LampTransforms.Num(), GuardrailTransforms.Num());
}

void AVVEndlessRoad::UpdateStreamedChunks(const FVector& ViewerPos, const FVector& CameraPos, bool bInitial)
{
	CSV_SCOPED_TIMING_STAT(VVWorld, StreamChunks);
	const FIntPoint CenterChunk(
		FMath::FloorToInt(ViewerPos.X / ChunkSizeCm),
		FMath::FloorToInt(ViewerPos.Y / ChunkSizeCm));

	auto DistanceToCenter = [&](const FIntPoint& Key)
	{
		return FMath::Max(FMath::Abs(Key.X - CenterChunk.X), FMath::Abs(Key.Y - CenterChunk.Y));
	};
	if (CenterChunk != LastRebuildCenterChunk)
	{
		LastRebuildCenterChunk = CenterChunk;
		PendingChunks.Reset();

		for (int32 dx = -NearGridRadius; dx <= NearGridRadius; ++dx)
		{
			for (int32 dy = -NearGridRadius; dy <= NearGridRadius; ++dy)
			{
				const FIntPoint Key(CenterChunk.X + dx, CenterChunk.Y + dy);
				if (!StreamedChunks.Contains(Key))
				{
					PendingChunks.Add(Key);
				}
			}
		}
		// Pop from the end, starting nearest the pawn.
		PendingChunks.StableSort([&](const FIntPoint& A, const FIntPoint& B)
		{
			auto DistanceSquared = [&](const FIntPoint& Key)
			{
				return FVector2D::DistSquared(FVector2D(ViewerPos.X, ViewerPos.Y),
					FVector2D((Key.X + .5f) * ChunkSizeCm, (Key.Y + .5f) * ChunkSizeCm));
			};
			return DistanceSquared(A) > DistanceSquared(B);
		});
	}

	// Build spawn collision synchronously as before. In play, stagger new cells;
	// still build the pawn's current cell immediately after a teleport.
	while (!PendingChunks.IsEmpty())
	{
		const FIntPoint Key = PendingChunks.Pop(EAllowShrinking::No);
		BuildTerrainChunk(Key, CameraPos);
		if (!bInitial && StreamedChunks.Contains(CenterChunk))
		{
			break;
		}
	}

	FIntPoint ReleaseKey;
	bool bRelease = false;
	for (const auto& Pair : StreamedChunks)
	{
		if (DistanceToCenter(Pair.Key) > RetainedGridRadius &&
			(!bRelease || DistanceToCenter(Pair.Key) > DistanceToCenter(ReleaseKey)))
		{
			ReleaseKey = Pair.Key;
			bRelease = true;
		}
	}
	if (bRelease)
	{
		ReleaseTerrainChunk(ReleaseKey);
	}
	if (!bInitial && FVector::DistSquared2D(CameraPos, LastFloraCameraPos) >= FMath::Square(FloraPollDistance))
	{
		UpdateFloraResidency(CameraPos);
	}
	CSV_CUSTOM_STAT(VVWorld, StreamedChunks, StreamedChunks.Num(), ECsvCustomStatOp::Set);
}

UProceduralMeshComponent* AVVEndlessRoad::CreateChunkSurface(UMaterialInterface* Material, bool bCollision)
{
	UProceduralMeshComponent* Surface = NewObject<UProceduralMeshComponent>(this);
	Surface->SetupAttachment(RootComponent);
	Surface->bUseComplexAsSimpleCollision = bCollision;
	Surface->SetCanEverAffectNavigation(false);
	Surface->SetCastShadow(bCollision);
	if (bCollision) Surface->SetCollisionProfileName(TEXT("BlockAll"));
	else Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (Material) Surface->SetMaterial(0, Material);
	Surface->RegisterComponent();
	return Surface;
}

void AVVEndlessRoad::ReleaseTerrainChunk(const FIntPoint& ChunkCoord)
{
	FStreamedChunk Chunk;
	if (!StreamedChunks.RemoveAndCopyValue(ChunkCoord, Chunk)) return;
	for (const FFloraChunkBatch& Batch : Chunk.Flora)
	{
		if (!Batch.LiveIds.IsEmpty()) FloraPools[Batch.Pool]->RemoveInstancesById(Batch.LiveIds, false);
	}
	if (TrunkColliderISM && !Chunk.Trunks.IsEmpty()) TrunkColliderISM->RemoveInstancesById(Chunk.Trunks, false);
	if (Chunk.Ground) Chunk.Ground->DestroyComponent();
	if (Chunk.Water) Chunk.Water->DestroyComponent();
}

void AVVEndlessRoad::UpdateFloraResidency(const FVector& CameraPos)
{
	CSV_SCOPED_TIMING_STAT(VVWorld, FloraResidency);
	LastFloraCameraPos = CameraPos;
	if (!CVarFloraResidency.GetValueOnGameThread()) return;
	for (auto& Pair : StreamedChunks)
	{
		for (FFloraChunkBatch& Batch : Pair.Value.Flora)
		{
			const float Limit = FloraEndDistance[Batch.Pool];
			const float DistanceSquared = Batch.Bounds.ComputeSquaredDistanceToPoint(FVector(CameraPos.X, CameraPos.Y, 0.));
			if (Batch.LiveIds.IsEmpty())
			{
				if (DistanceSquared <= FMath::Square(Limit + FloraLoadMargin))
					Batch.LiveIds = FloraPools[Batch.Pool]->AddInstancesById(Batch.Transforms, false, false);
			}
			else if (DistanceSquared > FMath::Square(Limit + FloraUnloadMargin))
			{
				FloraPools[Batch.Pool]->RemoveInstancesById(Batch.LiveIds, false);
				Batch.LiveIds.Reset();
			}
		}
	}
}

void AVVEndlessRoad::BuildTerrainChunk(const FIntPoint& ChunkCoord, const FVector& CameraPos)
{
	CSV_SCOPED_TIMING_STAT(VVWorld, BuildTerrainChunk);
	FStreamedChunk& Chunk = StreamedChunks.Add(ChunkCoord);
	const float X0 = ChunkCoord.X * ChunkSizeCm;
	const float Y0 = ChunkCoord.Y * ChunkSizeCm;

	// Quick ocean-only skip: if chunk corners are deep offshore (< -450m from peninsula), skip near terrain & flora!
	VVFloridaGeo::FBiomeSample C0 = VVFloridaGeo::EvaluateBiome(X0 + ChunkSizeCm * 0.5f, Y0 + ChunkSizeCm * 0.5f);
	if (C0.PeninsulaMask < -42000.f)
	{
		return;
	}

	constexpr int32 Cells = 34; // 400m / 34 = 11.7m vertices (crisp swamp sloughs & mud banks right beside road!)
	const float Step = ChunkSizeCm / Cells;

	TArray<FVector> V, N, WV, WN;
	TArray<FVector2D> UV, WUV;
	TArray<FColor> Col;
	TArray<int32> Tris, WTris;
	constexpr int32 VertexCount = (Cells + 1) * (Cells + 1);
	V.Reserve(VertexCount); N.Reserve(VertexCount); UV.Reserve(VertexCount); Col.Reserve(VertexCount);
	WV.Reserve(VertexCount); WN.Reserve(VertexCount); WUV.Reserve(VertexCount);
	Tris.Reserve(6 * Cells * Cells);

	bool bAnySwampWater = false;
	const bool bClipBuriedWater = CVarClipBuriedWater.GetValueOnGameThread() != 0;
	// The water material displaces the surface by at most 4 cm vertically and
	// 1.7 cm horizontally. Leave additional room for that displacement.
	constexpr float MaxBuriedWaterClearance = 18.f;
	for (int32 ix = 0; ix <= Cells; ++ix)
	{
		const float X = X0 + ix * Step;
		for (int32 iy = 0; iy <= Cells; ++iy)
		{
			const float Y = Y0 + iy * Step;
			VVFloridaGeo::FBiomeSample Bio;
			const float Z = VVFloridaGeo::SampleGroundZ(X, Y, &Bio, nullptr);
			const float Zdx = VVFloridaGeo::SampleGroundZ(X + 180.f, Y) - VVFloridaGeo::SampleGroundZ(X - 180.f, Y);
			const float Zdy = VVFloridaGeo::SampleGroundZ(X, Y + 180.f) - VVFloridaGeo::SampleGroundZ(X, Y - 180.f);
			const FVector SurfNrm(-Zdx / 360.f, -Zdy / 360.f, 1.f);

			V.Add(FVector(X, Y, Z));
			N.Add(SurfNrm.GetSafeNormal());
			UV.Add(FVector2D(X * 0.002f, Y * 0.002f));
			Col.Add(FColor(
				static_cast<uint8>(FMath::Clamp(Bio.SandFactor * 255.f, 0.f, 255.f)),
				static_cast<uint8>(FMath::Clamp((Bio.SwampFactor + Bio.bHasSwampWater * 0.45f) * 255.f, 0.f, 255.f)),
				static_cast<uint8>(FMath::Clamp(Bio.SawgrassFactor * 255.f, 0.f, 255.f)),
				255));

			if (Bio.bHasSwampWater || Bio.bHasLakeWater)
			{
				bAnySwampWater = true;
			}
			const float WaterZ = Bio.bHasLakeWater ? VVFloridaGeo::LakeOkeechobeeZ : VVFloridaGeo::SwampWaterZ;
			WV.Add(FVector(X, Y, (Bio.PeninsulaMask > 8000.f) ? WaterZ : -140.f));
			WN.Add(FVector(0, 0, 1));
			WUV.Add(FVector2D(X * 0.001f, Y * 0.001f));
		}
	}

	for (int32 ix = 0; ix < Cells; ++ix)
	{
		for (int32 iy = 0; iy < Cells; ++iy)
		{
			const int32 i00 = ix * (Cells + 1) + iy;
			const int32 i01 = i00 + 1;
			const int32 i10 = (ix + 1) * (Cells + 1) + iy;
			const int32 i11 = i10 + 1;
			Tris.Add(i00); Tris.Add(i01); Tris.Add(i11);
			Tris.Add(i00); Tris.Add(i11); Tris.Add(i10);
			if (bAnySwampWater)
			{
				const auto AddWaterTriangle = [&](int32 A, int32 B, int32 C)
				{
					if (!bClipBuriedWater ||
						V[A].Z <= WV[A].Z + MaxBuriedWaterClearance ||
						V[B].Z <= WV[B].Z + MaxBuriedWaterClearance ||
						V[C].Z <= WV[C].Z + MaxBuriedWaterClearance)
					{
						WTris.Add(A); WTris.Add(B); WTris.Add(C);
					}
				};
				AddWaterTriangle(i00, i01, i11);
				AddWaterTriangle(i00, i11, i10);
			}
		}
	}
	Chunk.Ground = CreateChunkSurface(TerrainMat, true);
	Chunk.Ground->CreateMeshSection(0, V, Tris, N, UV, Col, TArray<FProcMeshTangent>(), true);

	if (!WTris.IsEmpty() && SwampWaterMat)
	{
		Chunk.Water = CreateChunkSurface(SwampWaterMat, false);
		Chunk.Water->CreateMeshSection(0, WV, WTris, WN, WUV, TArray<FColor>(), TArray<FProcMeshTangent>(), false);
	}

	// Scatter HYPER-DENSE South Florida Vegetation, Multi-Tier Palms, Swamp Banyans & Grass Carpet!
	if (FloraPools.Num() > 0)
	{
		FRandomStream Rng(static_cast<int32>(Hash2D(ChunkCoord.X, ChunkCoord.Y, 9137u)));

		TArray<TArray<FTransform>> PerPoolBatch;
		PerPoolBatch.SetNum(FloraPools.Num());
		TArray<FTransform> TrunkColXforms;

		auto QueueInstance = [&](int32 PoolIdx, const FVector& Pos, float UserScale, float MaxTiltDeg, float ZStretch = 1.0f)
		{
			if (!FloraPools.IsValidIndex(PoolIdx)) return;
			const float BS = FloraBaseScale.IsValidIndex(PoolIdx) ? FloraBaseScale[PoolIdx] : 1.0f;
			const float S = UserScale * BS;
			PerPoolBatch[PoolIdx].Add(FTransform(
				FRotator(Rng.FRandRange(-MaxTiltDeg, MaxTiltDeg), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-MaxTiltDeg, MaxTiltDeg)),
				Pos,
				FVector(S, S, S * ZStretch)));
		};

		// 1. Tall & Medium Canopy Layer: 240 Royal/Coconut/Fan/Pinnate Palms, Prop-Root Swamp Banyans, Buttress Giants & Pines!
		const int32 TargetTrees = FMath::RoundToInt(ScaleCount(240));
		for (int32 k = 0; k < TargetTrees; ++k)
		{
			const float TX = X0 + Rng.FRandRange(60.f, ChunkSizeCm - 60.f);
			const float TY = Y0 + Rng.FRandRange(60.f, ChunkSizeCm - 60.f);
			VVFloridaGeo::FBiomeSample Bio;
			VVFloridaGeo::FRoadQuery Rd;
			const float TZ = VVFloridaGeo::SampleGroundZ(TX, TY, &Bio, &Rd);

			if (Bio.PeninsulaMask < 1600.f || Bio.bHasLakeWater) continue;
			if (Rd.bValid && Rd.Dist < Rd.HalfWidth + 235.f) continue;

			const float MeadowMask = VVFloridaGeo::ValueNoise2D(TX * 0.000019f + 5.f, TY * 0.000019f - 8.f);
			const bool bNearRoadBorder = Rd.bValid && Rd.Dist < Rd.HalfWidth + 3400.f;
			const bool bOpenField = !bNearRoadBorder && (MeadowMask > 0.78f && Bio.HammockFactor < 0.3f);
			if (bOpenField && Rng.FRand() > 0.22f) continue;

			int32 ChosenPool = -1;
			float MinS = 0.85f, MaxS = 1.38f;
			if (Bio.SandFactor > 0.42f)
			{
				if (TZ < 48.f && Pool_Mangroves.Num() > 0 && Rng.FRand() < 0.55f)
				{
					ChosenPool = Pool_Mangroves[Rng.RandRange(0, Pool_Mangroves.Num() - 1)];
				}
				else if (Pool_Palms.Num() > 0)
				{
					ChosenPool = Pool_Palms[Rng.RandRange(0, Pool_Palms.Num() - 1)];
				}
			}
			else if (Bio.SwampFactor > 0.34f || Bio.bHasSwampWater)
			{
				const float Pick = Rng.FRand();
				if (Pick < 0.52f && Pool_Cypress.Num() > 0)
				{
					ChosenPool = Pool_Cypress[Rng.RandRange(0, Pool_Cypress.Num() - 1)];
				}
				else if (Pick < 0.76f && Pool_Palms.Num() > 0)
				{
					ChosenPool = Pool_Palms[Rng.RandRange(0, Pool_Palms.Num() - 1)];
				}
				else if (Pool_Mangroves.Num() > 0)
				{
					ChosenPool = Pool_Mangroves[Rng.RandRange(0, Pool_Mangroves.Num() - 1)];
				}
			}
			else if (Bio.HammockFactor > 0.34f)
			{
				if (Rng.FRand() < 0.50f && Pool_HammockTrees.Num() > 0)
				{
					ChosenPool = Pool_HammockTrees[Rng.RandRange(0, Pool_HammockTrees.Num() - 1)];
				}
				else if (Pool_Palms.Num() > 0)
				{
					ChosenPool = Pool_Palms[Rng.RandRange(0, Pool_Palms.Num() - 1)];
				}
			}
			else
			{
				const float Pick = Rng.FRand();
				if (Pick < 0.54f && Pool_Palms.Num() > 0)
				{
					ChosenPool = Pool_Palms[Rng.RandRange(0, Pool_Palms.Num() - 1)];
				}
				else if (Pick < 0.78f && Pool_Pinelands.Num() > 0)
				{
					ChosenPool = Pool_Pinelands[Rng.RandRange(0, Pool_Pinelands.Num() - 1)];
				}
				else if (Pool_Cypress.Num() > 0)
				{
					ChosenPool = Pool_Cypress[Rng.RandRange(0, Pool_Cypress.Num() - 1)];
				}
			}

			if (ChosenPool >= 0)
			{
				const float S = Rng.FRandRange(MinS, MaxS);
				QueueInstance(ChosenPool, FVector(TX, TY, TZ - 8.f), S, 3.2f, Rng.FRandRange(0.92f, 1.12f));
				TrunkColXforms.Add(FTransform(FRotator::ZeroRotator, FVector(TX, TY, TZ + 120.f), FVector(0.55f * S, 0.55f * S, 2.2f)));
			}
		}

		// 2. Small / Juvenile Palms, Banana Palms & 5m Swamp Tree Ferns (180 per chunk вЂ” multi-height tropical layering!)
		if (Pool_SmallPalms.Num() > 0)
		{
			const int32 TargetSmallPalms = FMath::RoundToInt(ScaleCount(180));
			for (int32 sp = 0; sp < TargetSmallPalms; ++sp)
			{
				const float SX = X0 + Rng.FRandRange(50.f, ChunkSizeCm - 50.f);
				const float SY = Y0 + Rng.FRandRange(50.f, ChunkSizeCm - 50.f);
				VVFloridaGeo::FBiomeSample Bio;
				VVFloridaGeo::FRoadQuery Rd;
				const float SZ = VVFloridaGeo::SampleGroundZ(SX, SY, &Bio, &Rd);
				if (Bio.PeninsulaMask < 1400.f || Bio.bHasLakeWater || SZ < 10.f) continue;
				if (Rd.bValid && Rd.Dist < Rd.HalfWidth + 165.f) continue;

				const int32 SPool = Pool_SmallPalms[Rng.RandRange(0, Pool_SmallPalms.Num() - 1)];
				QueueInstance(SPool, FVector(SX, SY, SZ - 6.f), Rng.FRandRange(0.75f, 1.45f), 4.0f, Rng.FRandRange(0.90f, 1.18f));
			}
		}

		// 3. Lush Swamp & Jungle Understory: Elephant Ears, Heliconia, Bird of Paradise, Ferns & Dense Bushes (540 per chunk!)
		const int32 TargetUnderstory = FMath::RoundToInt(ScaleCount(540));
		for (int32 u = 0; u < TargetUnderstory; ++u)
		{
			const float UX = X0 + Rng.FRandRange(40.f, ChunkSizeCm - 40.f);
			const float UY = Y0 + Rng.FRandRange(40.f, ChunkSizeCm - 40.f);
			VVFloridaGeo::FBiomeSample Bio;
			VVFloridaGeo::FRoadQuery Rd;
			const float UZ = VVFloridaGeo::SampleGroundZ(UX, UY, &Bio, &Rd);

			if (Bio.PeninsulaMask < 1100.f || Bio.bHasLakeWater || UZ < -12.f) continue;
			if (Rd.bValid && Rd.Dist < Rd.HalfWidth + 105.f) continue;

			int32 UP = -1;
			if ((Bio.bHasSwampWater || Bio.SwampFactor > 0.32f || UZ < 75.f) && Pool_Sawgrass.Num() > 0 && Rng.FRand() < 0.62f)
			{
				UP = Pool_Sawgrass[Rng.RandRange(0, Pool_Sawgrass.Num() - 1)];
			}
			else if (Pool_Understory.Num() > 0)
			{
				UP = Pool_Understory[Rng.RandRange(0, Pool_Understory.Num() - 1)];
			}
			if (UP >= 0)
			{
				QueueInstance(UP, FVector(UX, UY, UZ - 5.f), Rng.FRandRange(0.90f, 1.65f), 4.5f, Rng.FRandRange(0.90f, 1.25f));
			}
		}

		// 4. CONTINUOUS PHOTOGRAMMETRY GRASS CARPET ("С‚СЂРёР»Р»РёРѕРЅС‹ С‚СЂР°РІС‹"): 1,800 chunk-wide + extra dense roadside verge carpet!
		if (Pool_GrassCarpet.Num() > 0)
		{
			const int32 TargetGrass = FMath::RoundToInt(ScaleCount(1800));
			const int32 VergeExtra = FMath::Clamp(CVarFloraVerge.GetValueOnGameThread(), 0, 4);
			for (int32 g = 0; g < TargetGrass; ++g)
			{
				const float GX = X0 + Rng.FRandRange(20.f, ChunkSizeCm - 20.f);
				const float GY = Y0 + Rng.FRandRange(20.f, ChunkSizeCm - 20.f);
				VVFloridaGeo::FBiomeSample Bio;
				VVFloridaGeo::FRoadQuery Rd;
				const float GZ = VVFloridaGeo::SampleGroundZ(GX, GY, &Bio, &Rd);

				if (Bio.PeninsulaMask < 900.f || Bio.bHasLakeWater) continue;
				// Leave deep swamp water center open so crystal-clear SingleLayerWater & wet mud shine!
				if (GZ < VVFloridaGeo::SwampWaterZ - 14.f) continue;
				if (Rd.bValid && Rd.Dist < Rd.HalfWidth + 75.f) continue;

				const int32 GP = Pool_GrassCarpet[Rng.RandRange(0, Pool_GrassCarpet.Num() - 1)];
				QueueInstance(GP, FVector(GX, GY, GZ - 4.f), Rng.FRandRange(0.95f, 1.68f), 5.0f, Rng.FRandRange(0.95f, 1.45f));

				// Extra roadside meadow/verge carpet within 60m of any highway. This used to add
				// two extra clumps per grass instance, which tripled the grass count in the one
				// place the player always looks; vv.FloraVerge controls it now.
				if (VergeExtra > 0 && Rd.bValid && Rd.Dist < Rd.HalfWidth + 6000.f)
				{
					for (int32 c = 0; c < VergeExtra; ++c)
					{
						const float Ox = GX + Rng.FRandRange(-210.f, 210.f);
						const float Oy = GY + Rng.FRandRange(-210.f, 210.f);
						VVFloridaGeo::FRoadQuery Rd2;
						const float Oz = VVFloridaGeo::SampleGroundZ(Ox, Oy, nullptr, &Rd2);
						if ((!Rd2.bValid || Rd2.Dist >= Rd2.HalfWidth + 75.f) && Oz >= VVFloridaGeo::SwampWaterZ - 12.f)
						{
							const int32 GP2 = Pool_GrassCarpet[Rng.RandRange(0, Pool_GrassCarpet.Num() - 1)];
							QueueInstance(GP2, FVector(Ox, Oy, Oz - 4.f), Rng.FRandRange(0.95f, 1.65f), 5.0f, Rng.FRandRange(1.0f, 1.50f));
						}
					}
				}
			}
		}

		// 5. Mossy Swamp Rocks & Sprawling Root Clusters along banks/sloughs
		if (Pool_Rocks.Num() > 0)
		{
			const int32 TargetRocks = FMath::RoundToInt(ScaleCount(28));
			for (int32 r = 0; r < TargetRocks; ++r)
			{
				const float RX = X0 + Rng.FRandRange(160.f, ChunkSizeCm - 160.f);
				const float RY = Y0 + Rng.FRandRange(160.f, ChunkSizeCm - 160.f);
				VVFloridaGeo::FBiomeSample Bio;
				VVFloridaGeo::FRoadQuery Rd;
				const float RZ = VVFloridaGeo::SampleGroundZ(RX, RY, &Bio, &Rd);
				if (Bio.PeninsulaMask < 900.f || (Rd.bValid && Rd.Dist < Rd.HalfWidth + 320.f)) continue;
				const int32 RP = Pool_Rocks[Rng.RandRange(0, Pool_Rocks.Num() - 1)];
				QueueInstance(RP, FVector(RX, RY, RZ - 10.f), Rng.FRandRange(0.75f, 1.45f), 3.0f);
			}
		}

		// An independent seed keeps all existing vegetation exactly where it was.
		if (CVarWetlandDetail.GetValueOnGameThread() && (!Pool_WetlandCypress.IsEmpty() || !Pool_WetlandReeds.IsEmpty()))
		{
			FRandomStream WetlandRng(static_cast<int32>(Hash2D(ChunkCoord.X, ChunkCoord.Y, 4729u)));
			auto ScatterWetland = [&](const TArray<int32>& Pools, float X, float Y, float Z,
				float Scale, bool bTrunk)
			{
				if (Pools.IsEmpty()) return;
				const int32 Pool = Pools[WetlandRng.RandRange(0, Pools.Num() - 1)];
				const float S = FloraBaseScale[Pool] * Scale;
				PerPoolBatch[Pool].Emplace(FRotator(0, WetlandRng.FRandRange(0.f, 360.f), 0),
					FVector(X, Y, Z - 4.f), FVector(S));
				if (bTrunk)
				{
					TrunkColXforms.Emplace(FRotator::ZeroRotator, FVector(X, Y, Z + 120.f), FVector(.55f * S, .55f * S, 2.2f));
				}
			};
			constexpr int32 Bands = 12;
			for (int32 IX = 0; IX < Bands; ++IX)
			{
				for (int32 IY = 0; IY < Bands; ++IY)
				{
					const float X = X0 + (IX + WetlandRng.FRand()) * (ChunkSizeCm / Bands);
					const float Y = Y0 + (IY + WetlandRng.FRand()) * (ChunkSizeCm / Bands);
					VVFloridaGeo::FBiomeSample Bio;
					VVFloridaGeo::FRoadQuery Road;
					const float Z = VVFloridaGeo::SampleGroundZ(X, Y, &Bio, &Road);
					if (Bio.PeninsulaMask < 8000.f || Bio.bHasLakeWater || Bio.SandFactor > .40f ||
						(Road.bValid && Road.Dist < Road.HalfWidth + 450.f)) continue;
					const float Depth = VVFloridaGeo::SwampWaterZ - Z;
					if (Depth < -34.f || Depth > 48.f) continue;
					const float Patch = VVFloridaGeo::ValueNoise2D(X * .00039f + 9.f, Y * .00039f - 7.f);
					if (Patch > .58f && WetlandRng.FRand() < .26f)
					{
						ScatterWetland(Pool_WetlandCypress, X, Y, Z, WetlandRng.FRandRange(.66f, 1.08f), true);
					}
					if (Patch > .38f && Depth <= 27.f)
					{
						const int32 ReedsPerBand = FMath::RoundToInt(ScaleCount(5));
					for (int32 Plant = 0; Plant < ReedsPerBand; ++Plant)
						{
							const float PX = X + WetlandRng.FRandRange(-620.f, 620.f);
							const float PY = Y + WetlandRng.FRandRange(-620.f, 620.f);
							if (PX < X0 || PX >= X0 + ChunkSizeCm || PY < Y0 || PY >= Y0 + ChunkSizeCm) continue;
							VVFloridaGeo::FRoadQuery PlantRoad;
							const float PZ = VVFloridaGeo::SampleGroundZ(PX, PY, nullptr, &PlantRoad);
							const float PlantDepth = VVFloridaGeo::SwampWaterZ - PZ;
							if (PlantDepth < -34.f || PlantDepth > 28.f ||
								(PlantRoad.bValid && PlantRoad.Dist < PlantRoad.HalfWidth + 160.f)) continue;
							ScatterWetland(Pool_WetlandReeds, PX, PY, PZ, WetlandRng.FRandRange(.68f, 1.30f), false);
						}
					}
				}
			}
		}

		// Short-range plants use smaller bins to avoid submitting whole patches far from the viewer.
		for (int32 p = 0; p < FloraPools.Num(); ++p)
		{
			if (PerPoolBatch[p].IsEmpty()) continue;
			TMap<FIntPoint, int32> Bins;
			const double BinSize = FloraEndDistance[p] <= 24000.f ? 6000. : 16000.;
			for (const FTransform& Transform : PerPoolBatch[p])
			{
				const FVector Location = Transform.GetLocation();
				const FIntPoint Bin(FMath::FloorToInt((Location.X - X0) / BinSize),
					FMath::FloorToInt((Location.Y - Y0) / BinSize));
				int32* Index = Bins.Find(Bin);
				if (!Index)
				{
					Index = &Bins.Add(Bin, Chunk.Flora.AddDefaulted());
					Chunk.Flora[*Index].Pool = p;
				}
				FFloraChunkBatch& Batch = Chunk.Flora[*Index];
				Batch.Transforms.Add(Transform);
				const double Pad = FloraMeshRadius[p] * Transform.GetMaximumAxisScale();
				Batch.Bounds += FVector(Location.X - Pad, Location.Y - Pad, 0.);
				Batch.Bounds += FVector(Location.X + Pad, Location.Y + Pad, 0.);
			}
		}
		for (FFloraChunkBatch& Batch : Chunk.Flora)
		{
			const float Limit = FloraEndDistance[Batch.Pool] + FloraLoadMargin;
			if (!CVarFloraResidency.GetValueOnGameThread() ||
				Batch.Bounds.ComputeSquaredDistanceToPoint(FVector(CameraPos.X, CameraPos.Y, 0.)) <= FMath::Square(Limit))
			{
				Batch.LiveIds = FloraPools[Batch.Pool]->AddInstancesById(Batch.Transforms, false, false);
			}
		}
		if (TrunkColliderISM && TrunkColXforms.Num() > 0)
		{
			Chunk.Trunks = TrunkColliderISM->AddInstancesById(TrunkColXforms, false, false);
		}
	}
}

void AVVEndlessRoad::InitWeatherAndAudio()
{
	// 1. Rain Streaks Pool (440 crisp falling droplets surrounding camera)
	if (UStaticMesh* DropMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
	{
		RainStreakISM = NewObject<UInstancedStaticMeshComponent>(this);
		RainStreakISM->SetupAttachment(RootComponent);
		RainStreakISM->SetStaticMesh(DropMesh);
		if (RainStreakMat) RainStreakISM->SetMaterial(0, RainStreakMat);
		RainStreakISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		RainStreakISM->SetCastShadow(false);
		RainStreakISM->SetHiddenInSceneCapture(true);
		RainStreakISM->bAffectDistanceFieldLighting = false;
		RainStreakISM->RegisterComponent();

		RainOffsets.Reserve(NumRainDrops);
		RainSpeeds.Reserve(NumRainDrops);
		TArray<FTransform> InitXforms;
		InitXforms.Reserve(NumRainDrops);
		for (int32 i = 0; i < NumRainDrops; ++i)
		{
			FVector Off(FMath::FRandRange(-1400.f, 1800.f), FMath::FRandRange(-1400.f, 1400.f), FMath::FRandRange(0.f, 1500.f));
			RainOffsets.Add(Off);
			RainSpeeds.Add(FMath::FRandRange(2100.f, 3200.f));
			InitXforms.Add(FTransform(FRotator(6.f, 0.f, -3.f), Off, FVector(0.004f, 0.004f, 1.15f)));
		}
		RainStreakISM->AddInstances(InitXforms, false, false);
		RainStreakISM->SetVisibility(bStormActive);
	}

	auto SpawnLoopAudio = [&](const TCHAR* AssetPath, float Vol) -> UAudioComponent*
	{
		if (USoundBase* Snd = LoadObject<USoundBase>(nullptr, AssetPath))
		{
			if (UAudioComponent* AC = UGameplayStatics::SpawnSound2D(GetWorld(), Snd, Vol, 1.f, 0.f, nullptr, false, false))
			{
				AC->Play();
				return AC;
			}
		}
		return nullptr;
	};

	RainLoopAudio = SpawnLoopAudio(TEXT("/Game/VV/Audio/sfx_rain_loop.sfx_rain_loop"), bStormActive ? 0.58f : 0.f);
	WindLoopAudio = SpawnLoopAudio(TEXT("/Game/VV/Audio/sfx_forest_wind.sfx_forest_wind"), 0.22f);
	OceanSurfAudio = SpawnLoopAudio(TEXT("/Game/VV/Audio/sfx_ocean_surf.sfx_ocean_surf"), 0.0f);
	ThunderSound = LoadObject<USoundBase>(nullptr, TEXT("/Game/VV/Audio/sfx_thunder.sfx_thunder"));
}

void AVVEndlessRoad::UpdateWeatherEffects(float DeltaSeconds, const FVector& CamPos, bool bInCar)
{
	if (RainLoopAudio)
	{
		const float TargetRainVol = bStormActive ? (bInCar ? 0.34f : 0.62f) : 0.0f;
		RainLoopAudio->SetVolumeMultiplier(FMath::FInterpTo(RainLoopAudio->VolumeMultiplier, TargetRainVol, DeltaSeconds, 3.0f));
	}
	if (OceanSurfAudio)
	{
		const float CoastIn = VVFloridaGeo::EvaluateCoastSignedDist(CamPos.X, CamPos.Y);
		const float SurfGain = (CoastIn < 35000.f) ? VVFloridaGeo::SmoothStep01((35000.f - CoastIn) / 42000.f) : 0.f;
		OceanSurfAudio->SetVolumeMultiplier(SurfGain * (bInCar ? 0.28f : 0.55f));
	}

	// Distant rolling thunderstorm thunder + sky illumination flash
	if (bStormActive && ThunderSound && GetWorld())
	{
		const float Now = GetWorld()->GetTimeSeconds();
		if (Now >= NextThunderTime)
		{
			NextThunderTime = Now + FMath::FRandRange(14.f, 27.f);
			LightningFlashTimer = 0.28f;
			UGameplayStatics::PlaySound2D(GetWorld(), ThunderSound, bInCar ? 0.38f : 0.65f, FMath::FRandRange(0.86f, 1.06f));
		}
		if (LightningFlashTimer > 0.f)
		{
			LightningFlashTimer = FMath::Max(0.f, LightningFlashTimer - DeltaSeconds);
			const float Pulse = FMath::Sin((LightningFlashTimer / 0.28f) * UE_PI) * 5.2f;
			for (TActorIterator<ADirectionalLight> It(GetWorld()); It; ++It)
			{
				if (UDirectionalLightComponent* DLC = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
				{
					DLC->SetIntensity(4.2f + Pulse);
				}
			}
		}
	}

	// Update camera-local 3D falling rain streak instances
	if (bStormActive && RainStreakISM && RainOffsets.Num() > 0)
	{
		TArray<FTransform> Updates;
		Updates.SetNumUninitialized(RainOffsets.Num());
		const FRotator RainTilt(8.f, 0.f, -4.f);
		for (int32 i = 0; i < RainOffsets.Num(); ++i)
		{
			FVector& Off = RainOffsets[i];
			Off.Z -= RainSpeeds[i] * DeltaSeconds;
			Off.X -= 220.f * DeltaSeconds;
			if (Off.Z < -320.f)
			{
				Off.Z = FMath::FRandRange(1050.f, 1450.f);
				Off.X = FMath::FRandRange(-1500.f, 1500.f);
				Off.Y = FMath::FRandRange(-1500.f, 1500.f);
			}
			Updates[i] = FTransform(RainTilt, CamPos + Off, FVector(0.004f, 0.004f, 1.15f));
		}
		// bMarkRenderStateDirty must stay false here: passing true rebuilt the whole
		// FInstancedStaticMeshSceneProxy (and re-uploaded all 440 instances, re-adding the
		// primitive to the scene) on every single frame.
		RainStreakISM->BatchUpdateInstancesTransforms(0, Updates, true, false, false);
	}
}

void AVVEndlessRoad::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	FVector ViewerPos = FVector::ZeroVector;
	FVector CamPos = FVector(0.f, 0.f, 400.f);
	bool bInCar = false;
	if (PC)
	{
		if (APawn* P = PC->GetPawn())
		{
			ViewerPos = P->GetActorLocation();
			bInCar = !P->IsA(ACharacter::StaticClass());
		}
		FRotator CamRot;
		PC->GetPlayerViewPoint(CamPos, CamRot);

		// Press T to toggle Tropical Storm Rain <-> Clear South Florida Sun
		const bool bTDown = PC->IsInputKeyDown(EKeys::T);
		if (bTDown && !bToggleKeyWasDown)
		{
			SetStormActive(!bStormActive);
		}
		bToggleKeyWasDown = bTDown;
	}

	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	if (Now >= NextChunkCheckTime)
	{
		NextChunkCheckTime = Now + 0.35f;
		UpdateStreamedChunks(ViewerPos, CamPos);
	}
	else if (!PendingChunks.IsEmpty())
	{
		UpdateStreamedChunks(ViewerPos, CamPos);
	}

	UpdateWeatherEffects(DeltaSeconds, CamPos, bInCar);
}
