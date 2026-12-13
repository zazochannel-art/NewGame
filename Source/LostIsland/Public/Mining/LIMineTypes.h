// Copyright LOST ISLAND Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "LIMineTypes.generated.h"

/** What a mine cell is made of. Air is empty: dug out, or a natural cave. */
UENUM(BlueprintType)
enum class ELIRock : uint8
{
	Air,
	Dirt,
	Sand,
	SoftRock,
	HardRock,
	DenseStone,
	/** Sell station walls. Cannot be dug. */
	Concrete,
	/** Sell station roof. Cannot be dug. */
	Station
};

UENUM(BlueprintType)
enum class ELIOre : uint8
{
	Gold,
	Silver,
	Copper,
	Iron,
	Coal,
	Diamond
};

/** Ore inside a cell. Purity is a percent; for diamonds it is the clarity. */
USTRUCT(BlueprintType)
struct LOSTISLAND_API FLIVein
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Mining")
	ELIOre Ore = ELIOre::Gold;

	UPROPERTY(BlueprintReadOnly, Category = "Mining")
	int32 Purity = 0;
};

/** Mining rules and economy numbers, in one place for tuning. */
namespace LIMining
{
	/** Bare hands dig up to this hardness: soil and soft rock. Harder rock needs a tool (a later phase). */
	constexpr float HandsTier = 2.f;

	/** Seconds of digging per hardness point. Soil (1.0) takes half a second with bare hands. */
	constexpr float SecondsPerHardness = 0.5f;

	/** Share of the market price paid for raw ore. Refining (phase 2) raises it. */
	constexpr float RawOreFactor = 0.5f;

	/** Digging difficulty, 1 = soil. Negative means the cell cannot be dug at all. */
	inline float Hardness(ELIRock Rock)
	{
		switch (Rock)
		{
		case ELIRock::Dirt:       return 1.f;
		case ELIRock::Sand:       return 0.8f;
		case ELIRock::SoftRock:   return 2.f;
		case ELIRock::HardRock:   return 4.f;
		case ELIRock::DenseStone: return 8.f;
		default:                  return -1.f;
		}
	}

	inline bool IsSolid(ELIRock Rock)
	{
		return Rock != ELIRock::Air;
	}

	inline FLinearColor RockColor(ELIRock Rock)
	{
		switch (Rock)
		{
		case ELIRock::Dirt:       return FLinearColor(0.42f, 0.30f, 0.18f);
		case ELIRock::Sand:       return FLinearColor(0.86f, 0.78f, 0.55f);
		case ELIRock::SoftRock:   return FLinearColor(0.55f, 0.52f, 0.47f);
		case ELIRock::HardRock:   return FLinearColor(0.40f, 0.39f, 0.38f);
		case ELIRock::DenseStone: return FLinearColor(0.26f, 0.26f, 0.28f);
		case ELIRock::Concrete:   return FLinearColor(0.62f, 0.62f, 0.60f);
		case ELIRock::Station:    return FLinearColor(0.95f, 0.60f, 0.15f);
		default:                  return FLinearColor::Black;
		}
	}

	inline FLinearColor OreColor(ELIOre Ore)
	{
		switch (Ore)
		{
		case ELIOre::Gold:    return FLinearColor(1.00f, 0.78f, 0.15f);
		case ELIOre::Silver:  return FLinearColor(0.85f, 0.87f, 0.90f);
		case ELIOre::Copper:  return FLinearColor(0.78f, 0.42f, 0.20f);
		case ELIOre::Iron:    return FLinearColor(0.55f, 0.25f, 0.15f);
		case ELIOre::Coal:    return FLinearColor(0.06f, 0.06f, 0.07f);
		case ELIOre::Diamond: return FLinearColor(0.60f, 0.95f, 1.00f);
		}
		return FLinearColor::White;
	}

	inline FString OreName(ELIOre Ore)
	{
		switch (Ore)
		{
		case ELIOre::Gold:    return TEXT("aur");
		case ELIOre::Silver:  return TEXT("argint");
		case ELIOre::Copper:  return TEXT("cupru");
		case ELIOre::Iron:    return TEXT("fier");
		case ELIOre::Coal:    return TEXT("cărbune");
		case ELIOre::Diamond: return TEXT("diamant");
		}
		return TEXT("?");
	}

	inline float OreWeightKg(ELIOre Ore)
	{
		switch (Ore)
		{
		case ELIOre::Gold:    return 1.2f;
		case ELIOre::Silver:  return 1.0f;
		case ELIOre::Copper:  return 1.4f;
		case ELIOre::Iron:    return 2.0f;
		case ELIOre::Coal:    return 1.5f;
		case ELIOre::Diamond: return 0.2f;
		}
		return 1.f;
	}

	/** Lei per piece at 100% purity, before the market and the raw-ore factor. */
	inline float OreBasePrice(ELIOre Ore)
	{
		switch (Ore)
		{
		case ELIOre::Gold:    return 120.f;
		case ELIOre::Silver:  return 40.f;
		case ELIOre::Copper:  return 18.f;
		case ELIOre::Iron:    return 8.f;
		case ELIOre::Coal:    return 6.f;
		case ELIOre::Diamond: return 400.f;
		}
		return 0.f;
	}

	/** What the station pays for one piece of raw ore. */
	inline int32 PriceOf(const FLIVein& Vein, float Market)
	{
		return FMath::RoundToInt(OreBasePrice(Vein.Ore) * (Vein.Purity / 100.f) * Market * RawOreFactor);
	}
}
