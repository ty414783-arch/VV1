#include "VVNevadaRoadGeometry.h"

#include "VVNevadaMeshBuffer.h"

namespace VVNevadaMesh
{
namespace
{
	using namespace VVNevadaData;

	struct FJunctionSegment
	{
		FVector A, B;
		double HalfWidth;
		uint32 RoadId;
	};

	FVector2D XY(const FVector& V) { return FVector2D(V.X, V.Y); }

	TArray<FJunctionSegment> GatherSegments(const FTile& Tile, const TArray<FTile>& Neighbors)
	{
		TArray<FJunctionSegment> Result;
		auto Add = [&](const FTile& Source)
		{
			const FVector Shift(Source.Origin() - Tile.Origin(), 0.0);
			for (const FRoad& Road : Source.Roads)
			{
				for (int32 I = 1; I < Road.Points.Num(); ++I)
				{
					const FVector A = Road.Points[I - 1] + Shift;
					const FVector B = Road.Points[I] + Shift;
					if (FMath::Max(A.X, B.X) < -1300.0 || FMath::Max(A.Y, B.Y) < -1300.0
						|| FMath::Min(A.X, B.X) > TileSizeCm + 1300.0 || FMath::Min(A.Y, B.Y) > TileSizeCm + 1300.0)
					{
						continue;
					}
					Result.Add({A, B, Road.WidthCm * 0.5, Road.Id});
				}
			}
		};
		Add(Tile);
		for (const FTile& Neighbor : Neighbors) Add(Neighbor);
		return Result;
	}

	bool InJunction(TConstArrayView<FJunctionSegment> Junctions, uint32 Id, const FVector& Point, double Margin)
	{
		for (const FJunctionSegment& J : Junctions)
		{
			if (Id == J.RoadId) continue;
			const FVector2D Axis = XY(J.B - J.A);
			const FVector2D Offset = XY(Point - J.A);
			const double Limit = J.HalfWidth + Margin;
			if (FMath::Abs(Offset.X) > FMath::Abs(Axis.X) + Limit
				|| FMath::Abs(Offset.Y) > FMath::Abs(Axis.Y) + Limit) continue;
			const double T = FMath::Clamp(FVector2D::DotProduct(Offset, Axis) / FMath::Max(1.0, Axis.SizeSquared()), 0.0, 1.0);
			if ((Offset - Axis * T).SizeSquared() < FMath::Square(Limit)
				&& FMath::Abs(Point.Z - FMath::Lerp(J.A.Z, J.B.Z, T)) < 128.0)
			{
				return true;
			}
		}
		return false;
	}

	FSample GroundAt(const FTile& Tile, const TArray<FTile>& Neighbors, const FVector2D& Local)
	{
		if (Local.X < 0.0 || Local.Y < 0.0 || Local.X >= TileSizeCm || Local.Y >= TileSizeCm)
		{
			const FVector2D World = Tile.Origin() + Local;
			const FIntPoint Key(FMath::FloorToInt(World.X / TileSizeCm), FMath::FloorToInt(World.Y / TileSizeCm));
			for (const FTile& Neighbor : Neighbors)
			{
				if (Neighbor.Key == Key) return Neighbor.Sample(World - Neighbor.Origin());
			}
		}
		return Tile.Sample(Local);
	}

	FVector2D EdgeAt(const FRoad& Road, int32 I)
	{
		if (Road.Miters.IsValidIndex(I)) return Road.Miters[I];
		const FVector2D Along = XY(Road.Points[FMath::Min(I + 1, Road.Points.Num() - 1)]
			- Road.Points[FMath::Max(0, I - 1)]).GetSafeNormal();
		return FVector2D(-Along.Y, Along.X);
	}

	void Strip(FMesh& Mesh, const FVector& A, const FVector& B, FVector2D RA, FVector2D RB, double L,
		double R, double Lift, const FVector2D& Origin)
	{
		const int32 Base = Mesh.Vertices.Num();
		const FVector Normal = FVector::CrossProduct(FVector(RA + RB, 0.0), A - B).GetSafeNormal();
		for (const double W : {L, R})
		{
			const FVector2D P = XY(A) + RA * W;
			Mesh.Add(FVector(P, A.Z + Lift), Normal, (P + Origin) / 500.0);
		}
		for (const double W : {R, L})
		{
			const FVector2D P = XY(B) + RB * W;
			Mesh.Add(FVector(P, B.Z + Lift), Normal, (P + Origin) / 500.0);
		}
		Mesh.Quad(Base, Base + 1, Base + 2, Base + 3);
	}

