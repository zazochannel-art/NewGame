// Copyright LOST ISLAND Team. All Rights Reserved.

#include "Core/LIChaos.h"

#include "Character/LICharacter.h"
#include "Core/LIGameState.h"
#include "Vehicles/LIVehicle.h"
#include "World/LIFarmAnimal.h"
#include "World/LIPhysicsProp.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerState.h"
#include "HAL/PlatformTime.h"

#define LOCTEXT_NAMESPACE "LIChaos"

bool LIChaos::IsOn(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const ALIGameState* GameState = World ? World->GetGameState<ALIGameState>() : nullptr;
	return GameState && GameState->IsChaosPhysics();
}

FString LIChaos::PlayerNameOf(const AActor* Actor)
{
	// A driver's controller possesses the vehicle, so the vehicle carries the player state while driving.
	if (const APawn* Pawn = Cast<APawn>(Actor))
	{
		if (const APlayerState* PlayerState = Pawn->GetPlayerState())
		{
			return PlayerState->GetPlayerName();
		}
	}
	if (const ALIVehicle* Vehicle = Cast<ALIVehicle>(Actor))
	{
		if (const ALICharacter* Driver = Vehicle->GetDriver(); Driver && Driver->GetPlayerState())
		{
			return Driver->GetPlayerState()->GetPlayerName();
		}
	}
	return FString();
}

void LIChaos::Report(const UObject* WorldContext, ELIMoment Kind, const FString& Who, const FString& Other, uint8 Extra, float Value)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	ALIGameState* GameState = World ? World->GetGameState<ALIGameState>() : nullptr;
	if (GameState && GameState->HasAuthority())
	{
		GameState->ReportMoment(Kind, Who, Other, Extra, Value);
	}
}

void LIChaos::Shove(ALICharacter* By)
{
	if (!By || !By->HasAuthority() || By->IsDead() || By->GetSeatedVehicle())
	{
		return;
	}
	UWorld* World = By->GetWorld();
	const bool bChaos = IsOn(By);
	const FVector From = By->GetActorLocation();
	// Where the player looks (the camera), flattened: that is what they mean to shove.
	const float Yaw = By->GetController() ? By->GetController()->GetControlRotation().Yaw : By->GetActorRotation().Yaw;
	const FVector Forward = FRotator(0.f, Yaw, 0.f).Vector();

	AActor* Best = nullptr;
	float BestDistance = 230.f;
	auto Consider = [&](AActor* Candidate, float Size)
	{
		if (!Candidate || Candidate == By)
		{
			return;
		}
		FVector To = Candidate->GetActorLocation() - From;
		if (FMath::Abs(To.Z) > 250.f)
		{
			return;
		}
		To.Z = 0.f;
		const float Distance = static_cast<float>(To.Size()) - Size;
		if (Distance > BestDistance)
		{
			return;
		}
		if (To.SizeSquared() > 1.f && FVector::DotProduct(To.GetSafeNormal(), Forward) < 0.4f)
		{
			return; // behind or beside: only what is in front
		}
		BestDistance = Distance;
		Best = Candidate;
	};
	for (TActorIterator<ALIFarmAnimal> It(World); It; ++It)
	{
		Consider(*It, It->GetSpecies() == ELIAnimalSpecies::Cow ? 70.f : 35.f);
	}
	for (TActorIterator<ALIPhysicsProp> It(World); It; ++It)
	{
		Consider(*It, 40.f);
	}
	for (TActorIterator<ALICharacter> It(World); It; ++It)
	{
		if (!It->IsDead() && !It->GetSeatedVehicle())
		{
			Consider(*It, 0.f);
		}
	}

	By->MulticastPlayAction(ELICharacterAction::Gather); // the swing, hit or miss
	if (!Best)
	{
		return;
	}
	const FString ByName = PlayerNameOf(By);
	if (ALIFarmAnimal* Animal = Cast<ALIFarmAnimal>(Best))
	{
		Animal->Launch(bChaos ? Forward * 750.f + FVector(0.f, 0.f, 800.f) : Forward * 260.f + FVector(0.f, 0.f, 380.f), ByName);
	}
	else if (ALIPhysicsProp* Prop = Cast<ALIPhysicsProp>(Best))
	{
		Prop->Shove(bChaos ? Forward * 950.f + FVector(0.f, 0.f, 520.f) : Forward * 420.f + FVector(0.f, 0.f, 180.f));
	}
	else if (ALICharacter* Victim = Cast<ALICharacter>(Best))
	{
		Victim->LaunchCharacter(bChaos ? Forward * 1100.f + FVector(0.f, 0.f, 620.f) : Forward * 450.f + FVector(0.f, 0.f, 260.f), true, true);
		Victim->MulticastPlayAction(ELICharacterAction::HitReact);
		Report(By, ELIMoment::Shoved, ByName, PlayerNameOf(Victim));
	}
}

// ---------------------------------------------------------------------------
// ALIGameState: the feed
// ---------------------------------------------------------------------------

