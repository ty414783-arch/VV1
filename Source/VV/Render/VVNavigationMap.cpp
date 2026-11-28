#include "VVNavigationMap.h"
#include "VVNavigationData.h"

#include "Brushes/SlateColorBrush.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Input/Reply.h"
#include "Layout/Clipping.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "VVTundraPawn.h"
#include "Nevada/VVNevadaData.h"

namespace
{
	const FSlateColorBrush WhiteBrush(FLinearColor::White);
	const FLinearColor Panel(0.018f, 0.027f, 0.036f, 1.f);
	const FLinearColor TextColor(0.86f, 0.91f, 0.91f, 1.f);
	const FLinearColor Gold(0.90f, 0.72f, 0.42f, 1.f);

	struct FMapView
	{
		FVector2D Center;
		FVector2D Anchor;
		double Scale;
		double Angle;

		FVector2D Screen(FVector2D P) const
		{
			const FVector2D D = P - Center;
			return Anchor + FVector2D(D.Y, -D.X).GetRotated(Angle) * Scale;
		}
	};

	void Box(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		FVector2D Position, FVector2D Size, FLinearColor Color)
	{
		FSlateDrawElement::MakeBox(Out, Layer, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(Position)),
			&WhiteBrush, ESlateDrawEffect::None, Color);
	}

	void Text(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		FVector2D P, const FString& Label, int32 Size, FLinearColor Color)
	{
		FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", Size);
		Font.OutlineSettings.OutlineSize = 1;
		Font.OutlineSettings.OutlineColor = Panel;
		FSlateDrawElement::MakeText(Out, Layer, Geometry.ToPaintGeometry(FSlateLayoutTransform(P)),
			Label, Font, ESlateDrawEffect::None, Color);
	}

	void Marker(FSlateWindowElementList& Out, int32 Layer, const FGeometry& Geometry,
		FVector2D Center, double Heading)
	{
		const auto At = [Center, Heading](double X, double Y)
		{
			return Center + FVector2D(X, Y).GetRotated(Heading);
		};
		const TArray<FVector2D> Chevron{At(-7, 6), At(0, -9), At(7, 6), At(0, 2), At(-7, 6)};
		FSlateDrawElement::MakeLines(Out, Layer, Geometry.ToPaintGeometry(), Chevron, ESlateDrawEffect::None, Panel, true, 5.f);
		FSlateDrawElement::MakeLines(Out, Layer + 1, Geometry.ToPaintGeometry(), Chevron, ESlateDrawEffect::None,
			FLinearColor(0.41f, 0.94f, 1.f), true, 2.5f);
	}
}

void SVVNavigationMap::Construct(const FArguments& Args)
{
	Data = Args._Data;
	Controller = Args._Controller;
	OnClose = Args._OnClose;
	bFull = Args._bFull;
	SetClipping(EWidgetClipping::ClipToBoundsAlways);
	ForceVolatile(!bFull);
	ResetView();
}

FVector2D SVVNavigationMap::ComputeDesiredSize(float) const
{
	return bFull ? FVector2D(800, 500) : FVector2D(291, 165);
}

void SVVNavigationMap::ResetView()
{
	if (Data)
	{
		Center = Data->Bounds.GetCenter();
		Zoom = 1.f;
		Invalidate(EInvalidateWidgetReason::Paint);
	}
}

FVector2D SVVNavigationMap::PlayerPosition() const
{
	const APlayerController* PC = Controller.Get();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	const FVector Pos = Pawn ? Pawn->GetActorLocation() : FVector(Center, 0);
	return FVector2D(Pos.X, Pos.Y);
}

float SVVNavigationMap::FitScale(FVector2D Size) const
{
	const FVector2D Extent = Data->Bounds.GetSize();
	return FMath::Min(Size.X * .91 / Extent.Y, Size.Y * .86 / Extent.X);
}

void SVVNavigationMap::ClampCenter()
{
	Center.X = FMath::Clamp(Center.X, Data->Bounds.Min.X, Data->Bounds.Max.X);
	Center.Y = FMath::Clamp(Center.Y, Data->Bounds.Min.Y, Data->Bounds.Max.Y);
	Invalidate(EInvalidateWidgetReason::Paint);
}

FReply SVVNavigationMap::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (bFull && !Event.IsRepeat())
	{
		if (Event.GetKey() == EKeys::Escape || Event.GetKey() == EKeys::M)
		{
			OnClose.ExecuteIfBound();
			return FReply::Handled();
		}
		if (Event.GetKey() == EKeys::Home)
		{
			Center = PlayerPosition();
			Zoom = 10.f;
			ClampCenter();
			return FReply::Handled();
		}
	}
	return FReply::Unhandled();
}

FReply SVVNavigationMap::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bFull || Event.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
	if (Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()).X > Geometry.GetLocalSize().X - 124
		&& Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()).Y < 58)
	{
		OnClose.ExecuteIfBound();
		return FReply::Handled();
	}
	return FReply::Handled().SetUserFocus(SharedThis(this)).CaptureMouse(SharedThis(this));
}

