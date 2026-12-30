#include "WindowingM1Harness.h"
#include "Blueprint/WidgetTree.h"
#include "Components/VerticalBox.h"
#include "Components/HorizontalBox.h"
#include "Engine/GameViewportClient.h"
#include "WpDockLayoutPanel.h"

#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "GenericPlatform/GenericWindow.h"
#include "Layout/WidgetPath.h"
#include "Layout/Children.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "WpWindowingSubsystem.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, WindowingM1, "WindowingM1");

TWeakObjectPtr<UWindowingM1Widget> UWindowingM1Widget::LastBuilt;
FSimpleDelegate UWindowingM1Widget::DuringBuild;

namespace
{
    TSharedPtr<SWindow> FindWindow(const TCHAR* Title)
    {
        for (const TSharedRef<SWindow>& Window : FSlateApplication::Get().GetTopLevelWindows())
        {
            if (Window->GetTitle().ToString() == Title)
            {
                return Window;
            }
        }
        return nullptr;
    }

#if PLATFORM_WINDOWS
    HWND NativeHandle(const TSharedPtr<SWindow>& Window)
    {
        const TSharedPtr<FGenericWindow> Native = Window ? Window->GetNativeWindow() : nullptr;
        return Native ? static_cast<HWND>(Native->GetOSWindowHandle()) : nullptr;
    }

    TSharedPtr<SWidget> FindWidgetByType(const TSharedRef<SWidget>& Root, FName Type)
    {
        if (Root->GetType() == Type)
        {
            return Root;
        }
        if (FChildren* Children = Root->GetChildren())
        {
            for (int32 Index = 0; Index < Children->Num(); ++Index)
            {
                if (const auto Found = FindWidgetByType(Children->GetChildAt(Index), Type))
                {
                    return Found;
                }
            }
        }
        return nullptr;
    }