	void Shoulder(FMesh& Mesh, const FTile& Tile, const TArray<FTile>& Neighbors, const FVector& A,
		const FVector& B, FVector2D RA, FVector2D RB, double Offset)
	{
		const double Side = FMath::Sign(Offset);
		const int32 Base = Mesh.Vertices.Num();
		const FVector2D Origin = Tile.Origin();
		for (int32 Row = 0; Row < 2; ++Row)
		{
			const FVector& P = Row ? B : A;
			const FVector2D Edge = Row ? RB : RA;
			for (int32 I = 0; I < 3; ++I)
			{
				const double T = .5 * I;
				const FVector2D Pos = XY(P) + Edge * (Offset + Side * T * ShoulderWidthCm);
				const FSample Ground = GroundAt(Tile, Neighbors, Pos);
				const double Z = I == 0 ? P.Z - .35 : I == 2 ? Ground.GroundCm + .8
					: FMath::Lerp(P.Z - .35, Ground.GroundCm + 1.3, T);
				FLinearColor Color = Ground.Color;
				Color.A = T;
				Mesh.Add(FVector(Pos, Z), FVector::UpVector, (Pos + Origin) / 150.0, Color);
			}
		}
		for (int32 I = Base; I < Base + 2; ++I)
		{
			if (Side > 0.0) Mesh.Quad(I, I + 1, I + 4, I + 3);
			else Mesh.Quad(I, I + 3, I + 4, I + 1);
		}
	}
}

UProceduralMeshComponent* CreateRoads(AActor& Owner, const FTile& Tile, const TArray<FTile>& Neighbors,
	const FMaterials& Materials)
{
	if (Tile.Roads.IsEmpty()) return nullptr;
	const TArray<FJunctionSegment> Junctions = GatherSegments(Tile, Neighbors);
	const FVector2D Origin = Tile.Origin();
	FMesh Asphalt, Gravel, White, Yellow;
	for (const FRoad& Road : Tile.Roads)
	{
		const double Width = .5 * Road.WidthCm;
		const bool bBridge = (Road.Flags & Bridge) != 0;
		const bool bPaint = (Road.Flags & Paved) != 0;
		for (int32 I = 1; I < Road.Points.Num(); ++I)
		{
			const FVector& A = Road.Points[I - 1];
			const FVector& B = Road.Points[I];
			const double Len = FVector2D::Distance(XY(A), XY(B));
			if (Len < 1.0) continue;
			const FVector2D RA = EdgeAt(Road, I - 1), RB = EdgeAt(Road, I);
			Strip(Asphalt, A, B, RA, RB, -Width, Width, 0.0, Origin);

			// Use station along the whole road, so a dash ends at the same point on both tiles.
			const double S0 = Road.Stations.IsValidIndex(I) ? Road.Stations[I - 1]
				: Origin.X + A.X + (Origin.Y + A.Y) * .707;
			const double S1 = Road.Stations.IsValidIndex(I) ? Road.Stations[I] : S0 + Len;
			constexpr double Period = 1200.0, Dash = 305.0;
			const int32 Pieces = FMath::CeilToInt(Len / 82.0);
			for (int32 J = 0; J < Pieces; ++J)
			{
				const double T0 = double(J) / Pieces, T1 = double(J + 1) / Pieces;
				const FVector P0 = FMath::Lerp(A, B, T0), P1 = FMath::Lerp(A, B, T1);
				const FVector Mid = (P0 + P1) * .5;
				const FVector2D R0 = FMath::Lerp(RA, RB, T0), R1 = FMath::Lerp(RA, RB, T1);
				const FVector2D RM = (R0 + R1) * .5;
				for (const double Side : {-1.0, 1.0})
				{
					if (!bBridge && !InJunction(Junctions, Road.Id, Mid + FVector(RM * Side * Width, 0.0), 175.0))
						Shoulder(Gravel, Tile, Neighbors, P0, P1, R0, R1, Side * Width);
					const double Edge = Side * (Width - 25.0);
					if (bPaint && !InJunction(Junctions, Road.Id, Mid + FVector(RM * Edge, 0.0), 66.0))
						Strip(White, P0, P1, R0, R1, Edge - 5.8, Edge + 5.8, 1.1, Origin);
				}
				if (!bPaint || InJunction(Junctions, Road.Id, Mid, 210.0) || S1 <= S0) continue;
				const double Start = FMath::Lerp(S0, S1, T0), End = FMath::Lerp(S0, S1, T1);
				for (double Mark = FMath::FloorToDouble(Start / Period) * Period; Mark < End; Mark += Period)
				{
					const double Lo = FMath::Max(Start, Mark), Hi = FMath::Min(End, Mark + Dash);
					if (Hi <= Lo) continue;
					const double D0 = (Lo - S0) / (S1 - S0), D1 = (Hi - S0) / (S1 - S0);
					Strip(Yellow, FMath::Lerp(A, B, D0), FMath::Lerp(A, B, D1),
						FMath::Lerp(RA, RB, D0), FMath::Lerp(RA, RB, D1), -6.0, 6.0, 1.2, Origin);
				}
			}
		}
	}

	UProceduralMeshComponent* Mesh = NewMesh(Owner, Origin, true);
	Asphalt.Submit(*Mesh, 0, true, Materials.Asphalt);
	Gravel.Submit(*Mesh, 1, true, Materials.Gravel);
	White.Submit(*Mesh, 2, false, Materials.White);
	Yellow.Submit(*Mesh, 3, false, Materials.Yellow);
	Mesh->RegisterComponent();
	return Mesh;
}
}
