// Developed by Neko Creative Technologies

#include "CommonActivatableWidget.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Modules/ModuleManager.h"
#include "WpFloatingInput.h"

namespace
{
    ULocalPlayer* ResolvePlayer(UGameInstance& GameInstance, const FKeyEvent& Event)
    {
        if (const FInputDeviceId Device = Event.GetInputDeviceId(); Device.IsValid())
        {
            return GameInstance.FindLocalPlayerFromDeviceId(Device);
        }

        // Keyboard events may carry a Slate user index without a device ID.
        for (ULocalPlayer* Player : GameInstance.GetLocalPlayers())
        {
            if (const auto User = Player->GetSlateUser(); User && User->GetUserIndex() == Event.GetUserIndex())
            {
                return Player;
            }
        }
        return nullptr;
    }

    bool RouteFloatingKey(UGameInstance& GameInstance, const SWidget& Border, const FKeyEvent& Event, EInputEvent Type)
    {
        ULocalPlayer* Player = ResolvePlayer(GameInstance, Event);
        UCommonUIActionRouterBase* Router = Player ? Player->GetSubsystem<UCommonUIActionRouterBase>() : nullptr;
        const UCommonActivatableWidget* Active = Router ? Router->GetLeafmostActivatableWidget() : nullptr;
        const TSharedPtr<SWidget> ActiveWidget = Active ? Active->GetCachedWidget() : nullptr;
        if (!ActiveWidget)
        {
            return false;
        }

        // The player-level router must not execute a different window's active menu.
        FSlateApplication& Slate = FSlateApplication::Get();
        const auto Window = Slate.FindWidgetWindow(Border.AsShared());
        return Window && Slate.FindWidgetWindow(ActiveWidget.ToSharedRef()) == Window &&
            Router->ProcessInput(Event.GetKey(), Type) == ERouteUIInputResult::Handled;
    }
}

class FWindowingCommonUIModule final : public IModuleInterface
{
    void StartupModule() override
    {
        WpFloatingInput::OnUnhandledKey().BindStatic(&RouteFloatingKey);
    }

    void ShutdownModule() override
    {
        WpFloatingInput::OnUnhandledKey().Unbind();
    }
};

IMPLEMENT_MODULE(FWindowingCommonUIModule, WindowingCommonUI)
