// Copyright LOST ISLAND Team. All Rights Reserved.

#include "World/LIFarmAnimal.h"

#include "Audio/LIAudio.h"
#include "Character/LICharacter.h"
#include "Core/LIChaos.h"
#include "Vehicles/LIVehicle.h"
#include "Visuals/LILowPolyMesh.h"
#include "Visuals/LIVisualAssets.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"

namespace
{
	constexpr float MaxStepUp = 45.f;     // steeper than this per step (a wall, a roof edge) blocks the way
	constexpr float BumpSpeedKmh = 9.f;   // a vehicle this fast clipping an animal sends it hopping
	constexpr float LaunchSpeedKmh = 14.f; // with chaos physics, this fast sends it flying
}

const ALIFarmAnimal::FSpeciesInfo& ALIFarmAnimal::GetInfo(ELIAnimalSpecies InSpecies)
{
	// Hips match COW_HIPS / SHEEP_HIPS / HEN_HIPS in Tools/Blender/make_animals.py (metres there, cm here).
	static const FSpeciesInfo Cow{ TEXT("Cow"),
		{ FVector(55.f, -24.f, 78.f), FVector(55.f, 24.f, 78.f), FVector(-55.f, -24.f, 78.f), FVector(-55.f, 24.f, 78.f) },
		FVector(15.f, 0.f, 85.f), FVector(100.f, 42.f, 62.f), 85.f, 330.f, 150.f, 20.f, 420.f, FLinearColor(0.92f, 0.9f, 0.86f) };
	static const FSpeciesInfo Sheep{ TEXT("Sheep"),
		{ FVector(32.f, -15.f, 42.f), FVector(32.f, 15.f, 42.f), FVector(-32.f, -15.f, 42.f), FVector(-32.f, 15.f, 42.f) },
		FVector(8.f, 0.f, 50.f), FVector(58.f, 32.f, 42.f), 70.f, 300.f, 85.f, 26.f, 360.f, FLinearColor(0.95f, 0.94f, 0.9f) };
	static const FSpeciesInfo Hen{ TEXT("Hen"),
		{ FVector(0.f, -6.f, 18.f), FVector(0.f, 6.f, 18.f) },
		FVector(0.f, 0.f, 26.f), FVector(20.f, 14.f, 26.f), 55.f, 260.f, 28.f, 34.f, 380.f, FLinearColor(0.97f, 0.96f, 0.92f) };
	switch (InSpecies)
	{
	case ELIAnimalSpecies::Sheep: return Sheep;
	case ELIAnimalSpecies::Hen:   return Hen;
	default:                      return Cow;
	}
}

ALIFarmAnimal::ALIFarmAnimal()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetReplicateMovement(true);
	SetNetUpdateFrequency(20.f);

	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	// Blocks characters only (object type Pawn): vehicle wheel probes and props ignore it, so a car never climbs a cow.
	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
	Box->SetupAttachment(RootComponent);
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Box->SetCollisionObjectType(ECC_Pawn);
	Box->SetCollisionResponseToAllChannels(ECR_Ignore);
	Box->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	Box->SetGenerateOverlapEvents(false);
	Box->SetCanEverAffectNavigation(false);

	BodyRoot = CreateDefaultSubobject<USceneComponent>(TEXT("BodyRoot"));
	BodyRoot->SetupAttachment(RootComponent);
}

void ALIFarmAnimal::Setup(ELIAnimalSpecies InSpecies, float InHomeRadius, int32 InSeed)
{
	Species = InSpecies;
	HomeRadius = InHomeRadius;
	Random.Initialize(InSeed);
}

void ALIFarmAnimal::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ALIFarmAnimal, Species, COND_InitialOnly);
	DOREPLIFETIME(ALIFarmAnimal, Flight);
}

