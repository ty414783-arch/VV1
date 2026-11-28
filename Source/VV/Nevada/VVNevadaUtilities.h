// Renders precomputed pole locations and hanging spans in local centimetres.
// Owns no simulation, assets, or tile lifetime.
#pragma once

#include "VVNevadaMesh.h"

namespace VVNevadaMesh
{
	UProceduralMeshComponent* CreateUtilities(AActor& Owner, const VVNevadaData::FTile& Tile,
		const FMaterials& Materials);
}
