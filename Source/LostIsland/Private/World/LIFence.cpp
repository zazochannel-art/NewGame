// Copyright LOST ISLAND Team. All Rights Reserved.

#include "World/LIFence.h"

#include "Vehicles/LIVehicle.h"
#include "Visuals/LILowPolyMesh.h"
#include "Visuals/LIVisualAssets.h"
#include "World/LIDebris.h"
#include "Audio/LIAudio.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"

namespace
{
	constexpr float RailHeights[] = { 45.f, 88.f };
	constexpr float FenceHeight = 115.f;
	const FLinearColor RailColor(0.82f, 0.64f, 0.42f);
	const FLinearColor PostColor(0.58f, 0.42f, 0.26f);
}

ALIFence::ALIFence()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetNetUpdateFrequency(5.f);
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ALIFence::Setup(float InLength)
{
	Length = FMath::Max(InLength, 100.f);
}

void ALIFence::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ALIFence, Length, COND_InitialOnly);
	DOREPLIFETIME(ALIFence, BrokenBays);
	DOREPLIFETIME(ALIFence, LastSmashVelocity);
}

void ALIFence::BeginPlay()
{
	Super::BeginPlay();
	Build();
	ApplyBroken(FVector::ZeroVector); // a fence that was already smashed before this machine joined
	CheckTimer = FMath::FRand() * 0.25f;
}

void ALIFence::Build()
{
	UWorld* World = GetWorld();
	const int32 Count = FMath::Clamp(FMath::CeilToInt(Length / 220.f), 1, 64);
	BayLength = Length / Count;

	UStaticMesh* PostArt = ULIVisualAssets::LoadOptional<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Art/Props/SM_Fence_Post.SM_Fence_Post")));
	UStaticMesh* RailArt = ULIVisualAssets::LoadOptional<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Art/Props/SM_Fence_Rail.SM_Fence_Rail")));
	UStaticMesh* Cube = (!PostArt || !RailArt) ? LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")) : nullptr;

	auto AddMesh = [this](UStaticMesh* Mesh, const FTransform& Relative)
	{
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this);
		Component->SetupAttachment(RootComponent);
		Component->SetStaticMesh(Mesh);
		Component->SetRelativeTransform(Relative);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetCanEverAffectNavigation(false);
		Component->RegisterComponent();
		Parts.Add(Component);
		return Component;
	};

	// Posts follow the ground, so the rails between them slope with it.
	TArray<float> PostZ;
	const FTransform Frame = GetActorTransform();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(LIFence), false, this);
	for (int32 Index = 0; Index <= Count; ++Index)
	{
		const FVector World3D = Frame.TransformPosition(FVector(Index * BayLength, 0.f, 0.f));
		FHitResult Hit;
		float Z = 0.f;
		if (World && World->LineTraceSingleByObjectType(Hit, World3D + FVector(0.f, 0.f, 300.f), World3D - FVector(0.f, 0.f, 600.f),
			FCollisionObjectQueryParams(ECC_WorldStatic), Params))
		{
			Z = Frame.InverseTransformPosition(Hit.ImpactPoint).Z;
		}
		PostZ.Add(Z);
		const FVector At(Index * BayLength, 0.f, Z - 8.f); // a little dug in
		if (PostArt)
		{
			AddMesh(PostArt, FTransform(FRotator(0.f, Index * 37.f, 0.f), At));
		}
		else
		{
			UStaticMeshComponent* Post = AddMesh(Cube, FTransform(FRotator::ZeroRotator, At + FVector(0.f, 0.f, FenceHeight * 0.5f), FVector(0.13f, 0.13f, FenceHeight / 100.f)));
			Post->SetMaterial(0, LIGetTintedMaterial(PostColor));
		}
	}

	Bays.SetNum(Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float Z0 = PostZ[Index];
		const float Z1 = PostZ[Index + 1];
		const float Slope = FMath::RadiansToDegrees(FMath::Atan2(Z1 - Z0, BayLength));
		const float Span = FMath::Sqrt(FMath::Square(BayLength) + FMath::Square(Z1 - Z0));
		const FVector Mid((Index + 0.5f) * BayLength, 0.f, (Z0 + Z1) * 0.5f);
		FBay& Bay = Bays[Index];
		int32 RailIndex = 0;
		for (const float Height : RailHeights)
		{
			const FVector At = Mid + FVector(0.f, (RailIndex++ % 2) ? -4.f : 4.f, Height); // alternate sides of the posts
			UStaticMeshComponent* Rail = RailArt
				? AddMesh(RailArt, FTransform(FRotator(Slope, 0.f, 0.f), At, FVector(Span / 200.f, 1.f, 1.f)))
				: AddMesh(Cube, FTransform(FRotator(Slope, 0.f, 0.f), At, FVector(Span / 100.f, 0.05f, 0.14f)));
			if (!RailArt)
			{
				Rail->SetMaterial(0, LIGetTintedMaterial(RailColor));
			}
			Bay.Rails.Add(Rail);
		}

		// Solid to people, animals and vehicles; object type Destructible so wheel probes never treat it as ground.
		UBoxComponent* Box = NewObject<UBoxComponent>(this);
		Box->SetupAttachment(RootComponent);
		Box->SetRelativeLocationAndRotation(Mid + FVector(0.f, 0.f, FenceHeight * 0.5f), FRotator(Slope, 0.f, 0.f));
		Box->SetBoxExtent(FVector(Span * 0.5f, 8.f, FenceHeight * 0.5f));
		Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Box->SetCollisionObjectType(ECC_Destructible);
		Box->SetCollisionResponseToAllChannels(ECR_Block);
		Box->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		Box->SetCanEverAffectNavigation(false);
		Box->SetGenerateOverlapEvents(false);
		Box->RegisterComponent();
		Parts.Add(Box);
		Bay.Box = Box;
	}
}

