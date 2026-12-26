// Developed by Neko Creative Technologies

#include "Layout/WpWorkspaceLayoutPresets.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Placement/WpPlacement.h"
#include "Serialization/Archive.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace
{
    constexpr int32 SchemaVersion = 1;
    constexpr int64 MaxFileBytes = 4 * 1024 * 1024;

    struct FPreset
    {
        FString Name;
        FWpWorkspaceLayoutSnapshot Snapshot;
    };

    FWpWindowResult Result(EWpWindowResultCode Code, const TCHAR* Message = TEXT(""))
    {
        FWpWindowResult Value;
        Value.Code = Code;
        Value.Message = Message;
        return Value;
    }

    bool IsPresetName(const FString& Name)
    {
        return !Name.IsEmpty() && Name == Name.TrimStartAndEnd() && FCString::Strlen(*Name) == Name.Len();
    }

    bool NonNegativeFinite(double Value)
    {
        return FMath::IsFinite(Value) && Value >= 0.0;
    }

    bool AddPanelKey(TSet<FName>& Keys, FName Key)
    {
        if (Key.IsNone() || Keys.Contains(Key))
        {
            return false;
        }
        Keys.Add(Key);
        return true;
    }

    bool ValidPlacement(const FWpLayoutFloatingPlacement& Value)
    {
        FWpPlacementSnapshot Placement;
        Placement.Normal = FIntRect(Value.NormalMin, Value.NormalMax);
        Placement.WorkArea = FIntRect(Value.WorkAreaMin, Value.WorkAreaMax);
        Placement.Dpi = Value.Dpi;
        return WpPlacement::IsValidSnapshot(Placement);
    }

    bool ValidSplit(const TArray<FWpLayoutSplitNode>& Nodes, TSet<FName>& Keys)
    {
        if (Nodes.Num() < 2 || Nodes[0].ParentIndex != INDEX_NONE || !Nodes[0].LayoutKey.IsNone())
        {
            return false;
        }

        // In preorder, each parent must still be on the path from the previous node.
        TArray<int32> Ancestors;
        for (int32 Index = 0; Index < Nodes.Num(); ++Index)
        {
            const FWpLayoutSplitNode& Node = Nodes[Index];
            if (Index > 0)
            {
                while (!Ancestors.IsEmpty() && Ancestors.Last() != Node.ParentIndex)
                {
                    Ancestors.Pop(EAllowShrinking::No);
                }
                if (Ancestors.IsEmpty())
                {
                    return false;
                }
            }

            if (!NonNegativeFinite(Node.Weight))
            {
                return false;
            }
            if (Node.LayoutKey.IsNone())
            {
                if (Node.bCollapsed || !Nodes.IsValidIndex(Index + 1) || Nodes[Index + 1].ParentIndex != Index)
                {
                    return false;
                }
                Ancestors.Add(Index);
            }
            else if (!AddPanelKey(Keys, Node.LayoutKey))
            {
                return false;
            }
        }
        return true;
    }

    bool ValidSnapshot(const FWpWorkspaceLayoutSnapshot& Snapshot)
    {
        if (!NonNegativeFinite(Snapshot.PreferredSideWidths.X) ||
            !NonNegativeFinite(Snapshot.PreferredSideWidths.Y) ||
            !NonNegativeFinite(Snapshot.PreferredRowHeights.X) ||
            !NonNegativeFinite(Snapshot.PreferredRowHeights.Y))
        {
            return false;
        }

        TSet<FName> Keys;
        TSet<EWpDockSide> OccupiedSides;
        for (const FWpLayoutGroup& Group : Snapshot.Groups)
        {
            if (Group.Side > EWpDockSide::Bottom || !ValidSplit(Group.Nodes, Keys))
            {
                return false;
            }
            if (Group.bFloating)
            {
                if (!ValidPlacement(Group.Placement))
                {
                    return false;
                }
            }
            else
            {
                if (!Group.bHasDockSide || OccupiedSides.Contains(Group.Side))
                {
                    return false;
                }
                OccupiedSides.Add(Group.Side);
            }
        }

        for (const FWpLayoutFloatingPanel& Panel : Snapshot.FloatingPanels)
        {
            if (!AddPanelKey(Keys, Panel.LayoutKey) || !ValidPlacement(Panel.Placement))
            {
                return false;
            }
        }
        return true;
    }

    // Use the same field names and types for reading and writing this schema.
    class FPresetJson
    {
    public:
        FPresetJson(FJsonObject& InObject, bool bInReading) : Object(InObject), bReading(bInReading) {}

        bool Number(const TCHAR* Field, double& Value)
        {
            if (bReading)
            {
                return Object.HasTypedField<EJson::Number>(Field) &&
                    Object.TryGetNumberField(Field, Value) && FMath::IsFinite(Value);
            }
            Object.SetNumberField(Field, Value);
            return true;
        }

        bool Integer(const TCHAR* Field, int32& Value)
        {
            double NumberValue = bReading ? 0.0 : Value;
            if (!Number(Field, NumberValue))
            {
                return false;
            }
            if (bReading)
            {
                if (NumberValue < MIN_int32 || NumberValue > MAX_int32 ||
                    FMath::TruncToDouble(NumberValue) != NumberValue)
                {
                    return false;
                }
                Value = static_cast<int32>(NumberValue);
            }
            return true;
        }

        bool String(const TCHAR* Field, FString& Value)
        {
            if (bReading)
            {
                return Object.HasTypedField<EJson::String>(Field) && Object.TryGetStringField(Field, Value);
            }
            Object.SetStringField(Field, Value);
            return true;
        }

        template <typename T>
        bool Array(const TCHAR* Field, TArray<T>& Values)
        {
            if (bReading)
            {
                const TArray<TSharedPtr<FJsonValue>>* Items = nullptr;
                if (!Object.TryGetArrayField(Field, Items))
                {
                    return false;
                }
                Values.Reserve(Items->Num());
                for (const TSharedPtr<FJsonValue>& Item : *Items)
                {
                    const TSharedPtr<FJsonObject>* Child = nullptr;
                    if (!Item || !Item->TryGetObject(Child) || !Child->IsValid() ||
                        !FPresetJson(**Child, true).Fields(Values.AddDefaulted_GetRef()))
                    {
                        return false;
                    }
                }
                return true;
            }

            TArray<TSharedPtr<FJsonValue>> Items;
            Items.Reserve(Values.Num());
            for (T& Value : Values)
            {
                const auto Child = MakeShared<FJsonObject>();
                if (!FPresetJson(*Child, false).Fields(Value))
                {
                    return false;
                }
                Items.Add(MakeShared<FJsonValueObject>(Child));
            }
            Object.SetArrayField(Field, MoveTemp(Items));
            return true;
        }

    private:
        bool Boolean(const TCHAR* Field, bool& Value)
        {
            if (bReading)
            {
                return Object.HasTypedField<EJson::Boolean>(Field) && Object.TryGetBoolField(Field, Value);
            }
            Object.SetBoolField(Field, Value);
            return true;
        }

        bool Key(const TCHAR* Field, FName& Value)
        {
            FString Text = bReading || Value.IsNone() ? FString() : Value.ToString();
            if (!String(Field, Text) || Text.Len() >= NAME_SIZE || FCString::Strlen(*Text) != Text.Len())
            {
                return false;
            }
            if (bReading)
            {
                Value = FName(*Text);
                return Text.IsEmpty() || !Value.IsNone();
            }
            return true;
        }

        template <typename T>
        bool ChildObject(const TCHAR* Field, T& Value)
        {
            if (bReading)
            {
                const TSharedPtr<FJsonObject>* Child = nullptr;
                return Object.TryGetObjectField(Field, Child) && Child->IsValid() &&
                    FPresetJson(**Child, true).Fields(Value);
            }
            const auto Child = MakeShared<FJsonObject>();
            if (!FPresetJson(*Child, false).Fields(Value))
            {
                return false;
            }
            Object.SetObjectField(Field, Child);
            return true;
        }

        bool Fields(FIntPoint& Value)
        {
            return Integer(TEXT("x"), Value.X) && Integer(TEXT("y"), Value.Y);
        }

        bool Fields(FVector2D& Value)
        {
            return Number(TEXT("x"), Value.X) && Number(TEXT("y"), Value.Y);
        }

        bool Fields(FWpLayoutFloatingPlacement& Value)
        {
            return ChildObject(TEXT("normalMin"), Value.NormalMin) &&
                ChildObject(TEXT("normalMax"), Value.NormalMax) &&
                ChildObject(TEXT("workAreaMin"), Value.WorkAreaMin) &&
                ChildObject(TEXT("workAreaMax"), Value.WorkAreaMax) &&
                String(TEXT("monitorId"), Value.MonitorId) &&
                Integer(TEXT("dpi"), Value.Dpi) &&
                Boolean(TEXT("maximized"), Value.bMaximized);
        }

        bool Fields(FWpLayoutFloatingPanel& Value)
        {
            return Key(TEXT("layoutKey"), Value.LayoutKey) &&
                ChildObject(TEXT("placement"), Value.Placement);
        }

        bool Fields(FWpLayoutSplitNode& Value)
        {
            return Integer(TEXT("parentIndex"), Value.ParentIndex) &&
                Key(TEXT("layoutKey"), Value.LayoutKey) &&
                Boolean(TEXT("horizontal"), Value.bHorizontal) &&
                Number(TEXT("weight"), Value.Weight) &&
                Boolean(TEXT("collapsed"), Value.bCollapsed);
        }

        bool Fields(FWpLayoutGroup& Value)
        {
            FString Title = bReading ? FString() : Value.Title.ToString();
            int32 Side = static_cast<int32>(Value.Side);
            if (!String(TEXT("title"), Title) || !Integer(TEXT("side"), Side) ||
                Side < static_cast<int32>(EWpDockSide::Left) || Side > static_cast<int32>(EWpDockSide::Bottom) ||
                !Boolean(TEXT("floating"), Value.bFloating) ||
                !Boolean(TEXT("hasDockSide"), Value.bHasDockSide) ||
                !Boolean(TEXT("collapsed"), Value.bCollapsed) ||
                (Value.bFloating && !ChildObject(TEXT("placement"), Value.Placement)) ||
                !Array(TEXT("nodes"), Value.Nodes))
            {
                return false;
            }
            if (bReading)
            {
                Value.Title = FText::FromString(MoveTemp(Title));
                Value.Side = static_cast<EWpDockSide>(Side);
            }
            return true;
        }

        bool Fields(FWpWorkspaceLayoutSnapshot& Value)
        {
            return Boolean(TEXT("hasDockLayoutPanel"), Value.bHasDockLayoutPanel) &&
                ChildObject(TEXT("preferredSideWidths"), Value.PreferredSideWidths) &&
                ChildObject(TEXT("preferredRowHeights"), Value.PreferredRowHeights) &&
                Boolean(TEXT("topOwnsRightCorner"), Value.bTopOwnsRightCorner) &&
                Array(TEXT("groups"), Value.Groups) &&
                Array(TEXT("floatingPanels"), Value.FloatingPanels);
        }

        bool Fields(FPreset& Value)
        {
            return String(TEXT("name"), Value.Name) && ChildObject(TEXT("snapshot"), Value.Snapshot);
        }

        FJsonObject& Object;
        const bool bReading;
    };

    FWpWindowResult ReadFile(const FString& Path, TArray<FPreset>& Out)
    {
        IPlatformFile& Files = FPlatformFileManager::Get().GetPlatformFile();
        TUniquePtr<FArchive> File(IFileManager::Get().CreateFileReader(*Path, FILEREAD_Silent));
        if (!File)
        {
            return Files.FileExists(*Path) || Files.DirectoryExists(*Path)
                ? Result(EWpWindowResultCode::InternalError, TEXT("Could not open the workspace preset file."))
                : Result(EWpWindowResultCode::Success);
        }
        if (File->TotalSize() > MaxFileBytes)
        {
            return Result(EWpWindowResultCode::InvalidState, TEXT("The workspace preset file exceeds 4 MiB."));
        }

        FString Text;
        if (!FFileHelper::LoadFileToString(Text, *File) || File->IsError())
        {
            return Result(EWpWindowResultCode::InternalError, TEXT("Could not read the workspace preset file."));
        }
        File.Reset();
        TSharedPtr<FJsonObject> Root;
        if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root)
        {
            return Result(EWpWindowResultCode::InvalidState, TEXT("The workspace preset file contains invalid JSON."));
        }

        FPresetJson Reader(*Root, true);
        int32 Version = 0;
        if (!Reader.Integer(TEXT("schemaVersion"), Version) || Version != SchemaVersion)
        {
            return Result(EWpWindowResultCode::InvalidState, TEXT("The workspace preset schema version is unsupported."));
        }
        if (!Reader.Array(TEXT("presets"), Out))
        {
            return Result(EWpWindowResultCode::InvalidState, TEXT("The workspace preset file has missing or invalid fields."));
        }

        TSet<FString> Names;
        for (const FPreset& Preset : Out)
        {
            if (!IsPresetName(Preset.Name) || Names.Contains(Preset.Name) || !ValidSnapshot(Preset.Snapshot))
            {
                return Result(EWpWindowResultCode::InvalidState,
                    TEXT("The workspace preset file contains a duplicate name or invalid layout."));
            }
            Names.Add(Preset.Name);
        }
        return Result(EWpWindowResultCode::Success);
    }

    FPreset* FindPreset(TArray<FPreset>& Presets, const FString& Name)
    {
        return Presets.FindByPredicate([&Name](const FPreset& Preset)
        {
            return Preset.Name.Equals(Name, ESearchCase::IgnoreCase);
        });
    }
}

