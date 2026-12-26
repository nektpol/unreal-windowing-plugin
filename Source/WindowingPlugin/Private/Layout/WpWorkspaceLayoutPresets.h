// Developed by Neko Creative Technologies

#pragma once

#include "WpWorkspaceLayoutSnapshot.h"

namespace WpWorkspaceLayoutPresets
{
    FString DefaultPath();
    FWpWindowResult Save(const FString& Path, const FString& Name, const FWpWorkspaceLayoutSnapshot& Snapshot);
    FWpWindowResult List(const FString& Path, TArray<FString>& OutNames);
    FWpWindowResult Read(const FString& Path, const FString& Name, FWpWorkspaceLayoutSnapshot& OutSnapshot);
}
