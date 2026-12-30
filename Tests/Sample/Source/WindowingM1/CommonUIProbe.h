#pragma once

#include "CommonActivatableWidget.h"
#include "CommonButtonBase.h"
#include "CommonGameViewportClient.h"
#include "WindowingM1Harness.h"
#include "Input/UIActionBinding.h"
#include "WpWindowTypes.h"
#include "CommonUIProbe.generated.h"

class UDataTable;

UCLASS()
class UCommonUIProbeViewport final : public UCommonGameViewportClient
{
    GENERATED_BODY()

public:
    bool InputKey(const FInputKeyEventArgs& Args) override;
    int32 KeyCount = 0;
};

UCLASS()
class UCommonUIProbeButton final : public UCommonButtonBase
{
    GENERATED_BODY()

protected:
    void InitializeNativeClassData() override;
};

UCLASS()
class UCommonUIProbeWidget final : public UCommonActivatableWidget
{
    GENERATED_BODY()

public:
    UPROPERTY()
    TObjectPtr<UCommonUIProbeButton> First;

    UPROPERTY()
    TObjectPtr<UCommonUIProbeButton> Second;

    int32 FirstClicks = 0;
    int32 SecondClicks = 0;
    int32 Actions = 0;
    int32 ReleasedActions = 0;
    FUIActionBindingHandle Binding;
    FUIActionBindingHandle ReleaseBinding;

protected:
    TSharedRef<SWidget> RebuildWidget() override;
    void NativeConstruct() override;
    UWidget* NativeGetDesiredFocusTarget() const override;
    TOptional<FUIInputConfig> GetDesiredInputConfig() const override;

private:
    UPROPERTY()
    TObjectPtr<UDataTable> ActionsTable;
};

UCLASS()
class UCommonUIProbeInstance final : public UWindowingM1GameInstance
{
    GENERATED_BODY()

    bool TickTests(float DeltaTime) override;
    void RunChecks(const TCHAR* Mode);
    void CheckGamepadActivation(const TCHAR* Mode);

    UPROPERTY()
    TObjectPtr<UCommonUIProbeWidget> Panel;

    FWpWindowHandle Handle;
    int32 CommonUIPhase = 0;
    int32 Pause = 0;
    int32 BeforeGamepadActivation = 0;
};