void ALIGameState::ReportMoment(ELIMoment Kind, const FString& Who, const FString& Other, uint8 Extra, float Value)
{
	if (!HasAuthority())
	{
		return;
	}
	// A record flight is always news; joins and leaves too. Everything else at most once a second and a half per kind,
	// so a bulldozer ploughing through a flock does not flood the screen.
	const bool bRecord = Kind == ELIMoment::AnimalLaunched && Value > BestFlightMetres && Value >= 8.f;
	if (Kind == ELIMoment::AnimalLaunched && Value > BestFlightMetres)
	{
		BestFlightMetres = Value;
	}
	const bool bAlways = bRecord || Kind == ELIMoment::Joined || Kind == ELIMoment::Left;
	const double Now = GetWorld()->GetTimeSeconds();
	double& Last = LastMomentTime.FindOrAdd(static_cast<uint8>(Kind), -100.0);
	if (!bAlways && Now - Last < 1.5)
	{
		return;
	}
	Last = Now;
	MulticastMoment(Kind, Who, Other, static_cast<uint8>(Extra | (bRecord ? 0x80 : 0)), Value);
}

void ALIGameState::MulticastMoment_Implementation(ELIMoment Kind, const FString& Who, const FString& Other, uint8 Extra, float Value)
{
	if (GetNetMode() == NM_DedicatedServer)
	{
		return;
	}
	const FText WhoText = FText::FromString(Who.IsEmpty() ? FString(TEXT("?")) : Who);
	const FText OtherText = FText::FromString(Other.IsEmpty() ? FString(TEXT("?")) : Other);
	const bool bRecord = (Extra & 0x80) != 0;
	FNumberFormattingOptions OneDecimal;
	OneDecimal.MinimumFractionalDigits = 1;
	OneDecimal.MaximumFractionalDigits = 1;
	const FText Metres = FText::AsNumber(FMath::RoundToInt(Value));

	FText Text;
	bool bBig = bRecord;
	switch (Kind)
	{
	case ELIMoment::Joined:
		Text = FText::Format(LOCTEXT("Joined", "{0} joined the farm"), WhoText);
		break;
	case ELIMoment::Left:
		Text = FText::Format(LOCTEXT("Left", "{0} left the farm"), WhoText);
		break;
	case ELIMoment::AnimalLaunched:
	{
		const ELIAnimalSpecies Species = static_cast<ELIAnimalSpecies>(Extra & 0x7F);
		if (Who.IsEmpty())
		{
			Text = Species == ELIAnimalSpecies::Sheep ? FText::Format(LOCTEXT("SheepFlew", "A sheep flew {0} m!"), Metres)
				: Species == ELIAnimalSpecies::Hen ? FText::Format(LOCTEXT("HenFlew", "A hen flew {0} m!"), Metres)
				: FText::Format(LOCTEXT("CowFlew", "A cow flew {0} m!"), Metres);
		}
		else
		{
			Text = Species == ELIAnimalSpecies::Sheep ? FText::Format(LOCTEXT("SheepLaunched", "{0} sent a sheep flying {1} m!"), WhoText, Metres)
				: Species == ELIAnimalSpecies::Hen ? FText::Format(LOCTEXT("HenLaunched", "{0} sent a hen flying {1} m!"), WhoText, Metres)
				: FText::Format(LOCTEXT("CowLaunched", "{0} sent a cow flying {1} m!"), WhoText, Metres);
		}
		if (bRecord)
		{
			Text = FText::Format(LOCTEXT("NewRecord", "{0}  NEW RECORD!"), Text);
		}
		bBig = bBig || Value >= 20.f;
		break;
	}
	case ELIMoment::PlayerLaunched:
		Text = FText::Format(LOCTEXT("PlayerLaunched", "{0} ran over {1}! Up, up and away!"), WhoText, OtherText);
		bBig = true;
		break;
	case ELIMoment::Shoved:
		Text = FText::Format(LOCTEXT("Shoved", "{0} shoved {1}!"), WhoText, OtherText);
		break;
	case ELIMoment::BigAir:
		Text = FText::Format(LOCTEXT("BigAir", "{0}: {1} seconds in the air!"), WhoText, FText::AsNumber(Value, &OneDecimal));
		bBig = Value >= 2.5f;
		break;
	case ELIMoment::Rollover:
		Text = FText::Format(LOCTEXT("Rollover", "{0} rolled over! (R: back on the wheels)"), WhoText);
		break;
	case ELIMoment::BaleLaunched:
		Text = FText::Format(LOCTEXT("BaleLaunched", "{0} sent a hay bale flying!"), WhoText);
		break;
	default:
		return;
	}

	FMomentLine& Line = Moments.AddDefaulted_GetRef();
	Line.Text = Text;
	Line.Time = FPlatformTime::Seconds();
	Line.bBig = bBig;
	while (Moments.Num() > 6)
	{
		Moments.RemoveAt(0);
	}
}

#undef LOCTEXT_NAMESPACE
