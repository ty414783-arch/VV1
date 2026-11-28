#include "VVNevadaWorld.h"

#include "Async/Async.h"
#include "ProceduralMeshComponent.h"

void AVVNevadaWorld::RemoveDistantRoads(FIntPoint Key)
{
	TObjectPtr<UProceduralMeshComponent> Mesh = nullptr;
	if (DistantRoadMeshes.RemoveAndCopyValue(Key, Mesh) && Mesh)
	{
		Mesh->DestroyComponent();
	}
}

void AVVNevadaWorld::UpdateDistantRoads(FVector Position, FVector ViewForward)
{
	using namespace VVNevadaData;

	if (bDistantRoadReading && DistantRoadRead.IsReady())
	{
		bDistantRoadReading = false;
		FTile Tile = DistantRoadRead.Get();
		if (Tile.Roads.IsEmpty())
		{
			EmptyDistantRoadTiles.Add(PendingDistantRoadTile);
		}
		else if (!Tiles.Contains(PendingDistantRoadTile))
		{
			if (UProceduralMeshComponent* Mesh = VVNevadaMesh::CreateDistantRoads(*this, Tile, Materials))
			{
				DistantRoadMeshes.Add(PendingDistantRoadTile, Mesh);
			}
		}
	}
	if (bDistantRoadReading) return;

	const FIntPoint Center = KeyAt(FVector2D(Position.X, Position.Y));
	const FVector2D Fwd2D = FVector2D(ViewForward.X, ViewForward.Y).GetSafeNormal();
	constexpr int32 Radius = 56; // 14.3 km distant highway ribbon climbing mountain passes!

	for (auto It = DistantRoadMeshes.CreateIterator(); It; ++It)
	{
		const FIntPoint D = It.Key() - Center;
		if (FMath::Max(FMath::Abs(D.X), FMath::Abs(D.Y)) > Radius + 6)
		{
			if (It.Value()) It.Value()->DestroyComponent();
			It.RemoveCurrent();
		}
	}

	FIntPoint BestKey = Center;
	double BestScore = TNumericLimits<double>::Max();
	bool bFound = false;

	for (int32 DY = -Radius; DY <= Radius; ++DY)
	{
		for (int32 DX = -Radius; DX <= Radius; ++DX)
		{
			const int32 Cheb = FMath::Max(FMath::Abs(DX), FMath::Abs(DY));
			if (Cheb <= 6) continue;
			const FIntPoint Key = Center + FIntPoint(DX, DY);
			if (Tiles.Contains(Key) || DistantRoadMeshes.Contains(Key) || EmptyDistantRoadTiles.Contains(Key))
			{
				continue;
			}
			const FVector2D Dir = FVector2D(DX, DY).GetSafeNormal();
			const double Dot = Fwd2D.IsNearlyZero() ? 1.0 : FVector2D::DotProduct(Dir, Fwd2D);
			if (Dot < -0.25) continue;
			const double Score = FVector2D(DX, DY).Size() * (1.35 - 0.55 * Dot);
			if (Score < BestScore)
			{
				BestScore = Score;
				BestKey = Key;
				bFound = true;
			}
		}
	}

	if (bFound)
	{
		PendingDistantRoadTile = BestKey;
		bDistantRoadReading = true;
		const FString CopyRoot = GeoRoot;
		DistantRoadRead = Async(EAsyncExecution::ThreadPool, [CopyRoot, BestKey]()
		{
			FTile Out;
			FString Err;
			ReadTile(CopyRoot, BestKey, Out, Err);
			return Out;
		});
	}
}
