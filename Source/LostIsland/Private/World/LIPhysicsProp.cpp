// Copyright LOST ISLAND Team. All Rights Reserved.

#include "World/LIPhysicsProp.h"

#include "Visuals/LILowPolyMesh.h"
#include "Vehicles/LIVehicle.h"
#include "World/LIDebris.h"
#include "Audio/LIAudio.h"
#include "Core/LIChaos.h"

#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/CollisionProfile.h"
#include "Net/UnrealNetwork.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "UObject/Package.h"
#include "ProceduralMeshComponent.h"

namespace
{
	// Round bale: lies on its side, the capsule axis is local Z.
	constexpr float BaleRadius = 60.f;
	constexpr float BaleHalfLength = 75.f;

	FVector BoxHalfExtent(ELIPropType Type)
	{
		switch (Type)
		{
		case ELIPropType::Barrel: return FVector(30.f, 30.f, 45.f);
		case ELIPropType::Cone:   return FVector(18.f, 18.f, 35.f);
		case ELIPropType::Pallet: return FVector(60.f, 50.f, 8.f);
		default:                  return FVector(40.f, 40.f, 40.f); // crate
		}
	}

	/** Surface feel per prop: friction and bounce (a cone skips, a hay bale thuds and stays put). */
	UPhysicalMaterial* PropPhysicalMaterial(ELIPropType Type)
	{
		static TMap<ELIPropType, TObjectPtr<UPhysicalMaterial>> Materials;
		if (TObjectPtr<UPhysicalMaterial>* Found = Materials.Find(Type))
		{
			return *Found;
		}
		float Friction = 0.7f;
		float Bounce = 0.1f;
		switch (Type)
		{
		case ELIPropType::HayBale: Friction = 0.95f; Bounce = 0.02f; break;
		case ELIPropType::Barrel:  Friction = 0.45f; Bounce = 0.3f;  break; // steel drum: slides and clangs
		case ELIPropType::Cone:    Friction = 0.8f;  Bounce = 0.35f; break; // rubbery plastic
		case ELIPropType::Pallet:  Friction = 0.75f; Bounce = 0.08f; break;
		default:                   Friction = 0.7f;  Bounce = 0.12f; break; // wooden crate
		}
		UPhysicalMaterial* Material = NewObject<UPhysicalMaterial>(GetTransientPackage());
		Material->AddToRoot();
		Material->Friction = Friction;
		Material->StaticFriction = Friction * 1.15f;
		Material->Restitution = Bounce;
		Materials.Add(Type, Material);
		return Material;
	}

	float PropMassKg(ELIPropType Type)
	{
		switch (Type)
		{
		case ELIPropType::HayBale: return 300.f;
		case ELIPropType::Barrel:  return 80.f;
		case ELIPropType::Cone:    return 4.f;
		case ELIPropType::Pallet:  return 25.f;
		default:                   return 40.f;
		}
	}
}

ALIPhysicsProp::ALIPhysicsProp()
{
	bReplicates = true;
	SetReplicateMovement(true);
	PrimaryActorTick.bCanEverTick = false;
}

void ALIPhysicsProp::InitBody(UPrimitiveComponent* InBody)
{
	Body = InBody;
	Body->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
	// Vehicle wheel rays query WorldStatic / WorldDynamic / PhysicsBody only, so a tyre never climbs a prop:
	// the chassis shoves it instead.
	Body->SetCollisionObjectType(ECC_Destructible);
	Body->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Body->SetCanEverAffectNavigation(false);
	Body->SetLinearDamping(0.15f);
	Body->SetAngularDamping(0.6f);
	Body->SetNotifyRigidBodyCollision(false);
	RootComponent = Body;

	Visual = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Visual"));
	Visual->SetupAttachment(Body);
	Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Visual->SetCanEverAffectNavigation(false);
}