void ALIFarmAnimal::BeginPlay()
{
	Super::BeginPlay();
	const FSpeciesInfo& Info = GetInfo(Species);
	Box->SetRelativeLocation(Info.BoxCenter);
	Box->SetBoxExtent(Info.BoxExtent);
	BuildModel();

	Home = GetActorLocation();
	GroundZ = Home.Z;
	LastLocation = Home;
	IdleTime = Random.FRandRange(0.5f, 4.f);
	PeckTimer = FMath::FRandRange(0.5f, 2.f);
	CallTimer = FMath::FRandRange(3.f, 20.f);
	ThinkTimer = Random.FRand() * 0.3f;
}

void ALIFarmAnimal::BuildModel()
{
	const FSpeciesInfo& Info = GetInfo(Species);
	auto ArtPath = [&Info](const FString& Part)
	{
		return FSoftObjectPath(FString::Printf(TEXT("/Game/Art/Animals/SM_%s_%s.SM_%s_%s"), Info.Name, *Part, Info.Name, *Part));
	};
	UStaticMesh* BodyMesh = ULIVisualAssets::LoadOptional<UStaticMesh>(ArtPath(TEXT("Body")));
	UStaticMesh* Sphere = nullptr;
	UStaticMesh* Cylinder = nullptr;
	UMaterialInterface* Tint = nullptr;
	if (!BodyMesh) // art not imported: plain tinted shapes
	{
		Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
		Tint = LIGetTintedMaterial(Info.Color);
	}

	auto MakeMesh = [this](USceneComponent* Parent, UStaticMesh* Mesh, const FName& Name)
	{
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(this, Name);
		Component->SetupAttachment(Parent);
		Component->SetStaticMesh(Mesh);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetCanEverAffectNavigation(false);
		Component->RegisterComponent();
		return Component;
	};

	// The body pivots about the hips' height, so grazing and pecking tip it nose-down without lifting the legs.
	const float HipZ = Info.Hips.Num() ? Info.Hips[0].Z : 0.f;
	BodyRoot->SetRelativeLocation(FVector(0.f, 0.f, HipZ));
	UStaticMeshComponent* Body = MakeMesh(BodyRoot, BodyMesh ? BodyMesh : Sphere, TEXT("Body"));
	if (BodyMesh)
	{
		Body->SetRelativeLocation(FVector(0.f, 0.f, -HipZ));
	}
	else
	{
		Body->SetRelativeLocation(Info.BoxCenter + FVector(0.f, 0.f, Info.BoxExtent.Z * 0.3f - HipZ));
		Body->SetRelativeScale3D(Info.BoxExtent * FVector(2.f, 2.f, 1.4f) / 100.f);
		Body->SetMaterial(0, Tint);
	}

	Legs.Reset();
	for (int32 Index = 0; Index < Info.Hips.Num(); ++Index)
	{
		USceneComponent* Pivot = NewObject<USceneComponent>(this, *FString::Printf(TEXT("Hip%d"), Index));
		Pivot->SetupAttachment(RootComponent);
		Pivot->SetRelativeLocation(Info.Hips[Index]);
		Pivot->RegisterComponent();
		UStaticMesh* LegMesh = BodyMesh ? ULIVisualAssets::LoadOptional<UStaticMesh>(ArtPath(FString::Printf(TEXT("Leg%d"), Index))) : nullptr;
		UStaticMeshComponent* Leg = MakeMesh(Pivot, LegMesh ? LegMesh : Cylinder, *FString::Printf(TEXT("Leg%d"), Index));
		if (!LegMesh)
		{
			const float Length = Info.Hips[Index].Z;
			const float Width = FMath::Max(Length * 0.18f, 3.f);
			Leg->SetRelativeLocation(FVector(0.f, 0.f, -Length * 0.5f));
			Leg->SetRelativeScale3D(FVector(Width, Width, Length) / 100.f);
			Leg->SetMaterial(0, LIGetTintedMaterial(Info.Color * 0.6f));
		}
		Legs.Add(Pivot);
	}
}

