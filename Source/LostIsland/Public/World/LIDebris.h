// Copyright LOST ISLAND Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LIDebris.generated.h"

class UStaticMeshComponent;

/**
 * ALIDebris
 *
 * One loose piece of a smashed crate or fence: it tumbles with physics for a few seconds, shrinks away and is gone.
 * Purely cosmetic and local (not replicated): each machine spawns its own pieces when something breaks.
 * Collision type Destructible, like the physics props, so vehicle wheels roll over it instead of climbing it;
 * characters walk through it.
 */
UCLASS(NotPlaceable)
class LOSTISLAND_API ALIDebris : public AActor
{
	GENERATED_BODY()

public:
	ALIDebris();

	/**
	 * Spawns a piece. Art = a mesh name in /Game/Art/Props (a plain tinted cube of FallbackSize cm when not imported).
	 * Scale stretches the mesh; Velocity in cm/s; a random spin is added.
	 */
	static ALIDebris* Spawn(UWorld* World, const TCHAR* Art, const FTransform& Transform, const FVector& FallbackSize,
		const FLinearColor& FallbackColor, const FVector& Velocity, float MassKg, float LifeSeconds = 7.f);

	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Debris")
	TObjectPtr<UStaticMeshComponent> Mesh;

	FVector StartScale = FVector::OneVector;
	float Age = 0.f;
	float Life = 7.f;
};
