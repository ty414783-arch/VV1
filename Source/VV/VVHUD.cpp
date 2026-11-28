#include "VVHUD.h"
#include "VVNavigationData.h"
#include "VVNavigationMap.h"

#include "Brushes/SlateColorBrush.h"
#include "Styling/SlateBrush.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "HAL/IConsoleManager.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/App.h"
#include "Layout/Clipping.h"
#include "RHI.h"
#include "Rendering/SlateRenderTransform.h"
#include "Styling/CoreStyle.h"
#include "VVCharacter.h"
#include "VVEndlessRoad.h"
#include "VVFloridaGeo.h"
#include "World/VVWorldSurface.h"
#include "Nevada/VVNevadaWorld.h"
#include "VVPerf.h"
#include "VVTundraPawn.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

static const FSlateColorBrush GVVWhiteBrush(FLinearColor::White);

namespace
{
	/** Map texture resolution. 256 texels over 1.2 km is ~4.7 m per texel. */
	constexpr int32 VVMinimapTexSize = 256;

	/** World distance covered by the whole map texture, in cm. */
	constexpr float VVMinimapSpanCm = 120000.f;

	/** Rows baked per tick, so a rebuild never stalls a frame. */
	constexpr int32 VVMinimapRowsPerTick = 4;

	/** Re-bake once the player has driven this far from the map centre. */
	constexpr float VVMinimapRecenterCm = 20000.f;

	/** Slate size of the (rotated, clipped) map image. Must be >= the box diagonal. */
	constexpr float VVMinimapImageSize = 430.f;

	/** How far below the map centre the player marker sits, in px. */
	constexpr float VVMinimapMarkerDropPx = 48.f;

	constexpr float VVMinimapBoxWidth = 291.f;
	constexpr float VVMinimapBoxHeight = 165.f;

	/** Flat 2D map colour for one world position: ocean, wetland biomes, water and roads. */
	FColor VVMinimapColor(float X, float Y)
	{
		using namespace VVFloridaGeo;

		const FBiomeSample Bio = EvaluateBiome(X, Y);
		FLinearColor C;

		if (Bio.PeninsulaMask < 0.f)
		{
			// Open Atlantic / Gulf: turquoise shelf fading to deep blue.
			C = FMath::Lerp(FLinearColor(0.20f, 0.56f, 0.62f), FLinearColor(0.02f, 0.09f, 0.22f),
				SmoothStep01(Bio.OceanDepth));
		}
		else if (Bio.bHasLakeWater)
		{
			C = FLinearColor(0.08f, 0.32f, 0.50f);
		}
		else
		{
			C = FLinearColor(0.16f, 0.27f, 0.15f);
			C = FMath::Lerp(C, FLinearColor(0.46f, 0.45f, 0.22f), Bio.SawgrassFactor * 0.75f);
			C = FMath::Lerp(C, FLinearColor(0.09f, 0.20f, 0.12f), Bio.SwampFactor * 0.85f);
			C = FMath::Lerp(C, FLinearColor(0.26f, 0.36f, 0.22f), Bio.PineFieldFactor * 0.60f);
			C = FMath::Lerp(C, FLinearColor(0.58f, 0.54f, 0.38f), Bio.SandFactor * 0.90f);
			if (Bio.bHasSwampWater)
			{
				C = FMath::Lerp(C, FLinearColor(0.10f, 0.26f, 0.31f), 0.60f);
			}
		}

		const FRoadQuery Road = QueryRoadNetwork(X, Y);
		if (Road.bValid)
		{
			if (Road.Dist <= Road.HalfWidth)
			{
				C = Road.bIsPaved
					? FLinearColor(0.70f, 0.71f, 0.74f)
					: FLinearColor(0.50f, 0.42f, 0.30f);
			}
			else if (Road.Dist <= Road.HalfWidth + 450.f)
			{
				const float T = 1.f - (Road.Dist - Road.HalfWidth) / 450.f;
				C = FMath::Lerp(C, FLinearColor(0.55f, 0.56f, 0.58f), 0.45f * T);
			}
		}

		return C.ToFColor(true);
	}
}

