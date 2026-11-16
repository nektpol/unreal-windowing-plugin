// Developed by Neko Creative Technologies

#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPtr.h"
#include "WpHeaderAppearance.generated.h"

class UFont;

USTRUCT(BlueprintType)
struct WINDOWINGPLUGIN_API FWpHeaderAppearance
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Windowing|Header")
	TSoftObjectPtr<UFont> TitleFont;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Windowing|Header")
	float TitleSize = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Windowing|Header")
	FLinearColor TitleColor = FLinearColor(0.75f, 0.75f, 0.75f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Windowing|Header")
	FLinearColor IconColor = FLinearColor(0.75f, 0.75f, 0.75f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Windowing|Header")
	FLinearColor BarColor = FLinearColor::Black;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Windowing|Header")
	float MinimumHeight = 26.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Windowing|Header")
	float HorizontalPadding = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Windowing|Header")
	float VerticalPadding = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Windowing|Header")
	float ButtonSize = 26.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Windowing|Header")
	float ButtonGap = 2.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Windowing|Header")
	float IconSize = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Windowing|Header")
	bool bOverrideButtonColors = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Windowing|Header", meta=(EditCondition="bOverrideButtonColors"))
	FLinearColor ButtonNormalColor = FLinearColor(0.035f, 0.035f, 0.035f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Windowing|Header", meta=(EditCondition="bOverrideButtonColors"))
	FLinearColor ButtonHoveredColor = FLinearColor(0.085f, 0.085f, 0.085f, 1.f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Windowing|Header", meta=(EditCondition="bOverrideButtonColors"))
	FLinearColor ButtonPressedColor = FLinearColor(0.13f, 0.13f, 0.13f, 1.f);
};
