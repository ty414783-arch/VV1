#include "VVNevadaMesh.h"

#include "VVNevadaMeshBuffer.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "VVNevadaWater.h"

namespace VVNevadaMesh
{
namespace
{
	using namespace VVNevadaData;

	FVector2D ToXY(const FVector& V) { return FVector2D(V.X, V.Y); }
	FVector2D PerpRight(FVector2D Fwd) { return FVector2D(-Fwd.Y, Fwd.X); }

	FLinearColor TerrainColor(const FVertex& V)
	{
		FLinearColor Color(V.Color);
		Color.A = V.Biome == 8 ? 1.f : 0.f;
		return Color;
	}

	FVector2D WorldUV(FVector2D Local, FVector2D Origin, double PeriodCm)
	{
		return (Local + FVector2D(FMath::Fmod(Origin.X, PeriodCm), FMath::Fmod(Origin.Y, PeriodCm))) / PeriodCm;
	}

	FVector2D Miter(const TArray<FVector>& Line, int32 I)
	{
		const FVector2D Cur = ToXY(Line[I]);
		const FVector2D In = I > 0 ? (Cur - ToXY(Line[I - 1])).GetSafeNormal() : FVector2D::ZeroVector;
		const FVector2D Out = I + 1 < Line.Num() ? (ToXY(Line[I + 1]) - Cur).GetSafeNormal() : FVector2D::ZeroVector;
		const FVector2D Normal = PerpRight(Out.IsNearlyZero() ? In : Out);
		const FVector2D Avg = PerpRight((In + Out).GetSafeNormal());
		// Tight miter clamp (0.72) guarantees ZERO sideways triangle spikes at sharp turns or tile seams!
		return Avg.IsNearlyZero() ? Normal : Avg / FMath::Max(FVector2D::DotProduct(Normal, Avg), 0.72);
	}