void ALIFarmAnimal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (DeltaSeconds <= 0.f)
	{
		return;
	}
	if (bLocalFlying)
	{
		UpdateFlight(DeltaSeconds);
	}
	else if (HasAuthority())
	{
		ThinkServer(DeltaSeconds);
	}
	AnimateModel(DeltaSeconds);
}

bool ALIFarmAnimal::FindThreat(FVector& OutFrom, bool& bOutHit, const ALIVehicle** OutHitBy) const
{
	const FSpeciesInfo& Info = GetInfo(Species);
	const FVector Here = GetActorLocation();
	float Best = TNumericLimits<float>::Max();
	bOutHit = false;
	for (TActorIterator<APawn> It(GetWorld()); It; ++It)
	{
		const APawn* Pawn = *It;
		float Radius = Info.ScareRadius;
		if (const ALIVehicle* Vehicle = Cast<ALIVehicle>(Pawn))
		{
			const float Kmh = Vehicle->GetSpeedKmh();
			if (!Vehicle->GetDriver() && Kmh < 3.f)
			{
				continue; // a parked car is just scenery
			}
			Radius *= Kmh > 15.f ? 2.f : 1.3f;
			const float Reach = Vehicle->GetRootComponent()->Bounds.SphereRadius * 0.55f + Info.BoxExtent.X;
			if (FMath::Abs(Kmh) > BumpSpeedKmh && FVector::DistSquared2D(Here, Vehicle->GetActorLocation()) < FMath::Square(Reach))
			{
				bOutHit = true;
				if (OutHitBy)
				{
					*OutHitBy = Vehicle;
				}
			}
		}
		else if (const ALICharacter* Character = Cast<ALICharacter>(Pawn); !Character || Character->GetSeatedVehicle())
		{
			continue; // only people on foot (a driver rides inside the vehicle)
		}
		const float DistSq = FVector::DistSquared2D(Here, Pawn->GetActorLocation());
		if (DistSq < FMath::Square(Radius) && DistSq < Best)
		{
			Best = DistSq;
			OutFrom = Pawn->GetActorLocation();
		}
	}
	return Best < TNumericLimits<float>::Max();
}

void ALIFarmAnimal::PickWanderTarget()
{
	const float Angle = Random.FRandRange(0.f, 2.f * PI);
	const float Distance = HomeRadius * FMath::Sqrt(Random.FRand());
	Target = Home + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.f) * Distance;
	bWalking = true;
}

