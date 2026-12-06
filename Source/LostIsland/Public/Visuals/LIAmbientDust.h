// Copyright LOST ISLAND Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "LIAmbientDust.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * Dust and pollen drifting in the air around the local player's camera: a few hundred tiny glowing motes that float
 * on the breeze and wrap around a box centred on the camera, so the air always has depth. Brightest by day, faint at
 * night. Purely visual (no collision, no shadows); only the locally controlled pawn shows it.
 */
UCLASS(ClassGroup = (LostIsland), meta = (BlueprintSpawnableComponent))
class LOSTISLAND_API ULIAmbientDust : public UActorComponent
{
	GENERATED_BODY()

public:
	ULIAmbientDust();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Motes in the box around the camera. */
	UPROPERTY(EditAnywhere, Category = "LostIsland|Dust", meta = (ClampMin = "0", ClampMax = "2000"))
	int32 MoteCount = 400;

	/** Size of the box (cm) the motes wrap around, centred on the camera (they fade out before its faces). */
	UPROPERTY(EditAnywhere, Category = "LostIsland|Dust", meta = (ClampMin = "200"))
	float BoxSize = 1800.f;

	/** Mean breeze (cm/s) carrying the motes. */
	UPROPERTY(EditAnywhere, Category = "LostIsland|Dust")
	FVector Breeze = FVector(22.f, 9.f, 2.f);

private:
	bool CreateMotes();

	UPROPERTY(Transient)
	TObjectPtr<UInstancedStaticMeshComponent> Motes;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MoteMaterial;

	/** Per mote: start position in the box (0..1), own drift (cm/s), wobble phase, size. */
	TArray<FVector> Seeds;
	TArray<FVector> Drift;
	TArray<float> Phase;
	TArray<float> Scale;
	TArray<FTransform> Transforms;
	float Time = 0.f;
	bool bTried = false;
};
