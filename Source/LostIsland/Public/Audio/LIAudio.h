// Copyright LOST ISLAND Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class AActor;
class UAudioComponent;
class USceneComponent;
class USoundAttenuation;
class USoundBase;

/**
 * The game's own synthesised sounds (Tools/Audio/make_sounds.py, imported as /Game/Audio/SW_<name>).
 * Everything here quietly does nothing when a sound is not imported, and on a dedicated server.
 */
namespace LIAudio
{
	/** /Game/Audio/SW_<Name>, or null when it is not in the project. */
	LOSTISLAND_API USoundBase* Get(const FString& Name);

	/** Shared 3D falloff: full volume within a tenth of Radius, silent at Radius (cm). */
	LOSTISLAND_API USoundAttenuation* GetAttenuation(float Radius);

	/** One-shot at a point in the world. */
	LOSTISLAND_API void PlayAt(const UObject* WorldContext, const FString& Name, const FVector& Location, float Volume = 1.f,
		float Pitch = 1.f, float Radius = 2500.f);

	/** A looping sound on an actor, not yet playing. Radius 0 = 2D (ambience). Null without the sound. */
	LOSTISLAND_API UAudioComponent* MakeLoop(AActor* Owner, USceneComponent* Parent, const FString& Name, float Radius);
}