class SVVPauseOverlay : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SVVPauseOverlay) {}
		SLATE_ARGUMENT(AVVHUD*, OwnerHUD)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		OwnerHUD = InArgs._OwnerHUD;
		if (OwnerHUD.IsValid() && OwnerHUD->GetMinimapTexture())
		{
			MinimapBrush = MakeShareable(new FSlateBrush());
			MinimapBrush->SetResourceObject(OwnerHUD->GetMinimapTexture());
			MinimapBrush->SetImageSize(FVector2D(VVMinimapTexSize, VVMinimapTexSize));
			MinimapBrush->DrawAs = ESlateBrushDrawType::Image;
			MinimapBrush->ImageType = ESlateBrushImageType::FullColor;
		}

		auto MakeMenuButton = [&](const FText& Label, FOnClicked OnClick) -> TSharedRef<SWidget>
		{
			return SNew(SBox)
				.HeightOverride(48.f)
				.Padding(FMargin(0.f, 0.f, 0.f, 8.f))
				[
					SNew(SButton)
					.OnClicked(OnClick)
					.ButtonColorAndOpacity(FLinearColor(0.11f, 0.13f, 0.18f, 0.90f))
					.ContentPadding(FMargin(18.f, 10.f))
					[
						SNew(STextBlock)
						.Text(Label)
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 15))
						.ColorAndOpacity(FSlateColor(FLinearColor(0.95f, 0.96f, 0.98f, 1.f)))
					]
				];
		};

		ChildSlot
		[
			SNew(SOverlay)

			+ SOverlay::Slot()
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Bottom)
			.Padding(FMargin(24.f, 0.f, 0.f, 22.f))
			[
				SNew(SBox)
				.WidthOverride(296.f)
				.HeightOverride(170.f)
				.Visibility(this, &SVVPauseOverlay::GetNavigationVisibility)
				[
					SNew(SVVNavigationMap)
					.Data(OwnerHUD.IsValid() ? OwnerHUD->GetNavigationData() : nullptr)
					.Controller(OwnerHUD.IsValid() ? OwnerHUD->GetOwningPlayerController() : nullptr)
				]
			]

			// 1A. Bottom-left 2D topographic minimap (292 x 168)
			+ SOverlay::Slot()
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Bottom)
			.Padding(FMargin(24.f, 0.f, 0.f, 22.f))
			[
				SNew(SBox)
				.WidthOverride(296.f)
				.HeightOverride(170.f)
				.Visibility(this, &SVVPauseOverlay::GetLegacyMinimapVisibility)
				[
					SNew(SBorder)
					.BorderImage(&GVVWhiteBrush)
					.BorderBackgroundColor(FLinearColor(0.08f, 0.10f, 0.13f, 0.92f))
					.Padding(FMargin(2.5f))
					[
						SNew(SBox)
						.WidthOverride(VVMinimapBoxWidth)
						.HeightOverride(VVMinimapBoxHeight)
						.Clipping(EWidgetClipping::ClipToBounds)
						[
							SNew(SOverlay)

							// Baked 2D map, rotated to the camera and clipped to the frame
							+ SOverlay::Slot()
							.HAlign(HAlign_Center)
							.VAlign(VAlign_Center)
							[
								SNew(SBox)
								.WidthOverride(VVMinimapImageSize)
								.HeightOverride(VVMinimapImageSize)
								.RenderTransform(this, &SVVPauseOverlay::GetMapTransform)
								.RenderTransformPivot(FVector2D(0.5f, 0.5f))
								[
									SNew(SImage)
									.Image(MinimapBrush.Get())
								]
							]

							// Subtle bottom dark gradient vignette for UI contrast
							+ SOverlay::Slot()
							.VAlign(VAlign_Bottom)
							[
								SNew(SBox)
								.HeightOverride(26.f)
								[
									SNew(SBorder)
									.BorderImage(&GVVWhiteBrush)
									.BorderBackgroundColor(FLinearColor(0.02f, 0.03f, 0.05f, 0.55f))
									.Padding(FMargin(8.f, 4.f))
									[
										SNew(STextBlock)
										.Text(this, &SVVPauseOverlay::GetRegionText)
										.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
										.ColorAndOpacity(FSlateColor(FLinearColor(0.86f, 0.91f, 0.96f, 0.92f)))
									]
								]
							]

							// Live North "N" compass indicator orbiting the map frame
							+ SOverlay::Slot()
							.HAlign(HAlign_Center)
							.VAlign(VAlign_Center)
							[
								SNew(SBorder)
								.BorderImage(&GVVWhiteBrush)
								.BorderBackgroundColor(FLinearColor(0.04f, 0.05f, 0.08f, 0.90f))
								.Padding(FMargin(4.f, 1.f))
								.RenderTransform(this, &SVVPauseOverlay::GetNorthBadgeTransform)
								.RenderTransformPivot(FVector2D(0.5f, 0.5f))
								[
									SNew(STextBlock)
									.Text(FText::FromString(TEXT("N")))
									.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
									.ColorAndOpacity(FSlateColor(FLinearColor(0.95f, 0.96f, 1.0f, 1.f)))
								]
							]

							// Sports car GPS blip (visible when walking near or away from the car)
							+ SOverlay::Slot()
							.HAlign(HAlign_Center)
							.VAlign(VAlign_Center)
							[
								SNew(SBox)
								.Visibility(this, &SVVPauseOverlay::GetCarBlipVisibility)
								.WidthOverride(9.f)
								.HeightOverride(9.f)
								.RenderTransform(this, &SVVPauseOverlay::GetCarBlipTransform)
								.RenderTransformPivot(FVector2D(0.5f, 0.5f))
								[
									SNew(SBorder)
									.BorderImage(&GVVWhiteBrush)
									.BorderBackgroundColor(FLinearColor(0.22f, 0.85f, 1.0f, 1.f))
								]
							]

							// Crisp player chevron marker, anchored in the lower third
							+ SOverlay::Slot()
							.HAlign(HAlign_Center)
							.VAlign(VAlign_Bottom)
							.Padding(FMargin(0.f, 0.f, 0.f, 34.f))
							[
								SNew(SBorder)
								.BorderImage(&GVVWhiteBrush)
								.BorderBackgroundColor(FLinearColor(0.02f, 0.03f, 0.05f, 0.85f))
								.Padding(FMargin(4.f, 1.f))
								[
									SNew(STextBlock)
									.Text(FText::FromString(TEXT("▲")))
									.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
									.ColorAndOpacity(FSlateColor(FLinearColor(0.98f, 0.99f, 1.0f, 1.f)))
								]
							]

							// Small crimson bottom-left GPS/Florida badge
							+ SOverlay::Slot()
							.HAlign(HAlign_Left)
							.VAlign(VAlign_Bottom)
							.Padding(FMargin(6.f, 0.f, 0.f, 30.f))
							[
								SNew(SBorder)
								.BorderImage(&GVVWhiteBrush)
								.BorderBackgroundColor(FLinearColor(0.84f, 0.16f, 0.22f, 0.94f))
								.Padding(FMargin(5.f, 2.f))
								[
									SNew(STextBlock)
									.Text(FText::FromString(TEXT("FL")))
									.Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
									.ColorAndOpacity(FSlateColor(FLinearColor::White))
								]
							]
						]
					]
				]
			]

			// 1B. Speedometer + FPS + Florida control hints, beside the minimap
			+ SOverlay::Slot()
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Bottom)
			.Padding(FMargin(334.f, 0.f, 0.f, 22.f))
			[
				SNew(SBorder)
				.BorderImage(&GVVWhiteBrush)
				.BorderBackgroundColor(this, &SVVPauseOverlay::GetHudBgColor)
				.Padding(FMargin(16.f, 10.f))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot()
					.AutoHeight()
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(0.f, 0.f, 12.f, 0.f)
						[
							SNew(STextBlock)
							.Text(FText::FromString(TEXT("VV")))
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 18))
							.ColorAndOpacity(FSlateColor(FLinearColor(0.92f, 0.16f, 0.18f, 1.f)))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(0.f, 0.f, 12.f, 0.f)
						[
							SNew(STextBlock)
							.Text(this, &SVVPauseOverlay::GetSpeedText)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 18))
							.ColorAndOpacity(FSlateColor(FLinearColor::White))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						[
							SNew(STextBlock)
							.Text(this, &SVVPauseOverlay::GetGearText)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
							.ColorAndOpacity(FSlateColor(FLinearColor(0.55f, 0.80f, 1.0f, 1.f)))
						]
						+ SHorizontalBox::Slot()
						.AutoWidth()
						.VAlign(VAlign_Center)
						.Padding(14.f, 0.f, 0.f, 0.f)
						[
							SNew(STextBlock)
							.Text(this, &SVVPauseOverlay::GetFpsText)
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 12))
							.ColorAndOpacity(this, &SVVPauseOverlay::GetFpsColor)
						]
					]
					+ SVerticalBox::Slot()
					.AutoHeight()
					.Padding(0.f, 4.f, 0.f, 0.f)
					[
						SNew(STextBlock)
						.Text(this, &SVVPauseOverlay::GetPromptText)
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
						.ColorAndOpacity(FSlateColor(FLinearColor(0.76f, 0.80f, 0.86f, 0.9f)))
					]
				]
			]

			// 1b. Bottom-right contextual prompt when standing beside the pickup
			+ SOverlay::Slot()
			.HAlign(HAlign_Right)
			.VAlign(VAlign_Bottom)
			.Padding(FMargin(0.f, 0.f, 32.f, 28.f))
			[
				SNew(SBorder)
				.Visibility(this, &SVVPauseOverlay::GetEnterPromptVisibility)
				.BorderImage(&GVVWhiteBrush)
				.BorderBackgroundColor(this, &SVVPauseOverlay::GetEnterPromptBgColor)
				.Padding(FMargin(14.f, 10.f))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					.Padding(0.f, 0.f, 12.f, 0.f)
					[
						SNew(SBorder)
						.BorderImage(&GVVWhiteBrush)
						.BorderBackgroundColor(this, &SVVPauseOverlay::GetEnterBadgeColor)
						.Padding(FMargin(9.f, 4.f))
						[
							SNew(STextBlock)
							.Text(FText::FromString(TEXT("E")))
							.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
							.ColorAndOpacity(this, &SVVPauseOverlay::GetEnterTextColor)
						]
					]
					+ SHorizontalBox::Slot()
					.AutoWidth()
					.VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(FText::FromString(TEXT("Нажмите E для входа в машину")))
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 14))
						.ColorAndOpacity(this, &SVVPauseOverlay::GetEnterTextColor)
					]
				]
			]

			// 2. Dim backdrop when pause menu slides open
			+ SOverlay::Slot()
			.HAlign(HAlign_Fill)
			.VAlign(VAlign_Fill)
			[
				SNew(SBorder)
				.Visibility(this, &SVVPauseOverlay::GetMenuVisibility)
				.BorderImage(&GVVWhiteBrush)
				.BorderBackgroundColor(this, &SVVPauseOverlay::GetBackdropColor)
			]

			// 3. Smoothly animated Left Side Rail Menu ("VV")
			+ SOverlay::Slot()
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Fill)
			[
				SNew(SHorizontalBox)
				.Visibility(this, &SVVPauseOverlay::GetMenuVisibility)
				.RenderTransform(this, &SVVPauseOverlay::GetSlideTransform)

				// Crimson TRD edge accent
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBox)
					.WidthOverride(5.f)
					[
						SNew(SBorder)
						.BorderImage(&GVVWhiteBrush)
						.BorderBackgroundColor(FLinearColor(0.88f, 0.12f, 0.14f, 0.96f))
					]
				]

				// Dark obsidian glass menu rail
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SBox)
					.WidthOverride(360.f)
					[
						SNew(SBorder)
						.BorderImage(&GVVWhiteBrush)
						.BorderBackgroundColor(FLinearColor(0.045f, 0.055f, 0.08f, 0.92f))
						.Padding(FMargin(32.f, 42.f, 28.f, 32.f))
						[
							SNew(SVerticalBox)

							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("VV")))
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 54))
								.ColorAndOpacity(FSlateColor(FLinearColor(0.96f, 0.97f, 1.0f, 1.f)))
							]

							+ SVerticalBox::Slot()
							.AutoHeight()
							.Padding(2.f, 2.f, 0.f, 32.f)
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("SOUTH FLORIDA // EVERGLADES & KEYS")))
								.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
								.ColorAndOpacity(FSlateColor(FLinearColor(0.88f, 0.18f, 0.20f, 0.95f)))
							]

							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								MakeMenuButton(
									FText::FromString(TEXT("ПРОДОЛЖИТЬ")),
									FOnClicked::CreateSP(this, &SVVPauseOverlay::OnResumeClicked))
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								MakeMenuButton(
									FText::FromString(TEXT("ВЕРНУТЬ НА ТРАССУ")),
									FOnClicked::CreateSP(this, &SVVPauseOverlay::OnResetRoadClicked))
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								MakeMenuButton(
									FText::FromString(TEXT("УПРАВЛЕНИЕ")),
									FOnClicked::CreateSP(this, &SVVPauseOverlay::OnControlsClicked))
							]
							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								MakeMenuButton(
									FText::FromString(TEXT("ВЫХОД ИЗ ИГРЫ")),
									FOnClicked::CreateSP(this, &SVVPauseOverlay::OnQuitClicked))
							]

							+ SVerticalBox::Slot()
							.FillHeight(1.f)
							[
								SNew(SBox)
							]

							+ SVerticalBox::Slot()
							.AutoHeight()
							[
								SNew(STextBlock)
								.Text(FText::FromString(TEXT("ESC — закрыть меню")))
								.Font(FCoreStyle::GetDefaultFontStyle("Regular", 10))
								.ColorAndOpacity(FSlateColor(FLinearColor(0.50f, 0.55f, 0.62f, 0.9f)))
							]
						]
					]
				]

				// Optional controls cheat-sheet panel beside the rail
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.VAlign(VAlign_Center)
				.Padding(16.f, 0.f, 0.f, 0.f)
				[
					SNew(SBorder)
					.Visibility(this, &SVVPauseOverlay::GetControlsVisibility)
					.BorderImage(&GVVWhiteBrush)
					.BorderBackgroundColor(FLinearColor(0.055f, 0.068f, 0.095f, 0.90f))
					.Padding(FMargin(24.f, 20.f))
					[
						SNew(STextBlock)
						.Text(FText::FromString(
							TEXT("УПРАВЛЕНИЕ\n\n")
							TEXT("W / S        Газ / Тормоз и Задний ход\n")
							TEXT("W + S        Бёрнаут (жжём резину на месте)\n")
							TEXT("A / D        Поворот и Контрруление\n")
							TEXT("Space        Ручник (дрифт / занос)\n")
							TEXT("V / C        Камера: Сзади / Капот / Салон\n")
							TEXT("T            Штормовой дождь / Солнце\n")
							TEXT("E            Сесть в машину / Выйти\n")
							TEXT("R / H        Ремонт на трассу / Клаксон\n")
							TEXT("1 - 5        Качество: Potato/Low/Med/High/Ultra\n")
							TEXT("G            Замер производительности\n")
							TEXT("Мышь / ПКМ   Обзор и Колёсико прибл.")))
						.Font(FCoreStyle::GetDefaultFontStyle("Regular", 12))
						.ColorAndOpacity(FSlateColor(FLinearColor(0.90f, 0.93f, 0.97f, 1.f)))
					]
				]
			]
		];
	}

	virtual bool SupportsKeyboardFocus() const override { return true; }

	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override
	{
		if (InKeyEvent.GetKey() == EKeys::Escape && OwnerHUD.IsValid())
		{
			OwnerHUD->ToggleMenu();
			return FReply::Handled();
		}
		return SCompoundWidget::OnKeyDown(MyGeometry, InKeyEvent);
	}

