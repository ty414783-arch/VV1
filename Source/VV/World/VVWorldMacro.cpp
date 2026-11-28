#include "VVWorldMacro.h"

#include "ProceduralMeshComponent.h"
#include "VVFloridaGeo.h"

namespace VVWorldMacro
{
	namespace
	{
		FString GLastReport;

		/** World-space bounding box of the peninsula coastline, in cm. */
		void LandBounds(FVector2D& OutMin, FVector2D& OutMax)
		{
			VVFloridaGeo::PeninsulaBounds(OutMin, OutMax);
			// Pad so the beach and the Keys are inside the silhouette, not cut by it.
			const float Pad = 60000.f;
			OutMin -= FVector2D(Pad, Pad);
			OutMax += FVector2D(Pad, Pad);
		}

		/** Build a regular grid of triangles over a rectangle, with a per-vertex callback. */
		void BuildGrid(
			const FVector2D& Min,
			const FVector2D& Max,
			float QuadCm,
			TFunctionRef<void(const FVector2D&, FVector&, FColor&)> Sample,
			TArray<FVector>& OutVerts,
			TArray<FVector>& OutNormals,
			TArray<FVector2D>& OutUVs,
			TArray<FColor>& OutColours,
			TArray<int32>& OutTris)
		{
			const int32 Nx = FMath::Max(2, FMath::CeilToInt((Max.X - Min.X) / QuadCm));
			const int32 Ny = FMath::Max(2, FMath::CeilToInt((Max.Y - Min.Y) / QuadCm));
			const float Dx = (Max.X - Min.X) / Nx;
			const float Dy = (Max.Y - Min.Y) / Ny;

			const int32 Verts = (Nx + 1) * (Ny + 1);
			OutVerts.Reserve(Verts);
			OutNormals.Reserve(Verts);
			OutUVs.Reserve(Verts);
			OutColours.Reserve(Verts);
			OutTris.Reserve(Nx * Ny * 6);

			for (int32 ix = 0; ix <= Nx; ++ix)
			{
				const float X = Min.X + ix * Dx;
				for (int32 iy = 0; iy <= Ny; ++iy)
				{
					const float Y = Min.Y + iy * Dy;
					FVector Pos(X, Y, 0.f);
					FColor Col(255, 255, 255, 255);
					Sample(FVector2D(X, Y), Pos, Col);
					OutVerts.Add(Pos);
					OutNormals.Add(FVector(0.f, 0.f, 1.f));
					OutUVs.Add(FVector2D(X * 0.00002f, Y * 0.00002f));
					OutColours.Add(Col);
				}
			}

			for (int32 ix = 0; ix < Nx; ++ix)
			{
				for (int32 iy = 0; iy < Ny; ++iy)
				{
					const int32 I00 = ix * (Ny + 1) + iy;
					const int32 I01 = I00 + 1;
					const int32 I10 = (ix + 1) * (Ny + 1) + iy;
					const int32 I11 = I10 + 1;
					OutTris.Add(I00); OutTris.Add(I01); OutTris.Add(I11);
					OutTris.Add(I00); OutTris.Add(I11); OutTris.Add(I10);
				}
			}
		}
	}

