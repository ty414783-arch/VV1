#include "VVNevadaWater.h"

#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "VVNevadaData.h"

namespace VVNevadaWater
{
	FLinearColor EncodeVertexColor(uint8 WaterKind, double DepthCm, bool bFlowing)
	{
		const float DepthAlpha = FMath::Clamp(float(DepthCm / 600.0), 0.f, 1.f);
		return FLinearColor(WaterKind == 4 ? 1.f : 0.f, DepthAlpha, bFlowing ? 1.f : 0.f, 1.f);
	}

	UProceduralMeshComponent* CreateTileMesh(AActor* Owner, const VVNevadaData::FTile& Tile)
	{
		if (!Owner) return nullptr;
		const bool bHasWater = Tile.Vertices.ContainsByPredicate([](const VVNevadaData::FVertex& V)
		{
			return V.Water != 0 && V.WaterCm > V.GroundCm;
		});
		if (!bHasWater) return nullptr;

		const int32 Side = Tile.Quads + 1;
		const double Step = double(VVNevadaData::TileSizeCm) / Tile.Quads;
		TArray<FVector> Verts;
		TArray<int32> Tris;
		TArray<FVector> Normals;
		TArray<FVector2D> UVs;
		TArray<FLinearColor> Colors;

		TArray<int32> MapIdx;
		MapIdx.Init(INDEX_NONE, Side * Side);

		auto GetOrAdd = [&](int32 X, int32 Y, double FallbackZ) -> int32
		{
			int32& Idx = MapIdx[X + Y * Side];
			if (Idx != INDEX_NONE) return Idx;
			const VVNevadaData::FVertex& V = Tile.Vertex(X, Y);
			const double Z = V.Water ? double(V.WaterCm) : FallbackZ;
			Idx = Verts.Num();
			Verts.Add(FVector(X * Step, Y * Step, Z));
			Normals.Add(FVector::UpVector);
			UVs.Add(FVector2D(X * Step / 1000.0, Y * Step / 1000.0));
			Colors.Add(EncodeVertexColor(V.Water ? V.Water : 4, Z - V.GroundCm, false));
			return Idx;
		};

		for (int32 Y = 0; Y < Tile.Quads; ++Y)
		{
			for (int32 X = 0; X < Tile.Quads; ++X)
			{
				const VVNevadaData::FVertex* C[4] = {
					&Tile.Vertex(X, Y), &Tile.Vertex(X, Y + 1),
					&Tile.Vertex(X + 1, Y + 1), &Tile.Vertex(X + 1, Y)
				};
				double WetZ = 0.0;
				int32 WetCnt = 0;
				for (const VVNevadaData::FVertex* P : C)
				{
					if (P->Water && P->WaterCm > P->GroundCm)
					{
						WetZ = P->WaterCm;
						++WetCnt;
					}
				}
				if (WetCnt < 2) continue;
				const int32 I0 = GetOrAdd(X, Y, WetZ);
				const int32 I1 = GetOrAdd(X, Y + 1, WetZ);
				const int32 I2 = GetOrAdd(X + 1, Y + 1, WetZ);
				const int32 I3 = GetOrAdd(X + 1, Y, WetZ);
				Tris.Append({ I0, I1, I2, I0, I2, I3 });
			}
		}
		if (Tris.IsEmpty()) return nullptr;

		UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(Owner, NAME_None, RF_Transient);
		Mesh->SetupAttachment(Owner->GetRootComponent());
		Mesh->SetRelativeLocation(FVector(Tile.Origin(), 0.0));
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCastShadow(false);
		Mesh->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UVs, Colors, {}, false, false);
		if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, MaterialPath))
		{
			Mesh->SetMaterial(0, Mat);
		}
		Mesh->RegisterComponent();
		return Mesh;
	}
}