FReply SVVNavigationMap::OnMouseButtonUp(const FGeometry&, const FPointerEvent& Event)
{
	return bFull && HasMouseCapture() && Event.GetEffectingButton() == EKeys::LeftMouseButton
		? FReply::Handled().ReleaseMouseCapture() : FReply::Unhandled();
}

FReply SVVNavigationMap::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bFull || !HasMouseCapture()) return FReply::Unhandled();
	const FVector2D Size = Geometry.GetLocalSize();
	const FVector2D Delta = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition())
		- Geometry.AbsoluteToLocal(Event.GetLastScreenSpacePosition());
	Center += FVector2D(Delta.Y, -Delta.X) / (FitScale(Size) * Zoom);
	ClampCenter();
	return FReply::Handled();
}

FReply SVVNavigationMap::OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bFull || !Data) return FReply::Unhandled();
	const FVector2D Size = Geometry.GetLocalSize();
	const FVector2D Cursor = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()) - Size * .5;
	const float OldZoom = Zoom;
	Zoom = FMath::Clamp(Zoom * FMath::Pow(1.42f, Event.GetWheelDelta()), 1.f, 220.f);
	Center += FVector2D(-Cursor.Y, Cursor.X) * ((1. / OldZoom - 1. / Zoom) / FitScale(Size));
	ClampCenter();
	return FReply::Handled();
}