void ALIFarmAnimal::ThinkServer(float DeltaSeconds)
{
	const FSpeciesInfo& Info = GetInfo(Species);
	UWorld* World = GetWorld();
	FVector Location = GetActorLocation();

	// Look around a few times a second, not every frame.
	ThinkTimer -= DeltaSeconds;
	if (ThinkTimer <= 0.f)
	{
		ThinkTimer = 0.25f;
		FVector From;
		bool bHit = false;
		const ALIVehicle* HitBy = nullptr;
		if (FindThreat(From, bHit, &HitBy))
		{
			// Chaos physics: a vehicle going at a fair clip does not nudge it, it sends it tumbling through the air.
			if (bHit && HitBy && FMath::Abs(HitBy->GetSpeedKmh()) > LaunchSpeedKmh && LIChaos::IsOn(this))
			{
				const FVector CarVelocity = HitBy->GetVelocity();
				const float Speed = static_cast<float>(CarVelocity.Size());
				const FVector Away = (GetActorLocation() - HitBy->GetActorLocation()).GetSafeNormal2D();
				const float Light = Species == ELIAnimalSpecies::Hen ? 1.3f : Species == ELIAnimalSpecies::Sheep ? 1.15f : 1.f;
				FVector LaunchVelocity = (CarVelocity * 1.15f + Away * 250.f) * Light + FVector(0.f, 0.f, (450.f + Speed * 0.55f) * Light);
				LaunchVelocity = LaunchVelocity.GetClampedToMaxSize(3500.f);
				Launch(LaunchVelocity, LIChaos::PlayerNameOf(HitBy));
				return;
			}
			FleeFrom = From;
			FleeTime = Random.FRandRange(1.5f, 2.5f);
			bWalking = false;
			if (bHit && HopTime <= 0.f)
			{
				HopTime = 0.6f;
				HopHeight = Species == ELIAnimalSpecies::Hen ? 90.f : 60.f; // cartoon leap out of the way
			}
		}
	}

	// Where to go.
	FVector Desired = FVector::ZeroVector;
	float Speed = 0.f;
	if (FleeTime > 0.f)
	{
		FleeTime -= DeltaSeconds;
		Desired = (Location - FleeFrom).GetSafeNormal2D();
		const float FromHome = FVector::Dist2D(Location, Home);
		if (FromHome > HomeRadius * 1.6f) // never bolt off across the whole valley: curve back round
		{
			Desired = (Desired + (Home - Location).GetSafeNormal2D() * ((FromHome - HomeRadius * 1.6f) / HomeRadius + 0.3f)).GetSafeNormal2D();
		}
		Speed = Info.RunSpeed;
	}
	else if (bWalking)
	{
		const FVector ToTarget = (Target - Location) * FVector(1.f, 1.f, 0.f);
		if (ToTarget.Size() < 25.f)
		{
			bWalking = false;
			IdleTime = Random.FRandRange(2.f, 7.f); // graze a while
		}
		Desired = ToTarget.GetSafeNormal();
		Speed = Info.WalkSpeed;
	}
	else
	{
		IdleTime -= DeltaSeconds;
		if (IdleTime <= 0.f)
		{
			PickWanderTarget();
		}
	}

	// Turn toward it, then walk forward once roughly facing it.
	FRotator Rotation = GetActorRotation();
	if (!Desired.IsNearlyZero())
	{
		const float TurnRate = Species == ELIAnimalSpecies::Hen ? 420.f : (FleeTime > 0.f ? 260.f : 140.f);
		Rotation.Yaw = FMath::FixedTurn(Rotation.Yaw, Desired.Rotation().Yaw, TurnRate * DeltaSeconds);
		const float Facing = FVector::DotProduct(Rotation.Vector(), Desired);
		Speed *= FMath::Clamp((Facing - 0.3f) / 0.5f, 0.f, 1.f);
	}

	if (Speed > 0.f)
	{
		const FVector Step = Rotation.Vector().GetSafeNormal2D() * Speed * DeltaSeconds;
		const FVector Next = Location + Step;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(LIFarmAnimal), false, this);
		FHitResult Hit;
		// Something in the way at chest height (a wall, a crate, a car)?
		FCollisionObjectQueryParams Obstacles(ECC_WorldStatic);
		Obstacles.AddObjectTypesToQuery(ECC_WorldDynamic);
		Obstacles.AddObjectTypesToQuery(ECC_PhysicsBody);
		Obstacles.AddObjectTypesToQuery(ECC_Destructible); // fences and loose props
		const FVector Chest(0.f, 0.f, Info.BoxCenter.Z);
		const FVector Ahead = Step.GetSafeNormal() * (Info.BoxExtent.X + 15.f);
		bool bBlocked = World->LineTraceSingleByObjectType(Hit, FVector(Location.X, Location.Y, GroundZ) + Chest,
			FVector(Next.X, Next.Y, GroundZ) + Chest + Ahead, Obstacles, Params);
		// Ground under the next step: follow it unless it is a cliff or a roof.
		float NextGround = GroundZ;
		if (!bBlocked)
		{
			const FCollisionObjectQueryParams Ground(ECC_WorldStatic);
			if (World->LineTraceSingleByObjectType(Hit, FVector(Next.X, Next.Y, GroundZ + 150.f), FVector(Next.X, Next.Y, GroundZ - 400.f), Ground, Params))
			{
				NextGround = Hit.ImpactPoint.Z;
				bBlocked = FMath::Abs(NextGround - GroundZ) > MaxStepUp;
			}
			else
			{
				bBlocked = true;
			}
		}
		if (bBlocked)
		{
			if (FleeTime > 0.f)
			{
				FleeFrom = Location + Rotation.Vector() * 100.f + FVector(Random.FRandRange(-80.f, 80.f), Random.FRandRange(-80.f, 80.f), 0.f);
			}
			else
			{
				bWalking = false;
				IdleTime = Random.FRandRange(0.5f, 1.5f);
			}
		}
		else
		{
			Location = FVector(Next.X, Next.Y, Location.Z);
			GroundZ = NextGround;
		}
	}

	float Lift = 0.f;
	if (HopTime > 0.f)
	{
		HopTime = FMath::Max(HopTime - DeltaSeconds, 0.f);
		const float T = 1.f - HopTime / 0.6f;
		Lift = HopHeight * 4.f * T * (1.f - T);
	}
	Location.Z = GroundZ + Lift;
	SetActorLocationAndRotation(Location, Rotation);
}

