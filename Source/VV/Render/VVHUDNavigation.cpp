#include "VVHUD.h"
#include "VVNavigationMap.h"

#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"

void AVVHUD::OpenNavigationMap()
{
	APlayerController* PC = GetOwningPlayerController();
	if (!PC || !NavigationData || NavigationWidget || bMenuOpen || !GetWorld()->GetGameViewport()) return;

	NavigationWidget = SNew(SVVNavigationMap)
		.Data(NavigationData)
		.Controller(PC)
		.bFull(true)
		.OnClose(FSimpleDelegate::CreateUObject(this, &AVVHUD::CloseNavigationMap));
	UGameViewportClient& Viewport = *GetWorld()->GetGameViewport();
	Viewport.AddViewportWidgetContent(NavigationWidget.ToSharedRef(), 80);
	bNavigationHadWorldRenderingDisabled = Viewport.bDisableWorldRendering;
	Viewport.bDisableWorldRendering = true;
	UGameplayStatics::SetGamePaused(GetWorld(), true);
	FInputModeGameAndUI InputMode;
	InputMode.SetWidgetToFocus(NavigationWidget);
	InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PC->SetInputMode(InputMode);
	PC->SetShowMouseCursor(true);
}

void AVVHUD::CloseNavigationMap()
{
	if (!NavigationWidget) return;
	if (UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
	{
		Viewport->RemoveViewportWidgetContent(NavigationWidget.ToSharedRef());
		Viewport->bDisableWorldRendering = bNavigationHadWorldRenderingDisabled;
	}
	NavigationWidget.Reset();
	ApplyMenuInputState(false);
}