FString WpWorkspaceLayoutPresets::DefaultPath()
{
    return FPaths::ConvertRelativePathToFull(
        FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WindowingPlugin/WorkspaceLayouts.json")));
}

FWpWindowResult WpWorkspaceLayoutPresets::Save(
    const FString& Path, const FString& Name, const FWpWorkspaceLayoutSnapshot& Snapshot)
{
#if PLATFORM_WINDOWS
    const FString PresetName = Name.TrimStartAndEnd();
    if (!IsPresetName(PresetName) || !ValidSnapshot(Snapshot))
    {
        return Result(EWpWindowResultCode::InvalidState, TEXT("Provide a preset name and a valid workspace snapshot."));
    }

    IPlatformFile& Files = FPlatformFileManager::Get().GetPlatformFile();
    const FString Directory = FPaths::GetPath(Path);
    if (!Files.DirectoryExists(*Directory) && !Files.CreateDirectoryTree(*Directory))
    {
        return Result(EWpWindowResultCode::InternalError, TEXT("Could not create the workspace preset directory."));
    }

    // Keep the lock file in place so every writer locks the same path.
    const FString LockPath = Path + TEXT(".lock");
    const HANDLE Lock = ::CreateFileW(*LockPath, GENERIC_WRITE, 0, nullptr,
        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (Lock == INVALID_HANDLE_VALUE)
    {
        return Result(EWpWindowResultCode::InternalError, TEXT("Could not lock the workspace preset file for saving."));
    }
    ON_SCOPE_EXIT { ::CloseHandle(Lock); };

    TArray<FPreset> Presets;
    const FWpWindowResult Loaded = ReadFile(Path, Presets);
    if (!Loaded.IsSuccess())
    {
        return Loaded;
    }
    if (FPreset* Existing = FindPreset(Presets, PresetName))
    {
        Existing->Snapshot = Snapshot;
    }
    else
    {
        Presets.Add({PresetName, Snapshot});
    }

    const auto Root = MakeShared<FJsonObject>();
    FPresetJson Writer(*Root, false);
    int32 Version = SchemaVersion;
    FString Text;
    if (!Writer.Integer(TEXT("schemaVersion"), Version) || !Writer.Array(TEXT("presets"), Presets) ||
        !FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Text)))
    {
        return Result(EWpWindowResultCode::InternalError, TEXT("Could not encode the workspace presets."));
    }
    if (FTCHARToUTF8(*Text, Text.Len()).Length() > MaxFileBytes)
    {
        return Result(EWpWindowResultCode::InvalidState, TEXT("The workspace preset file would exceed 4 MiB."));
    }

    const FString Temp = Path + TEXT(".tmp");
    ON_SCOPE_EXIT { Files.DeleteFile(*Temp); };
    if (!FFileHelper::SaveStringToFile(Text, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) ||
        !::MoveFileExW(*Temp, *Path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        return Result(EWpWindowResultCode::InternalError, TEXT("Could not write the workspace preset file."));
    }
    return Result(EWpWindowResultCode::Success);
#else
    return Result(EWpWindowResultCode::UnsupportedPlatform, TEXT("Workspace preset storage requires Windows."));
#endif
}

FWpWindowResult WpWorkspaceLayoutPresets::List(const FString& Path, TArray<FString>& OutNames)
{
    OutNames.Reset();
    TArray<FPreset> Presets;
    const FWpWindowResult Loaded = ReadFile(Path, Presets);
    if (Loaded.IsSuccess())
    {
        for (FPreset& Preset : Presets)
        {
            OutNames.Add(MoveTemp(Preset.Name));
        }
        OutNames.Sort([](const FString& A, const FString& B)
        {
            return A.Compare(B, ESearchCase::IgnoreCase) < 0;
        });
    }
    return Loaded;
}

FWpWindowResult WpWorkspaceLayoutPresets::Read(
    const FString& Path, const FString& Name, FWpWorkspaceLayoutSnapshot& OutSnapshot)
{
    OutSnapshot = {};
    const FString PresetName = Name.TrimStartAndEnd();
    if (!IsPresetName(PresetName))
    {
        return Result(EWpWindowResultCode::InvalidState, TEXT("Provide a valid workspace preset name."));
    }
    TArray<FPreset> Presets;
    const FWpWindowResult Loaded = ReadFile(Path, Presets);
    if (!Loaded.IsSuccess())
    {
        return Loaded;
    }
    if (FPreset* Preset = FindPreset(Presets, PresetName))
    {
        OutSnapshot = MoveTemp(Preset->Snapshot);
        return Result(EWpWindowResultCode::Success);
    }
    return Result(EWpWindowResultCode::NotFound, TEXT("The named workspace preset was not found."));
}