void ALIFarmAnimal::AnimateModel(float DeltaSeconds)
{
	const FSpeciesInfo& Info = GetInfo(Species);
	const FVector Location = GetActorLocation();
	const float Speed = FVector::Dist2D(Location, LastLocation) / DeltaSeconds;
	LastLocation = Location;
	SmoothedSpeed = FMath::FInterpTo(SmoothedSpeed, FMath::Min(Speed, Info.RunSpeed * 1.5f), DeltaSeconds, 10.f);

	// Legs: diagonal pairs swing together (a trot); the hen's two alternate. The swing grows with speed.
	LegPhase = FMath::Fmod(LegPhase + SmoothedSpeed * DeltaSeconds / Info.Stride * 2.f * PI, 2.f * PI);
	const float Amount = Info.Swing * FMath::Clamp(SmoothedSpeed / Info.WalkSpeed, 0.f, 1.5f);
	for (int32 Index = 0; Index < Legs.Num(); ++Index)
	{
		const bool bOdd = Legs.Num() == 2 ? Index == 1 : (Index == 1 || Index == 2);
		const float Angle = FMath::Sin(LegPhase + (bOdd ? PI : 0.f)) * Amount;
		Legs[Index]->SetRelativeRotation(FRotator(Angle, 0.f, 0.f));
	}

	// Body: a bob in step; at rest cows and sheep lower their heads to graze and hens peck at the ground.
	const float Moving = FMath::Clamp(SmoothedSpeed / Info.WalkSpeed, 0.f, 1.f);
	float Pitch = 0.f;
	if (Species == ELIAnimalSpecies::Hen)
	{
		PeckTimer -= DeltaSeconds;
		if (PeckTimer <= 0.f)
		{
			PeckTimer = FMath::FRandRange(0.8f, 2.5f);
			PeckAmount = Moving < 0.3f ? 1.f : 0.f;
		}
		PeckAmount = FMath::Max(PeckAmount - DeltaSeconds * 3.f, 0.f);
		Pitch = -40.f * FMath::Sin(PeckAmount * PI);
	}
	else
	{
		PeckAmount = FMath::FInterpTo(PeckAmount, Moving < 0.1f ? 1.f : 0.f, DeltaSeconds, 1.5f);
		Pitch = -(Species == ELIAnimalSpecies::Cow ? 7.f : 10.f) * PeckAmount;
	}
	// Calls: now and then while grazing, and a startled one on bolting.
	const bool bRunning = SmoothedSpeed > Info.WalkSpeed * 1.6f;
	if (bRunning && !bRunningLook)
	{
		PlayCall(1.15f);
	}
	bRunningLook = bRunning;
	CallTimer -= DeltaSeconds;
	if (CallTimer <= 0.f)
	{
		CallTimer = Species == ELIAnimalSpecies::Hen ? FMath::FRandRange(4.f, 14.f) : FMath::FRandRange(12.f, 30.f);
		if (Moving < 0.3f)
		{
			PlayCall(FMath::FRandRange(0.9f, 1.08f));
		}
	}

	const float HipZ = Info.Hips.Num() ? Info.Hips[0].Z : 0.f;
	const float Bob = FMath::Abs(FMath::Sin(LegPhase)) * Moving * HipZ * 0.05f;
	BodyRoot->SetRelativeLocationAndRotation(FVector(0.f, 0.f, HipZ + Bob), FRotator(Pitch, 0.f, 0.f));
}

