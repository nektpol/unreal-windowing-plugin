#include "CommonUIProbe.h"

#include "Blueprint/WidgetTree.h"
#include "CommonInputSubsystem.h"
#include "CommonUITypes.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Engine/DataTable.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "GenericPlatform/GenericApplicationMessageHandler.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Input/CommonUIInputTypes.h"
#include "WpWindowingSubsystem.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace
{
    struct FProbeActionRow : FCommonInputActionDataBase
    {
        FProbeActionRow()
        {
            DisplayName = INVTEXT("Compatibility probe action");
            KeyboardInputTypeInfo.SetKey(EKeys::F9);
            DefaultGamepadInputTypeInfo.SetKey(EKeys::Gamepad_FaceButton_Left);
        }
    };
}

bool UCommonUIProbeViewport::InputKey(const FInputKeyEventArgs& Args)
{
    if (Args.Event == IE_Pressed)
    {
        ++KeyCount;
    }
    return Super::InputKey(Args);
}

void UCommonUIProbeButton::InitializeNativeClassData()
{
    Super::InitializeNativeClassData();
    WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"), RF_Transient);
    auto* Label = WidgetTree->ConstructWidget<UTextBlock>();
    Label->SetText(INVTEXT("CommonUI Button"));
    WidgetTree->RootWidget = Label;
}

TSharedRef<SWidget> UCommonUIProbeWidget::RebuildWidget()
{
    auto* Column = WidgetTree->ConstructWidget<UVerticalBox>();
    First = WidgetTree->ConstructWidget<UCommonUIProbeButton>();
    Second = WidgetTree->ConstructWidget<UCommonUIProbeButton>();
    Column->AddChildToVerticalBox(First);
    Column->AddChildToVerticalBox(Second);
    WidgetTree->RootWidget = Column;
    return Super::RebuildWidget();
}

void UCommonUIProbeWidget::NativeConstruct()
{
    Super::NativeConstruct();
    First->OnClicked().AddWeakLambda(this, [this] { ++FirstClicks; });
    Second->OnClicked().AddWeakLambda(this, [this] { ++SecondClicks; });
    ActionsTable = NewObject<UDataTable>(this);
    ActionsTable->RowStruct = FCommonInputActionDataBase::StaticStruct();
    ActionsTable->AddRow(TEXT("Probe"), FProbeActionRow());
    ActionsTable->AddRow(TEXT("ProbeRelease"), FProbeActionRow());
    FDataTableRowHandle Row;
    Row.DataTable = ActionsTable;
    Row.RowName = TEXT("Probe");
    Binding = RegisterUIActionBinding(FBindUIActionArgs(Row, false,
        FSimpleDelegate::CreateWeakLambda(this, [this] { ++Actions; })));
    Row.RowName = TEXT("ProbeRelease");
    FBindUIActionArgs ReleaseArgs(Row, false,
        FSimpleDelegate::CreateWeakLambda(this, [this] { ++ReleasedActions; }));
    ReleaseArgs.KeyEvent = IE_Released;
    ReleaseBinding = RegisterUIActionBinding(ReleaseArgs);
    ActivateWidget();
}

UWidget* UCommonUIProbeWidget::NativeGetDesiredFocusTarget() const
{
    return First;
}

TOptional<FUIInputConfig> UCommonUIProbeWidget::GetDesiredInputConfig() const
{
    return FUIInputConfig(ECommonInputMode::Menu, EMouseCaptureMode::NoCapture);
}