int32 SVVNavigationMap::OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
	FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const
{
	if (!Data) return Layer;
	const FVector2D Size = Geometry.GetLocalSize();
	const APlayerController* PC = Controller.Get();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	const FVector2D Player = PlayerPosition();
	const double Heading = Pawn ? Pawn->GetActorRotation().Yaw : 0.;
	const FMapView View{bFull ? Center : Player,
		Size * .5 + FVector2D(0, bFull ? 0. : Size.Y * .22),
		bFull ? FitScale(Size) * Zoom : Size.X / 85000., bFull ? 0. : -Heading};
	const bool bDetail = !bFull || Zoom >= 26.f;
	const FSlateBrush& Atlas = bDetail ? Data->BaseBrush : Data->OverviewBrush;

	Box(Out, Layer, Geometry, FVector2D::ZeroVector, Size, FLinearColor(.15f, .33f, .49f, 1.f));
	const FVector2D AtlasSize = FVector2D(Data->Bounds.GetSize().Y, Data->Bounds.GetSize().X) * View.Scale;
	const FVector2D AtlasCenter = View.Screen(Data->Bounds.GetCenter());
	const FSlateRenderTransform Rotation{ FQuat2D(FMath::DegreesToRadians(View.Angle)) };
	FSlateDrawElement::MakeBox(Out, Layer + 1, Geometry.ToPaintGeometry(AtlasSize,
		FSlateLayoutTransform(AtlasCenter - AtlasSize * .5), Rotation), &Atlas, ESlateDrawEffect::None);

	const double Radius = Size.Size() / View.Scale * .68;
	const FBox2D Area(View.Center - FVector2D(Radius), View.Center + FVector2D(Radius));
	TArray<FBox2D, TInlineAllocator<48>> Occupied;
	TSet<uint32> Named;
	const auto Label = [&](FVector2D P, const FString& Name, int32 FontSize, FLinearColor Color)
	{
		const double Width = Name.Len() * FontSize * .59;
		const FVector2D TopLeft = P - FVector2D(Width * .5, FontSize * .60);
		const FBox2D Bounds(TopLeft - FVector2D(3), TopLeft + FVector2D(Width + 3, FontSize + 6));
		const double Top = bFull ? 62. : 6.;
		const double Bottom = bFull ? Size.Y - 49. : Size.Y - 21.;
		if (Bounds.Min.X < 4 || Bounds.Max.X > Size.X - 4 || Bounds.Min.Y < Top || Bounds.Max.Y > Bottom) return false;
		for (const FBox2D& Existing : Occupied)
		{
			if (Existing.Intersect(Bounds)) return false;
		}
		Occupied.Add(Bounds);
		Text(Out, Layer + 5, Geometry, TopLeft, Name, FontSize, Color);
		return true;
	};

	if (bFull)
	{
		for (int32 Tier = 0; Tier <= (Zoom >= 1.8f ? 2 : 1); ++Tier)
		{
			for (const FVVNavigationData::FPlace& Place : Data->Places)
			{
				if (Place.Tier == Tier)
				{
					Label(View.Screen(Place.Position), Place.Name, Tier == 0 ? 16 : 12, TextColor);
				}
			}
		}
	}

	if (bDetail || bFull)
	{
		TSet<int32> Roads;
		Data->FindRoads(Area, Roads);
		double ClosestLabel = TNumericLimits<double>::Max();
		uint32 NearbyName = 0;
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			for (const int32 Index : Roads)
			{
				const FVVNavigationData::FRoad& Road = Data->Roads[Index];
				const bool bMajor = (Road.Flags & VVNevadaData::Major) != 0;
				if (bMajor != (Pass == 1)) continue;
				TArray<FVector2f> Points;
				Points.Reserve(Road.Points.Num());
				for (const FVector2D& P : Road.Points) Points.Add(FVector2f(View.Screen(P)));
				if (bDetail || bMajor)
				{
					const bool bGravel = (Road.Flags & VVNevadaData::Gravel) != 0;
					const FLinearColor RoadColor = bMajor ? FLinearColor(0.98f, 0.78f, 0.24f, 1.f)
						: bGravel ? FLinearColor(0.54f, 0.44f, 0.32f, 1.f)
						: FLinearColor(0.92f, 0.92f, 0.90f, 1.f);
					// GTA-style crisp dark highway casing behind road fill
					if (bMajor)
					{
						FSlateDrawElement::MakeLines(Out, Layer + 2, Geometry.ToPaintGeometry(),
							Points, ESlateDrawEffect::None, FLinearColor(0.08f, 0.08f, 0.09f, 0.92f), true, 5.2f);
					}
					FSlateDrawElement::MakeLines(Out, Layer + 3 + Pass, Geometry.ToPaintGeometry(),
						MoveTemp(Points), ESlateDrawEffect::None, RoadColor, true, bMajor ? 3.1f : 1.5f);
				}
				if (!Road.NameIndex) continue;
				const FVector2D P = (Road.Points[0] + Road.Points.Last()) * .5;
				if (bFull && (bMajor || Zoom >= 24.f) && Occupied.Num() < 43 && !Named.Contains(Road.NameIndex)
					&& Label(View.Screen(P), Data->Names[Road.NameIndex], bMajor ? 11 : 9, bMajor ? Gold : TextColor))
				{
					Named.Add(Road.NameIndex);
				}
				double Distance = TNumericLimits<double>::Max();
				for (int32 Point = 1; !bFull && Point < Road.Points.Num(); ++Point)
				{
					const FVector2D A = Road.Points[Point - 1], Delta = Road.Points[Point] - A;
					const double T = FMath::Clamp(FVector2D::DotProduct(Player - A, Delta)
						/ FMath::Max(1., Delta.SizeSquared()), 0., 1.);
					Distance = FMath::Min(Distance, (Player - A - T * Delta).SizeSquared());
				}
				if (!bFull && Distance < ClosestLabel)
				{
					ClosestLabel = Distance;
					NearbyName = Road.NameIndex;
				}
			}
		}
		if (!bFull)
		{
			Box(Out, Layer + 6, Geometry, FVector2D(0, Size.Y - 20), FVector2D(Size.X, 20), Panel);
			Text(Out, Layer + 7, Geometry, FVector2D(8, Size.Y - 17),
				NearbyName ? Data->Names[NearbyName] : TEXT("South Florida"), 10, TextColor);
			Text(Out, Layer + 7, Geometry, FVector2D(Size.X - 59, Size.Y - 17), TEXT("[M] MAP"), 9, Gold);
		}
	}

	const FVector2D PlayerPin = View.Screen(Player);
	if (PlayerPin.X >= 0 && PlayerPin.Y >= 0 && PlayerPin.X < Size.X && PlayerPin.Y < Size.Y)
	{
		Marker(Out, Layer + 6, Geometry, PlayerPin, Heading + View.Angle);
	}
	if (!bFull && !Cast<AVVTundraPawn>(Pawn) && PC)
	{
		for (TActorIterator<AVVTundraPawn> It(PC->GetWorld()); It; ++It)
		{
			const FVector Pos = It->GetActorLocation();
			const FVector2D Pin = View.Screen({Pos.X, Pos.Y});
			if ((Pin - PlayerPin).SizeSquared() > 135.)
			{
				Box(Out, Layer + 6, Geometry, Pin - FVector2D(3), FVector2D(6), Gold);
			}
			break;
		}
	}

	if (bFull)
	{
		Box(Out, Layer + 8, Geometry, FVector2D::ZeroVector, FVector2D(Size.X, 54), Panel);
		Text(Out, Layer + 9, Geometry, FVector2D(30, 15), TEXT("NEVADA  //  10 BIOMES ATLAS"), 21, Gold);
		Text(Out, Layer + 9, Geometry, FVector2D(Size.X - 112, 19), TEXT("[M] CLOSE"), 13, TextColor);
		Box(Out, Layer + 8, Geometry, FVector2D(0, Size.Y - 42), FVector2D(Size.X, 42), Panel);
		Text(Out, Layer + 9, Geometry, FVector2D(30, Size.Y - 28),
			TEXT("Drag to pan  /  Scroll to zoom  /  Home: center on player  /  Red Rock - Valley of Fire - Sierra - Vegas"), 12, TextColor);
	}
	const FVector2D N = FVector2D(0, -1).GetRotated(View.Angle);
	const FVector2D Compass = bFull ? FVector2D(Size.X - 48, 90) : FVector2D(Size.X - 22, 22);
	FSlateDrawElement::MakeLines(Out, Layer + 9, Geometry.ToPaintGeometry(),
		TArray<FVector2D>{Compass - N * 5., Compass + N * 5.}, ESlateDrawEffect::None, Gold, true, 2.5f);
	Text(Out, Layer + 9, Geometry, Compass + N * 12. - FVector2D(4, 7), TEXT("N"), 10, TextColor);
	return Layer + 9;
}
