// Copyright LOST ISLAND Team. All Rights Reserved.

#include "Mining/LIMiningComponent.h"

#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Mining/LIMine.h"
#include "World/LIIslandGenerator.h"

namespace
{
	constexpr float NoticeSeconds = 4.f;
	/** The mine's top sits this far above the highest ground under it, so the terrain never hides it. */
	constexpr float GroundClearanceCm = 10.f;
}

ULIMiningComponent::ULIMiningComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void ULIMiningComponent::BeginPlay()
{
	Super::BeginPlay();
	FindMine();
}

ALIMine* ULIMiningComponent::FindMine()
{
	if (!Mine)
	{
		for (TActorIterator<ALIMine> It(GetWorld()); It; ++It)
		{
			Mine = *It;
			break;
		}
	}
	return Mine;
}

void ULIMiningComponent::SpawnMineNearOwner()
{
	ACharacter* CharacterOwner = Cast<ACharacter>(GetOwner());
	if (!CharacterOwner)
	{
		return;
	}
	const float HalfHeight = CharacterOwner->GetCapsuleComponent() ? CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 88.f;
	const FVector Feet = CharacterOwner->GetActorLocation() - FVector(0.f, 0.f, HalfHeight);
	const FVector MineFeet(Feet.X, Feet.Y, HighestGroundUnderMine(Feet) + GroundClearanceCm);

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	Mine = GetWorld()->SpawnActor<ALIMine>(ALIMine::StaticClass(), ALIMine::OriginFromStartFeet(MineFeet), FRotator::ZeroRotator, Params);
	if (Mine)
	{
		CharacterOwner->TeleportTo(MineFeet + FVector(0.f, 0.f, HalfHeight), CharacterOwner->GetActorRotation());
		Notice(TEXT("Mina e lângă stație, la nivelul pământului. Ține clic stânga ca să sapi."));
	}
}

float ULIMiningComponent::HighestGroundUnderMine(const FVector& Feet) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return Feet.Z;
	}

	// The footprint is the one ALIMine::OriginFromStartFeet puts under the player.
	const FVector Origin = ALIMine::OriginFromStartFeet(Feet);
	constexpr int32 Samples = 9;
	float Highest = -BIG_NUMBER;
	bool bFound = false;

	for (int32 I = 0; I < Samples; ++I)
	{
		for (int32 J = 0; J < Samples; ++J)
		{
			const float CellX = 0.5f + I * (ALIMine::SizeX - 1) / float(Samples - 1);
			const float CellZ = 0.5f + J * (ALIMine::SizeZ - 1) / float(Samples - 1);
			const FVector Top(Origin.X + CellX * ALIMine::CellCm, Origin.Y + CellZ * ALIMine::CellCm, Feet.Z + 10000.0);
			const FVector Bottom(Top.X, Top.Y, Feet.Z - 10000.0);

			TArray<FHitResult> Hits;
			FCollisionQueryParams Params;
			Params.AddIgnoredActor(GetOwner());
			World->LineTraceMultiByObjectType(Hits, Top, Bottom, FCollisionObjectQueryParams(ECC_WorldStatic), Params);
			// Hits come nearest first, so the first island hit is the top of the ground. Roofs and props are skipped.
			for (const FHitResult& Hit : Hits)
			{
				if (Cast<ALIIslandGenerator>(Hit.GetActor()))
				{
					Highest = FMath::Max(Highest, static_cast<float>(Hit.ImpactPoint.Z));
					bFound = true;
					break;
				}
			}
		}
	}
	return bFound ? Highest : Feet.Z;
}

void ULIMiningComponent::Notice(const FString& Text)
{
	LastNotice = Text;
	NoticeTimeLeft = NoticeSeconds;
	OnNotice.Broadcast(Text);
}

void ULIMiningComponent::ResetDig()
{
	DigProgress = 0.f;
	DigTarget = FIntVector(-1, -1, -1);
}

void ULIMiningComponent::SetDigHeld(bool bHeld)
{
	bDigHeld = bHeld;
	if (!bHeld)
	{
		ResetDig();
	}
}

float ULIMiningComponent::GetSackWeightKg() const
{
	float Total = 0.f;
	for (const FLIVein& Vein : Sack)
	{
		Total += LIMining::OreWeightKg(Vein.Ore);
	}
	return Total;
}

bool ULIMiningComponent::CanTake(const FLIVein& Vein) const
{
	return GetSackWeightKg() + LIMining::OreWeightKg(Vein.Ore) <= SackCapacityKg + KINDA_SMALL_NUMBER;
}

float ULIMiningComponent::MarketMultiplier() const
{
	// The price drifts up and down by 20 percent over about nine minutes.
	return 1.f + 0.2f * FMath::Sin(GetWorld()->GetTimeSeconds() / 90.f);
}

