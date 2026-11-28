#include "VVNevadaData.h"

#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"

namespace VVNevadaData
{
	namespace
	{
		constexpr uint32 RegionMagic = 0x52475656; // "VVGR"
		constexpr uint32 OverviewMagic = 0x4F475656; // "VVGO"
		constexpr uint32 BlockMagic = 0x42475656; // "VVGB"
		constexpr uint32 TileMagic = 0x54475656; // "VVGT"
		constexpr uint32 CurrentVersion = 1;

		void UnpackVertices(const uint8* Raw, int32 Count, TArray<FVertex>& Out)
		{
			Out.SetNumUninitialized(Count);
			for (int32 I = 0; I < Count; ++I)
			{
				const uint8* P = Raw + I * 9;
				FVertex& V = Out[I];
				FMemory::Memcpy(&V.GroundCm, P + 0, 2);
				V.Color = FColor(P[2], P[3], P[4], 255);
				V.Biome = P[5];
				V.Water = P[6];
				FMemory::Memcpy(&V.WaterCm, P + 7, 2);
			}
		}
	}

	FString DefaultRoot()
	{
		return FPaths::Combine(FPaths::ProjectContentDir(), TEXT("VVGeo/Nevada"));
	}

	bool ReadRegion(const FString& Root, FRegion& Out, FString& Error)
	{
		TArray<uint8> Bytes;
		const FString Path = FPaths::Combine(Root, TEXT("region.vvg"));
		if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() < 20)
		{
			Error = FString::Printf(TEXT("Missing or invalid %s"), *Path);
			return false;
		}
		uint32 Magic = 0, Version = 0;
		float SX = 0.f, SY = 0.f, SYaw = 0.f;
		FMemory::Memcpy(&Magic, Bytes.GetData() + 0, 4);
		FMemory::Memcpy(&Version, Bytes.GetData() + 4, 4);
		FMemory::Memcpy(&SX, Bytes.GetData() + 8, 4);
		FMemory::Memcpy(&SY, Bytes.GetData() + 12, 4);
		FMemory::Memcpy(&SYaw, Bytes.GetData() + 16, 4);
		if (Magic != RegionMagic || Version != CurrentVersion)
		{
			Error = TEXT("Bad region.vvg header");
			return false;
		}
		Out.Spawn = FVector2D(SX, SY);
		Out.SpawnYaw = SYaw;
		return true;
	}

	bool ReadOverview(const FString& Root, FOverview& Out, FString& Error)
	{
		TArray<uint8> Bytes;
		const FString Path = FPaths::Combine(Root, TEXT("overview.vvo"));
		if (!FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() < 28)
		{
			Error = FString::Printf(TEXT("Missing or invalid %s"), *Path);
			return false;
		}
		uint32 Magic = 0, Version = 0, NX = 0, NY = 0;
		float OX = 0.f, OY = 0.f, Step = 0.f;
		FMemory::Memcpy(&Magic, Bytes.GetData() + 0, 4);
		FMemory::Memcpy(&Version, Bytes.GetData() + 4, 4);
		FMemory::Memcpy(&NX, Bytes.GetData() + 8, 4);
		FMemory::Memcpy(&NY, Bytes.GetData() + 12, 4);
		FMemory::Memcpy(&OX, Bytes.GetData() + 16, 4);
		FMemory::Memcpy(&OY, Bytes.GetData() + 20, 4);
		FMemory::Memcpy(&Step, Bytes.GetData() + 24, 4);
		const int64 Count = int64(NX) * int64(NY);
		if (Magic != OverviewMagic || Version != CurrentVersion || NX < 2 || NY < 2 || Step <= 0.f || Count > 4000000
			|| Bytes.Num() < 28 + Count * 9)
		{
			Error = TEXT("Bad overview.vvo payload");
			return false;
		}
		Out.Size = FIntPoint(int32(NX), int32(NY));
		Out.Origin = FVector2D(OX, OY);
		Out.StepCm = Step;
		UnpackVertices(Bytes.GetData() + 28, int32(Count), Out.Vertices);
		return true;
	}

	bool ReadTile(const FString& Root, FIntPoint Key, FTile& Out, FString& Error)
	{
		const int32 BX = FMath::FloorToInt(double(Key.X) / BlockEdgeTiles);
		const int32 BY = FMath::FloorToInt(double(Key.Y) / BlockEdgeTiles);
		const int32 LX = Key.X - BX * BlockEdgeTiles;
		const int32 LY = Key.Y - BY * BlockEdgeTiles;
		const FString BlockPath = FPaths::Combine(Root, TEXT("Blocks"), FString::Printf(TEXT("%d_%d.vvb"), BX, BY));

		TUniquePtr<FArchive> Ar(IFileManager::Get().CreateFileReader(*BlockPath));
		if (!Ar)
		{
			Error = TEXT("Block file missing");
			return false;
		}
		uint32 BMagic = 0, BVer = 0;
		*Ar << BMagic << BVer;
		if (BMagic != BlockMagic || BVer != CurrentVersion)
		{
			Error = TEXT("Bad block header");
			return false;
		}
		Ar->Seek(8 + int64(LY * BlockEdgeTiles + LX) * 8);
		uint32 Offset = 0, Size = 0;
		*Ar << Offset << Size;
		if (Offset == 0 || Size < 20 || Size > 8u * 1024 * 1024 || int64(Offset) + Size > Ar->TotalSize())
		{
			Error = TEXT("Empty tile entry");
			return false;
		}
		TArray<uint8> Blob;
		Blob.SetNumUninitialized(Size);
		Ar->Seek(Offset);
		Ar->Serialize(Blob.GetData(), Size);

		uint32 TMagic = 0, TVer = 0, Quads = 0, Reserved = 0, RoadCount = 0;
		FMemory::Memcpy(&TMagic, Blob.GetData() + 0, 4);
		FMemory::Memcpy(&TVer, Blob.GetData() + 4, 4);
		FMemory::Memcpy(&Quads, Blob.GetData() + 8, 4);
		FMemory::Memcpy(&Reserved, Blob.GetData() + 12, 4);
		FMemory::Memcpy(&RoadCount, Blob.GetData() + 16, 4);
		if (TMagic != TileMagic || TVer != CurrentVersion || Quads == 0 || Quads > 128)
		{
			Error = TEXT("Corrupt tile header");
			return false;
		}
		const int32 VCount = (int32(Quads) + 1) * (int32(Quads) + 1);
		int32 Pos = 20 + VCount * 9;
		if (Reserved > 1 || Pos > Blob.Num() || RoadCount > uint32((Blob.Num() - Pos) / 10))
		{
			Error = TEXT("Corrupt tile header");
			return false;
		}

		Out.Key = Key;
		Out.Quads = int32(Quads);
		Out.bGradedRoadbed = Reserved == 1;
		Out.Poles.Reset();
		Out.Spans.Reset();
		UnpackVertices(Blob.GetData() + 20, VCount, Out.Vertices);
		Out.Roads.Reset();
		Out.Roads.Reserve(RoadCount);

		const int32 Stride = Out.bGradedRoadbed ? 24 : 12;
		for (uint32 R = 0; R < RoadCount; ++R)
		{
			if (Pos + 10 > Blob.Num()) break;
			FRoad& Road = Out.Roads.AddDefaulted_GetRef();
			uint16 NumPts = 0;
			FMemory::Memcpy(&Road.Id, Blob.GetData() + Pos + 0, 4);
			FMemory::Memcpy(&Road.Flags, Blob.GetData() + Pos + 4, 2);
			FMemory::Memcpy(&Road.WidthCm, Blob.GetData() + Pos + 6, 2);
			FMemory::Memcpy(&NumPts, Blob.GetData() + Pos + 8, 2);
			Pos += 10;
			if (Pos + int32(NumPts) * Stride > Blob.Num())
			{
				Out.Roads.Pop();
				break;
			}
			Road.Points.SetNumUninitialized(NumPts);
			for (uint16 P = 0; P < NumPts; ++P)
			{
				float Point[6];
				FMemory::Memcpy(Point, Blob.GetData() + Pos, Stride);
				Road.Points[P] = FVector(Point[0], Point[1], Point[2]);
				if (Out.bGradedRoadbed)
				{
					Road.Stations.Add(Point[3]);
					Road.Miters.Emplace(Point[4], Point[5]);
				}
				Pos += Stride;
			}
		}
		if (Out.bGradedRoadbed)
		{
			uint32 Counts[2];
			if (Pos + sizeof(Counts) > Blob.Num()) return false;
			FMemory::Memcpy(Counts, Blob.GetData() + Pos, sizeof(Counts));
			Pos += sizeof(Counts);
			if (int64(Pos) + (int64(Counts[0]) + 2 * int64(Counts[1])) * 20 != Blob.Num()) return false;
			auto ReadPole = [&]()
			{
				float Part[5];
				FMemory::Memcpy(Part, Blob.GetData() + Pos, sizeof(Part));
				Pos += sizeof(Part);
				return FUtilityPole{FVector(Part[0], Part[1], Part[2]), FVector2D(Part[3], Part[4])};
			};
			for (uint32 I = 0; I < Counts[0]; ++I) Out.Poles.Add(ReadPole());
			for (uint32 I = 0; I < Counts[1]; ++I) Out.Spans.Add({ReadPole(), ReadPole()});
		}
		return true;
	}

	FSample FTile::Sample(FVector2D Local) const
	{
		FSample Out;
		if (Vertices.IsEmpty() || Quads <= 0) return Out;
		const double Step = double(TileSizeCm) / Quads;
		const double GX = FMath::Clamp(Local.X / Step, 0.0, double(Quads));
		const double GY = FMath::Clamp(Local.Y / Step, 0.0, double(Quads));
		const int32 X0 = FMath::Min(FMath::FloorToInt(GX), Quads - 1);
		const int32 Y0 = FMath::Min(FMath::FloorToInt(GY), Quads - 1);
		const double FX = GX - X0;
		const double FY = GY - Y0;
		const FVertex& V00 = Vertex(X0, Y0);
		const FVertex& V10 = Vertex(X0 + 1, Y0);
		const FVertex& V01 = Vertex(X0, Y0 + 1);
		const FVertex& V11 = Vertex(X0 + 1, Y0 + 1);

		// Use the same triangle diagonal as the render and collision mesh.
		Out.GroundCm = FX >= FY
			? V00.GroundCm * (1.0 - FX) + V10.GroundCm * (FX - FY) + V11.GroundCm * FY
			: V00.GroundCm * (1.0 - FY) + V01.GroundCm * (FY - FX) + V11.GroundCm * FX;
		Out.WaterCm = FMath::Lerp(FMath::Lerp(double(V00.WaterCm), double(V10.WaterCm), FX),
			FMath::Lerp(double(V01.WaterCm), double(V11.WaterCm), FX), FY);
		Out.Color = FMath::Lerp(FMath::Lerp(FLinearColor(V00.Color), FLinearColor(V10.Color), float(FX)),
			FMath::Lerp(FLinearColor(V01.Color), FLinearColor(V11.Color), float(FX)), float(FY));
		const FVertex& Near = Vertex(FMath::RoundToInt(GX), FMath::RoundToInt(GY));
		Out.Biome = Near.Biome;
		Out.Water = Near.Water;
		return Out;
	}

	bool FindRoad(const FTile& Tile, FVector2D WorldXY, double MaxDistanceCm, FRoadSample& Out,
		TOptional<double> ReferenceZ)
	{
		const FVector2D Origin = Tile.Origin();
		const FVector2D Local = WorldXY - Origin;
		bool bFound = false;
		double BestScore = TNumericLimits<double>::Max();

		for (const FRoad& Road : Tile.Roads)
		{
			const double HalfW = Road.WidthCm * 0.5;
			for (int32 I = 1; I < Road.Points.Num(); ++I)
			{
				const FVector2D A(Road.Points[I - 1].X, Road.Points[I - 1].Y);
				const FVector2D B(Road.Points[I].X, Road.Points[I].Y);
				const FVector2D AB = B - A;
				const double Len2 = AB.SizeSquared();
				if (Len2 < 1.0) continue;
				const double T = FMath::Clamp(FVector2D::DotProduct(Local - A, AB) / Len2, 0.0, 1.0);
				const FVector2D Proj = A + AB * T;
				const double Dist = FVector2D::Distance(Local, Proj);
				if (Dist > MaxDistanceCm + HalfW) continue;
				const double DeckZ = FMath::Lerp(Road.Points[I - 1].Z, Road.Points[I].Z, T);
				const double Score = FMath::Max(0.0, Dist - HalfW)
					+ (ReferenceZ.IsSet() ? 1.5 * FMath::Abs(DeckZ - ReferenceZ.GetValue()) : 0.0)
					+ Dist * 0.001;
				if (Score < BestScore)
				{
					BestScore = Score;
					Out.Id = Road.Id;
					Out.Flags = Road.Flags;
					Out.HalfWidthCm = HalfW;
					Out.DistanceCm = Dist;
					Out.DeckCm = DeckZ;
					Out.Closest = Origin + Proj;
					Out.Tangent = AB.GetSafeNormal();
					const FVector2D Right(-Out.Tangent.Y, Out.Tangent.X);
					Out.SignedOffsetCm = FVector2D::DotProduct(Local - Proj, Right);
					bFound = true;
				}
			}
		}
		return bFound;
	}
}
