// Copyright LOST ISLAND Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LIFarmAnimal.generated.h"

class UBoxComponent;
class USceneComponent;
class UStaticMeshComponent;

UENUM(BlueprintType)
enum class ELIAnimalSpecies : uint8
{
	Cow,
	Sheep,
	Hen,
};

/**
 * ALIFarmAnimal
 *
 * A farmyard animal (cow, sheep, hen) that wanders around its home spot in the valley yard: it walks to a random
 * point, stops to graze or peck, and runs off when a player or a moving vehicle comes close. A fast vehicle that
 * clips it sends it hopping away (it is never hurt).
 *
 * The model is the Blender art in /Game/Art/Animals: a body plus one mesh per leg with its origin at the hip, so the
 * legs swing from there while it walks. Without the art it falls back to simple tinted shapes.
 *
 * The server moves it and the movement replicates; every machine animates the legs from how fast it actually moves.
 * Collision only blocks characters (object type Pawn, which vehicle wheels and physics props ignore).
 */
UCLASS()
class LOSTISLAND_API ALIFarmAnimal : public AActor
{
	GENERATED_BODY()

public:
	ALIFarmAnimal();

	/** Call between a deferred spawn and FinishSpawning. Home = where it wanders around, Radius in cm. */
	void Setup(ELIAnimalSpecies InSpecies, float InHomeRadius, int32 InSeed);

	ELIAnimalSpecies GetSpecies() const { return Species; }
	bool IsFleeing() const { return FleeTime > 0.f; }

	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;

private:
	struct FSpeciesInfo
	{
		const TCHAR* Name;
		TArray<FVector> Hips;   // leg pivots in actor space (cm), matching Tools/Blender/make_animals.py
		FVector BoxCenter;      // collision box
		FVector BoxExtent;
		float WalkSpeed;        // cm/s
		float RunSpeed;
		float Stride;           // cm travelled per leg cycle
		float Swing;            // leg swing, degrees either way
		float ScareRadius;      // a character this close makes it run
		FLinearColor Color;     // fallback shapes
	};
	static const FSpeciesInfo& GetInfo(ELIAnimalSpecies InSpecies);

	void BuildModel();
	void ThinkServer(float DeltaSeconds);
	void PickWanderTarget();
	bool FindThreat(FVector& OutFrom, bool& bOutHit) const;
	void AnimateModel(float DeltaSeconds);

	UPROPERTY(VisibleAnywhere, Category = "Animal")
	TObjectPtr<UBoxComponent> Box;

	UPROPERTY(VisibleAnywhere, Category = "Animal")
	TObjectPtr<USceneComponent> BodyRoot;

	/** One pivot per leg, at the hip; the leg mesh hangs from it. */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> Legs;

	UPROPERTY(Replicated)
	ELIAnimalSpecies Species = ELIAnimalSpecies::Cow;

	FVector Home = FVector::ZeroVector;
	float HomeRadius = 500.f;
	FRandomStream Random;

	// Server AI
	FVector Target = FVector::ZeroVector;
	bool bWalking = false;
	float IdleTime = 1.f;
	float FleeTime = 0.f;
	FVector FleeFrom = FVector::ZeroVector;
	float HopTime = 0.f;       // > 0 while hopping after a bump
	float HopHeight = 0.f;
	float GroundZ = 0.f;
	float ThinkTimer = 0.f;

	// Cosmetic, every machine
	FVector LastLocation = FVector::ZeroVector;
	float SmoothedSpeed = 0.f;
	float LegPhase = 0.f;
	float PeckTimer = 0.f;
	float PeckAmount = 0.f;
	float CallTimer = 0.f;
	bool bRunningLook = false;
	void PlayCall(float Pitch);
};