void ALIFence::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority())
	{
		return;
	}
	CheckTimer -= DeltaSeconds;
	if (CheckTimer <= 0.f)
	{
		CheckVehiclesServer();
	}
}

void ALIFence::CheckVehiclesServer()
{
	CheckTimer = 0.25f;
	const FTransform Frame = GetActorTransform();
	for (TActorIterator<ALIVehicle> It(GetWorld()); It; ++It)
	{
		ALIVehicle* Vehicle = *It;
		UPrimitiveComponent* Chassis = Vehicle->GetChassis();
		if (!Chassis || Vehicle->GetSpeedKmh() < BreakSpeedKmh)
		{
			continue;
		}
		// Near the fence line at all?
		const FVector Local = Frame.InverseTransformPosition(Vehicle->GetActorLocation());
		const float Reach = Chassis->Bounds.SphereRadius + 300.f;
		if (Local.X < -Reach || Local.X > Length + Reach || FMath::Abs(Local.Y) > Reach)
		{
			continue;
		}
		CheckTimer = 0.f; // close and moving: look every frame
		// Where the chassis will be a moment from now, so the rails give way before the car stops dead against them.
		const FVector Velocity = Chassis->GetPhysicsLinearVelocity();
		const FVector Ahead = Chassis->GetComponentLocation() + Velocity * 0.06f;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(LIFenceSmash), false, Vehicle);
		for (int32 Index = 0; Index < Bays.Num(); ++Index)
		{
			if ((BrokenBays & (int64(1) << Index)) == 0 && Bays[Index].Box
				&& Bays[Index].Box->ComponentOverlapComponent(Chassis, Ahead, Chassis->GetComponentQuat(), Params))
			{
				BreakBay(Index, Velocity);
			}
		}
	}
}

void ALIFence::BreakBay(int32 Index, const FVector& Velocity)
{
	BrokenBays |= int64(1) << Index;
	LastSmashVelocity = Velocity;
	ApplyBroken(Velocity); // the server (or listen host) shows it at once; clients follow through OnRep
}

void ALIFence::OnRep_BrokenBays()
{
	ApplyBroken(LastSmashVelocity);
}

void ALIFence::ApplyBroken(const FVector& Velocity)
{
	const bool bDebris = !Velocity.IsNearlyZero();
	for (int32 Index = 0; Index < Bays.Num(); ++Index)
	{
		FBay& Bay = Bays[Index];
		if (!Bay.bShown || (BrokenBays & (int64(1) << Index)) == 0)
		{
			continue;
		}
		Bay.bShown = false;
		if (bDebris && Bay.Box)
		{
			LIAudio::PlayAt(this, TEXT("wood_smash"), Bay.Box->GetComponentLocation(), 1.f, FMath::FRandRange(0.9f, 1.1f), 4000.f);
		}
		if (Bay.Box)
		{
			Bay.Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		for (UStaticMeshComponent* Rail : Bay.Rails)
		{
			if (!Rail)
			{
				continue;
			}
			Rail->SetVisibility(false);
			if (bDebris) // the rails fly off the way the vehicle was going, tumbling
			{
				const FVector Throw = Velocity * FMath::FRandRange(0.5f, 0.8f) + FVector(FMath::FRandRange(-150.f, 150.f), FMath::FRandRange(-150.f, 150.f), FMath::FRandRange(250.f, 450.f));
				ALIDebris::Spawn(GetWorld(), TEXT("Fence_Rail"), Rail->GetComponentTransform(), FVector(100.f, 100.f, 100.f), RailColor, Throw, 8.f);
			}
		}
	}
}
