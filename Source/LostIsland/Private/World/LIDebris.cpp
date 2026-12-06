// Copyright LOST ISLAND Team. All Rights Reserved.

#include "World/LIDebris.h"

#include "Visuals/LILowPolyMesh.h"
#include "Visuals/LIVisualAssets.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

ALIDebris::ALIDebris()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = false;

	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
	Mesh->SetCollisionObjectType(ECC_Destructible);
	Mesh->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Mesh->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Mesh->SetCollisionResponseToChannel(ECC_Destructible, ECR_Ignore); // pieces do not pile up on each other
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->SetGenerateOverlapEvents(false);
	Mesh->SetLinearDamping(0.2f);
	Mesh->SetAngularDamping(0.4f);
	RootComponent = Mesh;
}

ALIDebris* ALIDebris::Spawn(UWorld* World, const TCHAR* Art, const FTransform& Transform, const FVector& FallbackSize,
	const FLinearColor& FallbackColor, const FVector& Velocity, float MassKg, float LifeSeconds)
{
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return nullptr; // nothing to see on a dedicated server
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ALIDebris* Debris = World->SpawnActor<ALIDebris>(ALIDebris::StaticClass(), Transform, Params);
	if (!Debris)
	{
		return nullptr;
	}
	UStaticMesh* Art3D = ULIVisualAssets::LoadOptional<UStaticMesh>(FSoftObjectPath(FString::Printf(TEXT("/Game/Art/Props/SM_%s.SM_%s"), Art, Art)));
	if (Art3D)
	{
		Debris->Mesh->SetStaticMesh(Art3D);
	}
	else
	{
		Debris->Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
		Debris->Mesh->SetMaterial(0, LIGetTintedMaterial(FallbackColor));
		Debris->Mesh->SetWorldScale3D(Transform.GetScale3D() * FallbackSize / 100.f);
	}
	Debris->StartScale = Debris->Mesh->GetComponentScale();
	Debris->Life = LifeSeconds;
	Debris->Mesh->SetSimulatePhysics(true);
	Debris->Mesh->SetMassOverrideInKg(NAME_None, MassKg, true);
	Debris->Mesh->SetPhysicsLinearVelocity(Velocity);
	Debris->Mesh->SetPhysicsAngularVelocityInDegrees(FMath::VRand() * FMath::FRandRange(180.f, 540.f));
	return Debris;
}

void ALIDebris::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	const float Fade = FMath::Clamp((Life - Age) / 0.8f, 0.f, 1.f); // shrink away over the last 0.8 s
	if (Fade < 1.f)
	{
		if (Mesh->IsSimulatingPhysics())
		{
			Mesh->SetSimulatePhysics(false); // settle, then shrink in place
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		Mesh->SetWorldScale3D(StartScale * FMath::Max(Fade, 0.01f));
	}
	if (Age >= Life)
	{
		Destroy();
	}
}
