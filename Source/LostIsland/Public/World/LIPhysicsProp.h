// Copyright LOST ISLAND Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LIPhysicsProp.generated.h"

class UPrimitiveComponent;
class UProceduralMeshComponent;
class UStaticMeshComponent;

UENUM(BlueprintType)
enum class ELIPropType : uint8
{
	HayBale,  // round bale lying on its side: rolls when pushed
	Crate,
	Barrel,
	Cone,     // traffic cone
	Pallet,
};

/**
 * ALIPhysicsProp
 *
 * Loose farmyard clutter that simulates physics: hay bales, crates, barrels, traffic cones, pallets.
 * Vehicles and players shove them around; they tumble, roll and settle. The server simulates and the
 * movement replicates. The collision object type is Destructible, which the vehicles' wheel rays ignore,
 * so a tyre never "climbs" a cone: the chassis pushes the prop away instead.
 *
 * Collision is a simple shape (box / capsule / sphere) as the physics root, with a cosmetic low-poly model.
 */
UCLASS(Abstract)
class LOSTISLAND_API ALIPhysicsProp : public AActor
{
	GENERATED_BODY()

public:
	ALIPhysicsProp();

	/** Call between a deferred spawn and FinishSpawning. */
	void Setup(ELIPropType InType, int32 InVariant);

	/** The class with the right collision shape for a type (round props roll). */
	static TSubclassOf<ALIPhysicsProp> GetClassFor(ELIPropType InType);

	/** Distance from the ground to the actor origin when standing / lying as spawned. */
	static float GetGroundOffset(ELIPropType InType);

	/** Spawn rotation for a type (hay bales lie on their side). */
	static FRotator GetSpawnRotation(ELIPropType InType, float Yaw);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;

	/** Subclasses: size the collision shape for the type and set the mass. */
	virtual void ShapeBody() {}

	/** Subclass constructors: make the physics root and attach the model to it. */
	void InitBody(UPrimitiveComponent* InBody);

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UPrimitiveComponent> Body;

	UPROPERTY(VisibleAnywhere, Category = "Components")
	TObjectPtr<UProceduralMeshComponent> Visual;

	/** Own art (Blender, /Game/Art/Props) for the current type; null = the code-built model in Visual. */
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> ArtMesh;

	ELIPropType GetPropType() const { return Type; }

private:
	UFUNCTION()
	void OnRep_Type() { ApplyType(); }

	/** Collision shape, mass and model for the current type (again when it replicates). */
	void ApplyType();
	void BuildProp();

	UPROPERTY(ReplicatedUsing = OnRep_Type)
	ELIPropType Type = ELIPropType::Crate;

	UPROPERTY(ReplicatedUsing = OnRep_Type)
	int32 Variant = 0;

	// Crates smash into planks when something hits them hard enough (a vehicle, a fall from a stack).
	UFUNCTION()
	void OnBodyHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	UFUNCTION()
	void OnRep_Broken() { ShowBroken(); }

	/** Hides the crate and throws its planks (every machine, locally). */
	void ShowBroken();

	UPROPERTY(ReplicatedUsing = OnRep_Broken)
	bool bBroken = false;

	/** Velocity of whatever smashed it, for the planks. */
	UPROPERTY(Replicated)
	FVector_NetQuantize BreakVelocity = FVector::ZeroVector;

public:
	/** Relative speed (cm/s) above which a crate breaks. */
	static constexpr float CrateBreakSpeed = 450.f;
	bool IsBroken() const { return bBroken; }
	ELIPropType GetType() const { return Type; }

};

/** Crates, pallets, traffic cones: a box. */
UCLASS()
class LOSTISLAND_API ALIPhysicsPropBox : public ALIPhysicsProp
{
	GENERATED_BODY()

public:
	ALIPhysicsPropBox();

protected:
	virtual void ShapeBody() override;
};

/** Hay bales and barrels: a capsule, so they roll. */
UCLASS()
class LOSTISLAND_API ALIPhysicsPropRound : public ALIPhysicsProp
{
	GENERATED_BODY()

public:
	ALIPhysicsPropRound();

protected:
	virtual void ShapeBody() override;
};
