#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "GameFramework/Actor.h"
#include "VVNevadaMesh.h"
#include "VVNevadaWorld.generated.h"

class APawn;
class ADirectionalLight;
class AExponentialHeightFog;
class ASkyLight;
class AStaticMeshActor;
class UMaterialInstanceDynamic;
class UProceduralMeshComponent;
class USceneComponent;

UCLASS()
class VV_API AVVNevadaWorld : public AActor
{
	GENERATED_BODY()

public:
	AVVNevadaWorld();
	static AVVNevadaWorld* FindActive(UWorld* World);

	bool InitializeWorldSync();
	bool ResolveSpawn(FTransform& Out) const;
	bool PrimeAt(const FVector2D& Position);

	bool TrySample(const FVector2D& XY, VVNevadaData::FSample& Out) const;
	bool TryOverviewSample(const FVector2D& XY, VVNevadaData::FSample& Out) const;
	bool TryRoad(const FVector2D& XY, double RadiusCm, VVNevadaData::FRoadSample& Out,
		TOptional<double> ReferenceZ = NullOpt) const;

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	static FIntPoint KeyAt(const FVector2D& XY)
	{
		return FIntPoint(FMath::FloorToInt(XY.X / VVNevadaData::TileSizeCm),
			FMath::FloorToInt(XY.Y / VVNevadaData::TileSizeCm));
	}

private:
	struct FResident
	{
		VVNevadaData::FTile Data;
		TArray<TObjectPtr<UProceduralMeshComponent>> Meshes;
	};

	void LoadMaterials();
	bool LoadTile(FIntPoint Key);
	void UnloadTile(FIntPoint Key);
	const FResident* FindTile(FIntPoint Key) const { return Tiles.Find(Key); }

	void QueueOverviewTile(FIntPoint Key);
	void RefreshOverviewPatch(FIntPoint Key);
	void UpdateTiles(FVector Position, FVector Velocity);
	void UpdateDistantRoads(FVector Position, FVector ViewForward);
	void RemoveDistantRoads(FIntPoint Key);
	void KeepPawnInCoverage(APawn& Pawn);
	void CacheLightingActors();
	void RefreshLighting(bool bForceSkyRecapture = false);
	void UpdateDayNightCycle(float DeltaSeconds, const FVector& CamLoc);

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInterface>> LoadedMaterialRefs;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> StarDomeMID;

	VVNevadaMesh::FMaterials Materials;

	TWeakObjectPtr<ADirectionalLight> SunLight;
	TWeakObjectPtr<ASkyLight> SkyLightActor;
	TWeakObjectPtr<AExponentialHeightFog> FogActor;
	TWeakObjectPtr<AStaticMeshActor> StarDomeActor;

	double SolarHours = 15.25;
	float DayLengthSeconds = 1200.f;
	float LastSkyRecaptureNight = -1.f;
	bool bNightKeyWasDown = false;

	UPROPERTY()
	TMap<FIntPoint, TObjectPtr<UProceduralMeshComponent>> OverviewMeshes;

	UPROPERTY()
	TMap<FIntPoint, TObjectPtr<UProceduralMeshComponent>> DistantRoadMeshes;

	FString GeoRoot;
	VVNevadaData::FRegion RegionInfo;
	VVNevadaData::FOverview Overview;
	TMap<FIntPoint, FResident> Tiles;
	TSet<FIntPoint> MissingTiles;
	TSet<FIntPoint> DirtyOverviewPatches;
	TSet<FIntPoint> EmptyDistantRoadTiles;

	bool bReady = false;
	bool bDistantRoadReading = false;
	FIntPoint PendingDistantRoadTile = FIntPoint::ZeroValue;
	TFuture<VVNevadaData::FTile> DistantRoadRead;
};
