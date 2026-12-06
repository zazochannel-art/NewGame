// Copyright LOST ISLAND Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Core/LIGameState.h"

class AActor;
class ALICharacter;

/**
 * Chaos physics and the co-op feed.
 *
 * With chaos physics on (the host's menu setting, replicated in ALIGameState) the farm turns into slapstick:
 *  - a vehicle that hits a cow, sheep or hen sends it tumbling through the air (ALIFarmAnimal::Launch);
 *  - a vehicle that hits a player on foot throws them (no damage);
 *  - hay bales, barrels and cones pop up and roll away when rammed;
 *  - vehicles roll over more easily, bounce off hard crashes and keep less control in the air;
 *  - V on foot shoves whatever is in front (an animal, a prop or another player). It works without chaos too, softer.
 *
 * Every funny moment ("Ana sent a cow flying 23 m!", "Ion rolled over!") goes to everyone's feed on the HUD, in
 * each player's own language. Joins and leaves go there too.
 */
namespace LIChaos
{
	/** Whether the chaos physics are on in this world (every machine). */
	LOSTISLAND_API bool IsOn(const UObject* WorldContext);

	/** The player name behind an actor: a character, or a vehicle's driver. Empty if none. */
	LOSTISLAND_API FString PlayerNameOf(const AActor* Actor);

	/** Server: add a line to everyone's feed. */
	LOSTISLAND_API void Report(const UObject* WorldContext, ELIMoment Kind, const FString& Who, const FString& Other = FString(),
		uint8 Extra = 0, float Value = 0.f);

	/** Server: the V key. Shoves the nearest animal, prop or player in front of the character. */
	LOSTISLAND_API void Shove(ALICharacter* By);
}
