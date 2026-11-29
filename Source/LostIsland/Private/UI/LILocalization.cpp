// Copyright LOST ISLAND Team. All Rights Reserved.

#include "UI/LILocalization.h"

#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "HAL/PlatformMisc.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Internationalization/TextLocalizationResource.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace LILocalizationPrivate
{
	/** Content/Translations/LostIsland.tsv (staged with the game, see DefaultGame.ini). */
	FString GetTablePath()
	{
		return FPaths::ProjectContentDir() / TEXT("Translations/LostIsland.tsv");
	}

	/** How much bigger the medium font must be drawn to look like the large font. */
	constexpr float MediumToLargeScale = 2.f;

	FString Unescape(const FString& In)
	{
		FString Out = In;
		Out.ReplaceInline(TEXT("\\n"), TEXT("\n"), ESearchCase::CaseSensitive);
		Out.ReplaceInline(TEXT("\\t"), TEXT("\t"), ESearchCase::CaseSensitive);
		return Out;
	}
}

FLILocalization& FLILocalization::Get()
{
	static FLILocalization Instance;
	return Instance;
}

FLILocalization::FLILocalization()
{
	LoadTable();
}

void FLILocalization::LoadTable()
{
	Codes.Reset();
	Names.Reset();
	Rows.Reset();

	FString File;
	const FString Path = LILocalizationPrivate::GetTablePath();
	if (FFileHelper::LoadFileToString(File, *Path))
	{
		TArray<FString> Lines;
		File.ParseIntoArrayLines(Lines, /*bCullEmpty*/ true);
		for (const FString& Line : Lines)
		{
			TArray<FString> Cells;
			Line.ParseIntoArray(Cells, TEXT("\t"), /*bCullEmpty*/ false);
			if (Cells.Num() < 3)
			{
				continue;
			}
			if (Codes.Num() == 0)
			{
				// Header: Namespace, Key, en, ro, ru, ...
				for (int32 Index = 2; Index < Cells.Num(); ++Index)
				{
					Codes.Add(Cells[Index].TrimStartAndEnd().ToLower());
				}
				continue;
			}
			if (Cells[0] == TEXT("#Name"))
			{
				for (int32 Index = 2; Index < Cells.Num(); ++Index)
				{
					Names.Add(Cells[Index].TrimStartAndEnd());
				}
				continue;
			}
			if (Cells[0].StartsWith(TEXT("#")) || Cells[0].IsEmpty() || Cells[1].IsEmpty())
			{
				continue; // comment
			}
			FRow& Row = Rows.AddDefaulted_GetRef();
			Row.Namespace = Cells[0];
			Row.Key = Cells[1];
			for (int32 Index = 2; Index < Cells.Num(); ++Index)
			{
				Row.Texts.Add(LILocalizationPrivate::Unescape(Cells[Index]));
			}
		}
		UE_LOG(LogTemp, Log, TEXT("LostIsland: %d translated texts, %d languages (%s)"), Rows.Num(), Codes.Num(), *Path);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("LostIsland: no translation file at %s, the game stays in English"), *Path);
	}

	// English is always there, as the first language.
	if (Codes.Num() == 0 || Codes[0] != TEXT("en"))
	{
		Codes.Insert(TEXT("en"), 0);
		Names.Insert(TEXT("English"), 0);
		for (FRow& Row : Rows)
		{
			Row.Texts.Insert(Row.Texts.Num() > 0 ? Row.Texts[0] : FString(), 0);
		}
	}
	while (Names.Num() < Codes.Num())
	{
		Names.Add(Codes[Names.Num()]);
	}
}

const FString& FLILocalization::GetLanguageCode(int32 Index) const
{
	return Codes.IsValidIndex(Index) ? Codes[Index] : Codes[0];
}

const FString& FLILocalization::GetLanguageName(int32 Index) const
{
	return Names.IsValidIndex(Index) ? Names[Index] : Names[0];
}

int32 FLILocalization::FindLanguage(const FString& Code) const
{
	const FString Wanted = Code.TrimStartAndEnd().ToLower();
	for (int32 Index = 0; Index < Codes.Num(); ++Index)
	{
		if (Codes[Index] == Wanted)
		{
			return Index;
		}
	}
	return INDEX_NONE;
}

FString FLILocalization::GetSystemLanguage() const
{
	// e.g. "ro-MD", "ru-RU", "de-DE", "pt_BR"
	FString System = FPlatformMisc::GetDefaultLanguage().ToLower();
	System.ReplaceInline(TEXT("_"), TEXT("-"));
	if (FindLanguage(System) != INDEX_NONE)
	{
		return System;
	}
	FString Base, Region;
	if (System.Split(TEXT("-"), &Base, &Region) && FindLanguage(Base) != INDEX_NONE)
	{
		return Base;
	}
	return TEXT("en");
}

void FLILocalization::SetLanguage(const FString& Code)
{
	int32 LanguageIndex = FindLanguage(Code);
	if (LanguageIndex == INDEX_NONE)
	{
		LanguageIndex = 0;
	}
	const FString& NewCode = Codes[LanguageIndex];
	if (NewCode == Current && (bAppliedOnce || LanguageIndex == 0))
	{
		return; // already showing it (English needs nothing until another language was used)
	}

	// Every known text, with the chosen language's string (or the English source when it has no translation).
	FTextLocalizationResource Resource;
	for (const FRow& Row : Rows)
	{
		if (Row.Texts.Num() == 0 || Row.Texts[0].IsEmpty())
		{
			continue;
		}
		const FString& Source = Row.Texts[0];
		const bool bHasTranslation = Row.Texts.IsValidIndex(LanguageIndex) && !Row.Texts[LanguageIndex].IsEmpty();
		Resource.AddEntry(FTextId(FTextKey(*Row.Namespace), FTextKey(*Row.Key)), FString(Source),
			FString(bHasTranslation ? Row.Texts[LanguageIndex] : Source), 0);
	}
	FTextLocalizationManager::Get().UpdateFromLocalizationResource(Resource);

	Current = NewCode;
	bAppliedOnce = true;
	UE_LOG(LogTemp, Log, TEXT("LostIsland: language set to %s (%s)"), *Current, *Names[LanguageIndex]);
}

UFont* FLILocalization::GetTitleFont(float& InOutScale)
{
	if (!GEngine)
	{
		return nullptr;
	}
	if (Get().Current == TEXT("en"))
	{
		return GEngine->GetLargeFont();
	}
	InOutScale *= LILocalizationPrivate::MediumToLargeScale;
	return GEngine->GetMediumFont();
}