void ALIFarmAnimal::PlayCall(float Pitch)
{
	FString Name = TEXT("moo");
	float Radius = 3500.f;
	if (Species == ELIAnimalSpecies::Sheep)
	{
		Name = FString::Printf(TEXT("baa%d"), FMath::RandRange(0, 1));
		Radius = 2500.f;
	}
	else if (Species == ELIAnimalSpecies::Hen)
	{
		Name = FString::Printf(TEXT("cluck%d"), FMath::RandRange(0, 2));
		Radius = 1500.f;
	}
	LIAudio::PlayAt(this, Name, GetActorLocation() + FVector(0.f, 0.f, 60.f), 0.8f, Pitch, Radius);
}

// ---------------------------------------------------------------------------
// Flight (chaos physics)
// ---------------------------------------------------------------------------

void ALIFarmAnimal::Launch(const FVector& Velocity, const FString& By)
{
	if (!HasAuthority() || Flight.bActive)
	{
		return;
	}
	LaunchedBy = By;
	FlightOrigin = GetActorLocation();
	FlightTime = 0.f;
	Bounces = 0;
	FleeTime = 0.f;
	HopTime = 0.f;
	bWalking = false;

	// A gentle shove (no chaos) barely turns it; a real launch sends it head over heels.
	const float SpinScale = (LIChaos::IsOn(this) ? 1.f : 0.25f) * FMath::Clamp(static_cast<float>(Velocity.Size()) / 900.f, 0.3f, 1.5f);
	const FVector Spin(Random.FRandRange(-1.f, 1.f) * 560.f, Random.FRandRange(-1.f, 1.f) * 300.f, Random.FRandRange(-1.f, 1.f) * 560.f);

	// Clients fly the arc themselves from the replicated start (smooth at any frame rate); the transform
	// replicates again once it has landed.
	SetReplicateMovement(false);
	StartArc(GetActorLocation() + FVector(0.f, 0.f, 5.f), Velocity, Spin * SpinScale);
	MulticastLaunchCry();
}

void ALIFarmAnimal::StartArc(const FVector& From, const FVector& Velocity, const FVector& Spin)
{
	FlyVelocity = Velocity;
	FlySpin = Spin;
	bLocalFlying = true;
	SetActorLocation(From);
	if (HasAuthority())
	{
		Flight.Start = From;
		Flight.Velocity = Velocity;
		Flight.Spin = Spin;
		++Flight.Id;
		Flight.bActive = true;
	}
}

void ALIFarmAnimal::OnRep_Flight()
{
	if (Flight.bActive)
	{
		FlyVelocity = Flight.Velocity;
		FlySpin = Flight.Spin;
		bLocalFlying = true;
		SetActorLocation(Flight.Start);
	}
	else
	{
		bLocalFlying = false; // landed: the replicated transform takes over again
	}
}

void ALIFarmAnimal::MulticastLaunchCry_Implementation()
{
	if (GetNetMode() != NM_DedicatedServer)
	{
		PlayCall(1.35f); // a startled, higher call
		LIAudio::PlayAt(this, TEXT("impact_hay"), GetActorLocation(), 0.9f, 0.8f, 3000.f);
	}
}