private:
	FSlateColor GetHudBgColor() const
	{
		const float A = OwnerHUD.IsValid() ? (1.f - OwnerHUD->GetSlideAlpha()) : 1.f;
		return FSlateColor(FLinearColor(0.04f, 0.05f, 0.08f, 0.72f * A));
	}

	FSlateColor GetBackdropColor() const
	{
		const float A = OwnerHUD.IsValid() ? OwnerHUD->GetSlideAlpha() : 0.f;
		return FSlateColor(FLinearColor(0.0f, 0.0f, 0.02f, 0.45f * A));
	}

	EVisibility GetMenuVisibility() const
	{
		const float A = OwnerHUD.IsValid() ? OwnerHUD->GetSlideAlpha() : 0.f;
		return (A > 0.01f) ? EVisibility::Visible : EVisibility::Collapsed;
	}

	EVisibility GetControlsVisibility() const
	{
		return (OwnerHUD.IsValid() && OwnerHUD->IsControlsVisible() && OwnerHUD->IsMenuOpen())
			? EVisibility::Visible
			: EVisibility::Collapsed;
	}

	EVisibility GetEnterPromptVisibility() const
	{
		const float A = OwnerHUD.IsValid() ? OwnerHUD->GetEnterPromptAlpha() : 0.f;
		const bool bShow = A > 0.02f && OwnerHUD.IsValid() && !OwnerHUD->IsInVehicle() && !OwnerHUD->IsMenuOpen();
		return bShow ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
	}

	FSlateColor GetEnterPromptBgColor() const
	{
		const float A = OwnerHUD.IsValid() ? OwnerHUD->GetEnterPromptAlpha() : 0.f;
		return FSlateColor(FLinearColor(0.045f, 0.055f, 0.085f, 0.84f * A));
	}

	FSlateColor GetEnterBadgeColor() const
	{
		const float A = OwnerHUD.IsValid() ? OwnerHUD->GetEnterPromptAlpha() : 0.f;
		return FSlateColor(FLinearColor(0.88f, 0.14f, 0.16f, 0.96f * A));
	}

	FSlateColor GetEnterTextColor() const
	{
		const float A = OwnerHUD.IsValid() ? OwnerHUD->GetEnterPromptAlpha() : 0.f;
		return FSlateColor(FLinearColor(0.97f, 0.98f, 1.0f, A));
	}

	TOptional<FSlateRenderTransform> GetSlideTransform() const
	{
		const float A = OwnerHUD.IsValid() ? OwnerHUD->GetSlideAlpha() : 0.f;
		const float Ease = 1.f - FMath::Pow(1.f - A, 3.f);
		return FSlateRenderTransform(FVector2D(FMath::Lerp(-400.f, 0.f, Ease), 0.f));
	}

	FText GetSpeedText() const { return OwnerHUD.IsValid() ? OwnerHUD->GetSpeedText() : FText::GetEmpty(); }
	FText GetGearText() const { return OwnerHUD.IsValid() ? OwnerHUD->GetGearText() : FText::GetEmpty(); }
	FText GetPromptText() const { return OwnerHUD.IsValid() ? OwnerHUD->GetPromptText() : FText::GetEmpty(); }
	FText GetRegionText() const { return OwnerHUD.IsValid() ? OwnerHUD->GetRegionText() : FText::GetEmpty(); }
	FText GetFpsText() const { return OwnerHUD.IsValid() ? OwnerHUD->GetFpsText() : FText::GetEmpty(); }

	FSlateColor GetFpsColor() const
	{
		const FText Text = GetFpsText();
		const int32 Fps = FCString::Atoi(*Text.ToString());
		if (Fps >= 55) return FSlateColor(FLinearColor(0.45f, 0.92f, 0.55f, 1.f));
		if (Fps >= 35) return FSlateColor(FLinearColor(0.95f, 0.85f, 0.35f, 1.f));
		return FSlateColor(FLinearColor(0.95f, 0.35f, 0.32f, 1.f));
	}

	EVisibility GetNavigationVisibility() const
	{
		return OwnerHUD.IsValid() && OwnerHUD->GetNavigationData() && !OwnerHUD->IsMenuOpen()
			? EVisibility::HitTestInvisible : EVisibility::Collapsed;
	}

	EVisibility GetLegacyMinimapVisibility() const
	{
		const bool bPaused = OwnerHUD.IsValid() && OwnerHUD->IsMenuOpen();
		return bPaused || (OwnerHUD.IsValid() && OwnerHUD->GetNavigationData()) ? EVisibility::Collapsed : EVisibility::HitTestInvisible;
	}

	TOptional<FSlateRenderTransform> GetNorthBadgeTransform() const
	{
		const FVector2D Off = OwnerHUD.IsValid() ? OwnerHUD->GetNorthBadgeOffset() : FVector2D(0.f, -72.f);
		return FSlateRenderTransform(Off);
	}

	/** Rotates the baked 2D map so the camera heading points up, and drops the player to the lower third. */
	TOptional<FSlateRenderTransform> GetMapTransform() const
	{
		const float YawDeg = OwnerHUD.IsValid() ? OwnerHUD->GetMinimapYawDegrees() : 0.f;
		return FSlateRenderTransform(
			FQuat2D(FMath::DegreesToRadians(-YawDeg)),
			FVector2D(0.0, VVMinimapMarkerDropPx));
	}

	EVisibility GetCarBlipVisibility() const
	{
		return (OwnerHUD.IsValid() && OwnerHUD->ShouldShowCarBlip())
			? EVisibility::HitTestInvisible
			: EVisibility::Collapsed;
	}

	TOptional<FSlateRenderTransform> GetCarBlipTransform() const
	{
		const FVector2D Px = OwnerHUD.IsValid() ? OwnerHUD->GetCarBlipPixels() : FVector2D::ZeroVector;
		return FSlateRenderTransform(FVector2D(Px.X, Px.Y + VVMinimapMarkerDropPx));
	}

	FReply OnResumeClicked()
	{
		if (OwnerHUD.IsValid()) { OwnerHUD->CloseMenu(); }
		return FReply::Handled();
	}
	FReply OnResetRoadClicked()
	{
		if (OwnerHUD.IsValid()) { OwnerHUD->RespawnOnRoad(); }
		return FReply::Handled();
	}
	FReply OnControlsClicked()
	{
		if (OwnerHUD.IsValid()) { OwnerHUD->ToggleControlsPanel(); }
		return FReply::Handled();
	}
	FReply OnQuitClicked()
	{
		if (OwnerHUD.IsValid()) { OwnerHUD->QuitGame(); }
		return FReply::Handled();
	}

	TWeakObjectPtr<AVVHUD> OwnerHUD;
	TSharedPtr<FSlateBrush> MinimapBrush;
};

