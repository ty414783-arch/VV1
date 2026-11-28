#pragma once

#include "CoreMinimal.h"

class AActor;
class UProceduralMeshComponent;

namespace VVNevadaData { struct FTile; }

namespace VVNevadaWater
{
	inline constexpr TCHAR MaterialPath[] = TEXT("/Game/VV/Materials/M_VV_NevadaWater.M_VV_NevadaWater");

	FLinearColor EncodeVertexColor(uint8 WaterKind, double DepthCm, bool bFlowing);
	UProceduralMeshComponent* CreateTileMesh(AActor* Owner, const VVNevadaData::FTile& Tile);
}
