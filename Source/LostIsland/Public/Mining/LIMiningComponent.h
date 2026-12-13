// Copyright LOST ISLAND Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Mining/LIMineTypes.h"
#include "LIMiningComponent.generated.h"

class ALIMine;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FLIMiningNoticeSignature, const FString&, Message);

/**
 * Mining for the player: hold to dig the block under the crosshair, keep the ore in a sack,
 * and sell it at the station. Lives on the character.
 *
 * If the level has no ALIMine, the locally controlled player gets one spawned next to them.
 * Phase 1: bare hands, one sack, money in lei. Not replicated yet.
 */
UCLASS(ClassGroup = (LostIsland), meta = (BlueprintSpawnableComponent))
class LOSTISLAND_API ULIMiningComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	ULIMiningComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Hold (true) or release (false) the dig button. */
	UFUNCTION(BlueprintCallable, Category = "LostIsland|Mining")
	void SetDigHeld(bool bHeld);

	/** Sell everything in the sack, if the owner stands at the station. */
	UFUNCTION(BlueprintCallable, Category = "LostIsland|Mining")
	void SellAtStation();

	UFUNCTION(BlueprintPure, Category = "LostIsland|Mining")
	bool IsNearStation();

	UFUNCTION(BlueprintPure, Category = "LostIsland|Mining")
	float GetDigProgress() const { return DigProgress; }

	/** Diagnostic line for the dig attempt, empty when not digging. */
	const FString& GetDigStatus() const { return DigStatus; }

	UFUNCTION(BlueprintPure, Category = "LostIsland|Mining")
	float GetSackWeightKg() const;

	UFUNCTION(BlueprintPure, Category = "LostIsland|Mining")
	int32 GetSackCount() const { return Sack.Num(); }

	UFUNCTION(BlueprintPure, Category = "LostIsland|Mining")
	int32 GetMoney() const { return Money; }

	UFUNCTION(BlueprintPure, Category = "LostIsland|Mining")
	ALIMine* GetMine() const { return Mine; }

	/** The latest message and how long (seconds) it stays on screen. */
	UFUNCTION(BlueprintPure, Category = "LostIsland|Mining")
	FString GetLastNotice() const { return LastNotice; }

	UFUNCTION(BlueprintPure, Category = "LostIsland|Mining")
	float GetNoticeTimeLeft() const { return NoticeTimeLeft; }

	/** Short messages: found ore, full sack, sales. */
	UPROPERTY(BlueprintAssignable, Category = "LostIsland|Mining")
	FLIMiningNoticeSignature OnNotice;

	/** How far the dig reaches from the camera, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LostIsland|Mining", meta = (ClampMin = "50.0", Units = "cm"))
	float ReachCm = 300.f;

	/** How far from the station the owner can sell, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LostIsland|Mining", meta = (ClampMin = "50.0", Units = "cm"))
	float StationReachCm = 200.f;

	/** Sack capacity in kilograms. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LostIsland|Mining", meta = (ClampMin = "1.0"))
	float SackCapacityKg = 12.f;

	/** Spawn a mine next to the local player when the level has none. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "LostIsland|Mining")
	bool bSpawnMineIfMissing = true;

protected:
	virtual void BeginPlay() override;

private:
	ALIMine* FindMine();
	void SpawnMineNearOwner();
	/** Top of the terrain under the mine footprint that starts at Feet (the highest island hit). Feet.Z when nothing is found. */
	float HighestGroundUnderMine(const FVector& Feet) const;
	void Notice(const FString& Text);
	void ResetDig();
	bool CanTake(const FLIVein& Vein) const;
	float MarketMultiplier() const;

	UPROPERTY()
	TObjectPtr<ALIMine> Mine;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "LostIsland|Mining", meta = (AllowPrivateAccess = "true"))
	TArray<FLIVein> Sack;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "LostIsland|Mining", meta = (AllowPrivateAccess = "true"))
	int32 Money = 0;

	FString LastNotice;
	float NoticeTimeLeft = 0.f;
	bool bMineChecked = false;
	bool bDigHeld = false;
	float DigProgress = 0.f;
	FString DigStatus;
	FIntVector DigTarget = FIntVector(-1, -1, -1);
};
