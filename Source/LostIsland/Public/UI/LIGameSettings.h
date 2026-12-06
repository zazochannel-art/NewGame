// Copyright LOST ISLAND Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * FLIGameSettings
 *
 * The player's own (per machine) gameplay settings that the engine's UGameUserSettings does not cover:
 * language, mouse sensitivity, invert Y, field of view, render scale and the FPS counter.
 * Stored in GameUserSettings.ini, section [LostIsland.Settings]; loaded on first use.
 * Graphics (quality, window mode, resolution, VSync, frame limit) live in UGameUserSettings.
 */
struct LOSTISLAND_API FLIGameSettings
{
	/** Multiplier on mouse and right-stick look. */
	float MouseSensitivity = 1.f;

	bool bInvertY = false;

	/** Horizontal field of view on foot (degrees). Vehicles add their speed effect on top. */
	float FieldOfView = 90.f;

	/** 3D render resolution in percent of the screen (r.ScreenPercentage). */
	float RenderScale = 100.f;

	bool bShowFps = false;

	/** Game language code ("en", "ro", "ru", ...; see FLILocalization). The first start picks the system language. */
	FString Language = TEXT("en");

	/** Co-op: the name other players see above this player (empty until the first start picks "Farmer123"). */
	FString PlayerName;

	/** Co-op: the last address typed in "Join" (IP or host name, optional :port). */
	FString LastJoinAddress = TEXT("127.0.0.1");

	/** Chaos physics in games this machine hosts (flying cows, tipping tractors). */
	bool bChaosPhysics = true;

	/** The shared instance (loads from the ini the first time). */
	static FLIGameSettings& Get();

	/** Letters, digits, space, - and _ only, at most 20 characters (empty if nothing usable). */
	static FString SanitizePlayerName(const FString& InName);

	/** Write to GameUserSettings.ini. */
	void Save() const;

	/** Push the settings that live outside this struct (render scale console variable, language) to the engine. */
	void Apply() const;

private:
	void Load();
};
