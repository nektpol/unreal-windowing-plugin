// Developed by Neko Creative Technologies

#pragma once

#include "WpWindowTypes.h"
#include "WpWorkspaceLayoutSnapshot.generated.h"

USTRUCT(BlueprintType)
struct WINDOWINGPLUGIN_API FWpLayoutFloatingPlacement
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	FIntPoint NormalMin = FIntPoint::ZeroValue;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	FIntPoint NormalMax = FIntPoint::ZeroValue;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	FIntPoint WorkAreaMin = FIntPoint::ZeroValue;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	FIntPoint WorkAreaMax = FIntPoint::ZeroValue;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	FString MonitorId;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	int32 Dpi = 96;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	bool bMaximized = false;
};

USTRUCT(BlueprintType)
struct WINDOWINGPLUGIN_API FWpLayoutFloatingPanel
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	FName LayoutKey = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	FWpLayoutFloatingPlacement Placement;
};

// Split nodes have an empty layout key. Panel nodes carry their stable key.
USTRUCT(BlueprintType)
struct WINDOWINGPLUGIN_API FWpLayoutSplitNode
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	int32 ParentIndex = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	FName LayoutKey = NAME_None;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	bool bHorizontal = false;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	double Weight = 1.0;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	bool bCollapsed = false;
};

USTRUCT(BlueprintType)
struct WINDOWINGPLUGIN_API FWpLayoutGroup
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	FText Title;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	bool bFloating = false;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	bool bHasDockSide = false;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	EWpDockSide Side = EWpDockSide::Left;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	bool bCollapsed = false;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	FWpLayoutFloatingPlacement Placement;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	TArray<FWpLayoutSplitNode> Nodes;
};

USTRUCT(BlueprintType)
struct WINDOWINGPLUGIN_API FWpWorkspaceLayoutSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	bool bHasDockLayoutPanel = false;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	FVector2D PreferredSideWidths = FVector2D::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	FVector2D PreferredRowHeights = FVector2D::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	bool bTopOwnsRightCorner = false;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	TArray<FWpLayoutGroup> Groups;

	UPROPERTY(BlueprintReadOnly, Category="Windowing|Layout")
	TArray<FWpLayoutFloatingPanel> FloatingPanels;
};