void ALIFarmAnimal::UpdateFlight(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	const FSpeciesInfo& Info = GetInfo(Species);
	const float Dt = FMath::Min(DeltaSeconds, 1.f / 20.f);
	const FVector Location = GetActorLocation();
	FlightTime += Dt;

	FlyVelocity.Z += World->GetGravityZ() * Dt;
	FVector Next = Location + FlyVelocity * Dt;
	const FRotator Rotation = GetActorRotation() + FRotator(FlySpin.X * Dt, FlySpin.Y * Dt, FlySpin.Z * Dt);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(LIAnimalFlight), false, this);
	const FCollisionObjectQueryParams Static(ECC_WorldStatic);
	const FVector Middle(0.f, 0.f, Info.BoxCenter.Z);
	FHitResult Hit;

	// A wall, a barn, a silo: bounce off it.
	if (World->LineTraceSingleByObjectType(Hit, Location + Middle, Next + Middle, Static, Params) && Hit.ImpactNormal.Z < 0.5f)
	{
		const FVector Back = Hit.ImpactPoint - Middle + Hit.ImpactNormal * (Info.BoxExtent.Y + 5.f);
		if (GetNetMode() != NM_DedicatedServer)
		{
			LIAudio::PlayAt(this, TEXT("impact_wood"), Hit.ImpactPoint, 0.7f, 0.85f, 3000.f);
		}
		if (HasAuthority())
		{
			StartArc(Back, FlyVelocity.MirrorByVector(Hit.ImpactNormal) * 0.45f, FlySpin * 0.7f);
		}
		else
		{
			FlyVelocity.X = 0.f; // wait for the server's new arc
			FlyVelocity.Y = 0.f;
			SetActorLocationAndRotation(Back, Rotation);
		}
		return;
	}

	// The ground (falling only).
	const float Top = static_cast<float>(FMath::Max(Location.Z, Next.Z)) + 60.f;
	if (FlyVelocity.Z <= 0.f && World->LineTraceSingleByObjectType(Hit, FVector(Next.X, Next.Y, Top), FVector(Next.X, Next.Y, Next.Z - 5.f), Static, Params))
	{
		const FVector Ground = Hit.ImpactPoint;
		const float Impact = static_cast<float>(-FlyVelocity.Z);
		if (Impact > 250.f && GetNetMode() != NM_DedicatedServer)
		{
			LIAudio::PlayAt(this, TEXT("impact_hay"), Ground, FMath::Clamp(Impact / 1200.f, 0.3f, 1.f), 0.75f, 3000.f);
		}
		if (HasAuthority())
		{
			if (Impact > 380.f && Bounces < 2)
			{
				++Bounces;
				StartArc(Ground + FVector(0.f, 0.f, 2.f), FVector(FlyVelocity.X * 0.55f, FlyVelocity.Y * 0.55f, Impact * 0.38f), FlySpin * 0.5f);
			}
			else
			{
				Land(Ground);
			}
		}
		else
		{
			FlyVelocity = FVector::ZeroVector; // sit on the ground until the server says what happens next
			SetActorLocationAndRotation(Ground, Rotation);
		}
		return;
	}

	// Lost in the sky or under the world (should not happen): put it back at home.
	if (HasAuthority() && (FlightTime > 12.f || Next.Z < Home.Z - 20000.f))
	{
		Land(Home);
		return;
	}
	SetActorLocationAndRotation(Next, Rotation);
}

void ALIFarmAnimal::Land(const FVector& Where)
{
	if (!HasAuthority())
	{
		return;
	}
	bLocalFlying = false;
	Flight.bActive = false;
	SetActorLocationAndRotation(Where, FRotator(0.f, GetActorRotation().Yaw, 0.f));
	SetReplicateMovement(true);
	GroundZ = static_cast<float>(Where.Z);
	FlyVelocity = FVector::ZeroVector;
	bWalking = false;
	IdleTime = Random.FRandRange(1.5f, 3.f); // dazed for a moment

	const float Metres = static_cast<float>(FVector::Dist2D(FlightOrigin, Where)) / 100.f;
	if (Metres >= 4.f)
	{
		LIChaos::Report(this, ELIMoment::AnimalLaunched, LaunchedBy, FString(), static_cast<uint8>(Species), Metres);
	}
}
