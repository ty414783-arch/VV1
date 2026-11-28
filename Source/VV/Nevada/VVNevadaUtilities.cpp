#include "VVNevadaUtilities.h"

#include "VVNevadaMeshBuffer.h"

namespace VVNevadaMesh
{
namespace
{
	using namespace VVNevadaData;
	const FLinearColor Wood(.90f, .25f, .15f);
	const FLinearColor Ceramic(.95f, .95f, .95f);
	const FLinearColor Cable(.08f, .90f, .10f);

	void Box(FMesh& Mesh, FVector Center, FVector Forward, FVector Right, FVector Half, FLinearColor Color)
	{
		const FVector F = Forward * Half.X, R = Right * Half.Y, Z(0.0, 0.0, Half.Z);
		const FVector Corners[] = {Center - F - R - Z, Center + F - R - Z, Center + F + R - Z,
			Center - F + R - Z, Center - F - R + Z, Center + F - R + Z, Center + F + R + Z, Center - F + R + Z};
		const int32 Faces[][4] = {{0, 3, 7, 4}, {2, 1, 5, 6}, {1, 0, 4, 5}, {3, 2, 6, 7}, {4, 7, 6, 5}, {0, 1, 2, 3}};
		for (const auto& Face : Faces)
		{
			const FVector N = FVector::CrossProduct(Corners[Face[2]] - Corners[Face[0]],
				Corners[Face[1]] - Corners[Face[0]]).GetSafeNormal();
			const int32 Base = Mesh.Vertices.Num();
			for (int32 Corner : Face) Mesh.Add(Corners[Corner], N, FVector2D::ZeroVector, Color);
			Mesh.Quad(Base, Base + 1, Base + 2, Base + 3);
		}
	}

	void Pole(FMesh& Mesh, const FUtilityPole& Anchor)
	{
		const FVector R(Anchor.Right, 0.0);
		const FVector F(R.Y, -R.X, 0.0);
		Box(Mesh, Anchor.Base + FVector(0.0, 0.0, 370.0), F, R, FVector(13.5, 13.5, 490.0), Wood);
		Box(Mesh, Anchor.Base + FVector(0.0, 0.0, 795.0), F, R, FVector(9.0, 119.0, 9.0), Wood);
		Box(Mesh, Anchor.Base + FVector(0.0, 0.0, 666.0), F, R, FVector(6.0, 29.0, 7.0), Wood);
		for (double Side : {-96.0, 0.0, 96.0})
			Box(Mesh, Anchor.Base + R * Side + FVector(0.0, 0.0, 811.0), F, R, FVector(5.0, 5.0, 10.0), Ceramic);
		Box(Mesh, Anchor.Base + R * 19.0 + FVector(0.0, 0.0, 678.0), F, R, FVector(4.0, 4.0, 8.0), Ceramic);
	}

	void Wire(FMesh& Mesh, const FUtilitySpan& Span, double Offset, double Z, double Sag, double Radius)
	{
		const FVector A = Span.A.Base + FVector(Span.A.Right * Offset, Z);
		const FVector B = Span.B.Base + FVector(Span.B.Right * Offset, Z);
		const FVector Side = FVector::CrossProduct(FVector::UpVector, (B - A).GetSafeNormal()).GetSafeNormal();
		constexpr int32 Sides = 6;
		constexpr int32 Steps = 14;
		const int32 First = Mesh.Vertices.Num();
		for (int32 I = 0; I <= Steps; ++I)
		{
			const double T = double(I) / Steps;
			const FVector P = FMath::Lerp(A, B, T) - FVector(0.0, 0.0, 4.0 * Sag * T * (1.0 - T));
			const FVector Tangent = B - A - FVector(0.0, 0.0, 4.0 * Sag * (1.0 - 2.0 * T));
			const FVector Up = FVector::CrossProduct(Tangent.GetSafeNormal(), Side).GetSafeNormal();
			for (int32 J = 0; J < Sides; ++J)
			{
				const double Angle = 2.0 * UE_PI * double(J) / Sides;
				const FVector N = Side * FMath::Cos(Angle) + Up * FMath::Sin(Angle);
				Mesh.Add(P + N * Radius, N, FVector2D(T, double(J) / Sides), Cable);
				if (I == 0) continue;
				const int32 A0 = First + (I - 1) * Sides;
				const int32 Next = (J + 1) % Sides;
				Mesh.Quad(A0 + J, A0 + Sides + J, A0 + Sides + Next, A0 + Next);
			}
		}
	}
}

UProceduralMeshComponent* CreateUtilities(AActor& Owner, const VVNevadaData::FTile& Tile, const FMaterials& Materials)
{
	if (Tile.Poles.IsEmpty() && Tile.Spans.IsEmpty()) return nullptr;
	FMesh Poles, Wires;
	for (const FUtilityPole& Anchor : Tile.Poles) Pole(Poles, Anchor);
	for (const FUtilitySpan& Span : Tile.Spans)
	{
		const double Sag = FMath::Clamp(FVector::Dist2D(Span.A.Base, Span.B.Base) * .013, 35.0, 145.0);
		for (const double Side : {-96.0, 0.0, 96.0}) Wire(Wires, Span, Side, 819.0, Sag, 1.7);
		Wire(Wires, Span, 19.0, 684.0, Sag * .78, 1.45);
	}
	UProceduralMeshComponent* Mesh = NewMesh(Owner, Tile.Origin(), !Poles.Triangles.IsEmpty());
	Poles.Submit(*Mesh, 0, true, Materials.WoodPole);
	Wires.Submit(*Mesh, 1, false, Materials.WoodPole);
	Mesh->RegisterComponent();
	return Mesh;
}
}
