#pragma once

#include "Blueprint/UserWidget.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "WpWindowTypes.h"
#include "WpDockWorkspace.h"
#include "WindowingM1Harness.generated.h"

class SButton;
class SEditableTextBox;
class UWpWindowingSubsystem;

UCLASS()
class UWindowingM1Widget final : public UUserWidget
{
    GENERATED_BODY()

public:
    static TWeakObjectPtr<UWindowingM1Widget> LastBuilt;
    static FSimpleDelegate DuringBuild;

    TWeakPtr<SButton> Button;
    TWeakPtr<SEditableTextBox> Input;
    int32 Clicks = 0;

protected:
    TSharedRef<SWidget> RebuildWidget() override;
};

UCLASS()
class UWindowingM1GameInstance : public UGameInstance
{
    GENERATED_BODY()

    friend class UCommonUIProbeInstance;

    void Init() override;
    void Shutdown() override;

    virtual bool TickTests(float DeltaTime);
    bool TickLayoutKeyTest();
    bool TickLayoutCaptureTest();
    bool TickLayoutRestoreTest();
    bool TickLayoutRestoreRollbackTest();
    bool TickDockingTest();
    bool TickCollapseTest();
    bool TickFloatingGroupTest();
    bool TickUndockDragTest();
    void OpenInitialWindows();
    void CheckInputAndRequestCloses();
    void CheckInitialCloses();
    void CheckSessionIsolation();
    void CheckRollback();
    void CheckRegistrationRollback();
    void RunStressCycle();
    void Finish();
    bool Expect(bool Condition, const FString& Message);
    FWpWindowHandle Open(UWpWindowingSubsystem* Subsystem, const TCHAR* Title);
    FWpWindowHandle OpenLayoutPanel(const TCHAR* Title, FName Key);
    void Close(FWpWindowHandle Handle);

    UFUNCTION()
    void OnOpened(FWpWindowHandle Handle);

    UFUNCTION()
    void OnClosed(FWpWindowClosedEvent Event);

    UFUNCTION()
    void OnPresentationChanged(FWpWindowHandle Handle, FWpWindowPresentation Presentation);

    UFUNCTION()
    void OnLayoutPanelRequested(FName Key);

    int32 PresentationChanges = 0;

    enum class EPhase : uint8
    {
        Start, Input, InitialCloses, InputAfterClose, Isolation, Rollback, RegistrationRollback, Stress
    };

    FTSTicker::FDelegateHandle TickHandle;
    FString ReportPath;
    FString Scenario;
    FString LayoutPresetName;
    TArray<FString> Failures;
    TArray<FWpWindowHandle> Opened;
    TArray<FWpWindowClosedEvent> Closed;
    FWpWindowHandle A;
    FWpWindowHandle B;
    FWpWindowHandle C;
    FWpWindowHandle D;
    FWpWindowHandle PreviousCycle;
    FWpWindowHandle CloseFromOpened;
    FWpWindowHandle CloseFromClosed;
    TWeakObjectPtr<UWindowingM1Widget> WidgetB;
    TWeakObjectPtr<UWindowingM1Widget> WidgetC;
    TWeakObjectPtr<UWindowingM1Widget> PreviousWidget;
    EPhase Phase = EPhase::Start;
    int32 Cycles = 0;
    double Deadline = 0.0;
    bool bInputSent = false;
    bool bTextSent = false;
};

UCLASS()
class UWindowingM51Workspace final : public UWpDockWorkspace
{
    GENERATED_BODY()
public:
    bool bUseDockLayout = false;
    bool bOmitRightDock = false;
    int32 GetLeftDockChildCount() const;

protected:
    TSharedRef<SWidget> RebuildWidget() override;
};
