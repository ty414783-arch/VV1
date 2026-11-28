#pragma once

// Shares the offline South Florida atlas and its road index between both Slate maps.
// Coordinates are Unreal centimeters, +X north and +Y east.
#include "CoreMinimal.h"
#include "Styling/SlateBrush.h"
#include "UObject/StrongObjectPtr.h"

class UTexture2D;

struct FVVNavigationData
{
	struct FPlace
	{
		FVector2D Position;
		FString Name;
		uint8 Tier;
	};

	struct FRoad
	{
		FBox2D Bounds{ForceInit};
		TArray<FVector2D, TInlineAllocator<15>> Points;
		uint32 NameIndex;
		uint16 Flags;
	};

	static TSharedPtr<FVVNavigationData> Load();
	static FIntPoint Cell(FVector2D Point);
	bool Read(TArray<uint8>& Bytes);
	void FindRoads(const FBox2D& Area, TSet<int32>& Out) const;

	FBox2D Bounds{ForceInit};
	TArray<FString> Names;
	TArray<FPlace> Places;
	TArray<FRoad> Roads;
	TMap<FIntPoint, TArray<int32>> RoadCells;
	TStrongObjectPtr<UTexture2D> BaseTexture;
	TStrongObjectPtr<UTexture2D> OverviewTexture;
	FSlateBrush BaseBrush;
	FSlateBrush OverviewBrush;
};