AVVHUD::AVVHUD()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	bMenuOpen = false;
	bShowControls = false;
	bEscWasDown = false;
	SlideAlpha = 0.f;
	EnterPromptAlpha = 0.f;
	LastToggleRealTime = -10.f;
	NorthBadgeOffset = FVector2D(0.f, -73.f);
	CarBlipPixels = FVector2D::ZeroVector;
	bShowCarBlip = false;
	SmoothedFps = 0.f;
	for (int32 i = 0; i < 5; ++i)
	{
		PresetKeyWasDown[i] = false;
	}
	bSweepKeyWasDown = false;
}

FString AVVHUD::GetPresetLabel() const
{
	return FString(VVPerf::GetPresetName(VVPerf::GetCurrentPreset()));
}

void AVVHUD::BeginPlay()
{
	Super::BeginPlay();

	if (AVVNevadaWorld::FindActive(GetWorld()))
	{
		NavigationData = FVVNavigationData::Load();
	}
	if (!NavigationData) SetupMinimap();

	if (GEngine && GEngine->GameViewport)
	{
		OverlayWidget = SNew(SVVPauseOverlay).OwnerHUD(this);
		GEngine->GameViewport->AddViewportWidgetContent(OverlayWidget.ToSharedRef(), 50);
	}
}

void AVVHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (OverlayWidget.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(OverlayWidget.ToSharedRef());
	}
	CloseNavigationMap();
	OverlayWidget.Reset();
	Super::EndPlay(EndPlayReason);
}

void AVVHUD::SetupMinimap()
{
	MinimapTexture = UTexture2D::CreateTransient(VVMinimapTexSize, VVMinimapTexSize, PF_B8G8R8A8);
	if (!MinimapTexture)
	{
		UE_LOG(LogTemp, Warning, TEXT("VV Minimap: failed to create the 2D map texture"));
		return;
	}
	MinimapTexture->SRGB = true;
	MinimapTexture->Filter = TF_Bilinear;
	MinimapTexture->AddressX = TA_Clamp;
	MinimapTexture->AddressY = TA_Clamp;
	MinimapTexture->NeverStream = true;
	MinimapTexture->UpdateResource();

	MinimapPixels.SetNumZeroed(VVMinimapTexSize * VVMinimapTexSize * 4);
	MinimapBuildRow = VVMinimapTexSize;
	bMinimapBuildActive = false;
	bMinimapHasContent = false;
}

void AVVHUD::BeginMinimapBuild(const FVector2D& CenterXY)
{
	MinimapCenter = CenterXY;
	MinimapBuildRow = 0;
	bMinimapBuildActive = true;

	// Neutral "unknown" fill until the rows below overwrite it.
	for (int32 i = 0; i < MinimapPixels.Num(); i += 4)
	{
		MinimapPixels[i + 0] = 18;
		MinimapPixels[i + 1] = 22;
		MinimapPixels[i + 2] = 30;
		MinimapPixels[i + 3] = 255;
	}
}

