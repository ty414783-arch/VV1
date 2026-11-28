#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "VVHUD.generated.h"

class SVVPauseOverlay;
class UTexture2D;
class SVVNavigationMap;
struct FVVNavigationData;

/**
 * In-game VV HUD: bottom-left 2D topographic minimap, speed/gear/region telemetry pill,
 * contextual prompts, and animated Esc Pause Menu.
 *
 * The minimap used to be a USceneCaptureComponent2D, i.e. a SECOND full render of the world
 * that re-rendered up to 10 times a second every time the camera framing changed. That is
 * exactly what made looking at the horizon hitch while looking at the sky or straight down
 * was smooth. The map is now a plain 2D image baked once from VVFloridaGeo (biomes, ocean,
 * swamp water and the whole highway network), so it costs no extra scene render at all.
 */
UCLASS()
class VV_API AVVHUD : public AHUD
{
	GENERATED_BODY()

public:
	AVVHUD();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void Tick(float DeltaSeconds) override;

	void ToggleMenu();
	void CloseMenu();
	void ToggleControlsPanel();
	void RespawnOnRoad();
	void QuitGame();

	bool IsMenuOpen() const { return bMenuOpen; }
	float GetSlideAlpha() const { return SlideAlpha; }
	bool IsControlsVisible() const { return bShowControls; }

	FText GetSpeedText() const;
	FText GetGearText() const;
	FText GetPromptText() const;
	FText GetRegionText() const;
	FText GetFpsText() const;
	bool IsInVehicle() const;
	bool CanEnterVehicleNow() const;
	float GetEnterPromptAlpha() const { return EnterPromptAlpha; }

	/** Baked 2D map texture (no render target, no scene capture). */
	UTexture2D* GetMinimapTexture() const { return MinimapTexture; }

	/** Camera yaw the map is currently rotated to. */
	float GetMinimapYawDegrees() const { return MinimapYawDegrees; }

	FVector2D GetNorthBadgeOffset() const { return NorthBadgeOffset; }
	FVector2D GetCarBlipPixels() const { return CarBlipPixels; }
	bool ShouldShowCarBlip() const { return bShowCarBlip; }

	/** Current quality preset name, shown next to the FPS counter. */
	FString GetPresetLabel() const;

	UFUNCTION(BlueprintCallable, Category = "VV|Map")
	void OpenNavigationMap();

	UFUNCTION(BlueprintCallable, Category = "VV|Map")
	void CloseNavigationMap();

	UFUNCTION(BlueprintPure, Category = "VV|Map")
	bool IsNavigationMapOpen() const { return NavigationWidget.IsValid(); }
	TSharedPtr<FVVNavigationData> GetNavigationData() const { return NavigationData; }

private:
	void ApplyMenuInputState(bool bOpen);

	TSharedPtr<FVVNavigationData> NavigationData;
	TSharedPtr<SVVNavigationMap> NavigationWidget;
	bool bMapWasDown = false;
	bool bNavigationHadWorldRenderingDisabled = false;

	void SetupMinimap();
	void UpdateMinimap();
	void BeginMinimapBuild(const FVector2D& CenterXY);
	void WriteMinimapRows(int32 RowCount);
	void UploadMinimap();

	UPROPERTY(Transient)
	TObjectPtr<UTexture2D> MinimapTexture;

	/** BGRA8 pixels for the map currently being baked. */
	TArray<uint8> MinimapPixels;

	/** World XY at the centre of the baked map texture. */
	FVector2D MinimapCenter = FVector2D::ZeroVector;

	int32 MinimapBuildRow = 0;
	bool bMinimapBuildActive = false;
	bool bMinimapHasContent = false;
	float MinimapYawDegrees = 0.f;

	TSharedPtr<SVVPauseOverlay> OverlayWidget;
	FVector2D NorthBadgeOffset;
	FVector2D CarBlipPixels;
	bool bShowCarBlip;
	float SmoothedFps;
	bool PresetKeyWasDown[5];
	bool bSweepKeyWasDown;
	bool bMenuOpen;
	bool bShowControls;
	bool bEscWasDown;
	float SlideAlpha;
	float EnterPromptAlpha;
	float LastToggleRealTime;
};
