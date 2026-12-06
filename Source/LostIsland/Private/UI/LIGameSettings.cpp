// Copyright LOST ISLAND Team. All Rights Reserved.

#include "UI/LIGameSettings.h"

#include "UI/LILocalization.h"

#include "HAL/IConsoleManager.h"
#include "Misc/ConfigCacheIni.h"

namespace
{
	const TCHAR* SettingsSection = TEXT("LostIsland.Settings");
}

FLIGameSettings& FLIGameSettings::Get()
{
	static FLIGameSettings Settings;
	static bool bLoaded = false;
	if (!bLoaded)
	{
		bLoaded = true;
		Settings.Load();
		Settings.Apply();
	}
	return Settings;
}

FString FLIGameSettings::SanitizePlayerName(const FString& InName)
{
	// Letters (any alphabet), digits, space, - and _; at most 20 characters. Keeps URLs and the HUD tidy.
	FString Out;
	for (const TCHAR Char : InName.TrimStartAndEnd())
	{
		if (FChar::IsAlnum(Char) || Char == TEXT(' ') || Char == TEXT('-') || Char == TEXT('_'))
		{
			Out.AppendChar(Char);
		}
		if (Out.Len() >= 20)
		{
			break;
		}
	}
	return Out.TrimStartAndEnd();
}

void FLIGameSettings::Load()
{
	if (!GConfig)
	{
		return;
	}
	GConfig->GetFloat(SettingsSection, TEXT("MouseSensitivity"), MouseSensitivity, GGameUserSettingsIni);
	GConfig->GetBool(SettingsSection, TEXT("InvertY"), bInvertY, GGameUserSettingsIni);
	GConfig->GetFloat(SettingsSection, TEXT("FieldOfView"), FieldOfView, GGameUserSettingsIni);
	GConfig->GetFloat(SettingsSection, TEXT("RenderScale"), RenderScale, GGameUserSettingsIni);
	GConfig->GetBool(SettingsSection, TEXT("ShowFps"), bShowFps, GGameUserSettingsIni);
	if (!GConfig->GetString(SettingsSection, TEXT("Language"), Language, GGameUserSettingsIni) || Language.IsEmpty())
	{
		Language = FLILocalization::Get().GetSystemLanguage();
	}

	GConfig->GetString(SettingsSection, TEXT("PlayerName"), PlayerName, GGameUserSettingsIni);
	GConfig->GetString(SettingsSection, TEXT("LastJoinAddress"), LastJoinAddress, GGameUserSettingsIni);
	GConfig->GetBool(SettingsSection, TEXT("ChaosPhysics"), bChaosPhysics, GGameUserSettingsIni);
	PlayerName = SanitizePlayerName(PlayerName);
	if (PlayerName.IsEmpty())
	{
		PlayerName = FString::Printf(TEXT("Farmer%d"), FMath::RandRange(100, 999));
		GConfig->SetString(SettingsSection, TEXT("PlayerName"), *PlayerName, GGameUserSettingsIni);
	}

	MouseSensitivity = FMath::Clamp(MouseSensitivity, 0.1f, 3.f);
	FieldOfView = FMath::Clamp(FieldOfView, 60.f, 120.f);
	RenderScale = FMath::Clamp(RenderScale, 50.f, 100.f);
}

void FLIGameSettings::Save() const
{
	if (!GConfig)
	{
		return;
	}
	GConfig->SetFloat(SettingsSection, TEXT("MouseSensitivity"), MouseSensitivity, GGameUserSettingsIni);
	GConfig->SetBool(SettingsSection, TEXT("InvertY"), bInvertY, GGameUserSettingsIni);
	GConfig->SetFloat(SettingsSection, TEXT("FieldOfView"), FieldOfView, GGameUserSettingsIni);
	GConfig->SetFloat(SettingsSection, TEXT("RenderScale"), RenderScale, GGameUserSettingsIni);
	GConfig->SetBool(SettingsSection, TEXT("ShowFps"), bShowFps, GGameUserSettingsIni);
	GConfig->SetString(SettingsSection, TEXT("Language"), *Language, GGameUserSettingsIni);
	GConfig->SetString(SettingsSection, TEXT("PlayerName"), *PlayerName, GGameUserSettingsIni);
	GConfig->SetString(SettingsSection, TEXT("LastJoinAddress"), *LastJoinAddress, GGameUserSettingsIni);
	GConfig->SetBool(SettingsSection, TEXT("ChaosPhysics"), bChaosPhysics, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

void FLIGameSettings::Apply() const
{
	if (IConsoleVariable* ScreenPercentage = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))
	{
		ScreenPercentage->Set(RenderScale, ECVF_SetByGameSetting);
	}
	FLILocalization::Get().SetLanguage(Language);
}
