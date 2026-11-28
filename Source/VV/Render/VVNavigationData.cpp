#include "VVNavigationData.h"

#include "Engine/Texture2D.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"
#include "Nevada/VVNevadaData.h"

namespace
{
	FString ReadName(FMemoryReader& Reader)
	{
		uint16 Length = 0;
		Reader << Length;
		if (Length > 1024 || Reader.Tell() + Length > Reader.TotalSize())
		{
			Reader.SetError();
			return {};
		}
		TArray<UTF8CHAR, TInlineAllocator<128>> Text;
		Text.SetNumUninitialized(Length);
		Reader.Serialize(Text.GetData(), Length);
		if (!Length) return {};
		const FUTF8ToTCHAR Converted(Text.GetData(), Length);
		return FString(Converted.Length(), Converted.Get());
	}

	bool MakeTexture(TStrongObjectPtr<UTexture2D>& Texture, FSlateBrush& Brush,
		uint32 Width, uint32 Height, TConstArrayView64<uint8> Pixels)
	{
		Texture.Reset(UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8, NAME_None, Pixels));
		if (!Texture) return false;
		Texture->SRGB = true;
		Texture->Filter = TF_Bilinear;
		Texture->AddressX = TA_Clamp;
		Texture->AddressY = TA_Clamp;
		Texture->UpdateResource();
		Brush.SetResourceObject(Texture.Get());
		Brush.SetImageSize(FVector2D(Width, Height));
		Brush.DrawAs = ESlateBrushDrawType::Image;
		return true;
	}
}

TSharedPtr<FVVNavigationData> FVVNavigationData::Load()
{
	TArray<uint8> Bytes;
	const FString Path = FPaths::Combine(VVNevadaData::DefaultRoot(), TEXT("navigation.vvm"));
	auto Data = MakeShared<FVVNavigationData>();
	if (!FFileHelper::LoadFileToArray(Bytes, *Path) || !Data->Read(Bytes))
	{
		UE_LOG(LogTemp, Warning, TEXT("VV navigation map unavailable: %s"), *Path);
		return nullptr;
	}
	UE_LOG(LogTemp, Display, TEXT("VV navigation map loaded: %d road paths, %d road names, %d places"),
		Data->Roads.Num(), Data->Names.Num() - 1, Data->Places.Num());
	return Data;
}

FIntPoint FVVNavigationData::Cell(FVector2D Point)
{
	return FIntPoint(FMath::FloorToInt(Point.X / 256000.), FMath::FloorToInt(Point.Y / 256000.));
}

bool FVVNavigationData::Read(TArray<uint8>& Bytes)
{
	FMemoryReader Reader(Bytes, true);
	uint32 Magic = 0, Version = 0, W = 0, H = 0, NameCount = 0, RoadCount = 0, PlaceCount = 0;
	float South = 0, West = 0, North = 0, East = 0;
	Reader << Magic << Version << W << H << South << West << North << East;
	Reader << NameCount << RoadCount << PlaceCount;
	if (Reader.IsError() || Magic != 0x504D5656 || Version != 1 || !W || !H || W > 4096 || H > 4096
		|| !(South < North && West < East) || NameCount > 100000 || RoadCount > 300000 || PlaceCount > 2000)
	{
		return false;
	}
	Bounds = FBox2D(FVector2D(South, West), FVector2D(North, East));
	const int64 ImageBytes = int64(W) * H * 4;
	const int64 Offset = Reader.Tell();
	if (Offset + 2 * ImageBytes > Bytes.Num()) return false;
	Reader.Seek(Offset + 2 * ImageBytes);
	Names.Reserve(NameCount);
	for (uint32 I = 0; I < NameCount && !Reader.IsError(); ++I)
	{
		Names.Add(ReadName(Reader));
	}
	for (uint32 I = 0; I < PlaceCount && !Reader.IsError(); ++I)
	{
		int32 X = 0, Y = 0;
		uint8 Tier = 0;
		Reader << X << Y << Tier;
		Places.Add({FVector2D(X, Y), ReadName(Reader), Tier});
	}
	Roads.Reserve(RoadCount);
	for (uint32 I = 0; I < RoadCount && !Reader.IsError(); ++I)
	{
		uint16 Count = 0;
		FRoad& Road = Roads.AddDefaulted_GetRef();
		Reader << Road.NameIndex << Road.Flags << Count;
		if (!Names.IsValidIndex(Road.NameIndex) || Count < 2 || Count > 15) return false;
		for (uint16 Index = 0; Index < Count; ++Index)
		{
			int32 X = 0, Y = 0;
			Reader << X << Y;
			const FVector2D Point(X, Y);
			Road.Bounds += Point;
			Road.Points.Add(Point);
		}
		const FIntPoint Min = Cell(Road.Bounds.Min), Max = Cell(Road.Bounds.Max);
		if (Max.X - Min.X > 12 || Max.Y - Min.Y > 12) return false;
		for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
		{
			for (int32 X = Min.X; X <= Max.X; ++X)
			{
				RoadCells.FindOrAdd(FIntPoint(X, Y)).Add(I);
			}
		}
	}
	return !Reader.IsError() && Reader.AtEnd()
		&& MakeTexture(BaseTexture, BaseBrush, W, H, {Bytes.GetData() + Offset, ImageBytes})
		&& MakeTexture(OverviewTexture, OverviewBrush, W, H, {Bytes.GetData() + Offset + ImageBytes, ImageBytes});
}

void FVVNavigationData::FindRoads(const FBox2D& Area, TSet<int32>& Out) const
{
	const FIntPoint Min = Cell(Area.Min), Max = Cell(Area.Max);
	for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
	{
		for (int32 X = Min.X; X <= Max.X; ++X)
		{
			if (const TArray<int32>* Indices = RoadCells.Find(FIntPoint(X, Y)))
			{
				for (const int32 Index : *Indices)
				{
					if (Roads[Index].Bounds.Intersect(Area)) Out.Add(Index);
				}
			}
		}
	}
}
