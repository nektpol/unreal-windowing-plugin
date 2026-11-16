// Developed by Neko Creative Technologies

#include "Presentation/WpHeaderAppearanceStorage.h"

#include "Dom/JsonObject.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace
{
	constexpr int32 HeaderAppearanceVersion = 1;
	constexpr int64 MaxAppearanceFileBytes = 16 * 1024;

	constexpr struct FNumberField
	{
		const TCHAR* Name;
		float FWpHeaderAppearance::* Member;
	} NumberFields[] = {
		{TEXT("titleSize"), &FWpHeaderAppearance::TitleSize},
		{TEXT("minimumHeight"), &FWpHeaderAppearance::MinimumHeight},
		{TEXT("horizontalPadding"), &FWpHeaderAppearance::HorizontalPadding},
		{TEXT("verticalPadding"), &FWpHeaderAppearance::VerticalPadding},
		{TEXT("buttonSize"), &FWpHeaderAppearance::ButtonSize},
		{TEXT("buttonGap"), &FWpHeaderAppearance::ButtonGap},
		{TEXT("iconSize"), &FWpHeaderAppearance::IconSize},
	};

	constexpr struct FColorField
	{
		const TCHAR* Name;
		FLinearColor FWpHeaderAppearance::* Member;
	} ColorFields[] = {
		{TEXT("titleColor"), &FWpHeaderAppearance::TitleColor},
		{TEXT("iconColor"), &FWpHeaderAppearance::IconColor},
		{TEXT("barColor"), &FWpHeaderAppearance::BarColor},
		{TEXT("buttonNormalColor"), &FWpHeaderAppearance::ButtonNormalColor},
		{TEXT("buttonHoveredColor"), &FWpHeaderAppearance::ButtonHoveredColor},
		{TEXT("buttonPressedColor"), &FWpHeaderAppearance::ButtonPressedColor},
	};

	FWpWindowResult StorageResult(EWpWindowResultCode Code, FString Message = {})
	{
		FWpWindowResult Result;
		Result.Code = Code;
		Result.Message = MoveTemp(Message);
		return Result;
	}

	FWpWindowResult InvalidField(const TCHAR* Field)
	{
		return StorageResult(EWpWindowResultCode::InvalidState,
			FString::Printf(TEXT("Invalid or missing header appearance field: %s."), Field));
	}

	bool TryReadFontPath(const FString& Text, FSoftObjectPath& Out)
	{
		if (Text.IsEmpty())
		{
			Out.Reset();
			return true;
		}
		if (!FPackageName::IsValidObjectPath(Text))
		{
			return false;
		}
		Out = FSoftObjectPath(Text);
		return Out.IsAsset();
	}

	bool ReadFloat(const FJsonObject& Object, const TCHAR* Name, float& Out)
	{
		double Value = 0;
		if (!Object.HasTypedField<EJson::Number>(Name) || !Object.TryGetNumberField(Name, Value) ||
			!FMath::IsFinite(Value) || FMath::Abs(Value) > MAX_flt)
		{
			return false;
		}
		Out = static_cast<float>(Value);
		return true;
	}

	TSharedRef<FJsonObject> WriteColor(const FLinearColor& Color)
	{
		const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("r"), Color.R);
		Object->SetNumberField(TEXT("g"), Color.G);
		Object->SetNumberField(TEXT("b"), Color.B);
		Object->SetNumberField(TEXT("a"), Color.A);
		return Object;
	}

	bool ReadColor(const FJsonObject& Root, const TCHAR* Name, FLinearColor& Out)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		return Root.TryGetObjectField(Name, Object) && Object && Object->IsValid() &&
			ReadFloat(**Object, TEXT("r"), Out.R) && ReadFloat(**Object, TEXT("g"), Out.G) &&
			ReadFloat(**Object, TEXT("b"), Out.B) && ReadFloat(**Object, TEXT("a"), Out.A);
	}
}

FString WpHeaderAppearanceStorage::DefaultPath()
{
	return FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("WindowingPlugin/HeaderAppearance.json")));
}

