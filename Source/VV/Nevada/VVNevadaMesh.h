#pragma once

#include "CoreMinimal.h"
#include "VVNevadaData.h"

class AActor;
class UMaterialInterface;
class UProceduralMeshComponent;

namespace VVNevadaMesh
{
	struct FMaterials
	{
		TObjectPtr<UMaterialInterface> Terrain;
		TObjectPtr<UMaterialInterface> Asphalt;
		TObjectPtr<UMaterialInterface> Gravel;
		TObjectPtr<UMaterialInterface> Bridge;
		TObjectPtr<UMaterialInterface> Rail;
		TObjectPtr<UMaterialInterface> White;
		TObjectPtr<UMaterialInterface> Yellow;
		TObjectPtr<UMaterialInterface> DistantAsphalt;
		TObjectPtr<UMaterialInterface> Water;
		TObjectPtr<UMaterialInterface> SignBoard;
		TObjectPtr<UMaterialInterface> WoodPole;
	};

	UProceduralMeshComponent* CreateTerrain(AActor& Owner, const VVNevadaData::FTile& Tile, const FMaterials& Materials);
	UProceduralMeshComponent* CreateRoads(AActor& Owner, const VVNevadaData::FTile& Tile,
		const TArray<VVNevadaData::FTile>& Neighbors, const FMaterials& Materials);
	UProceduralMeshComponent* CreateDistantRoads(AActor& Owner, const VVNevadaData::FTile& Tile, const FMaterials& Materials);
	UProceduralMeshComponent* CreateOverviewPatch(AActor& Owner, const VVNevadaData::FOverview& Overview,
		FIntPoint From, FIntPoint To, const FMaterials& Materials, TFunctionRef<bool(FVector2D, double)> IsCovered);
}