bool UCommonUIProbeInstance::TickTests(float DeltaTime)
{
    if (Scenario != TEXT("commonui"))
    {
        return Super::TickTests(DeltaTime);
    }
    if (Pause-- > 0)
    {
        return true;
    }

    auto* Subsystem = GetSubsystem<UWpWindowingSubsystem>();
    switch (CommonUIPhase++)
    {
    case 0:
    {
        auto* Player = GetFirstLocalPlayerController();
        auto* Workspace = CreateWidget<UWindowingM51Workspace>(Player);
        Workspace->bUseDockLayout = true;
        Workspace->AddToViewport();
        FWpWindowCreateOptions Options;
        Options.Title = INVTEXT("Windowing CommonUI Probe");
        UUserWidget* Widget = nullptr;
        const auto OpenResult = Subsystem->OpenWidgetWindowWithWidget(UCommonUIProbeWidget::StaticClass(),
            Options, Player, Handle, Widget);
        Panel = Cast<UCommonUIProbeWidget>(Widget);
        const bool bReady = OpenResult.IsSuccess() && Panel && Subsystem->RegisterDockWorkspace(Workspace).IsSuccess() &&
            Subsystem->DockWindow(Handle, EWpDockSide::Top).IsSuccess();
        Expect(bReady, TEXT("open CommonActivatableWidget with owning player and dock it"));
        if (!bReady)
        {
            Expect(OpenResult.IsSuccess(), OpenResult.Message);
            Finish();
            return false;
        }
        Pause = 35;
        return true;
    }
    case 1:
        RunChecks(TEXT("docked"));
        Pause = 3;
        return true;
    case 2:
        CheckGamepadActivation(TEXT("docked"));
        Expect(Subsystem->UndockWindow(Handle).IsSuccess(), TEXT("undock the same widget"));
        Pause = 35;
        return true;
    case 3:
        Expect(Subsystem->GetWidgetFromHandle(Handle) == Panel.Get(), TEXT("floating preserves the CommonUI widget instance"));
        RunChecks(TEXT("floating"));
        Pause = 3;
        return true;
    case 4:
        CheckGamepadActivation(TEXT("floating"));
        Expect(Subsystem->DockWindow(Handle, EWpDockSide::Top).IsSuccess(), TEXT("redock the same widget"));
        Pause = 35;
        return true;
    case 5:
        RunChecks(TEXT("redocked"));
        Pause = 3;
        return true;
    case 6:
        CheckGamepadActivation(TEXT("redocked"));
        if (!Expect(Subsystem->UndockGroup(Subsystem->GetWindowPresentation(Handle).GroupId).IsSuccess(),
            TEXT("Float the whole CommonUI group.")))
        {
            Finish();
            return false;
        }
        Pause = 35;
        return true;
    case 7:
        RunChecks(TEXT("floating group"));
        Pause = 3;
        return true;
    case 8:
        CheckGamepadActivation(TEXT("floating group"));
        Finish();
        return false;
    default:
        return false;
    }
}