FWpWindowResult WpHeaderAppearanceStorage::Save(const FString& Path, const FWpHeaderAppearance& Profile)
{
#if PLATFORM_WINDOWS
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("schemaVersion"), HeaderAppearanceVersion);
	const FString FontPath = Profile.TitleFont.ToSoftObjectPath().ToString();
	FSoftObjectPath ParsedFont;
	if (!TryReadFontPath(FontPath, ParsedFont))
	{
		return InvalidField(TEXT("titleFont"));
	}
	Root->SetStringField(TEXT("titleFont"), FontPath);
	Root->SetBoolField(TEXT("overrideButtonColors"), Profile.bOverrideButtonColors);
	for (const FNumberField& Field : NumberFields)
	{
		Root->SetNumberField(Field.Name, Profile.*Field.Member);
	}
	for (const FColorField& Field : ColorFields)
	{
		Root->SetObjectField(Field.Name, WriteColor(Profile.*Field.Member));
	}

	FString Text;
	if (!FJsonSerializer::Serialize(Root, TJsonWriterFactory<>::Create(&Text)))
	{
		return StorageResult(EWpWindowResultCode::InternalError, TEXT("Could not encode header appearance."));
	}

	IPlatformFile& Files = FPlatformFileManager::Get().GetPlatformFile();
	const FString Directory = FPaths::GetPath(Path);
	if (!Files.DirectoryExists(*Directory) && !Files.CreateDirectoryTree(*Directory))
	{
		return StorageResult(EWpWindowResultCode::InternalError, TEXT("Could not create the header appearance directory."));
	}

	const FString Temp = Path + TEXT(".") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".tmp");
	ON_SCOPE_EXIT { Files.DeleteFile(*Temp); };
	if (!FFileHelper::SaveStringToFile(Text, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) ||
		!::MoveFileExW(*Temp, *Path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
	{
		return StorageResult(EWpWindowResultCode::InternalError, TEXT("Could not write the header appearance file."));
	}
	return StorageResult(EWpWindowResultCode::Success);
#else
	return StorageResult(EWpWindowResultCode::UnsupportedPlatform, TEXT("Header appearance storage requires Windows."));
#endif
}

FWpWindowResult WpHeaderAppearanceStorage::Load(const FString& Path, FWpHeaderAppearance& OutProfile)
{
	IPlatformFile& Files = FPlatformFileManager::Get().GetPlatformFile();
	const int64 Size = Files.FileSize(*Path);
	if (Size < 0)
	{
		if (Files.FileExists(*Path) || Files.DirectoryExists(*Path))
		{
			return StorageResult(EWpWindowResultCode::InternalError, TEXT("Could not read the header appearance file."));
		}
		return StorageResult(EWpWindowResultCode::NotFound, TEXT("There is no saved header appearance."));
	}
	if (Size > MaxAppearanceFileBytes)
	{
		return StorageResult(EWpWindowResultCode::InvalidState, TEXT("The header appearance file is too large."));
	}

	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		return StorageResult(EWpWindowResultCode::InternalError, TEXT("Could not read the header appearance file."));
	}
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root)
	{
		return StorageResult(EWpWindowResultCode::InvalidState, TEXT("The header appearance file contains invalid JSON."));
	}

	double Version = 0;
	if (!Root->HasTypedField<EJson::Number>(TEXT("schemaVersion")) ||
		!Root->TryGetNumberField(TEXT("schemaVersion"), Version))
	{
		return InvalidField(TEXT("schemaVersion"));
	}
	if (Version != HeaderAppearanceVersion)
	{
		return StorageResult(EWpWindowResultCode::InvalidState, TEXT("The header appearance schema version is unsupported."));
	}

	FWpHeaderAppearance Candidate;
	FString FontPath;
	FSoftObjectPath ParsedFont;
	if (!Root->HasTypedField<EJson::String>(TEXT("titleFont")) ||
		!Root->TryGetStringField(TEXT("titleFont"), FontPath) ||
		!TryReadFontPath(FontPath, ParsedFont))
	{
		return InvalidField(TEXT("titleFont"));
	}
	Candidate.TitleFont = TSoftObjectPtr<UFont>(ParsedFont);
	if (!Root->HasTypedField<EJson::Boolean>(TEXT("overrideButtonColors")) ||
		!Root->TryGetBoolField(TEXT("overrideButtonColors"), Candidate.bOverrideButtonColors))
	{
		return InvalidField(TEXT("overrideButtonColors"));
	}
	for (const FNumberField& Field : NumberFields)
	{
		if (!ReadFloat(*Root, Field.Name, Candidate.*Field.Member))
		{
			return InvalidField(Field.Name);
		}
	}
	for (const FColorField& Field : ColorFields)
	{
		if (!ReadColor(*Root, Field.Name, Candidate.*Field.Member))
		{
			return InvalidField(Field.Name);
		}
	}

	OutProfile = MoveTemp(Candidate);
	return StorageResult(EWpWindowResultCode::Success);
}