	void BuildPeninsula(UProceduralMeshComponent* Mesh, UMaterialInterface* Material)
	{
		if (!Mesh)
		{
			return;
		}
		if (Material)
		{
			Mesh->SetMaterial(0, Material);
		}
		Mesh->SetCastShadow(false);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->bUseComplexAsSimpleCollision = false;

		FVector2D Min, Max;
		LandBounds(Min, Max);

		TArray<FVector> V, N;
		TArray<FVector2D> UV;
		TArray<FColor> C;
		TArray<int32> T;

		// The silhouette sits slightly below the streamed chunks so the detailed terrain wins
		// wherever it exists, and rises into a plateau inland so there is no visible hole
		// between the two LOD levels.
		constexpr float SilhouetteZ = 120.f;
		constexpr float SeaFloorZ = -60.f;

		BuildGrid(Min, Max, PeninsulaQuadCm,
			[&](const FVector2D& P, FVector& OutPos, FColor& OutCol)
			{
				const float CoastDist = VVFloridaGeo::EvaluateCoastSignedDist(P.X, P.Y);
				const float LakeDist = VVFloridaGeo::EvaluateLakeOkeechobeeDist(P.X, P.Y);
				const bool bLand = CoastDist >= 0.f;
				const bool bLake = LakeDist > 0.f;

				// Land is opaque, water is pushed under the ocean plane and flagged in alpha
				// so the material can discard it instead of drawing a flat sheet.
				OutPos.Z = (bLand && !bLake) ? SilhouetteZ : SeaFloorZ;

				const VVFloridaGeo::FBiomeSample Bio = VVFloridaGeo::EvaluateBiome(P.X, P.Y);
				const float Depth = FMath::Clamp(Bio.OceanDepth, 0.f, 1.f);

				// R: greenness / vegetation density, G: sand, B: water depth, A: land mask.
				const float Sand = FMath::Clamp(Bio.SandFactor, 0.f, 1.f);
				const float Vegetation = FMath::Clamp(
					Bio.SwampFactor * 0.55f + Bio.SawgrassFactor * 0.35f
					+ Bio.PineFieldFactor * 0.5f + Bio.HammockFactor * 0.8f
					+ Bio.MangroveFactor * 0.7f, 0.f, 1.f);

				OutCol = FColor(
					static_cast<uint8>(Vegetation * 255.f),
					static_cast<uint8>(Sand * 255.f),
					static_cast<uint8>(Depth * 255.f),
					static_cast<uint8>((bLand && !bLake) ? 255 : 0));
			},
			V, N, UV, C, T);

		Mesh->ClearAllMeshSections();
		Mesh->CreateMeshSection(0, V, T, N, UV, C, TArray<FProcMeshTangent>(), false);

		GLastReport += FString::Printf(TEXT("peninsula verts=%d tris=%d quad=%.0fm extent=%.0fx%.0fkm; "),
			V.Num(), T.Num() / 3, PeninsulaQuadCm / 100.f,
			(Max.X - Min.X) / 100000.f, (Max.Y - Min.Y) / 100000.f);
	}

	void BuildOcean(UProceduralMeshComponent* Mesh, UMaterialInterface* Material)
	{
		if (!Mesh)
		{
			return;
		}
		if (Material)
		{
			Mesh->SetMaterial(0, Material);
		}
		Mesh->SetCastShadow(false);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->bUseComplexAsSimpleCollision = false;

		FVector2D LandMin, LandMax;
		LandBounds(LandMin, LandMax);

		const FVector2D Min(LandMin.X - OceanMarginCm, LandMin.Y - OceanMarginCm);
		const FVector2D Max(LandMax.X + OceanMarginCm, LandMax.Y + OceanMarginCm);

		TArray<FVector> V, N;
		TArray<FVector2D> UV;
		TArray<FColor> C;
		TArray<int32> T;

		BuildGrid(Min, Max, OceanQuadCm,
			[&](const FVector2D& P, FVector& OutPos, FColor& OutCol)
			{
				const float CoastDist = VVFloridaGeo::EvaluateCoastSignedDist(P.X, P.Y);
				const bool bLand = CoastDist >= 0.f;

				// Under land the plane dips below the silhouette so it never z-fights with
				// the peninsula mesh or pokes through a swamp.
				OutPos.Z = bLand ? -400.f : VVFloridaGeo::OceanLevelZ;

				const float DepthT = VVFloridaGeo::SmoothStep01((-CoastDist) / 120000.f);
				// R: shallow/shore mask, G: depth, B: unused, A: land mask.
				OutCol = FColor(
					static_cast<uint8>(FMath::Clamp((1.f - DepthT) * 255.f, 0.f, 255.f)),
					static_cast<uint8>(FMath::Clamp(DepthT * 255.f, 0.f, 255.f)),
					128,
					static_cast<uint8>(bLand ? 0 : 255));
			},
			V, N, UV, C, T);

		Mesh->ClearAllMeshSections();
		Mesh->CreateMeshSection(0, V, T, N, UV, C, TArray<FProcMeshTangent>(), false);

		GLastReport += FString::Printf(TEXT("ocean verts=%d tris=%d quad=%.0fm extent=%.0fx%.0fkm"),
			V.Num(), T.Num() / 3, OceanQuadCm / 100.f,
			(Max.X - Min.X) / 100000.f, (Max.Y - Min.Y) / 100000.f);
	}

	FString GetLastBuildReport()
	{
		const FString Out = GLastReport;
		GLastReport.Reset();
		return Out;
	}
}