void AVVHUD::WriteMinimapRows(int32 RowCount)
{
	if (!bMinimapBuildActive || MinimapPixels.Num() != VVMinimapTexSize * VVMinimapTexSize * 4)
	{
		return;
	}

	const float Half = VVMinimapSpanCm * 0.5f;
	const float Step = VVMinimapSpanCm / static_cast<float>(VVMinimapTexSize);
	const int32 EndRow = FMath::Min(VVMinimapTexSize, MinimapBuildRow + FMath::Max(1, RowCount));
	const AVVNevadaWorld* Region = AVVNevadaWorld::FindActive(GetWorld());

	for (int32 Row = MinimapBuildRow; Row < EndRow; ++Row)
	{
		// Row 0 is the north edge, so +X (north) grows upwards on screen.
		const float X = MinimapCenter.X + Half - (Row + 0.5f) * Step;
		uint8* Dst = MinimapPixels.GetData() + static_cast<int64>(Row) * VVMinimapTexSize * 4;
		for (int32 Col = 0; Col < VVMinimapTexSize; ++Col)
		{
			const float Y = MinimapCenter.Y - Half + (Col + 0.5f) * Step;
			const FColor C = Region ? VVWorldSurface::MapColor(*Region, X, Y) : VVMinimapColor(X, Y);
			Dst[0] = C.B;
			Dst[1] = C.G;
			Dst[2] = C.R;
			Dst[3] = 255;
			Dst += 4;
		}
	}

	MinimapBuildRow = EndRow;
	if (MinimapBuildRow >= VVMinimapTexSize)
	{
		bMinimapBuildActive = false;
		UploadMinimap();
	}
}

void AVVHUD::UploadMinimap()
{
	if (!MinimapTexture)
	{
		return;
	}

	const uint32 Bytes = static_cast<uint32>(VVMinimapTexSize) * VVMinimapTexSize * 4;

	// UpdateTextureRegions consumes the source buffer on the render thread, so hand it a
	// heap copy and let the cleanup callback free it.
	uint8* Copy = new uint8[Bytes];
	FMemory::Memcpy(Copy, MinimapPixels.GetData(), Bytes);
	FUpdateTextureRegion2D* Region = new FUpdateTextureRegion2D(0, 0, 0, 0, VVMinimapTexSize, VVMinimapTexSize);

	MinimapTexture->UpdateTextureRegions(
		0, 1, Region, VVMinimapTexSize * 4, 4, Copy,
		[](uint8* SrcData, const FUpdateTextureRegion2D* Regions)
		{
			delete[] SrcData;
			delete Regions;
		});

	bMinimapHasContent = true;
}

