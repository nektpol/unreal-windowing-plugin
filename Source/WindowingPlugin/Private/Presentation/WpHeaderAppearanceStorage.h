// Developed by Neko Creative Technologies

#pragma once

#include "WpHeaderAppearance.h"
#include "WpWindowTypes.h"

namespace WpHeaderAppearanceStorage
{
	FString DefaultPath();
	FWpWindowResult Save(const FString& Path, const FWpHeaderAppearance& Profile);
	FWpWindowResult Load(const FString& Path, FWpHeaderAppearance& OutProfile);
}