// Copyright LOST ISLAND Team. All Rights Reserved.

#include "Visuals/LIAmbientDust.h"

#include "LostIsland.h"
#include "Core/LIGameState.h"
#include "Visuals/LILowPolyMesh.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Math/RandomStream.h"

ULIAmbientDust::ULIAmbientDust()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork; // after the camera has moved this frame
}

bool ULIAmbientDust::CreateMotes()
{
	UMaterialInterface* Material = LIGetDustMaterial();
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	if (!Material || !Sphere || MoteCount <= 0)
	{
		return false;
	}

	Motes = NewObject<UInstancedStaticMeshComponent>(GetOwner(), TEXT("DustMotes"));
	Motes->SetUsingAbsoluteLocation(true);
	Motes->SetUsingAbsoluteRotation(true);
	Motes->SetUsingAbsoluteScale(true);
	Motes->SetStaticMesh(Sphere);
	MoteMaterial = UMaterialInstanceDynamic::Create(Material, this);
	Motes->SetMaterial(0, MoteMaterial);
	Motes->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Motes->SetCanEverAffectNavigation(false);
	Motes->SetGenerateOverlapEvents(false);
	Motes->SetCastShadow(false);
	Motes->SetMobility(EComponentMobility::Movable);
	Motes->bAffectDistanceFieldLighting = false;
	Motes->SetupAttachment(GetOwner()->GetRootComponent());
	Motes->RegisterComponent();
	Motes->SetWorldTransform(FTransform::Identity);

	FRandomStream Random(0xD057);
	Seeds.SetNum(MoteCount);
	Drift.SetNum(MoteCount);
	Phase.SetNum(MoteCount);
	Scale.SetNum(MoteCount);
	Transforms.SetNum(MoteCount);
	for (int32 Index = 0; Index < MoteCount; ++Index)
	{
		Seeds[Index] = FVector(Random.FRand(), Random.FRand(), Random.FRand());
		Drift[Index] = FVector(Random.FRandRange(-6.f, 6.f), Random.FRandRange(-6.f, 6.f), Random.FRandRange(-3.f, 4.f));
		Phase[Index] = Random.FRandRange(0.f, 2.f * PI);
		Scale[Index] = Random.FRandRange(0.025f, 0.055f); // 2.5 - 5.5 cm: the glow is soft, the bright core small
		Transforms[Index] = FTransform::Identity;
	}
	Motes->AddInstances(Transforms, /*bShouldReturnIndices*/ false, /*bWorldSpace*/ true);
	UE_LOG(LogLostIsland, Log, TEXT("Ambient dust: %d motes."), MoteCount);
	return true;
}

void ULIAmbientDust::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	const APawn* Pawn = Cast<APawn>(GetOwner());
	const APlayerController* Controller = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!Controller || !Controller->IsLocalController() || !Controller->PlayerCameraManager)
	{
		if (Motes)
		{
			Motes->SetVisibility(false);
		}
		return;
	}
	if (!Motes)
	{
		if (bTried)
		{
			return;
		}
		bTried = true;
		if (!CreateMotes())
		{
			SetComponentTickEnabled(false);
			return;
		}
	}
	Motes->SetVisibility(true);

	// Daylight: full by day, fading through dusk and dawn to a faint glint at night.
	float Daylight = 1.f;
	if (const ALIGameState* State = GetWorld()->GetGameState<ALIGameState>())
	{
		const float Hours = State->GetTimeOfDayHours();
		Daylight = FMath::SmoothStep(5.5f, 8.f, Hours) * (1.f - FMath::SmoothStep(18.5f, 20.5f, Hours));
	}
	MoteMaterial->SetScalarParameterValue(TEXT("Brightness"), FMath::Lerp(0.12f, 1.f, Daylight));

	Time += DeltaTime;
	const FVector Camera = Controller->PlayerCameraManager->GetCameraLocation();
	const FVector Box(BoxSize, BoxSize, BoxSize);
	for (int32 Index = 0; Index < Seeds.Num(); ++Index)
	{
		// Each mote's position moves with the breeze and its own drift and wobble; the box wraps around the camera.
		const float P = Phase[Index];
		const FVector Wobble(FMath::Sin(Time * 0.7f + P) * 18.f, FMath::Cos(Time * 0.55f + P * 1.3f) * 18.f, FMath::Sin(Time * 0.9f + P * 0.7f) * 10.f);
		const FVector World = Seeds[Index] * Box + (Breeze + Drift[Index]) * Time + Wobble;
		FVector Rel = World - Camera;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const float Size = Box[Axis];
			Rel[Axis] = Rel[Axis] - Size * FMath::FloorToFloat(Rel[Axis] / Size + 0.5f);
		}
		Transforms[Index] = FTransform(FQuat::Identity, Camera + Rel, FVector(Scale[Index]));
	}
	Motes->BatchUpdateInstancesTransforms(0, Transforms, /*bWorldSpace*/ true, /*bMarkRenderStateDirty*/ true, /*bTeleport*/ true);
}

void ULIAmbientDust::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (Motes)
	{
		Motes->DestroyComponent();
		Motes = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}