void AVVHUD::UpdateMinimap()
{
	UWorld* World = GetWorld();
	APlayerController* PC = GetOwningPlayerController();
	APawn* P = PC ? PC->GetPawn() : nullptr;
	if (!World || !PC || !P)
	{
		return;
	}

	FVector CamLoc;
	FRotator CamRot;
	PC->GetPlayerViewPoint(CamLoc, CamRot);
	MinimapYawDegrees = CamRot.Yaw;

	const FVector PPos = P->GetActorLocation();
	const FVector2D PXY(PPos.X, PPos.Y);

	// Start (or re-centre) the bake when the player has left the baked area.
	if (!bMinimapBuildActive)
	{
		const bool bNeedsFirstBuild = !bMinimapHasContent;
		const bool bMovedAway = FVector2D::Distance(PXY, MinimapCenter) > VVMinimapRecenterCm;
		if (bNeedsFirstBuild || bMovedAway)
		{
			BeginMinimapBuild(PXY);
		}
	}
	if (bMinimapBuildActive)
	{
		WriteMinimapRows(VVMinimapRowsPerTick);
	}

	// True North (+X) badge gliding around the rectangular map perimeter.
	const float NorthAngleRad = FMath::DegreesToRadians(-CamRot.Yaw);
	const float Nx = FMath::Sin(NorthAngleRad);
	const float Ny = -FMath::Cos(NorthAngleRad);
	const float ScalePerimeter = 1.f / FMath::Max(
		FMath::Abs(Nx) / (VVMinimapBoxWidth * 0.5f),
		FMath::Abs(Ny) / (VVMinimapBoxHeight * 0.5f));
	NorthBadgeOffset = FVector2D(Nx * ScalePerimeter, Ny * ScalePerimeter);

	// Car blip in map pixels, already rotated with the map.
	bShowCarBlip = false;
	CarBlipPixels = FVector2D::ZeroVector;
	if (!IsInVehicle())
	{
		for (TActorIterator<AVVTundraPawn> It(World); It; ++It)
		{
			const AVVTundraPawn* Car = *It;
			if (!Car)
			{
				continue;
			}
			const FVector Delta = Car->GetActorLocation() - PPos;
			const float YawRad = FMath::DegreesToRadians(CamRot.Yaw);
			const float Cy = FMath::Cos(YawRad);
			const float Sy = FMath::Sin(YawRad);
			// World (north = +X, east = +Y) -> map screen space (right = +Y, down = -X),
			// then un-rotate by the camera yaw so the map heading points up.
			const float Sx = Delta.Y;
			const float Spy = -Delta.X;
			const float Rx = Sx * Cy + Spy * Sy;
			const float Ry = -Sx * Sy + Spy * Cy;
			const float PxPerCm = VVMinimapImageSize / VVMinimapSpanCm;
			const float ClampX = VVMinimapBoxWidth * 0.5f - 10.f;
			// The map image is shifted down by VVMinimapMarkerDropPx, so clamp in that frame.
			const float ClampTop = (VVMinimapBoxHeight * 0.5f - 10.f) - VVMinimapMarkerDropPx;
			const float ClampBottom = -(VVMinimapBoxHeight * 0.5f - 10.f) - VVMinimapMarkerDropPx;
			CarBlipPixels = FVector2D(
				FMath::Clamp(Rx * PxPerCm, -ClampX, ClampX),
				FMath::Clamp(Ry * PxPerCm, ClampBottom, ClampTop));
			bShowCarBlip = true;
			break;
		}
	}
}

void AVVHUD::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const APlayerController* PC = GetOwningPlayerController();
	const bool bEscDown = PC && PC->IsInputKeyDown(EKeys::Escape);
	if (bEscDown && !bEscWasDown && !IsNavigationMapOpen())
	{
		ToggleMenu();
	}
	bEscWasDown = bEscDown;
	const bool bMapDown = PC && PC->IsInputKeyDown(EKeys::M);
	if (bMapDown && !bMapWasDown && !bMenuOpen && !IsNavigationMapOpen() && NavigationData)
	{
		OpenNavigationMap();
	}
	bMapWasDown = bMapDown;

	const float RealDt = FMath::Clamp(static_cast<float>(FApp::GetDeltaTime()), 0.001f, 0.05f);
	const float Target = bMenuOpen ? 1.f : 0.f;
	SlideAlpha = FMath::FInterpTo(SlideAlpha, Target, RealDt, 13.f);

	const float EnterTarget = (!bMenuOpen && !IsInVehicle() && CanEnterVehicleNow()) ? 1.f : 0.f;
	EnterPromptAlpha = FMath::FInterpTo(EnterPromptAlpha, EnterTarget, RealDt, 10.f);

	const float InstantFps = 1.f / FMath::Max(DeltaSeconds, 0.0001f);
	SmoothedFps = (SmoothedFps <= 0.f) ? InstantFps : FMath::Lerp(SmoothedFps, InstantFps, 0.08f);

	// 1..5 = quality presets, G = run the isolation sweep.
	if (PC && !bMenuOpen)
	{
		static const FKey PresetKeys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five };
		for (int32 i = 0; i < UE_ARRAY_COUNT(PresetKeys); ++i)
		{
			const bool bDown = PC->IsInputKeyDown(PresetKeys[i]);
			if (bDown && !PresetKeyWasDown[i])
			{
				VVPerf::ApplyPreset(static_cast<VVPerf::EPreset>(i));
			}
			PresetKeyWasDown[i] = bDown;
		}

		const bool bSweepDown = PC->IsInputKeyDown(EKeys::G);
		if (bSweepDown && !bSweepKeyWasDown)
		{
			VVPerf::StartSweep(GetWorld());
		}
		bSweepKeyWasDown = bSweepDown;

		VVPerf::TickSweep(GetWorld(), DeltaSeconds);
	}

	if (!bMenuOpen && !NavigationData)
	{
		UpdateMinimap();
	}
}