	void Ribbon(FMesh& Mesh, const TArray<FVector>& Road, const TArray<FVector2D>& Miters,
		double Left, double Right, double ZOffset, FVector2D Origin)
	{
		const int32 Base = Mesh.Vertices.Num();
		for (int32 I = 0; I < Road.Num(); ++I)
		{
			const FVector2D XY = ToXY(Road[I]);
			for (const double Off : { Left, Right })
			{
				const FVector2D P = XY + Miters[I] * Off;
				Mesh.Add(FVector(P, Road[I].Z + ZOffset), FVector::UpVector, WorldUV(P, Origin, 500.0));
			}
			if (I > 0)
			{
				const int32 A = Base + (I - 1) * 2;
				Mesh.Quad(A, A + 1, A + 3, A + 2);
			}
		}
	}


}

UProceduralMeshComponent* CreateTerrain(AActor& Owner, const FTile& Tile, const FMaterials& Materials)
{
	const int32 Side = Tile.Quads + 1;
	const double Step = double(TileSizeCm) / Tile.Quads;
	const FVector2D Origin = Tile.Origin();
	FMesh Buffer;
	for (int32 Y = 0; Y < Side; ++Y)
	{
		for (int32 X = 0; X < Side; ++X)
		{
			const FVertex& V = Tile.Vertex(X, Y);
			const double SX = (Tile.Vertex(FMath::Min(X + 1, Tile.Quads), Y).GroundCm - Tile.Vertex(FMath::Max(0, X - 1), Y).GroundCm)
				/ ((X == 0 || X == Tile.Quads ? 1 : 2) * Step);
			const double SY = (Tile.Vertex(X, FMath::Min(Y + 1, Tile.Quads)).GroundCm - Tile.Vertex(X, FMath::Max(0, Y - 1)).GroundCm)
				/ ((Y == 0 || Y == Tile.Quads ? 1 : 2) * Step);
			const FVector2D P(X * Step, Y * Step);
			Buffer.Add(FVector(P, V.GroundCm), FVector(-SX, -SY, 1.0).GetSafeNormal(),
				WorldUV(P, Origin, 1000.0), TerrainColor(V));
			if (X < Tile.Quads && Y < Tile.Quads)
			{
				const int32 I = X + Y * Side;
				Buffer.Quad(I, I + Side, I + Side + 1, I + 1);
			}
		}
	}
	UProceduralMeshComponent* Mesh = NewMesh(Owner, Origin, true);
	Buffer.Submit(*Mesh, 0, true, Materials.Terrain);
	Mesh->RegisterComponent();
	return Mesh;
}

UProceduralMeshComponent* CreateDistantRoads(AActor& Owner, const FTile& Tile, const FMaterials& Materials)
{
	FMesh Asphalt;
	const FVector2D Origin = Tile.Origin();
	for (const FRoad& Road : Tile.Roads)
	{
		if (Road.Points.Num() < 2) continue;
		TArray<FVector2D> Miters;
		Miters.Reserve(Road.Points.Num());
		for (int32 I = 0; I < Road.Points.Num(); ++I) Miters.Add(Road.Miters.IsValidIndex(I) ? Road.Miters[I] : Miter(Road.Points, I));
		// Use the same edges and grade on both sides of the streaming boundary.
		const double HalfW = Road.WidthCm * 0.5;
		Ribbon(Asphalt, Road.Points, Miters, -HalfW, HalfW, 2.0, Origin);
	}
	if (Asphalt.Triangles.IsEmpty()) return nullptr;
	UProceduralMeshComponent* Mesh = NewMesh(Owner, Origin, false);
	Mesh->BoundsScale = 1.5f;
	Asphalt.Submit(*Mesh, 0, false, Materials.DistantAsphalt);
	Mesh->RegisterComponent();
	return Mesh;
}

UProceduralMeshComponent* CreateOverviewPatch(AActor& Owner, const FOverview& Overview, FIntPoint From, FIntPoint To,
	const FMaterials& Materials, TFunctionRef<bool(FVector2D, double)> IsCovered)
{
	const int32 SX = To.X - From.X + 1, SY = To.Y - From.Y + 1;
	const double Step = Overview.StepCm;
	const FVector2D Origin = Overview.Origin + FVector2D(From.X, From.Y) * Step;
	FMesh Land;
	for (int32 Y = 0; Y < SY; ++Y)
	{
		for (int32 X = 0; X < SX; ++X)
		{
			const int32 GX = From.X + X, GY = From.Y + Y;
			const FVertex& V = Overview.Vertex(GX, GY);
			const int32 IX1 = FMath::Min(GX + 1, Overview.Size.X - 1);
			const int32 IX0 = FMath::Max(GX - 1, 0);
			const int32 IY1 = FMath::Min(GY + 1, Overview.Size.Y - 1);
			const int32 IY0 = FMath::Max(GY - 1, 0);
			const double DX = (Overview.Vertex(IX1, GY).GroundCm - Overview.Vertex(IX0, GY).GroundCm) / (FMath::Max(1, IX1 - IX0) * Step);
			const double DY = (Overview.Vertex(GX, IY1).GroundCm - Overview.Vertex(GX, IY0).GroundCm) / (FMath::Max(1, IY1 - IY0) * Step);
			const FVector2D P(X * Step, Y * Step);
			Land.Add(FVector(P, V.GroundCm - 18.0), FVector(-DX, -DY, 1.0).GetSafeNormal(),
				WorldUV(P, Origin, 1000.0), TerrainColor(V));
		}
	}
	for (int32 Y = 0; Y < SY - 1; ++Y)
	{
		for (int32 X = 0; X < SX - 1; ++X)
		{
			const FVector2D P(X * Step, Y * Step);
			if (IsCovered(Origin + P, Step)) continue;
			const int32 I = X + Y * SX;
			Land.Quad(I, I + SX, I + SX + 1, I + 1);
		}
	}
	if (Land.Triangles.IsEmpty()) return nullptr;
	UProceduralMeshComponent* Mesh = NewMesh(Owner, Origin, false);
	Mesh->BoundsScale = 1.5f;
	Land.Submit(*Mesh, 0, false, Materials.Terrain);
	Mesh->RegisterComponent();
	return Mesh;
}
}
