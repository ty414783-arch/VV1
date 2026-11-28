#pragma once

#include "CoreMinimal.h"

namespace VVNevadaData
{
	inline constexpr int32 TileSizeCm = 25600;
	inline constexpr int32 BlockEdgeTiles = 48;

	enum ERoadFlags : uint16
	{
		Paved = 1 << 0,
		Gravel = 1 << 1,
		Bridge = 1 << 2,
		Major = 1 << 3,
	};

	struct FVertex
	{
		int16 GroundCm = 0;
		FColor Color = FColor(180, 164, 136);
		uint8 Biome = 2;
		uint8 Water = 0;
		int16 WaterCm = 0;
	};

	struct FRoad
	{
		uint32 Id = 0;
		uint16 Flags = 0;
		uint16 WidthCm = 940;
		TArray<FVector> Points;
		TArray<double> Stations;
		TArray<FVector2D> Miters;
	};

	struct FUtilityPole
	{
		FVector Base;
		FVector2D Right;
	};

	struct FUtilitySpan
	{
		FUtilityPole A, B;
	};

	struct FSample
	{
		double GroundCm = 0.0;
		FLinearColor Color = FLinearColor(0.70f, 0.64f, 0.53f, 1.0f);
		uint8 Biome = 2;
		uint8 Water = 0;
		double WaterCm = 0.0;
	};

	struct FRoadSample
	{
		uint32 Id = 0;
		uint16 Flags = 0;
		double HalfWidthCm = 470.0;
		double DistanceCm = 0.0;
		double SignedOffsetCm = 0.0;
		double DeckCm = 0.0;
		FVector2D Closest = FVector2D::ZeroVector;
		FVector2D Tangent = FVector2D(1.0, 0.0);
	};

	struct FRegion
	{
		FVector2D Spawn = FVector2D::ZeroVector;
		float SpawnYaw = 0.0f;
	};

	struct FOverview
	{
		FIntPoint Size = FIntPoint::ZeroValue;
		FVector2D Origin = FVector2D::ZeroVector;
		double StepCm = 12800.0;
		TArray<FVertex> Vertices;

		const FVertex& Vertex(int32 X, int32 Y) const
		{
			return Vertices[X + Y * Size.X];
		}
	};

	struct FTile
	{
		FIntPoint Key = FIntPoint::ZeroValue;
		int32 Quads = 32;
		TArray<FVertex> Vertices;
		TArray<FRoad> Roads;
		TArray<FUtilityPole> Poles;
		TArray<FUtilitySpan> Spans;
		bool bGradedRoadbed = false;

		FVector2D Origin() const { return FVector2D(Key.X, Key.Y) * double(TileSizeCm); }
		const FVertex& Vertex(int32 X, int32 Y) const { return Vertices[X + Y * (Quads + 1)]; }
		FSample Sample(FVector2D Local) const;
	};

	FString DefaultRoot();
	bool ReadRegion(const FString& Root, FRegion& Out, FString& Error);
	bool ReadOverview(const FString& Root, FOverview& Out, FString& Error);
	bool ReadTile(const FString& Root, FIntPoint Key, FTile& Out, FString& Error);
	bool FindRoad(const FTile& Tile, FVector2D WorldXY, double MaxDistanceCm, FRoadSample& Out,
		TOptional<double> ReferenceZ = NullOpt);
}