void ALIPhysicsProp::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ALIPhysicsProp, Type, COND_InitialOnly);
	DOREPLIFETIME_CONDITION(ALIPhysicsProp, Variant, COND_InitialOnly);
	DOREPLIFETIME(ALIPhysicsProp, bBroken);
	DOREPLIFETIME(ALIPhysicsProp, BreakVelocity);
}

void ALIPhysicsProp::Setup(ELIPropType InType, int32 InVariant)
{
	Type = InType;
	Variant = InVariant;
}

TSubclassOf<ALIPhysicsProp> ALIPhysicsProp::GetClassFor(ELIPropType InType)
{
	if (InType == ELIPropType::HayBale)
	{
		return ALIPhysicsPropRound::StaticClass();
	}
	return ALIPhysicsPropBox::StaticClass();
}

float ALIPhysicsProp::GetGroundOffset(ELIPropType InType)
{
	return InType == ELIPropType::HayBale ? BaleRadius : BoxHalfExtent(InType).Z;
}

FRotator ALIPhysicsProp::GetSpawnRotation(ELIPropType InType, float Yaw)
{
	// Pitch 90 lays the bale's axis (local Z) horizontal.
	return InType == ELIPropType::HayBale ? FRotator(90.f, Yaw, 0.f) : FRotator(0.f, Yaw, 0.f);
}

void ALIPhysicsProp::BeginPlay()
{
	Super::BeginPlay();

	ApplyType();
	if (HasAuthority())
	{
		// Clients follow the replicated movement (the engine turns their simulation on to match).
		Body->SetSimulatePhysics(true);
	}
	// Hits on every machine: the impact sounds are local; only the server decides that a crate breaks.
	Body->SetNotifyRigidBodyCollision(true);
	Body->OnComponentHit.AddDynamic(this, &ALIPhysicsProp::OnBodyHit);
}

void ALIPhysicsProp::ApplyType()
{
	if (!Body)
	{
		return;
	}
	ShapeBody();
	Body->SetMassOverrideInKg(NAME_None, PropMassKg(Type), true);
	Body->SetPhysMaterialOverride(PropPhysicalMaterial(Type));
	Body->SetUseCCD(true); // light, thin props (cones, pallets) must not tunnel through a car hitting them at speed
	BuildProp();
}

