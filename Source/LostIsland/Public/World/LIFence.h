// Copyright LOST ISLAND Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LIFence.generated.h"

class UBoxComponent;
class UStaticMeshComponent;

/**
 * ALIFence
 *
 * A straight wooden post-and-rail fence along the actor's +X, split into bays of about 2 m. It keeps people and
 * animals out (or in), and a vehicle driving into it faster than a walk smashes the bays it hits: the rails fly
 * off as debris and the gap stays open until the game is loaded again.
 *
 * The server notices the smash (a box overlap a little wider than each bay, checked often while a moving vehicle
 * is near) and replicates which bays are broken; every machine then hides those rails and throws its own debris.
 * Rails and posts are the Blender art Fence_Rail / Fence_Post in /Game/Art/Props, plain tinted boxes without it.
 */
UCLASS()
class LOSTISLAND_API ALIFence : public AActor
{
	GENERATED_BODY()

public:
	ALIFence();

	/** Call between a deferred spawn and FinishSpawning: Length in cm along +X (at most 64 bays). */
	void Setup(float InLength);

	float GetLength() const { return Length; }
	int32 GetBayCount() const { return Bays.Num(); }
	int32 GetBrokenBayCount() const { return static_cast<int32>(FMath::CountBits64(static_cast<uint64>(BrokenBays))); }

	/** Speed above which a vehicle breaks through instead of bumping to a stop. */
	static constexpr float BreakSpeedKmh = 9.f;

	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

protected:
	virtual void BeginPlay() override;

private:
	struct FBay
	{
		TObjectPtr<UBoxComponent> Box = nullptr;
		TArray<TObjectPtr<UStaticMeshComponent>> Rails;
		bool bShown = true;
	};

	void Build();
	void CheckVehiclesServer();
	void BreakBay(int32 Index, const FVector& Velocity);

	UFUNCTION()
	void OnRep_BrokenBays();
	void ApplyBroken(const FVector& Velocity);

	UPROPERTY(Replicated)
	float Length = 400.f;

	UPROPERTY(ReplicatedUsing = OnRep_BrokenBays)
	int64 BrokenBays = 0;

	/** Direction the last smash came from, for the debris on clients. */
	UPROPERTY(Replicated)
	FVector_NetQuantize LastSmashVelocity = FVector::ZeroVector;

	/** Keeps the dynamically created components alive (FBay is not reflected). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UActorComponent>> Parts;

	TArray<FBay> Bays;
	float BayLength = 200.f;
	float CheckTimer = 0.f;
};