    bool DragPanelLeft(const TSharedRef<SWindow>& Source, const TSharedRef<SWindow>& Target)
    {
        const auto Title = FindWidgetByType(Source, TEXT("SWpDockDragTitle"));
        const auto Body = FindWidgetByType(Target, TEXT("SWpDockPanelDropTarget"));
        FSlateApplication& Slate = FSlateApplication::Get();
        FWidgetPath TitlePath;
        FWidgetPath BodyPath;
        if (!Title || !Body || !Slate.GeneratePathToWidgetUnchecked(Title.ToSharedRef(), TitlePath) ||
            !Slate.GeneratePathToWidgetUnchecked(Body.ToSharedRef(), BodyPath))
        {
            return false;
        }

        const FGeometry& TitleGeometry = TitlePath.Widgets.Last().Geometry;
        const FVector2D Start = TitleGeometry.GetAbsolutePositionAtCoordinates({0.25, 0.5});
        const FVector2D Move = TitleGeometry.GetAbsolutePositionAtCoordinates({0.5, 0.5});
        const FVector2D End = BodyPath.Widgets.Last().Geometry.GetAbsolutePositionAtCoordinates({0.12, 0.5});
        const auto StartHit = Slate.LocateWindowUnderMouse(Start, {Source}, false, 0);
        const auto MoveHit = Slate.LocateWindowUnderMouse(Move, {Source}, false, 0);
        const auto EndHit = Slate.LocateWindowUnderMouse(End, {Target}, false, 0);
        if (!StartHit.ContainsWidget(Title.Get()) || !MoveHit.ContainsWidget(Title.Get()) ||
            !EndHit.ContainsWidget(Body.Get()))
        {
            return false;
        }

        const TSet<FKey> LeftPressed{EKeys::LeftMouseButton};
        const FPointerEvent Down(FSlateApplication::CursorPointerIndex, Start, Start,
            LeftPressed, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
        const FPointerEvent DragStart(FSlateApplication::CursorPointerIndex, Move, Start,
            LeftPressed, EKeys::Invalid, 0.0f, FModifierKeysState());
        const FPointerEvent DragMove(FSlateApplication::CursorPointerIndex, End, Move,
            LeftPressed, EKeys::Invalid, 0.0f, FModifierKeysState());
        const FPointerEvent Up(FSlateApplication::CursorPointerIndex, End, End,
            {}, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
        Slate.RoutePointerDownEvent(StartHit, Down);
        Slate.RoutePointerMoveEvent(MoveHit, DragStart, false);
        Slate.RoutePointerMoveEvent(EndHit, DragMove, false);
        const bool bDragging = Slate.IsDragDropping();
        return Slate.RoutePointerUpEvent(EndHit, Up).IsEventHandled() && bDragging;
    }

    bool DragPanelToWorkspaceCenter(const TSharedRef<SWindow>& Window, bool bCancel)
    {
        const auto Title = FindWidgetByType(Window, TEXT("SWpDockDragTitle"));
        const auto Native = Window->GetNativeWindow();
        FSlateApplication& Slate = FSlateApplication::Get();
        FWidgetPath TitlePath;
        if (!Title || !Native || !Slate.GeneratePathToWidgetUnchecked(Title.ToSharedRef(), TitlePath))
        {
            return false;
        }

        const FGeometry& TitleGeometry = TitlePath.Widgets.Last().Geometry;
        const FVector2D Start = TitleGeometry.GetAbsolutePositionAtCoordinates({0.25, 0.5});
        const FVector2D Move = TitleGeometry.GetAbsolutePositionAtCoordinates({0.5, 0.5});
        const FVector2D Center = Window->GetTickSpaceGeometry().GetAbsolutePositionAtCoordinates({0.5, 0.75});
        if (!Slate.LocateWindowUnderMouse(Start, {Window}, false, 0).ContainsWidget(Title.Get()))
        {
            return false;
        }

        const TSet<FKey> LeftPressed{EKeys::LeftMouseButton};
        const FPointerEvent Down(FSlateApplication::CursorPointerIndex, Start, Start,
            LeftPressed, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
        const FPointerEvent DragStart(FSlateApplication::CursorPointerIndex, Move, Start,
            LeftPressed, EKeys::Invalid, 0.0f, FModifierKeysState());
        const FPointerEvent DragMove(FSlateApplication::CursorPointerIndex, Center, Move,
            LeftPressed, EKeys::Invalid, 0.0f, FModifierKeysState());
        const FPointerEvent Up(FSlateApplication::CursorPointerIndex, Center, Center,
            {}, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());

        Slate.ProcessMouseButtonDownEvent(Native, Down);
        Slate.ProcessMouseMoveEvent(DragStart);
        Slate.ProcessMouseMoveEvent(DragMove);
        const bool bDragging = Slate.IsDragDropping();
        if (bCancel)
        {
            Slate.CancelDragDrop();
        }
        Slate.ProcessMouseButtonUpEvent(Up);
        return bDragging && !Slate.IsDragDropping();
    }

    FString ClickWidget(UWindowingM1Widget& Widget, const TSharedRef<SWindow>& Window)
    {
        const TSharedPtr<SButton> Button = Widget.Button.Pin();
        if (!Button)
        {
            return TEXT("The Slate button is missing.");
        }

        FSlateApplication& Slate = FSlateApplication::Get();
        FWidgetPath Path;
        if (!Slate.GeneratePathToWidgetUnchecked(Button.ToSharedRef(), Path) ||
            Path.GetWindow() != Window)
        {
            return TEXT("Slate could not locate the button in the window.");
        }
        const FVector2D Center = Path.Widgets.Last().Geometry.GetAbsolutePositionAtCoordinates(
            FVector2D(0.5, 0.5));
        const FWidgetPath Hit = Slate.LocateWindowUnderMouse(Center, { Window }, false, 0);
        if (!Hit.ContainsWidget(Button.Get()))
        {
            return TEXT("Slate hit testing did not reach the button in window B.");
        }

        const FPointerEvent Down(FSlateApplication::CursorPointerIndex, Center, Center,
            { EKeys::LeftMouseButton }, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
        const FPointerEvent Up(FSlateApplication::CursorPointerIndex, Center, Center,
            {}, EKeys::LeftMouseButton, 0.0f, FModifierKeysState());
        const bool bDownHandled = Slate.RoutePointerDownEvent(Hit, Down).IsEventHandled();
        Slate.RoutePointerUpEvent(Hit, Up);
        return bDownHandled ? FString() : TEXT("Slate did not route the click.");
    }
#endif

    void DestroyTestSession(UGameInstance& Instance, UWorld* World)
    {
        Instance.Shutdown();
        GEngine->DestroyWorldContext(World);
        World->DestroyWorld(false);
    }
}

TSharedRef<SWidget> UWindowingM1Widget::RebuildWidget()
{
    TSharedPtr<SButton> NewButton;
    TSharedPtr<SEditableTextBox> NewInput;
    TSharedRef<SVerticalBox> Root = SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight().Padding(12)
        [
            SAssignNew(NewButton, SButton)
            .Text(FText::FromString(TEXT("Increment")))
            .ClickMethod(EButtonClickMethod::MouseDown)
            .OnClicked(FOnClicked::CreateWeakLambda(this, [this]()
            {
                ++Clicks;
                return FReply::Handled();
            }))
        ]
        + SVerticalBox::Slot().AutoHeight().Padding(12)
        [
            SAssignNew(NewInput, SEditableTextBox)
            .HintText(FText::FromString(TEXT("Native input")))
        ];
    Button = NewButton;
    Input = NewInput;
    LastBuilt = this;
    DuringBuild.ExecuteIfBound();
    return Root;
}

void UWindowingM1GameInstance::Init()
{
    Super::Init();
    if (FParse::Value(FCommandLine::Get(), TEXT("M1Report="), ReportPath))
    {
        FParse::Value(FCommandLine::Get(), TEXT("M1Scenario="), Scenario);
        TickHandle = FTSTicker::GetCoreTicker().AddTicker(
            FTickerDelegate::CreateUObject(this, &ThisClass::TickTests));
    }
}

void UWindowingM1GameInstance::Shutdown()
{
    FTSTicker::RemoveTicker(TickHandle);
    Super::Shutdown();
}

bool UWindowingM1GameInstance::Expect(bool Condition, const FString& Message)
{
    if (!Condition)
    {
        Failures.Add(Message);
        UE_LOG(LogTemp, Error, TEXT("M1: %s"), *Message);
    }
    return Condition;
}

FWpWindowHandle UWindowingM1GameInstance::Open(
    UWpWindowingSubsystem* Subsystem, const TCHAR* Title)
{
    FWpWindowCreateOptions Options;
    Options.Title = FText::FromString(Title);
    FWpWindowHandle Handle;
    const FWpWindowResult Result = Subsystem->OpenWidgetWindow(
        UWindowingM1Widget::StaticClass(), Options, nullptr, Handle);
    Expect(Result.IsSuccess() && Handle.IsValid(),
        FString::Printf(TEXT("Open %s failed (%d): %s"), Title,
            static_cast<int32>(Result.Code), *Result.Message));
    return Handle;
}

void UWindowingM1GameInstance::Close(FWpWindowHandle Handle)
{
    Expect(GetSubsystem<UWpWindowingSubsystem>()->RequestCloseWindow(Handle).IsSuccess(),
        FString::Printf(TEXT("Close failed for %s"), *Handle.Id.ToString()));
}

void UWindowingM1GameInstance::OnOpened(FWpWindowHandle Handle)
{
    Opened.Add(Handle);
    if (Scenario == TEXT("m71"))
    {
        const auto* Subsystem = GetSubsystem<UWpWindowingSubsystem>();
        const FName Key = Subsystem->GetWindowLayoutKey(Handle);
        Expect(Key.IsNone() || Subsystem->FindWindowByLayoutKey(Key).Id == Handle.Id,
            TEXT("The layout key is available during the opened event."));
    }
    if (CloseFromOpened.IsValid())
    {
        const FWpWindowHandle Target = CloseFromOpened;
        CloseFromOpened = {};
        Close(Target);
    }
}

void UWindowingM1GameInstance::OnClosed(FWpWindowClosedEvent Event)
{
    Closed.Add(Event);
    if (CloseFromClosed.IsValid())
    {
        const FWpWindowHandle Target = CloseFromClosed;
        CloseFromClosed = {};
        Close(Target);
    }
}

bool UWindowingM1GameInstance::TickTests(float)
{
    if (Scenario == TEXT("m71")) { return TickLayoutKeyTest(); }
    if (Scenario == TEXT("m72") || Scenario == TEXT("m73")) { return TickLayoutCaptureTest(); }
    if (Scenario == TEXT("m74")) { return TickLayoutRestoreTest(); }
    if (Scenario == TEXT("m74-rollback")) { return TickLayoutRestoreRollbackTest(); }
    if (Scenario == TEXT("m51")) { return TickDockingTest(); }
    if (Scenario == TEXT("m52") || Scenario == TEXT("m535")) { return TickCollapseTest(); }
    if (Scenario == TEXT("m543")) { return TickFloatingGroupTest(); }
    if (Scenario == TEXT("m544")) { return TickUndockDragTest(); }
    if (Phase == EPhase::Start)
    {
        Deadline = FPlatformTime::Seconds() + 60.0;
        if (Scenario == TEXT("registration-rollback"))
        {
            CheckRegistrationRollback();
        }
        else
        {
            OpenInitialWindows();
        }
    }
    else if (FPlatformTime::Seconds() > Deadline)
    {
        Expect(false, FString::Printf(TEXT("Timed out in phase %d, cycle %d."),
            static_cast<int32>(Phase), Cycles));
    }
    else
    {
        switch (Phase)
        {
        case EPhase::Input:
        case EPhase::InputAfterClose: CheckInputAndRequestCloses(); break;
        case EPhase::InitialCloses: CheckInitialCloses(); break;
        case EPhase::Isolation: CheckSessionIsolation(); break;
        case EPhase::Rollback: CheckRollback(); break;
        case EPhase::RegistrationRollback:
        {
            CollectGarbage(RF_NoFlags);
            Expect(!PreviousWidget.IsValid(), TEXT("The registration rollback widget should be collectible."));
            FWpWindowCreateOptions Options;
            Options.Title = INVTEXT("M1 registration rollback retry");
            Options.LayoutKey = FName(TEXT("Test.RegistrationRollback"));
            FWpWindowHandle Retry;
            Expect(GetSubsystem<UWpWindowingSubsystem>()->OpenWidgetWindow(
                UWindowingM1Widget::StaticClass(), Options, nullptr, Retry).Code ==
                EWpWindowResultCode::NativeCreationFailed && !Retry.IsValid(),
                TEXT("Failed native creation releases the layout key after cleanup."));
            Finish();
            return false;
        }
        case EPhase::Stress: RunStressCycle(); break;
        default: break;
        }
    }

    if (!Failures.IsEmpty() || Scenario == TEXT("shutdown") ||
        (Cycles == 100 && !PreviousCycle.IsValid()))
    {
        Finish();
        return false;
    }
    return true;
}

bool UWindowingM1GameInstance::TickLayoutKeyTest()
{
    UWpWindowingSubsystem* Subsystem = GetSubsystem<UWpWindowingSubsystem>();
    const FName Key(TEXT("Test.Inventory"));
    FWpWindowCreateOptions Options;
    Options.Title = INVTEXT("M71 panel");
    Options.LayoutKey = Key;
    const auto OpenPanel = [&Options](UWpWindowingSubsystem* Target, FWpWindowHandle& OutHandle)
    {
        return Target->OpenWidgetWindow(UWindowingM1Widget::StaticClass(), Options, nullptr, OutHandle);
    };

    if (Phase == EPhase::Start)
    {
        Deadline = FPlatformTime::Seconds() + 20.0;
        Subsystem->OnWindowOpened.AddDynamic(this, &ThisClass::OnOpened);
        Subsystem->OnWindowClosed.AddDynamic(this, &ThisClass::OnClosed);
        UWindowingM51Workspace* Workspace = CreateWidget<UWindowingM51Workspace>(this);
        Workspace->AddToViewport();
        Expect(Subsystem->RegisterDockWorkspace(Workspace).IsSuccess(), TEXT("Register workspace"));

        bool bInBuildCallback = false;
        bool bCheckedReservation = false;
        UWindowingM1Widget::DuringBuild.BindLambda([&]
        {
            if (bInBuildCallback)
            {
                return;
            }
            TGuardValue<bool> Guard(bInBuildCallback, true);
            FWpWindowHandle Duplicate;
            bCheckedReservation = true;
            Expect(!Subsystem->FindWindowByLayoutKey(Key).IsValid(),
                TEXT("The key does not publish a partially constructed panel."));
            Expect(OpenPanel(Subsystem, Duplicate).Code == EWpWindowResultCode::DuplicateLayoutKey &&
                !Duplicate.IsValid(), TEXT("The key is reserved during widget construction."));
        });
        const FWpWindowResult OpenedPanel = OpenPanel(Subsystem, A);
        UWindowingM1Widget::DuringBuild.Unbind();
        Expect(OpenedPanel.IsSuccess() && A.IsValid() && bCheckedReservation, TEXT("Open the keyed panel."));

        FWpWindowHandle Duplicate = A;
        Expect(OpenPanel(Subsystem, Duplicate).Code == EWpWindowResultCode::DuplicateLayoutKey &&
            !Duplicate.IsValid(), TEXT("A duplicate key fails with an invalid output handle."));
        Expect(Subsystem->FindWindowByLayoutKey(FName(TEXT("test.inventory"))).Id == A.Id &&
            Subsystem->GetWindowLayoutKey(A) == Key, TEXT("Look up the published panel in both directions."));
        Expect(!Subsystem->FindWindowByLayoutKey(NAME_None).IsValid() &&
            Subsystem->GetWindowLayoutKey({}).IsNone(), TEXT("Empty lookup inputs return empty results."));

        FWpWindowCreateOptions UnkeyedOptions;
        UnkeyedOptions.Title = INVTEXT("M71 unkeyed");
        FWpWindowHandle FirstUnkeyed;
        FWpWindowHandle SecondUnkeyed;
        Expect(Subsystem->OpenWidgetWindow(UWindowingM1Widget::StaticClass(), UnkeyedOptions,
            nullptr, FirstUnkeyed).IsSuccess() &&
            Subsystem->OpenWidgetWindow(UWindowingM1Widget::StaticClass(), UnkeyedOptions,
                nullptr, SecondUnkeyed).IsSuccess() &&
            FirstUnkeyed.IsValid() && SecondUnkeyed.IsValid() && FirstUnkeyed.Id != SecondUnkeyed.Id &&
            Subsystem->GetWindowLayoutKey(FirstUnkeyed).IsNone() &&
            !Subsystem->FindWindowByLayoutKey(NAME_None).IsValid(),
            TEXT("Multiple panels with the default empty key remain supported."));
        if (FirstUnkeyed.IsValid())
        {
            Close(FirstUnkeyed);
        }
        if (SecondUnkeyed.IsValid())
        {
            Close(SecondUnkeyed);
        }

        UUserWidget* Original = Subsystem->GetWidgetFromHandle(A);
        Expect(Original && Subsystem->DockWindow(A, EWpDockSide::Top).IsSuccess() &&
            Subsystem->FindWindowByLayoutKey(Key).Id == A.Id, TEXT("The key survives docking."));
        Expect(Subsystem->UndockWindow(A).IsSuccess() && Subsystem->SetWindowTitle(A, INVTEXT("Renamed")).IsSuccess() &&
            Subsystem->FindWindowByLayoutKey(Key).Id == A.Id &&
            Subsystem->GetWidgetFromHandle(A) == Original, TEXT("Undocking and renaming preserve panel identity."));

        TStrongObjectPtr<UGameInstance> Other(NewObject<UGameInstance>(GEngine));
        Other->InitializeStandalone();
        auto* Secondary = Other->GetSubsystem<UWpWindowingSubsystem>();
        FWpWindowHandle OtherHandle;
        Expect(Secondary && OpenPanel(Secondary, OtherHandle).IsSuccess() && OtherHandle.IsValid() &&
            Secondary->FindWindowByLayoutKey(Key).Id == OtherHandle.Id &&
            Secondary->GetWindowLayoutKey(A).IsNone() &&
            Subsystem->FindWindowByLayoutKey(Key).Id == A.Id,
            TEXT("Each GameInstance can use the same key independently."));
        DestroyTestSession(*Other, Other->GetWorld());

        Close(A);
        Expect(!Subsystem->FindWindowByLayoutKey(Key).IsValid() &&
            Subsystem->GetWindowLayoutKey(A).IsNone(), TEXT("Closing panels disappear from both lookups."));
        FWpWindowHandle WhileClosing = A;
        Expect(OpenPanel(Subsystem, WhileClosing).Code == EWpWindowResultCode::DuplicateLayoutKey &&
            !WhileClosing.IsValid(), TEXT("The key remains reserved until close cleanup finishes."));
        Phase = EPhase::InitialCloses;
    }
    else if (Phase == EPhase::InitialCloses && Subsystem->GetWindowState(A) == EWpWindowState::Invalid)
    {
        Expect(OpenPanel(Subsystem, B).IsSuccess() && B.IsValid() && B.Id != A.Id &&
            Subsystem->FindWindowByLayoutKey(Key).Id == B.Id,
            TEXT("The same stable key resolves to a fresh handle after reopening."));
        Expect(Subsystem->GetWindowLayoutKey(A).IsNone(), TEXT("The old handle stays invalid after reopening."));
        if (B.IsValid())
        {
            Close(B);
        }
        Phase = EPhase::InputAfterClose;
    }
    else if (Phase == EPhase::InputAfterClose && Subsystem->GetWindowState(B) == EWpWindowState::Invalid)
    {
        Expect(!Subsystem->FindWindowByLayoutKey(Key).IsValid() && Opened.Num() == 4 && Closed.Num() == 4,
            TEXT("Every panel closes once and releases its layout key."));
        Finish();
        return false;
    }
    else if (FPlatformTime::Seconds() > Deadline)
    {
        Expect(false, TEXT("Timed out waiting for the original panel to close."));
    }

    if (!Failures.IsEmpty())
    {
        Finish();
        return false;
    }
    return true;
}

bool UWindowingM1GameInstance::TickLayoutCaptureTest()
{
    auto* Subsystem = GetSubsystem<UWpWindowingSubsystem>();
    auto* Workspace = CreateWidget<UWindowingM51Workspace>(this);
    Workspace->bUseDockLayout = true;
    Workspace->AddToViewport();
    auto* Layout = Cast<UWpDockLayoutPanel>(Workspace->GetRootWidget());
    if (!Expect(Layout && Subsystem->RegisterDockWorkspace(Workspace).IsSuccess(),
        TEXT("Register the bounded workspace.")))
    {
        Finish();
        return false;
    }
    Layout->SetTopOwnsRightCorner(true);
    Subsystem->OnWindowOpened.AddDynamic(this, &ThisClass::OnOpened);
    Subsystem->OnWindowClosed.AddDynamic(this, &ThisClass::OnClosed);
    const auto OpenKeyed = [&](const TCHAR* Title, FName Key)
    {
        FWpWindowCreateOptions Options;
        Options.Title = FText::FromString(Title);
        Options.LayoutKey = Key;
        FWpWindowHandle Handle;
        Expect(Subsystem->OpenWidgetWindow(UWindowingM1Widget::StaticClass(), Options, nullptr, Handle).IsSuccess(),
            FString::Printf(TEXT("Open %s."), Title));
        return Handle;
    };
    const FName KeyA(TEXT("Test.A"));
    const FName KeyB(TEXT("Test.B"));
    const FName KeyFloating(TEXT("Test.Floating"));
    A = OpenKeyed(TEXT("M72 A"), KeyA);
    B = OpenKeyed(TEXT("M72 B"), KeyB);
    C = OpenKeyed(TEXT("M72 Floating"), KeyFloating);
    const auto Unkeyed = OpenKeyed(TEXT("M72 Unkeyed"), NAME_None);
    const UUserWidget* Original = Subsystem->GetWidgetFromHandle(A);
    Expect(Subsystem->DockWindow(A, EWpDockSide::Top).IsSuccess() &&
        Subsystem->DockWindow(B, EWpDockSide::Top).IsSuccess() &&
        Subsystem->DockWindow(Unkeyed, EWpDockSide::Top).IsSuccess() &&
        Subsystem->NestAdjacentDockPanels(A, B).IsSuccess() &&
        Subsystem->SetWindowCollapsed(B, true).IsSuccess(), TEXT("Build a nested Top docker."));

    FWpWorkspaceLayoutSnapshot Docked;
    const auto Result = Subsystem->CaptureWorkspaceLayout(Docked);
    Expect(Result.IsSuccess(), Result.Message);
    Expect(Docked.bHasDockLayoutPanel && Docked.bTopOwnsRightCorner &&
        Docked.PreferredSideWidths == Layout->PreferredSideWidths &&
        Docked.PreferredRowHeights == Layout->PreferredRowHeights, TEXT("Capture layout preferences and corner ownership."));
    if (Expect(Docked.Groups.Num() == 1 && Docked.FloatingPanels.Num() == 1,
        TEXT("Capture one group and one individual floating panel.")))
    {
        const auto& Group = Docked.Groups[0];
        const auto& Floating = Docked.FloatingPanels[0];
        Expect(Group.bHasDockSide && Group.Side == EWpDockSide::Top && !Group.bFloating &&
            Group.Title.ToString() == TEXT("Top Docker"), TEXT("Capture the dock side and title."));
        Expect(Floating.LayoutKey == KeyFloating && Floating.Placement.NormalMax.X > Floating.Placement.NormalMin.X &&
            Floating.Placement.WorkAreaMax.Y > Floating.Placement.WorkAreaMin.Y && Floating.Placement.Dpi > 0,
            TEXT("Capture normal screen bounds and monitor data without a placement key."));
        if (Expect(Group.Nodes.Num() == 4, TEXT("Exclude the unkeyed sibling from the captured tree.")))
        {
            const auto& Nodes = Group.Nodes;
            Expect(Nodes[0].ParentIndex == INDEX_NONE && Nodes[0].bHorizontal &&
                Nodes[1].ParentIndex == 0 && !Nodes[1].bHorizontal && Nodes[1].Weight == 2.0 &&
                Nodes[2].ParentIndex == 1 && Nodes[2].LayoutKey == KeyA && !Nodes[2].bCollapsed &&
                Nodes[3].ParentIndex == 1 && Nodes[3].LayoutKey == KeyB && Nodes[3].bCollapsed,
                TEXT("Capture nesting, order, split weights, and collapse state."));
        }

        const auto Native = FindWindow(TEXT("M72 Floating"));
        if (Expect(Native.IsValid(), TEXT("Find the floating window.")))
        {
            Native->Maximize();
            FWpWorkspaceLayoutSnapshot Maximized;
            Expect(Subsystem->CaptureWorkspaceLayout(Maximized).IsSuccess() &&
                Maximized.FloatingPanels.Num() == 1 &&
                Maximized.FloatingPanels[0].Placement.bMaximized &&
                Maximized.FloatingPanels[0].Placement.NormalMin == Floating.Placement.NormalMin &&
                Maximized.FloatingPanels[0].Placement.NormalMax == Floating.Placement.NormalMax,
                TEXT("Maximized windows preserve their normal restore bounds."));
        }
    }

    const FString PresetName = TEXT("M73 Docked ") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
    if (Scenario == TEXT("m73"))
    {
        const FWpWindowResult Saved = Subsystem->SaveWorkspaceLayoutPreset(PresetName);
        Expect(Saved.IsSuccess(), FString::Printf(TEXT("Save the live docked layout. %s"), *Saved.Message));
    }

    const FGuid GroupId = Subsystem->GetWindowPresentation(A).GroupId;
    Expect(Subsystem->UndockGroup(GroupId).IsSuccess(), TEXT("Float the captured group."));
    FWpWorkspaceLayoutSnapshot Floated;
    const auto FloatedResult = Subsystem->CaptureWorkspaceLayout(Floated);
    Expect(FloatedResult.IsSuccess(), FloatedResult.Message);
    if (Expect(Floated.Groups.Num() == 1, TEXT("Capture a single floating group.")))
    {
        const auto& Group = Floated.Groups[0];
        Expect(Group.bFloating && Group.bHasDockSide && Group.Side == EWpDockSide::Top &&
            Group.Nodes.Num() == 4 && !Group.Nodes.Last().bCollapsed &&
            Group.Placement.NormalMax.X > Group.Placement.NormalMin.X,
            TEXT("Capture the floating group, return edge, expanded children, and native bounds."));
    }

    if (Scenario == TEXT("m73"))
    {
        TArray<FString> PresetNames;
        FWpWorkspaceLayoutSnapshot SavedSnapshot;
        Expect(Subsystem->ListWorkspaceLayoutPresets(PresetNames).IsSuccess() && PresetNames.Contains(PresetName),
            TEXT("The preset list includes the saved docked layout."));
        Expect(Subsystem->ReadWorkspaceLayoutPreset(PresetName, SavedSnapshot).IsSuccess() &&
            SavedSnapshot.Groups.Num() == 1 && !SavedSnapshot.Groups[0].bFloating &&
            SavedSnapshot.Groups[0].Nodes.Num() == 4 && SavedSnapshot.Groups[0].Nodes.Last().bCollapsed &&
            Subsystem->GetWindowPresentation(A).Mode == EWpWindowPresentationMode::InFloatingGroup,
            TEXT("Reading the saved docked layout leaves the live group floating."));
    }

    TStrongObjectPtr<UGameInstance> Other(NewObject<UGameInstance>(GEngine));
    Other->InitializeStandalone();
    FWpWorkspaceLayoutSnapshot OtherSnapshot = Floated;
    const auto OtherResult = Other->GetSubsystem<UWpWindowingSubsystem>()->CaptureWorkspaceLayout(OtherSnapshot);
    Expect(OtherResult.IsSuccess() && !OtherSnapshot.bHasDockLayoutPanel &&
        OtherSnapshot.Groups.IsEmpty() && OtherSnapshot.FloatingPanels.IsEmpty(),
        TEXT("A different GameInstance captures only its own windows."));
    DestroyTestSession(*Other, Other->GetWorld());

    Expect(Original && Subsystem->GetWidgetFromHandle(A) == Original && Opened.Num() == 4 && Closed.IsEmpty(),
        TEXT("Capture and transfer keep the original widget without opening or closing panels."));
    Finish();
    return false;
}

FWpWindowHandle UWindowingM1GameInstance::OpenLayoutPanel(const TCHAR* Title, FName Key)
{
    FWpWindowCreateOptions Options;
    Options.Title = FText::FromString(Title);
    Options.LayoutKey = Key;
    FWpWindowHandle Handle;
    const auto Result = GetSubsystem<UWpWindowingSubsystem>()->OpenWidgetWindow(
        UWindowingM1Widget::StaticClass(), Options, nullptr, Handle);
    Expect(Result.IsSuccess(), FString::Printf(TEXT("Open %s. %s"), Title, *Result.Message));
    return Handle;
}

void UWindowingM1GameInstance::OnLayoutPanelRequested(FName Key)
{
    Expect(Key == FName(TEXT("Restore.B")), TEXT("The host receives the missing stable key."));
    B = OpenLayoutPanel(TEXT("M74 B reopened"), Key);
}

bool UWindowingM1GameInstance::TickLayoutRestoreTest()
{
    auto* Subsystem = GetSubsystem<UWpWindowingSubsystem>();
    if (Phase == EPhase::Start)
    {
        Deadline = FPlatformTime::Seconds() + 20.0;
        auto* Workspace = CreateWidget<UWindowingM51Workspace>(this);
        Workspace->bUseDockLayout = true;
        Workspace->AddToViewport();
        auto* Layout = Cast<UWpDockLayoutPanel>(Workspace->GetRootWidget());
        if (!Expect(Layout && Subsystem->RegisterDockWorkspace(Workspace).IsSuccess(),
            TEXT("Register the restore workspace.")))
        {
            Finish();
            return false;
        }
        Layout->SetPreferredDockSizes(FVector2D(210, 230), FVector2D(190, 160));
        Layout->SetTopOwnsRightCorner(true);
        Subsystem->OnWindowOpened.AddDynamic(this, &ThisClass::OnOpened);
        Subsystem->OnWindowClosed.AddDynamic(this, &ThisClass::OnClosed);
        A = OpenLayoutPanel(TEXT("M74 A"), FName(TEXT("Restore.A")));
        B = OpenLayoutPanel(TEXT("M74 B"), FName(TEXT("Restore.B")));
        C = OpenLayoutPanel(TEXT("M74 C"), FName(TEXT("Restore.C")));
        D = OpenLayoutPanel(TEXT("M74 D"), FName(TEXT("Restore.D")));
        WidgetB = Cast<UWindowingM1Widget>(Subsystem->GetWidgetFromHandle(A));
        if (WidgetB.IsValid())
        {
            WidgetB->Clicks = 17;
        }

        Expect(Subsystem->DockWindow(A, EWpDockSide::Top).IsSuccess() &&
            Subsystem->DockWindow(B, EWpDockSide::Top).IsSuccess() &&
            Subsystem->NestAdjacentDockPanels(A, B).IsSuccess() &&
            Subsystem->SetWindowCollapsed(B, true).IsSuccess() &&
            Subsystem->DockWindow(C, EWpDockSide::Right).IsSuccess() &&
            Subsystem->SetWindowCollapsed(C, true).IsSuccess(),
            TEXT("Create nested docks for the preset."));
        const FGuid CGroup = Subsystem->GetWindowPresentation(C).GroupId;
        Expect(Subsystem->UndockGroup(CGroup).IsSuccess(), TEXT("Save C as a floating group."));
        if (auto Floating = FindWindow(TEXT("M74 D")))
        {
            Floating->Maximize();
        }
        else
        {
            Expect(false, TEXT("Find the individual panel before saving."));
        }

        LayoutPresetName = TEXT("M74 Restore ") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        const auto Saved = Subsystem->SaveWorkspaceLayoutPreset(LayoutPresetName);
        Expect(Saved.IsSuccess(), Saved.Message);
        Expect(Subsystem->UndockGroup(Subsystem->GetWindowPresentation(A).GroupId).IsSuccess() &&
            Subsystem->DockGroup(CGroup).IsSuccess() &&
            Subsystem->DockWindow(D, EWpDockSide::Bottom).IsSuccess(),
            TEXT("Move the saved panels to different presentations."));
        PreviousCycle = OpenLayoutPanel(TEXT("M74 unrelated"), NAME_None);
        Expect(Subsystem->DockWindow(PreviousCycle, EWpDockSide::Top).IsSuccess(),
            TEXT("Occupy the saved dock edge with an unrelated panel."));
        Layout->SetPreferredDockSizes(FVector2D(120, 110), FVector2D(60, 200));
        Layout->SetTopOwnsRightCorner(false);
        Close(B);
        Phase = EPhase::InitialCloses;
        if (!Failures.IsEmpty())
        {
            Finish();
            return false;
        }
        return true;
    }

    if (Subsystem->GetWindowState(B) != EWpWindowState::Invalid)
    {
        if (FPlatformTime::Seconds() < Deadline)
        {
            return true;
        }
        Expect(false, TEXT("Timed out waiting for B to close."));
        Finish();
        return false;
    }

    TArray<FName> Missing;
    const FGuid OriginalGroup = Subsystem->GetWindowPresentation(A).GroupId;
    const FWpWindowResult Incomplete = Subsystem->ApplyWorkspaceLayoutPreset(LayoutPresetName, Missing);
    Expect(Incomplete.Code == EWpWindowResultCode::NotFound &&
        Missing == TArray<FName>{FName(TEXT("Restore.B"))} &&
        Subsystem->GetWindowPresentation(A).GroupId == OriginalGroup &&
        Subsystem->GetWindowPresentation(PreviousCycle).Mode == EWpWindowPresentationMode::Docked,
        TEXT("Missing panels leave existing presentations in place."));

    const auto OldHandle = B;
    Subsystem->OnLayoutPanelRequested.AddDynamic(this, &ThisClass::OnLayoutPanelRequested);
    const auto Applied = Subsystem->ApplyWorkspaceLayoutPreset(LayoutPresetName, Missing);
    Expect(Applied.IsSuccess() && Missing.IsEmpty(), Applied.Message);
    const auto AView = Subsystem->GetWindowPresentation(A);
    const auto BView = Subsystem->GetWindowPresentation(B);
    Expect(B.IsValid() && B.Id != OldHandle.Id && AView.Mode == EWpWindowPresentationMode::Docked &&
        AView.Side == EWpDockSide::Top && AView.GroupId == BView.GroupId && BView.bCollapsed,
        TEXT("The host reopens B and the restore places it beside A."));
    Expect(Subsystem->GetWindowPresentation(C).Mode == EWpWindowPresentationMode::InFloatingGroup &&
        Subsystem->GetWindowPresentation(D).Mode == EWpWindowPresentationMode::Floating &&
        Subsystem->GetWindowPresentation(PreviousCycle).Mode == EWpWindowPresentationMode::InFloatingGroup,
        TEXT("Restore floating presentations and keep the unrelated panel available."));
    Expect(WidgetB.IsValid() && Subsystem->GetWidgetFromHandle(A) == WidgetB.Get() &&
        WidgetB->Clicks == 17 && Opened.Num() == 6 && Closed.Num() == 1,
        TEXT("Reused panels keep their handles, widgets, contents, and lifecycle."));

    FWpWorkspaceLayoutSnapshot Restored;
    Expect(Subsystem->CaptureWorkspaceLayout(Restored).IsSuccess() &&
        Restored.bTopOwnsRightCorner && Restored.PreferredSideWidths == FVector2D(210, 230) &&
        Restored.PreferredRowHeights == FVector2D(190, 160) && Restored.Groups.Num() == 2 &&
        Restored.Groups[0].Nodes.Num() == 4 &&
        Restored.Groups[0].Nodes[1].Weight == 2.0 &&
        Restored.Groups[0].Nodes[1].ParentIndex == 0 &&
        !Restored.Groups[0].Nodes[1].bHorizontal &&
        Restored.FloatingPanels.Num() == 1 && Restored.FloatingPanels[0].Placement.bMaximized,
        TEXT("Restore split structure, preferences, corner ownership, and maximized state."));
    Expect(Subsystem->DockGroup(Subsystem->GetWindowPresentation(C).GroupId).IsSuccess() &&
        Subsystem->GetWindowPresentation(C).bCollapsed,
        TEXT("Restoring a floating group preserves an existing panel's dock collapse preference."));
    Finish();
    return false;
}

bool UWindowingM1GameInstance::TickLayoutRestoreRollbackTest()
{
    auto* Subsystem = GetSubsystem<UWpWindowingSubsystem>();
    auto* Workspace = CreateWidget<UWindowingM51Workspace>(this);
    Workspace->AddToViewport();
    Expect(Subsystem->RegisterDockWorkspace(Workspace).IsSuccess(), TEXT("Register the complete workspace."));
    A = OpenLayoutPanel(TEXT("M74 rollback A"), FName(TEXT("Rollback.A")));
    B = OpenLayoutPanel(TEXT("M74 rollback B"), FName(TEXT("Rollback.B")));
    C = OpenLayoutPanel(TEXT("M74 rollback C"), FName(TEXT("Rollback.C")));
    Expect(Subsystem->DockWindow(A, EWpDockSide::Left).IsSuccess() &&
        Subsystem->DockWindow(B, EWpDockSide::Right).IsSuccess(), TEXT("Create the two saved edges."));
    LayoutPresetName = TEXT("M74 Rollback ") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
    const auto Saved = Subsystem->SaveWorkspaceLayoutPreset(LayoutPresetName);
    Expect(Saved.IsSuccess(), Saved.Message);
    const auto AGroup = Subsystem->GetWindowPresentation(A).GroupId;
    const auto BGroup = Subsystem->GetWindowPresentation(B).GroupId;
    Expect(Subsystem->UndockGroup(AGroup).IsSuccess() && Subsystem->UndockGroup(BGroup).IsSuccess(),
        TEXT("Float both groups before replacing the workspace."));
    Expect(Subsystem->UnregisterDockWorkspace(Workspace).IsSuccess(), TEXT("Unregister the complete workspace."));
    Workspace->RemoveFromParent();

    auto* Incomplete = CreateWidget<UWindowingM51Workspace>(this);
    Incomplete->bOmitRightDock = true;
    Incomplete->AddToViewport();
    Expect(Subsystem->RegisterDockWorkspace(Incomplete).IsSuccess(), TEXT("Register a workspace with no Right slot."));
    const auto* OriginalA = Subsystem->GetWidgetFromHandle(A);
    const auto* OriginalB = Subsystem->GetWidgetFromHandle(B);
    const auto* OriginalC = Subsystem->GetWidgetFromHandle(C);
    Subsystem->OnWindowPresentationChanged.AddDynamic(this, &ThisClass::OnPresentationChanged);
    TArray<FName> Missing;
    const auto Applied = Subsystem->ApplyWorkspaceLayoutPreset(LayoutPresetName, Missing);
    Expect(Applied.Code == EWpWindowResultCode::DockAttachmentFailed &&
        Incomplete->GetLeftDockChildCount() == 0 && PresentationChanges == 0,
        TEXT("A failed destination removes the staged slot without broadcasting partial transfers."));
    const auto AView = Subsystem->GetWindowPresentation(A);
    const auto BView = Subsystem->GetWindowPresentation(B);
    Expect(AView.GroupId == AGroup && AView.Mode == EWpWindowPresentationMode::InFloatingGroup &&
        BView.GroupId == BGroup && BView.Mode == EWpWindowPresentationMode::InFloatingGroup &&
        OriginalA && OriginalB && Subsystem->GetWidgetFromHandle(A) == OriginalA &&
        Subsystem->GetWidgetFromHandle(B) == OriginalB && OriginalC &&
        Subsystem->GetWidgetFromHandle(C) == OriginalC &&
        Subsystem->GetWindowPresentation(C).Mode == EWpWindowPresentationMode::Floating,
        TEXT("The failure preserves the original group and floating hosts and widgets."));
    Finish();
    return false;
}

void UWindowingM1GameInstance::OpenInitialWindows()
{
    UWpWindowingSubsystem* Subsystem = GetSubsystem<UWpWindowingSubsystem>();
    if (!Expect(Subsystem && FSlateApplication::IsInitialized(), TEXT("Windowing or Slate unavailable.")) ||
        !Expect(Scenario == TEXT("lifecycle") || Scenario == TEXT("shutdown"), TEXT("Unknown scenario.")))
    {
        return;
    }

    Subsystem->OnWindowOpened.AddDynamic(this, &ThisClass::OnOpened);
    Subsystem->OnWindowClosed.AddDynamic(this, &ThisClass::OnClosed);
    A = Open(Subsystem, TEXT("M1 A"));
    B = Open(Subsystem, TEXT("M1 B"));
    WidgetB = UWindowingM1Widget::LastBuilt;
    C = Open(Subsystem, TEXT("M1 C"));
    WidgetC = UWindowingM1Widget::LastBuilt;
    Expect(A.Id != B.Id && A.Id != C.Id && B.Id != C.Id &&
        Subsystem->IsWindowOpen(A) && Subsystem->IsWindowOpen(B) && Subsystem->IsWindowOpen(C),
        TEXT("Three independent windows should be open."));
    Expect(Opened.Num() == 3, TEXT("Expected three opened events."));

    if (Scenario == TEXT("shutdown"))
    {
        Close(A);
        Expect(Subsystem->GetWindowState(A) == EWpWindowState::Closing &&
            Subsystem->IsWindowOpen(B) && Subsystem->IsWindowOpen(C),
            TEXT("Shutdown should start with one pending finalization and two open windows."));
        return;
    }

    Expect(Subsystem->SetWindowTitle(B, FText::FromString(TEXT("M1 B renamed"))).IsSuccess() &&
        FindWindow(TEXT("M1 A")) && FindWindow(TEXT("M1 B renamed")) && FindWindow(TEXT("M1 C")),
        TEXT("Rename should affect only window B."));

    CollectGarbage(RF_NoFlags);
    Expect(WidgetB.IsValid() && WidgetC.IsValid() && WidgetB != WidgetC,
        TEXT("Open windows should retain distinct widgets across GC."));
    Phase = EPhase::Input;
}

void UWindowingM1GameInstance::CheckInputAndRequestCloses()
{
#if PLATFORM_WINDOWS
    const bool bAfterClose = Phase == EPhase::InputAfterClose;
    const TSharedPtr<SWindow> NativeB = FindWindow(TEXT("M1 B renamed"));
    if (!Expect(WidgetB.IsValid() && NativeB, TEXT("Expected native window B.")))
    {
        return;
    }

    const TSharedPtr<SEditableTextBox> InputB = WidgetB->Input.Pin();
    if (!bInputSent)
    {
        bInputSent = true;
        const FString Error = ClickWidget(*WidgetB, NativeB.ToSharedRef());
        Expect(Error.IsEmpty(), Error);
        return;
    }
    if (!bTextSent && WidgetB->Clicks == (bAfterClose ? 2 : 1))
    {
        bTextSent = true;
        FSlateApplication::Get().SetKeyboardFocus(InputB, EFocusCause::SetDirectly);
        Expect(::PostMessageW(NativeHandle(NativeB), WM_CHAR, bAfterClose ? TEXT('y') : TEXT('x'), 1),
            TEXT("Could not send native keyboard input to B."));
        return;
    }
    const FString Entered = InputB ? InputB->GetText().ToString() : FString();
    if (Entered.Len() < (bAfterClose ? 2 : 1))
    {
        return;
    }
    if (bAfterClose)
    {
        Expect(Entered.Contains(TEXT("x")) && Entered.Contains(TEXT("y")) &&
            WidgetB->Clicks == 2, TEXT("Window B should remain interactive after A and C close."));
        UWpWindowingSubsystem* Subsystem = GetSubsystem<UWpWindowingSubsystem>();
        CloseFromOpened = B;
        A = Open(Subsystem, TEXT("M1 replacement"));
        Expect(Subsystem->GetWindowState(B) == EWpWindowState::Closing &&
            Subsystem->RequestCloseWindow(B).Code == EWpWindowResultCode::AlreadyClosing,
            TEXT("Opened listener should close B exactly once."));
        CollectGarbage(RF_NoFlags);
        Expect(WidgetB.IsValid(), TEXT("A closing record should retain its widget until drain."));
        Phase = EPhase::Isolation;
        return;
    }

    const TSharedPtr<SEditableTextBox> InputC = WidgetC.IsValid() ? WidgetC->Input.Pin() : nullptr;
    Expect(Entered == TEXT("x") && WidgetB->Clicks == 1 && InputC &&
        WidgetC->Clicks == 0 && InputC->GetText().IsEmpty(),
        TEXT("Native input should update only window B."));

    CloseFromClosed = A;
    const HWND HandleC = NativeHandle(FindWindow(TEXT("M1 C")));
    Expect(HandleC && ::PostMessageW(HandleC, WM_SYSCOMMAND, SC_CLOSE, 0),
        TEXT("Could not post the native title-bar close command to C."));
    Phase = EPhase::InitialCloses;
#else
    Expect(false, TEXT("The native acceptance harness requires Windows."));
#endif
}

void UWindowingM1GameInstance::CheckInitialCloses()
{
    if (Closed.Num() < 2)
    {
        return;
    }
    UWpWindowingSubsystem* Subsystem = GetSubsystem<UWpWindowingSubsystem>();
    Expect(Closed.Num() == 2 &&
        Closed[0].Handle.Id == C.Id && Closed[0].Reason == EWpWindowCloseReason::UserOrPlatform &&
        Closed[1].Handle.Id == A.Id && Closed[1].Reason == EWpWindowCloseReason::HostRequest &&
        Subsystem->IsWindowOpen(B), TEXT("Native close of C should cause one reentrant close of A."));
    Expect(Subsystem->GetWindowState(C) == EWpWindowState::Invalid &&
        Subsystem->RequestCloseWindow(C).Code == EWpWindowResultCode::NotFound &&
        Subsystem->SetWindowTitle(C, FText::GetEmpty()).Code == EWpWindowResultCode::NotFound &&
        !FindWindow(TEXT("M1 C")), TEXT("Retired handles and native windows should be gone."));

    bInputSent = false;
    bTextSent = false;
    Phase = EPhase::InputAfterClose;
}

void UWindowingM1GameInstance::CheckSessionIsolation()
{
    UWpWindowingSubsystem* Primary = GetSubsystem<UWpWindowingSubsystem>();
    if (Primary->GetWindowState(B) != EWpWindowState::Invalid)
    {
        return;
    }

    TStrongObjectPtr<UGameInstance> Other(NewObject<UGameInstance>(GEngine));
    Other->InitializeStandalone();
    UWorld* World = Other->GetWorld();
    UWpWindowingSubsystem* Secondary = Other->GetSubsystem<UWpWindowingSubsystem>();
    B = Open(Secondary, TEXT("M1 secondary"));
    Expect(Secondary->GetWindowState(A) == EWpWindowState::Invalid &&
        Secondary->RequestCloseWindow(A).Code == EWpWindowResultCode::NotFound &&
        Secondary->SetWindowTitle(A, FText::GetEmpty()).Code == EWpWindowResultCode::NotFound &&
        Primary->GetWindowState(B) == EWpWindowState::Invalid,
        TEXT("Handles should be isolated by GameInstance."));
    if (APlayerController* Player = GetFirstLocalPlayerController())
    {
        FWpWindowHandle Invalid;
        Expect(Secondary->OpenWidgetWindow(UWindowingM1Widget::StaticClass(), {}, Player, Invalid).Code
            == EWpWindowResultCode::InvalidOwningContext && !Invalid.IsValid(),
            TEXT("A foreign controller should be rejected."));
    }
    Secondary->OnWindowClosed.AddDynamic(this, &ThisClass::OnClosed);
    DestroyTestSession(*Other, World);
    Expect(Primary->IsWindowOpen(A) && !FindWindow(TEXT("M1 secondary")),
        TEXT("Ending the second session should close only its window."));
    Close(A);
    Phase = EPhase::Rollback;
}

void UWindowingM1GameInstance::CheckRollback()
{
    if (Closed.Num() < 4)
    {
        return;
    }

    TStrongObjectPtr<UGameInstance> Other(NewObject<UGameInstance>(GEngine));
    Other->InitializeStandalone();
    UWorld* World = Other->GetWorld();
    UWpWindowingSubsystem* Secondary = Other->GetSubsystem<UWpWindowingSubsystem>();
    Secondary->OnWindowOpened.AddDynamic(this, &ThisClass::OnOpened);
    Secondary->OnWindowClosed.AddDynamic(this, &ThisClass::OnClosed);

    FWpWindowHandle Handle = A;
    Expect(Secondary->OpenWidgetWindow(nullptr, {}, nullptr, Handle).Code ==
        EWpWindowResultCode::InvalidWidgetClass && !Handle.IsValid(), TEXT("Invalid widget class."));
    FWpWindowCreateOptions Options;
    Options.InitialClientSize.X = 0;
    Expect(Secondary->OpenWidgetWindow(UWindowingM1Widget::StaticClass(), Options, nullptr, Handle).Code
        == EWpWindowResultCode::InvalidSize && !Handle.IsValid(), TEXT("Invalid initial client size."));
    Options = {};
    Options.Title = FText::FromString(TEXT("M1 rollback"));
    UWindowingM1Widget::DuringBuild.BindLambda([&Other]() { Other->Shutdown(); });
    const FWpWindowResult Result = Secondary->OpenWidgetWindow(
        UWindowingM1Widget::StaticClass(), Options, nullptr, Handle);
    UWindowingM1Widget::DuringBuild.Unbind();
    Expect(Result.Code == EWpWindowResultCode::ShuttingDown && !Handle.IsValid() &&
        !FindWindow(TEXT("M1 rollback")) && Opened.Num() == 4 && Closed.Num() == 4,
        TEXT("Session loss during widget construction should roll back without events."));
    GEngine->DestroyWorldContext(World);
    World->DestroyWorld(false);
    Phase = EPhase::Stress;
}

void UWindowingM1GameInstance::CheckRegistrationRollback()
{
    UWpWindowingSubsystem* Subsystem = GetSubsystem<UWpWindowingSubsystem>();
    Subsystem->OnWindowOpened.AddDynamic(this, &ThisClass::OnOpened);
    Subsystem->OnWindowClosed.AddDynamic(this, &ThisClass::OnClosed);
    FSlateApplication& Slate = FSlateApplication::Get();
    int32 Destroyed = 0;
    const FDelegateHandle Watch = Slate.OnWindowBeingDestroyed().AddLambda(
        [&Destroyed](const SWindow& Window)
        {
            if (Window.GetTitle().ToString() == TEXT("M1 registration rollback"))
            {
                ++Destroyed;
            }
        });

    FWpWindowCreateOptions Options;
    Options.Title = FText::FromString(TEXT("M1 registration rollback"));
    Options.LayoutKey = FName(TEXT("Test.RegistrationRollback"));
    FWpWindowHandle Handle;
    const FWpWindowResult Result = Subsystem->OpenWidgetWindow(
        UWindowingM1Widget::StaticClass(), Options, nullptr, Handle);
    Slate.OnWindowBeingDestroyed().Remove(Watch);
    Expect(Result.Code == EWpWindowResultCode::NativeCreationFailed && !Handle.IsValid() &&
        Destroyed == 1 && !FindWindow(TEXT("M1 registration rollback")) &&
        Opened.IsEmpty() && Closed.IsEmpty(),
        TEXT("Off-screen registration should destroy its partial Slate window without publishing a handle."));
    PreviousWidget = UWindowingM1Widget::LastBuilt;
    Expect(PreviousWidget.IsValid(), TEXT("The registration attempt should have created a widget."));
    Phase = EPhase::RegistrationRollback;
}

void UWindowingM1GameInstance::RunStressCycle()
{
    UWpWindowingSubsystem* Subsystem = GetSubsystem<UWpWindowingSubsystem>();
    if (PreviousCycle.IsValid())
    {
        if (Subsystem->GetWindowState(PreviousCycle) != EWpWindowState::Invalid)
        {
            return;
        }
        Expect(Opened.Num() == 4 + Cycles && Closed.Num() == 4 + Cycles &&
            Closed.Last().Handle.Id == PreviousCycle.Id &&
            Closed.Last().Reason == EWpWindowCloseReason::HostRequest &&
            !FindWindow(TEXT("M1 stress")), TEXT("Stress cycle should retire exactly one window."));
        PreviousCycle = {};
        if (Cycles % 10 == 0)
        {
            CollectGarbage(RF_NoFlags);
            Expect(!PreviousWidget.IsValid(), TEXT("Retired stress widget should be collectible."));
        }
    }

    if (Cycles < 100 && Failures.IsEmpty())
    {
        PreviousCycle = Open(Subsystem, TEXT("M1 stress"));
        PreviousWidget = UWindowingM1Widget::LastBuilt;
        Close(PreviousCycle);
        ++Cycles;
    }
}

void UWindowingM1GameInstance::Finish()
{
    TArray<FString> Report;
    Report.Add(Failures.IsEmpty() ? TEXT("PASS") : TEXT("FAIL"));
    Report.Add(FString::Printf(TEXT("scenario=%s"), *Scenario));
    Report.Add(FString::Printf(TEXT("cycles=%d opened=%d closed=%d"),
        Cycles, Opened.Num(), Closed.Num()));
    Report.Append(Failures);
    const bool Saved = FFileHelper::SaveStringArrayToFile(Report, *ReportPath);
    FPlatformMisc::RequestExitWithStatus(false, Saved && Failures.IsEmpty() ? 0 : 1);
}

int32 UWindowingM51Workspace::GetLeftDockChildCount() const
{
    return LeftDock ? LeftDock->GetChildrenCount() : 0;
}

TSharedRef<SWidget> UWindowingM51Workspace::RebuildWidget()
{
    if (bUseDockLayout)
    {
        auto* Layout = WidgetTree->ConstructWidget<UWpDockLayoutPanel>();
        Layout->SetVisibility(ESlateVisibility::Visible);
        TopDock = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("TopDock"));
        BottomDock = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("BottomDock"));
        LeftDock = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("LeftDock"));
        RightDock = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("RightDock"));
        Layout->AddChild(TopDock);
        Layout->AddChild(BottomDock);
        Layout->AddChild(LeftDock);
        Layout->AddChild(RightDock);
        Layout->AddChild(WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Center")));
        WidgetTree->RootWidget = Layout;
        return Super::RebuildWidget();
    }

    UVerticalBox* Root = WidgetTree->ConstructWidget<UVerticalBox>();
    TopDock = WidgetTree->ConstructWidget<UHorizontalBox>();
    BottomDock = WidgetTree->ConstructWidget<UHorizontalBox>();
    LeftDock = WidgetTree->ConstructWidget<UVerticalBox>();
    RightDock = bOmitRightDock ? nullptr : WidgetTree->ConstructWidget<UVerticalBox>();
    Root->AddChild(TopDock);
    Root->AddChild(LeftDock);
    if (RightDock)
    {
        Root->AddChild(RightDock);
    }
    Root->AddChild(BottomDock);
    WidgetTree->RootWidget = Root;
    return Super::RebuildWidget();
}

bool UWindowingM1GameInstance::TickDockingTest()
{
    UWpWindowingSubsystem* Subsystem = GetSubsystem<UWpWindowingSubsystem>();
    if (Phase == EPhase::Start)
    {
        Deadline = FPlatformTime::Seconds() + 20.0;
        UWindowingM51Workspace* Workspace = CreateWidget<UWindowingM51Workspace>(this);
        Workspace->AddToViewport();
        Expect(Subsystem->RegisterDockWorkspace(Workspace).IsSuccess(), TEXT("Register workspace"));
        Subsystem->OnWindowOpened.AddDynamic(this, &ThisClass::OnOpened);
        Subsystem->OnWindowClosed.AddDynamic(this, &ThisClass::OnClosed);
        A = Open(Subsystem, TEXT("M51 A"));
        const auto WidgetA = UWindowingM1Widget::LastBuilt;
        B = Open(Subsystem, TEXT("M51 B"));
        if (WidgetA.IsValid())
        {
            WidgetA->Clicks = 17;
        }
        for (const EWpDockSide Side : { EWpDockSide::Left, EWpDockSide::Top, EWpDockSide::Bottom })
        {
            Expect(Subsystem->DockWindow(A, Side).IsSuccess() &&
                Subsystem->GetWindowPresentation(A).Side == Side, TEXT("Dock panel on edge"));
            Expect(Subsystem->UndockWindow(A).IsSuccess() &&
                Subsystem->GetWindowPresentation(A).Mode == EWpWindowPresentationMode::Floating,
                TEXT("Undock individual panel"));
        }
        Expect(Subsystem->DockWindow(A, EWpDockSide::Right).IsSuccess() &&
            Subsystem->DockWindow(B, EWpDockSide::Right).IsSuccess(), TEXT("Dock a two-child group"));
        const FGuid Group = Subsystem->GetWindowPresentation(A).GroupId;
        Expect(Group.IsValid() && Group == Subsystem->GetWindowPresentation(B).GroupId, TEXT("Shared group ID"));
        Expect(Subsystem->UndockGroup(Group).IsSuccess() && FindWindow(TEXT("Right Docker")) &&
            Subsystem->GetWindowPresentation(B).Mode == EWpWindowPresentationMode::InFloatingGroup,
            TEXT("Float both children in one host"));
        Expect(Subsystem->DockGroup(Group).IsSuccess() &&
            Subsystem->GetWindowPresentation(A).GroupId == Group &&
            Subsystem->GetWindowPresentation(A).Mode == EWpWindowPresentationMode::Docked,
            TEXT("Dock the original group back"));
        Expect(WidgetA.IsValid() && WidgetA->Clicks == 17 && Opened.Num() == 2 && Closed.IsEmpty(),
            TEXT("Preserve widget instance and logical lifecycle"));
        Close(A);
        Close(B);
        Phase = EPhase::InitialCloses;
    }
    else if (Closed.Num() == 2 || FPlatformTime::Seconds() > Deadline)
    {
        Expect(Closed.Num() == 2 && !Subsystem->IsWindowOpen(A) && !Subsystem->IsWindowOpen(B),
            TEXT("Close both docked members once"));
        Finish();
        return false;
    }
    if (!Failures.IsEmpty())
    {
        Finish();
        return false;
    }
    return true;
}
void UWindowingM1GameInstance::OnPresentationChanged(FWpWindowHandle, FWpWindowPresentation)
{
    ++PresentationChanges;
}

bool UWindowingM1GameInstance::TickFloatingGroupTest()
{
    auto* Subsystem = GetSubsystem<UWpWindowingSubsystem>();
    if (Phase == EPhase::Start)
    {
        Deadline = FPlatformTime::Seconds() + 20.0;
        Subsystem->OnWindowOpened.AddDynamic(this, &ThisClass::OnOpened);
        Subsystem->OnWindowClosed.AddDynamic(this, &ThisClass::OnClosed);
        Subsystem->OnWindowPresentationChanged.AddDynamic(this, &ThisClass::OnPresentationChanged);
        A = Open(Subsystem, TEXT("M543 A"));
        B = Open(Subsystem, TEXT("M543 B"));
        WidgetB = Cast<UWindowingM1Widget>(Subsystem->GetWidgetFromHandle(B));
        if (const auto Target = FindWindow(TEXT("M543 B")))
        {
            Target->Maximize();
        }
        Phase = EPhase::Input;
    }
    else if (FPlatformTime::Seconds() > Deadline)
    {
        Expect(false, TEXT("Floating group scenario timed out"));
    }
    else if (Phase == EPhase::Input)
    {
#if PLATFORM_WINDOWS
        const auto Source = FindWindow(TEXT("M543 A"));
        const auto Target = FindWindow(TEXT("M543 B"));
        if (Source && Target && Target->IsWindowMaximized() &&
            Source->GetTickSpaceGeometry().GetLocalSize().X > 0.0 &&
            Target->GetTickSpaceGeometry().GetLocalSize().X > 0.0)
        {
            UUserWidget* OriginalA = Subsystem->GetWidgetFromHandle(A);
            if (Expect(DragPanelLeft(Source.ToSharedRef(), Target.ToSharedRef()),
                TEXT("A left-side drop on a maximized native B creates a group")))
            {
                const auto GroupA = Subsystem->GetWindowPresentation(A);
                const auto GroupB = Subsystem->GetWindowPresentation(B);
                Expect(GroupA.Mode == EWpWindowPresentationMode::InFloatingGroup &&
                    GroupB.Mode == EWpWindowPresentationMode::InFloatingGroup &&
                    GroupA.GroupId.IsValid() && GroupA.GroupId == GroupB.GroupId &&
                    !GroupA.bHasDockSide && !GroupB.bHasDockSide,
                    TEXT("Both members share a floating group without an assigned edge"));
                Expect(IsValid(OriginalA) && WidgetB.IsValid() &&
                    Subsystem->GetWidgetFromHandle(A) == OriginalA &&
                    Subsystem->GetWidgetFromHandle(B) == WidgetB.Get(),
                    TEXT("Grouping retains both widget instances"));
                Expect(Opened.Num() == 2 && Closed.IsEmpty() && PresentationChanges == 2,
                    TEXT("Grouping emits a presentation event per child and preserves logical lifetimes"));
                Phase = EPhase::InputAfterClose;
            }
        }
#else
        Expect(false, TEXT("The floating group scenario requires the Windows native host"));
#endif
    }
    else if (Phase == EPhase::InputAfterClose)
    {
        const auto Group = FindWindow(TEXT("M543 B Group"));
        if (Group && !FindWindow(TEXT("M543 A")) && !FindWindow(TEXT("M543 B")))
        {
            Expect(!Group->IsWindowMaximized(), TEXT("The group opens at normal bounds"));
            Group->RequestDestroyWindow();
            Phase = EPhase::InitialCloses;
        }
    }
    else if (Closed.Num() >= 2)
    {
        Expect(Closed.Num() == 2 && !Subsystem->GetWidgetFromHandle(A) && !Subsystem->GetWidgetFromHandle(B),
            TEXT("Closing the native group closes each member once"));
        Finish();
        return false;
    }

    if (!Failures.IsEmpty())
    {
        Finish();
        return false;
    }
    return true;
}

bool UWindowingM1GameInstance::TickUndockDragTest()
{
    auto* Subsystem = GetSubsystem<UWpWindowingSubsystem>();
    if (Phase == EPhase::Start)
    {
        Deadline = FPlatformTime::Seconds() + 20.0;
        auto* Workspace = CreateWidget<UWindowingM51Workspace>(this);
        Workspace->bUseDockLayout = true;
        Workspace->AddToViewport();
        Expect(Subsystem->RegisterDockWorkspace(Workspace).IsSuccess(), TEXT("Register bounded workspace"));
        Subsystem->OnWindowOpened.AddDynamic(this, &ThisClass::OnOpened);
        Subsystem->OnWindowClosed.AddDynamic(this, &ThisClass::OnClosed);
        Subsystem->OnWindowPresentationChanged.AddDynamic(this, &ThisClass::OnPresentationChanged);
        A = Open(Subsystem, TEXT("M544 A"));
        PreviousWidget = Cast<UWindowingM1Widget>(Subsystem->GetWidgetFromHandle(A));
        if (auto* Panel = PreviousWidget.Get())
        {
            Panel->Clicks = 544;
        }
        Expect(Subsystem->DockWindow(A, EWpDockSide::Top).IsSuccess(), TEXT("Dock A before dragging it"));
        Phase = EPhase::Input;
    }
    else if (FPlatformTime::Seconds() > Deadline)
    {
        Expect(false, TEXT("Drag-to-undock scenario timed out"));
    }
    else if (Phase == EPhase::Input || Phase == EPhase::InputAfterClose)
    {
#if PLATFORM_WINDOWS
        const auto* Viewport = GetGameViewportClient();
        const auto Window = Viewport ? Viewport->GetWindow() : nullptr;
        if (Window && !FindWindow(TEXT("M544 A")))
        {
            // The real Win32 hit test must see the sample, even when the runner lacks foreground permission.
            Expect(::SetWindowPos(NativeHandle(Window), HWND_TOPMOST, 0, 0, 0, 0,
                SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE) != 0, TEXT("Expose the sample workspace for the drop"));
            const bool bCancel = Phase == EPhase::Input;
            const int32 Before = PresentationChanges;
            Expect(DragPanelToWorkspaceCenter(Window.ToSharedRef(), bCancel),
                TEXT("The managed title starts and finishes the undock gesture"));
            const auto Presentation = Subsystem->GetWindowPresentation(A);
            Expect(bCancel ? Presentation.Mode == EWpWindowPresentationMode::Docked
                    && Presentation.GroupId.IsValid() && PresentationChanges == Before
                : Presentation.Mode == EWpWindowPresentationMode::Floating
                    && !Presentation.GroupId.IsValid() && PresentationChanges == Before + 1,
                TEXT("Cancellation keeps A docked and a center release floats it once"));
            Expect(PreviousWidget.IsValid() && Subsystem->GetWidgetFromHandle(A) == PreviousWidget.Get() &&
                PreviousWidget->Clicks == 544 && Opened.Num() == 1 && Closed.IsEmpty(),
                TEXT("The gesture preserves A's live widget and logical lifetime"));
            if (bCancel)
            {
                Phase = EPhase::InputAfterClose;
            }
            else
            {
                Expect(FindWindow(TEXT("M544 A")).IsValid(), TEXT("A gets an individual native window"));
                Close(A);
                Phase = EPhase::InitialCloses;
            }
        }
#else
        Expect(false, TEXT("The drag-to-undock scenario requires the Windows native host"));
#endif
    }
    else if (!Closed.IsEmpty())
    {
        Expect(Closed.Num() == 1 && !Subsystem->GetWidgetFromHandle(A),
            TEXT("The undocked panel closes once"));
        Finish();
        return false;
    }

    if (!Failures.IsEmpty())
    {
        Finish();
        return false;
    }
    return true;
}

bool UWindowingM1GameInstance::TickCollapseTest()
{
    UWpWindowingSubsystem* Subsystem = GetSubsystem<UWpWindowingSubsystem>();
    if (Phase == EPhase::Start)
    {
        Deadline = FPlatformTime::Seconds() + 20.0;
        auto* Workspace = CreateWidget<UWindowingM51Workspace>(this);
        Workspace->AddToViewport();
        if (!Expect(Subsystem->RegisterDockWorkspace(Workspace).IsSuccess(), TEXT("Register workspace")))
        {
            Finish();
            return false;
        }
        Subsystem->OnWindowOpened.AddDynamic(this, &ThisClass::OnOpened);
        Subsystem->OnWindowClosed.AddDynamic(this, &ThisClass::OnClosed);
        Subsystem->OnWindowPresentationChanged.AddDynamic(this, &ThisClass::OnPresentationChanged);

        FWpWindowCreateOptions Options;
        UUserWidget* Created = nullptr;
        const auto FailedOpen = Subsystem->OpenWidgetWindowWithWidget(nullptr, Options, nullptr, A, Created);
        Expect(FailedOpen.Code == EWpWindowResultCode::InvalidWidgetClass && !A.IsValid() && !Created,
            TEXT("Failed open must leave both outputs empty"));

        Options.Title = FText::FromString(TEXT("M52 A"));
        const auto Result = Subsystem->OpenWidgetWindowWithWidget(
            UWindowingM1Widget::StaticClass(), Options, nullptr, A, Created);
        auto* Panel = Cast<UWindowingM1Widget>(Created);
        if (!Expect(Result.IsSuccess() && Panel && Panel == Subsystem->GetWidgetFromHandle(A),
            TEXT("Open and lookup must return the exact created widget")))
        {
            Finish();
            return false;
        }
        Panel->Clicks = 52;
        B = Open(Subsystem, TEXT("M52 B"));

        const auto IsCollapsed = [Subsystem](FWpWindowHandle Handle)
        {
            return Subsystem->GetWindowPresentation(Handle).bCollapsed;
        };
        for (const EWpDockSide Side : {EWpDockSide::Top, EWpDockSide::Right})
        {
            const int32 Before = PresentationChanges;
            Expect(Subsystem->SetWindowCollapsed(A, true).Code == EWpWindowResultCode::InvalidState &&
                !IsCollapsed(A) && PresentationChanges == Before,
                TEXT("Individually floating panel rejects collapse without publishing an event"));
            Expect(Subsystem->DockWindow(A, Side).IsSuccess() &&
                Subsystem->DockWindow(B, Side).IsSuccess(), TEXT("Dock both panels on the test edge"));
            if (Scenario == TEXT("m535"))
            {
                const FGuid GroupBefore = Subsystem->GetWindowPresentation(A).GroupId;
                Expect(Subsystem->NestAdjacentDockPanels(A, A).Code == EWpWindowResultCode::InvalidState,
                    TEXT("A panel cannot be nested with itself"));
                Expect(Subsystem->NestAdjacentDockPanels(B, A).IsSuccess() &&
                    Subsystem->GetWindowPresentation(A).GroupId == GroupBefore &&
                    Subsystem->GetWindowPresentation(B).GroupId == GroupBefore &&
                    Subsystem->GetWidgetFromHandle(A) == Panel,
                    TEXT("Nest adjacent siblings without changing their group or widget identity"));
            }
            const int32 BeforeCollapse = PresentationChanges;
            Expect(Subsystem->SetWindowCollapsed(A, true).IsSuccess() && IsCollapsed(A) &&
                !IsCollapsed(B) && PresentationChanges == BeforeCollapse + 1,
                TEXT("Collapse affects only A and publishes exactly one event"));
            Expect(Subsystem->SetWindowCollapsed(A, true).IsSuccess() &&
                PresentationChanges == BeforeCollapse + 1, TEXT("Repeated collapse is a no-op"));

            const FGuid Group = Subsystem->GetWindowPresentation(A).GroupId;
            Expect(Subsystem->UndockGroup(Group).IsSuccess() && !IsCollapsed(A) &&
                Subsystem->GetWindowPresentation(A).Mode == EWpWindowPresentationMode::InFloatingGroup,
                TEXT("Floating a group shows its child bodies"));
            Expect(Subsystem->DockGroup(Group).IsSuccess() && IsCollapsed(A) && !IsCollapsed(B),
                TEXT("Returning a group restores the docked collapse preference"));
            Expect(Subsystem->UndockWindow(A).IsSuccess() && !IsCollapsed(A) &&
                Subsystem->GetWidgetFromHandle(A) == Panel && Panel->Clicks == 52,
                TEXT("Undocking shows the original widget with its state intact"));
            Expect(Subsystem->DockWindow(A, Side).IsSuccess() && IsCollapsed(A),
                TEXT("Redocking the panel restores its collapse preference"));
            const int32 BeforeExpand = PresentationChanges;
            Expect(Subsystem->SetWindowCollapsed(A, false).IsSuccess() && !IsCollapsed(A) &&
                PresentationChanges == BeforeExpand + 1, TEXT("Expand publishes exactly one event"));
            Expect(Subsystem->UndockWindow(A).IsSuccess() && Subsystem->UndockWindow(B).IsSuccess(),
                TEXT("Release both panels before testing the next axis"));
        }
        Expect(Opened.Num() == 2 && Closed.IsEmpty() && Panel == Subsystem->GetWidgetFromHandle(A),
            TEXT("Transfers and collapse leave logical lifetime and widget identity intact"));
        Close(A);
        Close(B);
        Phase = EPhase::InitialCloses;
    }
    else if (Closed.Num() == 2 || FPlatformTime::Seconds() > Deadline)
    {
        Expect(Closed.Num() == 2 && !Subsystem->GetWidgetFromHandle(A) && !Subsystem->GetWidgetFromHandle(B),
            TEXT("Each panel closes once and retired widget lookups return null"));
        Finish();
        return false;
    }

    if (!Failures.IsEmpty())
    {
        Finish();
        return false;
    }
    return true;
}