void UCommonUIProbeInstance::RunChecks(const TCHAR* Mode)
{
    auto& Slate = FSlateApplication::Get();
    auto* Player = GetFirstLocalPlayerController();
    auto* LocalPlayer = Player ? Player->GetLocalPlayer() : nullptr;
    auto* Viewport = Cast<UCommonUIProbeViewport>(GetGameViewportClient());
    auto* Router = LocalPlayer ? LocalPlayer->GetSubsystem<UCommonUIActionRouterBase>() : nullptr;
    auto* CommonInput = LocalPlayer ? LocalPlayer->GetSubsystem<UCommonInputSubsystem>() : nullptr;
    const auto Test = [&](bool Passed, const TCHAR* Label)
    {
        Expect(Passed, FString::Printf(TEXT("%s %s"), Mode, Label));
    };
    if (!Player || !LocalPlayer || !Viewport || !Router || !CommonInput || !Panel->First || !Panel->Second)
    {
        Test(false, TEXT("fixture prerequisites"));
        return;
    }
    Test(Panel->IsActivated() && Panel->Binding.IsValid() && Panel->ReleaseBinding.IsValid(),
        TEXT("CommonUI panel activated and press and release actions bound"));

    const auto ContentWindow = Slate.FindWidgetWindow(Panel->TakeWidget());
    const auto MainWindow = Viewport->GetWindow();
    const bool bDetached = FStringView(Mode).StartsWith(TEXT("floating"));
    const bool bPresentation = ContentWindow && MainWindow && (bDetached ? ContentWindow != MainWindow : ContentWindow == MainWindow);
    Test(bPresentation, TEXT("content is in the expected Slate window"));
    if (!bPresentation)
    {
        return;
    }

    const FPlatformUserId User = LocalPlayer->GetPlatformUserId();
    auto& Mapper = IPlatformInputDeviceMapper::Get();
    FInputDeviceId Device = Mapper.GetPrimaryInputDeviceForUser(User);
    if (!Device.IsValid())
    {
        Device = Mapper.GetDefaultInputDevice();
    }
    const auto HasFocus = [Player](UWidget* Target)
    {
        return Target->HasUserFocus(Player) || Target->HasUserFocusedDescendants(Player);
    };
    const auto SeedFocus = [&]
    {
        ContentWindow->BringToFront(true);
        Panel->First->GetRootWidget()->SetUserFocus(Player);
        return HasFocus(Panel->First);
    };
    const auto Keyboard = [&Slate](int32 Key)
    {
        Slate.OnKeyDown(Key, 0, false);
        Slate.OnKeyUp(Key, 0, false);
    };
    const auto Gamepad = [&Slate, User, Device](const FKey& Key)
    {
        Slate.OnControllerButtonPressed(Key.GetFName(), User, Device, false);
        Slate.OnControllerButtonReleased(Key.GetFName(), User, Device, false);
    };
    const auto ReportAction = [&](const TCHAR* Label, int32 PriorPresses, int32 PriorReleases, int32 PriorKeys)
    {
        const int32 Presses = Panel->Actions - PriorPresses;
        const int32 Releases = Panel->ReleasedActions - PriorReleases;
        const int32 ViewportPresses = Viewport->KeyCount - PriorKeys;
        Expect(Presses == 1 && Releases == 1 && ViewportPresses == (bDetached ? 0 : 1),
            FString::Printf(TEXT("%s %s (press callbacks=%d release callbacks=%d viewport presses=%d)"),
                Mode, Label, Presses, Releases, ViewportPresses));
    };

    CommonInput->SetCurrentInputType(ECommonInputType::MouseAndKeyboard);
    Test(SeedFocus(), TEXT("focus first CommonUI button for keyboard"));
    Keyboard(VK_DOWN);
    Test(HasFocus(Panel->Second), TEXT("keyboard Down navigates to second button"));
    const int32 FirstClicksBeforeEnter = Panel->FirstClicks;
    const int32 BeforeKeyboard = Panel->SecondClicks;
    Keyboard(VK_RETURN);
    Test(Panel->SecondClicks == BeforeKeyboard + 1 && Panel->FirstClicks == FirstClicksBeforeEnter,
        TEXT("keyboard Enter activates only the focused second button"));
    SeedFocus();
    const int32 PriorKeyboardActions = Panel->Actions;
    const int32 PriorKeyboardReleases = Panel->ReleasedActions;
    const int32 PriorKeyboardKeys = Viewport->KeyCount;
    Keyboard(VK_F9);
    ReportAction(TEXT("keyboard F9 routes CommonUI action"), PriorKeyboardActions, PriorKeyboardReleases, PriorKeyboardKeys);

    CommonInput->SetCurrentInputType(ECommonInputType::Gamepad);
    Test(SeedFocus(), TEXT("focus first CommonUI button for gamepad"));
    const int32 PriorGamepadActions = Panel->Actions;
    const int32 PriorGamepadReleases = Panel->ReleasedActions;
    const int32 PriorGamepadKeys = Viewport->KeyCount;
    Gamepad(EKeys::Gamepad_FaceButton_Left);
    ReportAction(TEXT("gamepad left face button routes CommonUI action"), PriorGamepadActions, PriorGamepadReleases, PriorGamepadKeys);

    Gamepad(EKeys::Gamepad_DPad_Down);
    Test(HasFocus(Panel->Second), TEXT("gamepad D-pad Down navigates to second button"));
    BeforeGamepadActivation = Panel->SecondClicks;
}

void UCommonUIProbeInstance::CheckGamepadActivation(const TCHAR* Mode)
{
    auto* Player = GetFirstLocalPlayerController();
    if (!Player || !Player->GetLocalPlayer() || !Panel || !Panel->Second)
    {
        return;
    }
    const FPlatformUserId User = Player->GetLocalPlayer()->GetPlatformUserId();
    auto& Mapper = IPlatformInputDeviceMapper::Get();
    FInputDeviceId Device = Mapper.GetPrimaryInputDeviceForUser(User);
    if (!Device.IsValid())
    {
        Device = Mapper.GetDefaultInputDevice();
    }
    auto& Slate = FSlateApplication::Get();
    Slate.OnControllerButtonPressed(EKeys::Gamepad_FaceButton_Bottom.GetFName(), User, Device, false);
    Slate.OnControllerButtonReleased(EKeys::Gamepad_FaceButton_Bottom.GetFName(), User, Device, false);
    Expect(Panel->SecondClicks == BeforeGamepadActivation + 1,
        FString::Printf(TEXT("%s gamepad bottom face button activates second button"), Mode));
}