FText AVVHUD::GetFpsText() const
{
	const int32 Fps = FMath::RoundToInt(SmoothedFps);
	const TCHAR* PresetName = VVPerf::GetPresetName(VVPerf::GetCurrentPreset());
	if (VVPerf::IsSweepActive())
	{
		return FText::FromString(FString::Printf(TEXT("%d FPS  ЗАМЕР..."), Fps));
	}
	return FText::FromString(FString::Printf(TEXT("%d FPS  %s  [1-5]"), Fps, PresetName));
}

void AVVHUD::ToggleMenu()
{
	const float RealNow = GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.f;
	if (RealNow - LastToggleRealTime < 0.18f)
	{
		return;
	}
	LastToggleRealTime = RealNow;

	bMenuOpen = !bMenuOpen;
	if (!bMenuOpen)
	{
		bShowControls = false;
	}
	ApplyMenuInputState(bMenuOpen);
}

void AVVHUD::CloseMenu()
{
	bMenuOpen = false;
	bShowControls = false;
	ApplyMenuInputState(false);
}

void AVVHUD::ToggleControlsPanel()
{
	bShowControls = !bShowControls;
}

void AVVHUD::RespawnOnRoad()
{
	CloseMenu();
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	for (TActorIterator<AVVTundraPawn> It(World); It; ++It)
	{
		if (AVVTundraPawn* Truck = *It)
		{
			Truck->ResetToRoad();
			if (!Truck->IsOccupied())
			{
				if (APlayerController* PC = GetOwningPlayerController())
				{
					if (APawn* P = PC->GetPawn())
					{
						P->SetActorLocation(Truck->GetActorLocation() + FVector(-220.f, -240.f, 100.f));
					}
				}
			}
			break;
		}
	}
}

void AVVHUD::QuitGame()
{
	if (APlayerController* PC = GetOwningPlayerController())
	{
		UKismetSystemLibrary::QuitGame(GetWorld(), PC, EQuitPreference::Quit, false);
	}
}

void AVVHUD::ApplyMenuInputState(bool bOpen)
{
	APlayerController* PC = GetOwningPlayerController();
	if (!PC)
	{
		return;
	}
	UGameplayStatics::SetGamePaused(GetWorld(), bOpen);
	if (bOpen)
	{
		PC->SetShowMouseCursor(true);
		FInputModeGameAndUI Mode;
		if (OverlayWidget.IsValid())
		{
			Mode.SetWidgetToFocus(OverlayWidget);
		}
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		PC->SetInputMode(Mode);
	}
	else
	{
		PC->SetShowMouseCursor(false);
		PC->SetInputMode(FInputModeGameOnly());
	}
}

bool AVVHUD::IsInVehicle() const
{
	const APlayerController* PC = GetOwningPlayerController();
	return PC && Cast<AVVTundraPawn>(PC->GetPawn()) != nullptr;
}

bool AVVHUD::CanEnterVehicleNow() const
{
	const APlayerController* PC = GetOwningPlayerController();
	const AVVCharacter* Char = PC ? Cast<AVVCharacter>(PC->GetPawn()) : nullptr;
	return Char && Char->HasEnterableVehicle();
}

FText AVVHUD::GetSpeedText() const
{
	const APlayerController* PC = GetOwningPlayerController();
	if (const AVVTundraPawn* Truck = PC ? Cast<AVVTundraPawn>(PC->GetPawn()) : nullptr)
	{
		return FText::FromString(FString::Printf(TEXT("%.0f KM/H"), Truck->GetSpeedKph()));
	}
	return FText::FromString(TEXT("ПЕШКОМ"));
}

FText AVVHUD::GetGearText() const
{
	const APlayerController* PC = GetOwningPlayerController();
	if (const AVVTundraPawn* Truck = PC ? Cast<AVVTundraPawn>(PC->GetPawn()) : nullptr)
	{
		const int32 G = Truck->GetCurrentGearDisplay();
		FString GearStr;
		if (G < 0)
		{
			GearStr = TEXT("[R]");
		}
		else if (G == 0)
		{
			GearStr = TEXT("[N]");
		}
		else
		{
			GearStr = FString::Printf(TEXT("[D%d]"), G);
		}
		const float Integrity = Truck->GetIntegrityPercent();
		if (Integrity < 99.5f)
		{
			GearStr += FString::Printf(TEXT("   КУЗОВ %.0f%%"), Integrity);
		}
		return FText::FromString(GearStr);
	}
	return FText::GetEmpty();
}

FText AVVHUD::GetRegionText() const
{
	const APlayerController* PC = GetOwningPlayerController();
	const APawn* P = PC ? PC->GetPawn() : nullptr;
	if (!P)
	{
		return FText::FromString(TEXT("SOUTH FLORIDA"));
	}
	const FVector Loc = P->GetActorLocation();
	const VVFloridaGeo::FBiomeSample Bio = VVWorldSurface::Biome(GetWorld(), Loc.X, Loc.Y);
	return FText::FromString(Bio.RegionName);
}

FText AVVHUD::GetPromptText() const
{
	const APlayerController* PC = GetOwningPlayerController();
	if (const AVVTundraPawn* Truck = PC ? Cast<AVVTundraPawn>(PC->GetPawn()) : nullptr)
	{
		return FText::FromString(FString::Printf(
			TEXT("W/S газ  W+S бернаут  Space дрифт  V (%s)  T шторм  R ремонт  H сигнал  E выйти"),
			*Truck->GetCameraModeLabel()));
	}
	return FText::FromString(TEXT("WASD ходьба  Shift бег  N день/ночь  ПКМ обзор  E сесть в спорткар  Esc меню  1-5 качество  G замер"));
}
