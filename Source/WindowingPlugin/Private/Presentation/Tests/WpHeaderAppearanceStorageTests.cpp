// Developed by Neko Creative Technologies

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS

#include "HAL/PlatformFileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Presentation/WpHeaderAppearanceState.h"
#include "Presentation/WpHeaderAppearanceStorage.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWpHeaderAppearanceStorageTest, "WindowingPlugin.M63.HeaderAppearanceStorage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWpHeaderAppearanceStorageTest::RunTest(const FString&)
{
	using namespace WpHeaderAppearanceStorage;
	IPlatformFile& Files = FPlatformFileManager::Get().GetPlatformFile();
	const FString Directory = FPaths::Combine(FPaths::ProjectIntermediateDir(), TEXT("WindowingPluginTests"));
	const FString Path = FPaths::ConvertRelativePathToFull(FPaths::Combine(
		Directory, FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".json")));
	ON_SCOPE_EXIT { Files.DeleteFile(*Path); };

	FWpHeaderAppearance Loaded;
	Loaded.TitleSize = 25.f;
	TestTrue(TEXT("Missing file reports NotFound"), Load(Path, Loaded).Code == EWpWindowResultCode::NotFound);
	TestEqual(TEXT("Missing file leaves the output unchanged"), Loaded.TitleSize, 25.f);

	FWpHeaderAppearance Profile;
	Profile.TitleSize = 22.f;
	Profile.MinimumHeight = 48.f;
	Profile.HorizontalPadding = 6.f;
	Profile.VerticalPadding = 4.f;
	Profile.ButtonSize = 32.f;
	Profile.ButtonGap = 3.f;
	Profile.IconSize = 18.f;
	Profile.TitleColor = FLinearColor::Yellow;
	Profile.IconColor = FLinearColor(0.f, 1.f, 1.f, 1.f);
	Profile.BarColor = FLinearColor::Black;
	Profile.bOverrideButtonColors = true;
	Profile.ButtonNormalColor = FLinearColor::Blue;
	Profile.ButtonHoveredColor = FLinearColor::Green;
	Profile.ButtonPressedColor = FLinearColor::Red;
	Profile.TitleFont = TSoftObjectPtr<UFont>(FSoftObjectPath(TEXT("/Game/TestFont.TestFont")));

	if (!TestTrue(TEXT("Save appearance"), Save(Path, Profile).IsSuccess()) ||
		!TestTrue(TEXT("Load appearance"), Load(Path, Loaded).IsSuccess()))
	{
		return false;
	}
	TestTrue(TEXT("Font asset path round-trips"), Loaded.TitleFont == Profile.TitleFont);
	TestEqual(TEXT("Title size"), Loaded.TitleSize, Profile.TitleSize);
	TestEqual(TEXT("Minimum height"), Loaded.MinimumHeight, Profile.MinimumHeight);
	TestEqual(TEXT("Horizontal padding"), Loaded.HorizontalPadding, Profile.HorizontalPadding);
	TestEqual(TEXT("Vertical padding"), Loaded.VerticalPadding, Profile.VerticalPadding);
	TestEqual(TEXT("Button size"), Loaded.ButtonSize, Profile.ButtonSize);
	TestEqual(TEXT("Button gap"), Loaded.ButtonGap, Profile.ButtonGap);
	TestEqual(TEXT("Icon size"), Loaded.IconSize, Profile.IconSize);
	TestEqual(TEXT("Title color"), Loaded.TitleColor, Profile.TitleColor);
	TestEqual(TEXT("Icon color"), Loaded.IconColor, Profile.IconColor);
	TestEqual(TEXT("Bar color"), Loaded.BarColor, Profile.BarColor);
	TestTrue(TEXT("Button colors enabled"), Loaded.bOverrideButtonColors);
	TestEqual(TEXT("Normal color"), Loaded.ButtonNormalColor, Profile.ButtonNormalColor);
	TestEqual(TEXT("Hovered color"), Loaded.ButtonHoveredColor, Profile.ButtonHoveredColor);
	TestEqual(TEXT("Pressed color"), Loaded.ButtonPressedColor, Profile.ButtonPressedColor);

	Profile.TitleFont.Reset();
	Profile.TitleSize = 19.f;
	Profile.BarColor = FLinearColor::Blue;
	if (!TestTrue(TEXT("Save replaces the existing file"), Save(Path, Profile).IsSuccess()) ||
		!TestTrue(TEXT("Load the replacement"), Load(Path, Loaded).IsSuccess()))
	{
		return false;
	}
	FWpHeaderAppearanceState State;
	TestTrue(TEXT("The loaded values apply through the runtime validator"), State.Apply(Loaded).IsSuccess());
	TestTrue(TEXT("Empty font restores the default font"), Loaded.TitleFont.IsNull());
	TestEqual(TEXT("Replacement title size"), State.Get().TitleSize, 19.f);
	TestEqual(TEXT("Replacement bar color"), State.Get().BarColor, Profile.BarColor);

	FWpHeaderAppearance InvalidFont = Profile;
	InvalidFont.TitleSize = 29.f;
	InvalidFont.TitleFont = TSoftObjectPtr<UFont>(FSoftObjectPath(TEXT("/Game/TestFont.TestFont:EmbeddedFont")));
	TestTrue(TEXT("Save rejects a font subobject path"),
		Save(Path, InvalidFont).Code == EWpWindowResultCode::InvalidState);
	TestTrue(TEXT("Rejected save leaves the previous profile readable"), Load(Path, Loaded).IsSuccess());
	TestEqual(TEXT("Rejected save preserves the previous file"), Loaded.TitleSize, 19.f);

	const TCHAR* InvalidFiles[] = {
		TEXT("{"),
		TEXT("{\"schemaVersion\":2}"),
		TEXT("{\"schemaVersion\":1}"),
		TEXT("{\"schemaVersion\":\"1\"}"),
	};
	for (const TCHAR* Invalid : InvalidFiles)
	{
		if (!TestTrue(TEXT("Write an invalid file"), FFileHelper::SaveStringToFile(Invalid, *Path)))
		{
			return false;
		}
		TestTrue(FString::Printf(TEXT("Reject invalid file %s"), Invalid),
			Load(Path, Loaded).Code == EWpWindowResultCode::InvalidState);
		TestEqual(TEXT("Rejected file leaves output unchanged"), Loaded.TitleSize, 19.f);
	}
	return true;
}

#endif