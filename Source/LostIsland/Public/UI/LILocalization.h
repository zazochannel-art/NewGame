// Copyright LOST ISLAND Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UFont;

/**
 * FLILocalization
 *
 * The game's languages. All player-facing text is written in C++ as LOCTEXT with an English source; the
 * translations live in one UTF-8 tab-separated file, Content/Translations/LostIsland.tsv (one row per text,
 * one column per language; edit it in a spreadsheet or text editor, Tools/Localization/update_translations.py
 * adds rows for new texts). Picking a language feeds that column to the engine's text localization manager,
 * so every LOCTEXT on screen (HUD, menu, prompts, item names, messages) switches at once, without a restart
 * and without changing the engine/editor culture.
 *
 * A text whose English in the file no longer matches the code (or with an empty cell) stays in English.
 */
class LOSTISLAND_API FLILocalization
{
public:
	static FLILocalization& Get();

	/** Languages from the file's header; index 0 is always English ("en"). */
	int32 GetNumLanguages() const { return Codes.Num(); }
	const FString& GetLanguageCode(int32 Index) const;
	/** The language's own name ("Română", "Русский", ...). */
	const FString& GetLanguageName(int32 Index) const;
	int32 FindLanguage(const FString& Code) const;

	/** The operating system's language if the game has it, else "en". */
	FString GetSystemLanguage() const;

	/** Show every game text in this language (a code from the file, e.g. "ro"); unknown codes fall back to English. */
	void SetLanguage(const FString& Code);
	const FString& GetCurrentLanguage() const { return Current; }

	/**
	 * The font for big titles. English keeps the engine's large (distance field) font; other languages use the
	 * medium font scaled up, because the large font only has basic Latin letters (no ă, ș, ț, Cyrillic...).
	 * InOutScale is the scale meant for the large font and is adjusted to match.
	 */
	static UFont* GetTitleFont(float& InOutScale);

private:
	FLILocalization();
	void LoadTable();

	struct FRow
	{
		FString Namespace;
		FString Key;
		/** One per language, same order as Codes; [0] is the English source. */
		TArray<FString> Texts;
	};

	TArray<FString> Codes;
	TArray<FString> Names;
	TArray<FRow> Rows;
	FString Current = TEXT("en");
	bool bAppliedOnce = false;
};
