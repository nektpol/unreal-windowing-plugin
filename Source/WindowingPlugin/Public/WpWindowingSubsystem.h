// Developed by Neko Creative Technologies

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "WpWindowTypes.h"
#include "WpHeaderAppearance.h"
#include "WpWorkspaceLayoutSnapshot.h"
#include "WpWindowingSubsystem.generated.h"

class UUserWidget;
class APlayerController;
class UWpDockWorkspace;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FWpOnWindowOpened, FWpWindowHandle, Handle);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(
	FWpOnWindowClosed, FWpWindowClosedEvent, Event);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FWpOnWindowFocusChanged,
	FWpWindowFocusSnapshot, Previous,
	FWpWindowFocusSnapshot, Current);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FWpOnWindowPresentationChanged, FWpWindowHandle, Handle,
	FWpWindowPresentation, Presentation);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FWpOnLayoutPanelRequested, FName, LayoutKey);

UCLASS()
class WINDOWINGPLUGIN_API UWpWindowingSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintCallable, Category="Windowing")
	FWpWindowResult OpenWidgetWindow(
		TSubclassOf<UUserWidget> WidgetClass,
		const FWpWindowCreateOptions& Options,
		APlayerController* OwningPlayer,
		FWpWindowHandle& OutHandle);

	UFUNCTION(BlueprintPure, Category="Windowing")
	UUserWidget* GetWidgetFromHandle(FWpWindowHandle Handle) const;

	UFUNCTION(BlueprintPure, Category="Windowing|Layout")
	FWpWindowHandle FindWindowByLayoutKey(FName LayoutKey) const;

	UFUNCTION(BlueprintPure, Category="Windowing|Layout")
	FName GetWindowLayoutKey(FWpWindowHandle Handle) const;

	UFUNCTION(BlueprintCallable, Category="Windowing|Layout")
	FWpWindowResult CaptureWorkspaceLayout(FWpWorkspaceLayoutSnapshot& OutSnapshot) const;

	UFUNCTION(BlueprintCallable, Category="Windowing|Layout")
	FWpWindowResult SaveWorkspaceLayoutPreset(const FString& Name) const;

	UFUNCTION(BlueprintCallable, Category="Windowing|Layout")
	FWpWindowResult ListWorkspaceLayoutPresets(TArray<FString>& OutNames) const;

	UFUNCTION(BlueprintCallable, Category="Windowing|Layout")
	FWpWindowResult ReadWorkspaceLayoutPreset(const FString& Name, FWpWorkspaceLayoutSnapshot& OutSnapshot) const;

	UFUNCTION(BlueprintCallable, Category="Windowing|Layout")
	FWpWindowResult ApplyWorkspaceLayoutPreset(const FString& Name, TArray<FName>& OutMissingKeys);

	UPROPERTY(BlueprintAssignable, Category="Windowing|Layout")
	FWpOnLayoutPanelRequested OnLayoutPanelRequested;

	UFUNCTION(BlueprintCallable, Category="Windowing",
		meta=(DisplayName="Open Panel Window", DeterminesOutputType="WidgetClass", DynamicOutputParam="OutWidget"))
	FWpWindowResult OpenWidgetWindowWithWidget(
		TSubclassOf<UUserWidget> WidgetClass, const FWpWindowCreateOptions& Options,
		APlayerController* OwningPlayer, FWpWindowHandle& OutHandle, UUserWidget*& OutWidget);

	UFUNCTION(BlueprintCallable, Category="Windowing")
	FWpWindowResult RequestCloseWindow(FWpWindowHandle Handle);

	UFUNCTION(BlueprintPure, Category="Windowing")
	bool IsWindowOpen(FWpWindowHandle Handle) const;

	UFUNCTION(BlueprintPure, Category="Windowing")
	EWpWindowState GetWindowState(FWpWindowHandle Handle) const;

	UFUNCTION(BlueprintCallable, Category="Windowing")
	FWpWindowResult SetWindowTitle(FWpWindowHandle Handle, FText NewTitle);

	UFUNCTION(BlueprintCallable, Category="Windowing")
	FWpWindowResult RegisterDockWorkspace(UWpDockWorkspace* Workspace);

	UFUNCTION(BlueprintCallable, Category="Windowing")
	FWpWindowResult UnregisterDockWorkspace(UWpDockWorkspace* Workspace);

	UFUNCTION(BlueprintCallable, Category="Windowing")
	FWpWindowResult UndockGroup(FGuid GroupId);

	UFUNCTION(BlueprintCallable, Category="Windowing")
	FWpWindowResult DockGroup(FGuid GroupId);

	UFUNCTION(BlueprintCallable, Category="Windowing")
	FWpWindowResult DockWindow(FWpWindowHandle Handle, EWpDockSide Side);

	UFUNCTION(BlueprintCallable, Category="Windowing")
	FWpWindowResult UndockWindow(FWpWindowHandle Handle);

	UFUNCTION(BlueprintPure, Category="Windowing")
	FWpWindowPresentation GetWindowPresentation(FWpWindowHandle Handle) const;

	UFUNCTION(BlueprintPure, Category="Windowing|Header")
	FWpHeaderAppearance GetHeaderAppearance() const;

	UFUNCTION(BlueprintCallable, Category="Windowing|Header")
	FWpWindowResult SetHeaderAppearance(const FWpHeaderAppearance& Appearance);

	UFUNCTION(BlueprintCallable, Category="Windowing|Header")
	FWpWindowResult ResetHeaderAppearance();

	UFUNCTION(BlueprintCallable, Category="Windowing|Header")
	FWpWindowResult SaveHeaderAppearance();

	UFUNCTION(BlueprintCallable, Category="Windowing|Header")
	FWpWindowResult LoadHeaderAppearance();

	UFUNCTION(BlueprintPure, Category="Windowing")
	FWpWindowFocusSnapshot GetWindowFocus() const;

	UPROPERTY(BlueprintAssignable, Category="Windowing")
	FWpOnWindowOpened OnWindowOpened;

	UPROPERTY(BlueprintAssignable, Category="Windowing")
	FWpOnWindowClosed OnWindowClosed;

	UPROPERTY(BlueprintAssignable, Category="Windowing")
	FWpOnWindowFocusChanged OnWindowFocusChanged;

	UPROPERTY(BlueprintAssignable, Category="Windowing")
	FWpOnWindowPresentationChanged OnWindowPresentationChanged;

	UFUNCTION(BlueprintCallable, Category="Windowing")
	FWpWindowResult SetWindowCollapsed(FWpWindowHandle Handle, bool bCollapsed);

	UFUNCTION(BlueprintCallable, Category="Windowing")
	FWpWindowResult NestAdjacentDockPanels(FWpWindowHandle First, FWpWindowHandle Second);

private:
	friend class FWpWindowLifetimeService;

	FGuid SessionId;
	bool bDeinitializing = false;
	bool bApplyingWorkspaceLayout = false;

	void NotifyOpened(FWpWindowHandle Handle);
	void NotifyClosed(const FWpWindowClosedEvent& Event);
	void NotifyFocusChanged(const FWpWindowFocusSnapshot& Current);
	void NotifyPresentationChanged(FWpWindowHandle Handle, const FWpWindowPresentation& Presentation);
	FWpWindowFocusSnapshot LastReportedFocus;

};