bool ULIMiningComponent::IsNearStation()
{
	ALIMine* MineActor = FindMine();
	return MineActor && GetOwner() && MineActor->DistanceToStation(GetOwner()->GetActorLocation()) <= StationReachCm;
}

void ULIMiningComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	NoticeTimeLeft = FMath::Max(0.f, NoticeTimeLeft - DeltaTime);

	// Once per session: spawn a mine if the level has none and this is the player's own character.
	APawn* PawnOwner = Cast<APawn>(GetOwner());
	if (!bMineChecked && PawnOwner && PawnOwner->IsLocallyControlled())
	{
		bMineChecked = true;
		if (!FindMine() && bSpawnMineIfMissing)
		{
			SpawnMineNearOwner();
		}
	}

	if (!bDigHeld)
	{
		DigStatus.Reset();
		return;
	}

	ALIMine* MineActor = FindMine();
	APlayerController* PC = PawnOwner ? Cast<APlayerController>(PawnOwner->GetController()) : nullptr;
	if (!MineActor || !PC)
	{
		ResetDig();
		DigStatus = TEXT("Nu există mină sau controller.");
		return;
	}

	FVector ViewLocation;
	FRotator ViewRotation;
	PC->GetPlayerViewPoint(ViewLocation, ViewRotation);

	FIntVector Cell;
	FIntVector Normal;
	if (!MineActor->Raycast(ViewLocation, ViewRotation.Vector(), ReachCm, Cell, Normal))
	{
		ResetDig();
		DigStatus = TEXT("Nu văd niciun bloc solid în 3 m. Privește spre pământ.");
		return;
	}

	const FLIMineCell* Block = MineActor->GetCell(Cell);
	if (!Block)
	{
		ResetDig();
		DigStatus = TEXT("Blocul e în afara minei.");
		return;
	}

	const float Hardness = LIMining::Hardness(Block->Rock);
	if (Hardness < 0.f)
	{
		ResetDig();
		DigStatus = TEXT("Blocul acesta nu se sapă (stație sau aer).");
		Notice(TEXT("Asta nu se poate săpa."));
		return;
	}
	if (Hardness > LIMining::HandsTier)
	{
		ResetDig();
		DigStatus = TEXT("Piatra e prea tare pentru mâini.");
		Notice(TEXT("Cu mâinile nu poți săpa piatra asta. Îți trebuie o unealtă."));
		return;
	}
	if (Block->bHasVein && !CanTake(Block->Vein))
	{
		ResetDig();
		DigStatus = TEXT("Sacul e plin.");
		Notice(TEXT("Sacul e plin. Du-te la stația de vânzare."));
		return;
	}

	if (DigTarget != Cell)
	{
		DigTarget = Cell;
		DigProgress = 0.f;
	}
	DigProgress += DeltaTime / (Hardness * LIMining::SecondsPerHardness);
	DigStatus = FString::Printf(TEXT("Sap: %d%%"), FMath::FloorToInt(FMath::Clamp(DigProgress, 0.f, 1.f) * 100.f));
	if (DigProgress < 1.f)
	{
		return;
	}

	const FLIDigResult Result = MineActor->DigCell(Cell);
	ResetDig();
	if (!Result.bDug)
	{
		return;
	}

	if (Result.Removed.bHasVein)
	{
		Sack.Add(Result.Removed.Vein);
		Notice(FString::Printf(TEXT("Ai scos %s (puritate %d%%)."), *LIMining::OreName(Result.Removed.Vein.Ore), Result.Removed.Vein.Purity));
	}
	for (const FLIVein& Vein : Result.Revealed)
	{
		Notice(FString::Printf(TEXT("Ai descoperit %s (puritate %d%%)!"), *LIMining::OreName(Vein.Ore), Vein.Purity));
	}
}

void ULIMiningComponent::SellAtStation()
{
	ALIMine* MineActor = FindMine();
	if (!MineActor)
	{
		Notice(TEXT("Nu există nicio mină în nivel."));
		return;
	}
	if (!IsNearStation())
	{
		Notice(TEXT("Mergi la stația de vânzare."));
		return;
	}
	if (Sack.IsEmpty())
	{
		Notice(TEXT("Sacul e gol."));
		return;
	}

	const float Market = MarketMultiplier();
	int32 Total = 0;
	for (const FLIVein& Vein : Sack)
	{
		Total += LIMining::PriceOf(Vein, Market);
	}
	const int32 Count = Sack.Num();
	Sack.Empty();
	Money += Total;
	Notice(FString::Printf(TEXT("Ai vândut %d bucăți pentru %d lei. Ai acum %d lei."), Count, Total, Money));
}
