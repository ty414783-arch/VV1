#pragma once

// Presents the baked regional atlas as a heading-up minimap or a north-up interactive map.
#include "CoreMinimal.h"
#include "Widgets/SLeafWidget.h"

class APlayerController;
struct FVVNavigationData;

class SVVNavigationMap : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SVVNavigationMap) : _bFull(false) {}
		SLATE_ARGUMENT(TSharedPtr<FVVNavigationData>, Data)
		SLATE_ARGUMENT(APlayerController*, Controller)
		SLATE_ARGUMENT(bool, bFull)
		SLATE_EVENT(FSimpleDelegate, OnClose)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	void ResetView();
	virtual FVector2D ComputeDesiredSize(float) const override;
	virtual bool SupportsKeyboardFocus() const override { return bFull; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull,
		FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;

private:
	float FitScale(FVector2D Size) const;
	FVector2D PlayerPosition() const;
	void ClampCenter();

	TSharedPtr<FVVNavigationData> Data;
	TWeakObjectPtr<APlayerController> Controller;
	FSimpleDelegate OnClose;
	FVector2D Center = FVector2D::ZeroVector;
	float Zoom = 1.f;
	bool bFull = false;
};