void ALIPhysicsProp::BuildProp()
{
	if (!Visual)
	{
		return;
	}

	// Own art from Blender (Tools/Blender/make_props.py) when it is in the project; the code-built model is the fallback.
	if (ArtMesh)
	{
		ArtMesh->DestroyComponent();
		ArtMesh = nullptr;
	}
	static const TCHAR* const BarrelArt[] = { TEXT("Barrel_Blue"), TEXT("Barrel_Red"), TEXT("Barrel_Green") }; // same order as the paints below
	const TCHAR* ArtName = Type == ELIPropType::HayBale ? TEXT("HayBale") : Type == ELIPropType::Crate ? TEXT("Crate")
		: Type == ELIPropType::Barrel ? BarrelArt[FMath::Abs(Variant) % 3] : Type == ELIPropType::Cone ? TEXT("Cone") : TEXT("Pallet");
	ArtMesh = LIAttachArtMesh(this, Body, FVector::ZeroVector, ArtName, TEXT("Props"));
	if (ArtMesh)
	{
		Visual->ClearAllMeshSections();
		return;
	}

	FRandomStream Random(int32(Type) * 7919 + Variant * 131 + 17);
	FLILowPolyMesh Mesh;

	switch (Type)
	{
	case ELIPropType::HayBale:
	{
		// Sun-dried straw, a little uneven, two twine bands. The bale's axis is local Z.
		const float Shade = Random.FRandRange(-0.05f, 0.05f);
		const FLinearColor Straw(0.86f + Shade, 0.72f + Shade, 0.38f + Shade * 0.5f);
		const FLinearColor StrawEnd(0.74f + Shade, 0.58f + Shade, 0.28f);
		const FLinearColor Twine(0.48f, 0.32f, 0.18f);
		Mesh.AddFrustum(FTransform(FVector(0.f, 0.f, -BaleHalfLength)), 14, BaleRadius, BaleRadius, BaleHalfLength * 2.f, Straw, 0.03f, &Random);
		// Slightly sunken, darker spiral ends.
		for (const float Z : { -BaleHalfLength - 1.f, BaleHalfLength - 1.f })
		{
			Mesh.AddFrustum(FTransform(FVector(0.f, 0.f, Z)), 14, BaleRadius * 0.8f, BaleRadius * 0.8f, 2.f, StrawEnd);
		}
		for (const float Z : { -32.f, 28.f })
		{
			Mesh.AddFrustum(FTransform(FVector(0.f, 0.f, Z)), 14, BaleRadius + 1.2f, BaleRadius + 1.2f, 4.f, Twine);
		}
		break;
	}
	case ELIPropType::Crate:
	{
		const float Shade = Random.FRandRange(-0.06f, 0.06f);
		const FLinearColor Wood(0.62f + Shade, 0.44f + Shade, 0.24f + Shade * 0.5f);
		const FLinearColor Frame(0.42f + Shade, 0.28f + Shade, 0.14f);
		const float H = 40.f;
		Mesh.AddBox(FTransform::Identity, FVector(H - 2.f), Wood);
		// Darker frame on the edges, like nailed-on battens.
		for (const float A : { -1.f, 1.f })
		{
			for (const float B : { -1.f, 1.f })
			{
				Mesh.AddBox(FTransform(FVector(A * (H - 4.f), B * (H - 4.f), 0.f)), FVector(4.5f, 4.5f, H), Frame);
				Mesh.AddBox(FTransform(FVector(A * (H - 4.f), 0.f, B * (H - 4.f))), FVector(4.5f, H, 4.5f), Frame);
				Mesh.AddBox(FTransform(FVector(0.f, A * (H - 4.f), B * (H - 4.f))), FVector(H, 4.5f, 4.5f), Frame);
			}
		}
		// A diagonal brace on two faces.
		for (const float A : { -1.f, 1.f })
		{
			Mesh.AddBox(FTransform(FRotator(0.f, 0.f, 45.f), FVector(A * (H - 1.f), 0.f, 0.f)), FVector(2.f, H * 1.2f, 4.f), Frame);
		}
		break;
	}
	case ELIPropType::Barrel:
	{
		const FLinearColor Colors[] =
		{
			FLinearColor(0.12f, 0.32f, 0.62f), // blue
			FLinearColor(0.70f, 0.16f, 0.10f), // red
			FLinearColor(0.20f, 0.42f, 0.20f), // green
		};
		const FLinearColor Paint = Colors[FMath::Abs(Variant) % int32(UE_ARRAY_COUNT(Colors))];
		const FLinearColor Ring(Paint.R * 0.6f, Paint.G * 0.6f, Paint.B * 0.6f);
		const FLinearColor Lid(0.32f, 0.32f, 0.34f);
		Mesh.AddFrustum(FTransform(FVector(0.f, 0.f, -45.f)), 12, 29.f, 29.f, 90.f, Paint);
		for (const float Z : { -45.f, -18.f, 16.f, 42.f })
		{
			Mesh.AddFrustum(FTransform(FVector(0.f, 0.f, Z)), 12, 30.5f, 30.5f, 3.f, Ring);
		}
		Mesh.AddFrustum(FTransform(FVector(0.f, 0.f, 44.f)), 12, 26.f, 26.f, 1.5f, Lid);
		Mesh.AddFrustum(FTransform(FVector(12.f, 0.f, 45.f)), 6, 3.f, 3.f, 2.f, Ring); // bung
		break;
	}
	case ELIPropType::Cone:
	{
		const FLinearColor Orange(0.98f, 0.36f, 0.06f);
		const FLinearColor White(0.95f, 0.95f, 0.92f);
		Mesh.AddBox(FTransform(FVector(0.f, 0.f, -33.f)), FVector(19.f, 19.f, 2.f), Orange);
		Mesh.AddFrustum(FTransform(FVector(0.f, 0.f, -31.f)), 10, 14.f, 2.5f, 66.f, Orange);
		// White reflective band (follows the cone's taper, slightly proud of it).
		Mesh.AddFrustum(FTransform(FVector(0.f, 0.f, -5.f)), 10, 9.7f, 7.6f, 12.f, White);
		break;
	}
	case ELIPropType::Pallet:
	{
		const float Shade = Random.FRandRange(-0.05f, 0.05f);
		const FLinearColor Wood(0.72f + Shade, 0.58f + Shade, 0.38f + Shade);
		const FLinearColor Block(0.55f + Shade, 0.42f + Shade, 0.26f);
		for (const float Y : { -42.f, 0.f, 42.f })
		{
			Mesh.AddBox(FTransform(FVector(0.f, Y, -3.f)), FVector(60.f, 7.f, 5.f), Block); // runners
		}
		for (const float X : { -50.f, -25.f, 0.f, 25.f, 50.f })
		{
			Mesh.AddBox(FTransform(FVector(X, 0.f, 5.5f)), FVector(9.f, 50.f, 2.f), Wood); // top boards
		}
		for (const float X : { -50.f, 0.f, 50.f })
		{
			Mesh.AddBox(FTransform(FVector(X, 0.f, -7.f)), FVector(9.f, 50.f, 1.f), Wood); // bottom boards
		}
		break;
	}
	}

	Mesh.ApplyTo(Visual);
}

