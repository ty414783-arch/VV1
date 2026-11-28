#pragma once

#include "CoreMinimal.h"
#include "InstanceDataSceneProxy.h"
#include "GameFramework/Actor.h"
#include "VVFloridaGeo.h"
#include "VVEndlessRoad.generated.h"

class UAudioComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UProceduralMeshComponent;
class UStaticMesh;
class USoundBase;
class USkinnedAsset;
class AVVFloridaWildlife;

UCLASS()
class VV_API AVVEndlessRoad : public AActor
{
	GENERATED_BODY()

public:
	AVVEndlessRoad();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Synchronous deterministic initialization callable BEFORE RestartPlayer() so road & terrain collision exist immediately. */
	void InitializeWorldSync();

	bool IsStormActive() const { return bStormActive; }
	void SetStormActive(bool bActive);

	static AVVEndlessRoad* FindActive(UWorld* World);

protected:
	void InitMaterialsAndMeshes();
	void ConfigureOvercastFloridaAtmosphere();
	void HideLegacyStarterLevelActors();
	void BuildHorizonPeninsulaAndOcean();
	void BuildHighwayNetworkMeshes();
	void InitWeatherAndAudio();

	void UpdateStreamedChunks(const FVector& ViewerPos, const FVector& CameraPos, bool bInitial = false);
	void BuildTerrainChunk(const FIntPoint& ChunkCoord, const FVector& CameraPos);
	void UpdateFloraResidency(const FVector& CameraPos);
	void ReleaseTerrainChunk(const FIntPoint& ChunkCoord);
	UProceduralMeshComponent* CreateChunkSurface(UMaterialInterface* Material, bool bCollision);
	void UpdateWeatherEffects(float DeltaSeconds, const FVector& CamPos, bool bInCar);
	void ApplyRainToGameMaterials(float RainStrength);

	static uint32 Hash2D(int32 A, int32 B, uint32 Salt = 0u);
	static float HashFloat(int32 A, int32 B, uint32 Salt = 0u);

	struct FFloraChunkBatch
	{
		int32 Pool = INDEX_NONE;
		FBox Bounds = FBox(ForceInit);
		TArray<FTransform> Transforms;
		TArray<FPrimitiveInstanceId> LiveIds;
	};

	struct FStreamedChunk
	{
		UProceduralMeshComponent* Ground = nullptr;
		UProceduralMeshComponent* Water = nullptr;
		TArray<FFloraChunkBatch> Flora;
		TArray<FPrimitiveInstanceId> Trunks;
	};

	struct FTreeChoice
	{
		UStaticMesh* Mesh = nullptr;
		int32 PoolIndex = -1;
		float MinScale = 0.85f;
		float MaxScale = 1.35f;
		bool bHasTrunkCollider = true;
		float ColliderScale = 1.0f;
	};

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> WorldRoot;

	// 50+ km horizon Ocean & Macro Peninsula LOD skirt
	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> OceanMesh;

	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> MacroPeninsulaMesh;

	// Continuous near/mid driveable highway & intersection ribbons + swamp water
	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> RoadAsphaltMesh;

	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> RoadGravelMesh;

	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> RoadMarkingsMesh;

	// Pooled InstancedStaticMesh components (one per foliage/rock/prop mesh) + trunk collision + rain streaks
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> FloraPools;

	UPROPERTY(Transient)
	TArray<float> FloraRadiusBias;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> TrunkColliderISM;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> GuardrailISM;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> StreetLampISM;

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> RainStreakISM;

	// Loaded Materials
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> TerrainMat;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> OceanMat;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> SwampWaterMat;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> AsphaltMat;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> GravelMat;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> WhiteMat;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> YellowMat;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> GuardrailMat;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> RainStreakMat;

	// Audio
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> RainLoopAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> WindLoopAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> OceanSurfAudio;

	UPROPERTY(Transient)
	TObjectPtr<USoundBase> ThunderSound;

	UPROPERTY(Transient)
	TObjectPtr<AVVFloridaWildlife> WildlifeActor;

	UPROPERTY(Transient)
	TObjectPtr<class UWindDirectionalSourceComponent> WindSourceComp;

	// Foliage species index mapping per biome + natural mesh scale normalization
	TArray<float> FloraBaseScale;
	TArray<float> FloraEndDistance;
	TArray<float> FloraMeshRadius;
	TArray<int32> Pool_Palms;
	TArray<int32> Pool_SmallPalms;
	TArray<int32> Pool_Cypress;
	TArray<int32> Pool_Mangroves;
	TArray<int32> Pool_Pinelands;
	TArray<int32> Pool_HammockTrees;
	TArray<int32> Pool_GrassCarpet;
	TArray<int32> Pool_Sawgrass;
	TArray<int32> Pool_Understory;
	TArray<int32> Pool_Rocks;
	TArray<int32> Pool_WetlandCypress;
	TArray<int32> Pool_WetlandReeds;

	TMap<FIntPoint, FStreamedChunk> StreamedChunks;
	TArray<FIntPoint> PendingChunks;
	FIntPoint LastRebuildCenterChunk = FIntPoint(999999, 999999);
	FVector LastFloraCameraPos = FVector(1.e10);
	float NextChunkCheckTime = 0.f;

	// Weather & Rain drops state
	bool bWorldInitialized = false;
	bool bStormActive = true;
	bool bToggleKeyWasDown = false;
	float NextThunderTime = 6.5f;
	float LightningFlashTimer = 0.f;
	TArray<FVector> RainOffsets;
	TArray<float> RainSpeeds;
};