// ---------------------------------------------------------------------------

ALIPhysicsPropBox::ALIPhysicsPropBox()
{
	UBoxComponent* Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Body"));
	Box->InitBoxExtent(FVector(40.f));
	InitBody(Box);
}

void ALIPhysicsPropBox::ShapeBody()
{
	if (UBoxComponent* Box = Cast<UBoxComponent>(Body))
	{
		Box->SetBoxExtent(BoxHalfExtent(GetPropType()));
	}
}

ALIPhysicsPropRound::ALIPhysicsPropRound()
{
	UCapsuleComponent* Capsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Body"));
	Capsule->InitCapsuleSize(BaleRadius, BaleHalfLength);
	InitBody(Capsule);
}

void ALIPhysicsPropRound::ShapeBody()
{
	if (UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(Body))
	{
		Capsule->SetCapsuleSize(BaleRadius, BaleHalfLength);
	}
}

void ALIPhysicsProp::OnBodyHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	if (bBroken || !Body || GetGameTimeSinceCreation() < 2.f) // let a fresh stack settle first
	{
		return;
	}
	// How hard the knock was: the change of speed it gave the prop, or a vehicle ramming it.
	const float DeltaV = NormalImpulse.Size() / FMath::Max(Body->GetMass(), 1.f);
	PlayImpactSound(DeltaV, Hit.ImpactPoint);
	const ALIVehicle* Vehicle = Cast<ALIVehicle>(OtherActor);

	// Chaos physics: rammed bales, barrels and cones do not just slide away, they leap into the air and tumble.
	const float Now = GetWorld()->GetTimeSeconds();
	if (HasAuthority() && Vehicle && Type != ELIPropType::Crate && Now - LastPopTime > 1.f && LIChaos::IsOn(this))
	{
		const float Kmh = FMath::Abs(Vehicle->GetSpeedKmh());
		if (Kmh > 15.f)
		{
			LastPopTime = Now;
			Body->AddImpulse(Vehicle->GetVelocity() * 0.6f + FVector(0.f, 0.f, 350.f + Kmh * 14.f), NAME_None, /*bVelChange*/ true);
			Body->AddAngularImpulseInDegrees(FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f)) * 420.f,
				NAME_None, /*bVelChange*/ true);
			if (Type == ELIPropType::HayBale && Kmh > 25.f)
			{
				LIChaos::Report(this, ELIMoment::BaleLaunched, LIChaos::PlayerNameOf(Vehicle));
			}
		}
	}

	if (!HasAuthority() || Type != ELIPropType::Crate)
	{
		return;
	}
	if (DeltaV < CrateBreakSpeed && !(Vehicle && Vehicle->GetSpeedKmh() > 18.f))
	{
		return;
	}
	bBroken = true;
	BreakVelocity = OtherComp && OtherComp->IsSimulatingPhysics() ? OtherComp->GetPhysicsLinearVelocity() : Body->GetPhysicsLinearVelocity();
	ShowBroken();
	SetLifeSpan(2.f); // gone for everyone; the planks are local and fade on their own
}

void ALIPhysicsProp::Shove(const FVector& VelocityChange)
{
	if (!HasAuthority() || bBroken || !Body || !Body->IsSimulatingPhysics())
	{
		return;
	}
	Body->AddImpulse(VelocityChange, NAME_None, /*bVelChange*/ true);
	Body->AddAngularImpulseInDegrees(FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f)) * 300.f,
		NAME_None, /*bVelChange*/ true);
	LastPopTime = GetWorld()->GetTimeSeconds();
}

void ALIPhysicsProp::PlayImpactSound(float DeltaV, const FVector& Where)
{
	// Only knocks you would hear: a real bump, not resting contact or a slow roll; at most a few per second.
	constexpr float MinSpeed = 110.f; // cm/s change of speed
	const float Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	if (DeltaV < MinSpeed || Now - LastImpactSoundTime < 0.12f)
	{
		return;
	}
	LastImpactSoundTime = Now;
	const float Strength = FMath::Clamp((DeltaV - MinSpeed) / 650.f, 0.f, 1.f);
	const TCHAR* Sound = Type == ELIPropType::Barrel ? TEXT("impact_metal") : Type == ELIPropType::Cone ? TEXT("impact_plastic")
		: Type == ELIPropType::HayBale ? TEXT("impact_hay") : TEXT("impact_wood");
	// Soft knocks are quieter and a touch higher; hard ones full and deep.
	LIAudio::PlayAt(this, Sound, Where.IsNearlyZero() ? GetActorLocation() : Where, FMath::Lerp(0.18f, 1.f, Strength),
		FMath::Lerp(1.12f, 0.92f, Strength) * FMath::FRandRange(0.94f, 1.06f), 2800.f);
}

void ALIPhysicsProp::ShowBroken()
{
	if (!Body || Body->GetCollisionEnabled() == ECollisionEnabled::NoCollision)
	{
		return; // already shown
	}
	Body->SetSimulatePhysics(false);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (Visual)
	{
		Visual->SetVisibility(false);
	}
	if (ArtMesh)
	{
		ArtMesh->SetVisibility(false);
	}
	LIAudio::PlayAt(this, TEXT("wood_smash"), Body->GetComponentLocation(), 0.9f, FMath::FRandRange(1.0f, 1.2f), 4000.f);
	// Planks burst out from the crate and carry on the way the hit went.
	const FTransform Frame = Body->GetComponentTransform();
	const FVector Push = FVector(BreakVelocity) * 0.45f;
	for (int32 Index = 0; Index < 8; ++Index)
	{
		const FVector Local(FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(-25.f, 30.f));
		const FVector Out = Frame.TransformVector(Local).GetSafeNormal();
		const FRotator Rotation = Frame.Rotator() + FRotator(FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(0.f, 180.f), FMath::FRandRange(-60.f, 60.f));
		ALIDebris::Spawn(GetWorld(), TEXT("Plank"), FTransform(Rotation, Frame.TransformPosition(Local)), FVector(76.f, 24.f, 4.f),
			FLinearColor(0.66f, 0.48f, 0.27f), Push + Out * FMath::FRandRange(200.f, 380.f) + FVector(0.f, 0.f, 260.f), 3.f, 6.f);
	}
}
