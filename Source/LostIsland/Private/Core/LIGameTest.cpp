// Copyright LOST ISLAND Team. All Rights Reserved.
//
// LIGameTest: a scripted play-test of the whole game (see the declaration in LIPlayerController.h).
// Every check drives the real game code (the tractor's implements, the silo, the dealer...), never a shortcut,
// and logs one "LIGameTest: PASS|FAIL" line, so a run from the command line is easy to read back.

#include "Core/LIPlayerController.h"
#include "Audio/LIAudio.h"

#include "Character/LICharacter.h"
#include "Construction/LIConstruction.h"
#include "Core/LIGameMode.h"
#include "Core/LIGameState.h"
#include "Crafting/LICraftingComponent.h"
#include "Farm/LIFarmField.h"
#include "Interaction/LIInteractable.h"
#include "Inventory/LIInventoryComponent.h"
#include "Items/LIItemTypes.h"
#include "LostIsland.h"
#include "Resources/LIResourceNode.h"
#include "Save/LISaveSubsystem.h"
#include "Survival/LISurvivalComponent.h"
#include "UI/LIGameSettings.h"
#include "UI/LILocalization.h"
#include "Vehicles/LIFarmVehicles.h"
#include "Vehicles/LIFuelPump.h"
#include "Vehicles/LIVehicle.h"
#include "Vehicles/LIVehicleDealer.h"
#include "World/LICampfire.h"
#include "World/LIFarmAnimal.h"
#include "World/LIFence.h"
#include "World/LIPhysicsProp.h"
#include "World/LIIslandGenerator.h"

#include "Components/BoxComponent.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

#if !UE_BUILD_SHIPPING
namespace LIGameTestPrivate
{
	/** One step: Begin sets something up (and may return false to fail at once), then after Wait seconds End checks. */
	struct FStep
	{
		FString Name;
		TFunction<bool(FString&)> Begin;
		float Wait = 0.f;
		TFunction<bool(FString&)> End;
	};

	struct FRun
	{
		TArray<FStep> Steps;
		int32 Index = -1;
		bool bInStep = false;
		double StepStart = 0.0;
		double WaitStart = 0.0;
		bool bQuit = false;
		int32 Passed = 0;
		TArray<FString> Failed;

		// Shared state between the steps.
		TWeakObjectPtr<ALIFarmField> Field;
		TWeakObjectPtr<ALITractor> Tractor;
		TWeakObjectPtr<ALIGrainTrailer> Trailer;
		TWeakObjectPtr<ALIDumpTruck> DumpTruck;
		TWeakObjectPtr<ALIVehicle> Refuelled;
		TWeakObjectPtr<ALIConstructionSite> Site;
		TWeakObjectPtr<ALIFarmAnimal> Animal;
		TWeakObjectPtr<ALIFence> Fence;
		TWeakObjectPtr<ALIPhysicsProp> Crate;
		FVector SmashPoint = FVector::ZeroVector;
		FVector AnimalStart = FVector::ZeroVector;
		FVector LaneStart = FVector::ZeroVector;
		FRotator LaneFacing = FRotator::ZeroRotator;
		float LaneSeconds = 10.f;
		int32 Before = 0;
		int32 MoneyBefore = 0;
		float FuelBefore = 0.f;
		FString Language;
	};

	FString ExpectFile()
	{
		return FPaths::ProjectSavedDir() / TEXT("LIGameTest_expected.txt");
	}

	FVector GroundAt(UWorld* World, FVector Point)
	{
		FHitResult Hit;
		if (World->LineTraceSingleByObjectType(Hit, Point + FVector(0.f, 0.f, 3000.f), Point - FVector(0.f, 0.f, 3000.f),
			FCollisionObjectQueryParams(ECC_WorldStatic)))
		{
			Point.Z = Hit.ImpactPoint.Z;
		}
		return Point;
	}

	/** Puts a vehicle down at a spot, standing still, as if it had been parked there. */
	void Park(ALIVehicle* Vehicle, const FVector& GroundPoint, const FRotator& Facing, float Lift = 140.f)
	{
		Vehicle->SetActorLocationAndRotation(GroundPoint + FVector(0.f, 0.f, Lift), FRotator(0.f, Facing.Yaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
		if (UBoxComponent* Chassis = Vehicle->GetChassis())
		{
			Chassis->SetPhysicsLinearVelocity(FVector::ZeroVector);
			Chassis->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
		}
		Vehicle->DevSetInput(0.f, 0.f);
	}

	template <typename T>
	T* First(UWorld* World)
	{
		TActorIterator<T> It(World);
		return It ? *It : nullptr;
	}

	template <typename T>
	int32 CountOf(UWorld* World)
	{
		int32 Count = 0;
		for (TActorIterator<T> It(World); It; ++It)
		{
			++Count;
		}
		return Count;
	}

	int32 TotalCells(UWorld* World, ELIFieldCell State)
	{
		int32 Count = 0;
		for (TActorIterator<ALIFarmField> It(World); It; ++It)
		{
			Count += It->CountCells(State);
		}
		return Count;
	}

	void SetImplement(ALITractor* Tractor, ELIFarmTool Tool)
	{
		if (Tractor->IsToolActive())
		{
			Tractor->DevToggleTool();
		}
		for (int32 Guard = 0; Guard < 4 && Tractor->GetImplement() != Tool; ++Guard)
		{
			Tractor->DevCycleTool();
		}
	}
}
#endif

void ALIPlayerController::LIGameTest(int32 bQuitWhenDone, const FString& Mode)
{
#if !UE_BUILD_SHIPPING
	using namespace LIGameTestPrivate;
	UWorld* World = GetWorld();
	if (!HasAuthority() || !World || World->GetNetMode() != NM_Standalone)
	{
		UE_LOG(LogLostIsland, Warning, TEXT("LIGameTest: run it in a standalone game."));
		return;
	}
	const ALIGameMode* GameMode = World->GetAuthGameMode<ALIGameMode>();
	const bool bValley = GameMode && GameMode->IsValleyWorld();
	const bool bVerify = Mode.Equals(TEXT("verify"), ESearchCase::IgnoreCase);

	TSharedRef<FRun> Run = MakeShared<FRun>();
	Run->bQuit = bQuitWhenDone != 0;
	TWeakObjectPtr<ALIPlayerController> WeakThis(this);

	auto GetCharacter = [WeakThis]() -> ALICharacter*
	{
		return WeakThis.IsValid() ? ALIVehicle::GetCharacterFromPawn(WeakThis->GetPawn()) : nullptr;
	};
	auto GetState = [World]() { return World->GetGameState<ALIGameState>(); };
	auto Shot = [](const FString& Name)
	{
		FScreenshotRequest::RequestScreenshot(FPaths::ScreenShotDir() / FString::Printf(TEXT("LIGame_%s.png"), *Name), false, false);
	};
	auto GetOut = [GetCharacter]()
	{
		if (ALICharacter* Character = GetCharacter())
		{
			if (ALIVehicle* Vehicle = Cast<ALIVehicle>(Character->GetSeatedVehicle()))
			{
				Vehicle->ExitVehicle();
			}
		}
	};
	auto StandAt = [GetCharacter, WeakThis, World](const FVector& Point, const FVector& LookAt)
	{
		ALICharacter* Character = GetCharacter();
		if (!Character || Character->GetSeatedVehicle())
		{
			return;
		}
		const FVector Ground = GroundAt(World, Point);
		const float Yaw = (LookAt - Ground).Rotation().Yaw;
		Character->TeleportTo(Ground + FVector(0.f, 0.f, 120.f), FRotator(0.f, Yaw, 0.f), false, true);
		if (WeakThis.IsValid())
		{
			WeakThis->SetControlRotation(FRotator(-15.f, Yaw, 0.f));
		}
	};
	auto Use = [GetCharacter](AActor* Target) -> bool
	{
		ALICharacter* Character = GetCharacter();
		if (!Character || !Target || !Target->Implements<ULIInteractable>())
		{
			return false;
		}
		const bool bCan = ILIInteractable::Execute_CanInteract(Target, Character);
		if (bCan)
		{
			ILIInteractable::Execute_Interact(Target, Character);
		}
		return bCan;
	};
	auto Add = [Run](const FString& Name, float Wait, TFunction<bool(FString&)> Begin, TFunction<bool(FString&)> End)
	{
		Run->Steps.Add({ Name, MoveTemp(Begin), Wait, MoveTemp(End) });
	};
	auto NoCheck = [](FString&) { return true; };

	if (bValley && !bVerify)
	{
		// ---- World ----
		Add(TEXT("World"), 0.f, NoCheck, [World, GetState](FString& Detail)
		{
			const ALIGameState* State = GetState();
			const int32 Fields = CountOf<ALIFarmField>(World);
			const int32 Dealers = CountOf<ALIVehicleDealer>(World);
			const int32 Depots = CountOf<ALIMaterialDepot>(World);
			const int32 Sites = CountOf<ALIConstructionSite>(World);
			const int32 Pumps = CountOf<ALIFuelPump>(World);
			const int32 Silos = CountOf<ALIGrainSilo>(World);
			const ALITractor* Tractor = First<ALITractor>(World);
			Detail = FString::Printf(TEXT("%d fields, %d silo, %d dealers, %d pump, %d depots, %d sites, %d vehicles, money %d, trailer %s"),
				Fields, Silos, Dealers, Pumps, Depots, Sites, CountOf<ALIVehicle>(World), State ? State->GetMoney() : -1,
				Tractor && Tractor->GetTrailer() ? TEXT("hitched") : TEXT("NOT hitched"));
			return State && State->IsFarmEconomyEnabled() && Fields == 4 && Silos == 1 && Dealers == 7 && Pumps == 1 && Depots == 3 && Sites == 2
				&& Tractor && Tractor->GetTrailer() && First<ALIDumpTruck>(World) && First<ALIPickupTruck>(World);
		});
		Add(TEXT("HUD on foot"), 1.f, [Shot](FString&) { Shot(TEXT("hud_on_foot")); return true; }, NoCheck);

		// ---- Farming: plough, sow, grow, ripen, harvest ----
		auto DriveLane = [Run, World, GetCharacter, GetOut](ELIFarmTool Tool, bool bWithTrailer, FString& Detail) -> bool
		{
			ALITractor* Tractor = Run->Tractor.Get();
			ALICharacter* Character = GetCharacter();
			if (!Tractor || !Character)
			{
				Detail = TEXT("no tractor or character");
				return false;
			}
			GetOut();
			ALIGrainTrailer* Trailer = Run->Trailer.Get();
			if (Trailer && Trailer->GetTractor())
			{
				Trailer->Unhitch();
			}
			SetImplement(Tractor, Tool);
			Park(Tractor, Run->LaneStart, Run->LaneFacing);
			if (bWithTrailer && Trailer)
			{
				Trailer->HitchTo(Tractor);
			}
			if (!Tractor->EnterVehicle(Character))
			{
				Detail = TEXT("could not get into the tractor");
				return false;
			}
			Tractor->SetFuel(-1.f);
			Tractor->DevToggleTool(); // lower it
			Tractor->DevSetInput(1.f, 0.f);
			return true;
		};
		auto StopLane = [Run]()
		{
			if (ALITractor* Tractor = Run->Tractor.Get())
			{
				Tractor->DevSetInput(0.f, 0.f);
				if (Tractor->IsToolActive())
				{
					Tractor->DevToggleTool();
				}
			}
		};

		Add(TEXT("Plough"), 0.f, [Run, World, DriveLane](FString& Detail)
		{
			ALIFarmField* Field = nullptr;
			for (TActorIterator<ALIFarmField> It(World); It; ++It)
			{
				if (It->GetFieldIndex() == 0)
				{
					Field = *It;
				}
			}
			Run->Field = Field;
			Run->Tractor = First<ALITractor>(World);
			Run->Trailer = Run->Tractor.IsValid() ? Run->Tractor->GetTrailer() : nullptr;
			if (!Field || !Run->Tractor.IsValid())
			{
				Detail = TEXT("no field 0 or no tractor");
				return false;
			}
			// A lane along X, 2.5 m in from the field's -Y edge; the tractor starts 7 m before the field.
			const float HalfX = Field->GetCellsX() * Field->GetCellSize() * 0.5f;
			const float HalfY = Field->GetCellsY() * Field->GetCellSize() * 0.5f;
			Run->LaneFacing = FRotator::ZeroRotator;
			Run->LaneStart = GroundAt(World, Field->GetActorLocation() + FVector(-HalfX - 700.f, -HalfY + 250.f, 0.f));
			Run->LaneSeconds = FMath::Clamp((2.f * HalfX + 700.f) / 380.f + 3.f, 8.f, 30.f); // ~14 km/h working speed
			Run->Before = Field->CountCells(ELIFieldCell::Plowed);
			return DriveLane(ELIFarmTool::Plough, false, Detail);
		}, NoCheck);
		Add(TEXT("Plough HUD"), 6.f, NoCheck, [Shot](FString&) { Shot(TEXT("hud_tractor_plough")); return true; });
		Add(TEXT("Plough result"), 0.f, NoCheck, [Run, StopLane](FString& Detail)
		{
			StopLane();
			const ALIFarmField* Field = Run->Field.Get();
			const int32 Now = Field ? Field->CountCells(ELIFieldCell::Plowed) : 0;
			Detail = FString::Printf(TEXT("ploughed cells %d -> %d (tractor %.1f km/h)"), Run->Before, Now,
				Run->Tractor.IsValid() ? Run->Tractor->GetSpeedKmh() : 0.f);
			return Now > Run->Before;
		});

		Add(TEXT("Sow"), 0.f, [Run, GetState, DriveLane](FString& Detail)
		{
			Run->Before = Run->Field.IsValid() ? Run->Field->CountCells(ELIFieldCell::Sown) : 0;
			Run->MoneyBefore = GetState() ? GetState()->GetMoney() : 0;
			return DriveLane(ELIFarmTool::Seeder, false, Detail);
		}, NoCheck);
		Add(TEXT("Sow result"), 0.f, NoCheck, [Run, GetState, StopLane](FString& Detail)
		{
			StopLane();
			const ALIFarmField* Field = Run->Field.Get();
			const int32 Sown = Field ? Field->GetNumCells() - Field->CountCells(ELIFieldCell::Grass) - Field->CountCells(ELIFieldCell::Plowed)
				- Field->CountCells(ELIFieldCell::Stubble) : 0;
			const int32 Money = GetState() ? GetState()->GetMoney() : 0;
			const int32 SeedCost = Field ? Field->SeedCostPerCell : 0;
			Detail = FString::Printf(TEXT("cells with a crop %d, money %d -> %d (seed %d a patch)"), Sown, Run->MoneyBefore, Money, SeedCost);
			return Sown > 0 && (Money == Run->MoneyBefore - Sown * SeedCost || Money == Run->MoneyBefore);
		});

		Add(TEXT("Growth"), 5.f, NoCheck, [Run](FString& Detail)
		{
			const ALIFarmField* Field = Run->Field.Get();
			float MaxGrowth = 0.f;
			if (Field)
			{
				for (const float G : Field->GetCellGrowth())
				{
					MaxGrowth = FMath::Max(MaxGrowth, G);
				}
			}
			Detail = FString::Printf(TEXT("highest growth after 5 s: %.3f (full at 1.0)"), MaxGrowth);
			return MaxGrowth > 0.f;
		});
		Add(TEXT("Rain"), 6.f, [WeakThis](FString&) { if (WeakThis.IsValid()) { WeakThis->LIRain(1.f); } return true; },
			[GetState, WeakThis, Shot](FString& Detail)
		{
			const float Rain = GetState() ? GetState()->GetRainAmount() : 0.f;
			Detail = FString::Printf(TEXT("rain amount %.2f"), Rain);
			Shot(TEXT("rain"));
			if (WeakThis.IsValid())
			{
				WeakThis->LIRain(0.f);
			}
			return Rain > 0.2f;
		});
		Add(TEXT("Ripen"), 1.f, [WeakThis](FString&) { if (WeakThis.IsValid()) { WeakThis->LIRipenFields(); } return true; },
			[World](FString& Detail)
		{
			const int32 Ripe = TotalCells(World, ELIFieldCell::Ripe);
			Detail = FString::Printf(TEXT("%d ripe cells"), Ripe);
			return Ripe > 0;
		});
		Add(TEXT("Harvest"), 0.f, [Run, DriveLane](FString& Detail)
		{
			Run->Before = Run->Trailer.IsValid() ? Run->Trailer->GetGrainKg() : 0;
			if (!Run->Trailer.IsValid())
			{
				Detail = TEXT("no grain trailer");
				return false;
			}
			return DriveLane(ELIFarmTool::Harvester, true, Detail);
		}, NoCheck);
		Add(TEXT("Harvest HUD"), 6.f, NoCheck, [Shot](FString&) { Shot(TEXT("hud_tractor_harvest")); return true; });
		Add(TEXT("Harvest result"), 0.f, NoCheck, [Run, StopLane](FString& Detail)
		{
			StopLane();
			const int32 Kg = Run->Trailer.IsValid() ? Run->Trailer->GetGrainKg() : 0;
			Detail = FString::Printf(TEXT("trailer %d -> %d kg, still hitched: %s"), Run->Before, Kg,
				Run->Trailer.IsValid() && Run->Trailer->GetTractor() ? TEXT("yes") : TEXT("no"));
			return Kg > Run->Before;
		});

		// ---- Silo: unload, then sell ----
		Add(TEXT("Silo unload"), 2.f, [Run, World, GetOut, StandAt](FString& Detail)
		{
			GetOut();
			ALIGrainSilo* Silo = First<ALIGrainSilo>(World);
			ALIGrainTrailer* Trailer = Run->Trailer.Get();
			if (!Silo || !Trailer)
			{
				Detail = TEXT("no silo or trailer");
				return false;
			}
			Trailer->Unhitch();
			const FVector Spot = GroundAt(World, Silo->GetActorLocation() + FVector(900.f, -900.f, 0.f));
			Park(Trailer, Spot, FRotator(0.f, 90.f, 0.f));
			StandAt(Silo->GetActorLocation() + FVector(450.f, 0.f, 0.f), Silo->GetActorLocation());
			return true;
		}, [Run, World, GetState, Use](FString& Detail)
		{
			ALIGameState* State = GetState();
			const int32 InTrailer = Run->Trailer.IsValid() ? Run->Trailer->GetGrainKg() : 0;
			const int32 SiloBefore = State ? State->GetGrainKg() : 0;
			Use(First<ALIGrainSilo>(World));
			const int32 SiloAfter = State ? State->GetGrainKg() : 0;
			Detail = FString::Printf(TEXT("trailer had %d kg, silo %d -> %d kg, trailer now %d kg"), InTrailer, SiloBefore, SiloAfter,
				Run->Trailer.IsValid() ? Run->Trailer->GetGrainKg() : -1);
			return InTrailer > 0 && SiloAfter == SiloBefore + InTrailer && Run->Trailer.IsValid() && Run->Trailer->GetGrainKg() == 0;
		});
		Add(TEXT("Silo sell"), 0.5f, [Shot](FString&) { Shot(TEXT("silo")); return true; }, [World, GetState, Use](FString& Detail)
		{
			ALIGameState* State = GetState();
			const int32 Kg = State ? State->GetGrainKg() : 0;
			const int32 Money = State ? State->GetMoney() : 0;
			const int32 Value = State ? State->GetGrainValue(Kg) : 0;
			Use(First<ALIGrainSilo>(World));
			const int32 After = State ? State->GetMoney() : 0;
			Detail = FString::Printf(TEXT("sold %d kg: money %d -> %d (expected +%d), silo now %d kg"), Kg, Money, After, Value,
				State ? State->GetGrainKg() : -1);
			return Kg > 0 && After == Money + Value && State && State->GetGrainKg() == 0;
		});

		// ---- Dealer ----
		Add(TEXT("Dealer"), 0.f, [Run, World, GetState, StandAt](FString& Detail)
		{
			ALIGameState* State = GetState();
			ALIVehicleDealer* Dealer = First<ALIVehicleDealer>(World);
			if (!State || !Dealer)
			{
				Detail = TEXT("no dealer");
				return false;
			}
			State->SetFarmState(State->GetMoney() + 5000, State->GetGrainKg()); // test money
			StandAt(Dealer->GetActorLocation() + Dealer->GetActorForwardVector() * 300.f, Dealer->GetActorLocation());
			return true;
		}, [World, GetState, Use](FString& Detail)
		{
			ALIGameState* State = GetState();
			const int32 Vehicles = CountOf<ALIVehicle>(World);
			const int32 Money = State->GetMoney();
			ALIVehicleDealer* Dealer = First<ALIVehicleDealer>(World);
			Use(Dealer);
			const int32 After = State->GetMoney();
			Detail = FString::Printf(TEXT("vehicles %d -> %d, money %d -> %d"), Vehicles, CountOf<ALIVehicle>(World), Money, After);
			return CountOf<ALIVehicle>(World) == Vehicles + 1 && After < Money;
		});
		Add(TEXT("Dealer HUD"), 2.f, NoCheck, [Shot](FString&) { Shot(TEXT("dealer")); return true; });

		// ---- Fuel pump ----
		Add(TEXT("Fuel"), 2.f, [Run, World, StandAt](FString& Detail)
		{
			ALIFuelPump* Pump = First<ALIFuelPump>(World);
			ALIPickupTruck* Pickup = First<ALIPickupTruck>(World);
			if (!Pump || !Pickup)
			{
				Detail = TEXT("no pump or pickup");
				return false;
			}
			Run->Refuelled = Pickup;
			Pickup->SetFuel(5.f);
			Park(Pickup, GroundAt(World, Pump->GetActorLocation() - Pump->GetActorRightVector() * 450.f), Pump->GetActorRotation() + FRotator(0.f, 90.f, 0.f));
			StandAt(Pump->GetActorLocation() + Pump->GetActorRightVector() * 250.f, Pump->GetActorLocation());
			return true;
		}, [Run, World, GetState, Use, Shot](FString& Detail)
		{
			ALIGameState* State = GetState();
			ALIVehicle* Pickup = Run->Refuelled.Get();
			const float Fuel = Pickup ? Pickup->GetFuel() : 0.f;
			const int32 Money = State->GetMoney();
			Use(First<ALIFuelPump>(World));
			Shot(TEXT("pump"));
			const ALIFuelPump* Pump = First<ALIFuelPump>(World);
			Detail = FString::Printf(TEXT("fuel %.1f -> %.1f L of %.0f, money %d -> %d, pickup %.0f cm from the pump (pump at %s, pickup at %s)"),
				Fuel, Pickup ? Pickup->GetFuel() : 0.f, Pickup ? Pickup->GetFuelCapacity() : 0.f, Money, State->GetMoney(),
				Pickup && Pump ? FVector::Dist(Pickup->GetActorLocation(), Pump->GetActorLocation()) : -1.f,
				Pump ? *Pump->GetActorLocation().ToCompactString() : TEXT("-"), Pickup ? *Pickup->GetActorLocation().ToCompactString() : TEXT("-"));
			return Pickup && Pickup->GetFuel() > Fuel + 1.f && State->GetMoney() < Money;
		});

		// ---- Construction: buy a load at a depot, tip it on the barn plot ----
		Add(TEXT("Depot"), 3.f, [Run, World, GetOut, StandAt](FString& Detail)
		{
			GetOut();
			ALIConstructionSite* Barn = nullptr;
			for (TActorIterator<ALIConstructionSite> It(World); It; ++It)
			{
				if (It->GetBuildingType() == ELIBuildingType::Barn)
				{
					Barn = *It;
				}
			}
			ALIDumpTruck* Truck = First<ALIDumpTruck>(World);
			ALIMaterialDepot* Depot = nullptr;
			for (TActorIterator<ALIMaterialDepot> It(World); Barn && It; ++It)
			{
				if (It->GetMaterial() == Barn->GetNeededMaterial())
				{
					Depot = *It;
				}
			}
			Run->Site = Barn;
			Run->DumpTruck = Truck;
			if (!Barn || !Truck || !Depot)
			{
				Detail = TEXT("no barn site, dump truck or matching depot");
				return false;
			}
			if (Truck->IsToolActive())
			{
				Truck->DevToggleTool();
			}
			Park(Truck, GroundAt(World, Depot->GetActorLocation() + Depot->GetActorForwardVector() * 800.f), Depot->GetActorRotation() + FRotator(0.f, 90.f, 0.f));
			StandAt(Depot->GetActorLocation() + Depot->GetActorForwardVector() * 350.f, Depot->GetActorLocation());
			return true;
		}, [Run, World, GetState, Use](FString& Detail)
		{
			ALIGameState* State = GetState();
			ALIDumpTruck* Truck = Run->DumpTruck.Get();
			ALIMaterialDepot* Depot = nullptr;
			for (TActorIterator<ALIMaterialDepot> It(World); Run->Site.IsValid() && It; ++It)
			{
				if (It->GetMaterial() == Run->Site->GetNeededMaterial())
				{
					Depot = *It;
				}
			}
			const int32 Money = State->GetMoney();
			Run->MoneyBefore = Money;
			Use(Depot);
			Detail = FString::Printf(TEXT("cargo %d (wanted %d), money %d -> %d, truck %.1f km/h"), Truck ? int32(Truck->GetCargo()) : -1,
				Run->Site.IsValid() ? int32(Run->Site->GetNeededMaterial()) : -1, Money, State->GetMoney(), Truck ? Truck->GetSpeedKmh() : 0.f);
			return Truck && Run->Site.IsValid() && Truck->GetCargo() == Run->Site->GetNeededMaterial() && State->GetMoney() < Money;
		});
		Add(TEXT("Tip at the barn"), 7.f, [Run, World, GetCharacter](FString& Detail)
		{
			ALIDumpTruck* Truck = Run->DumpTruck.Get();
			ALIConstructionSite* Site = Run->Site.Get();
			if (!Truck || !Site)
			{
				return false;
			}
			Run->Before = Site->GetDeliveredLoads();
			// Tail toward the plot: the truck faces away from it, 9 m out from its front edge.
			const FVector Out = Site->GetActorForwardVector();
			Park(Truck, GroundAt(World, Site->GetActorLocation() + Out * 1300.f), Out.Rotation());
			if (ALICharacter* Character = GetCharacter())
			{
				Truck->EnterVehicle(Character);
			}
			Truck->DevToggleTool(); // raise the bed
			return true;
		}, [Run, Shot](FString& Detail)
		{
			ALIDumpTruck* Truck = Run->DumpTruck.Get();
			ALIConstructionSite* Site = Run->Site.Get();
			Shot(TEXT("dump_tipped"));
			const int32 Loads = Site ? Site->GetDeliveredLoads() : -1;
			const FVector TipLocal = Site && Truck ? Site->GetActorTransform().InverseTransformPosition(Truck->GetTipPoint()) : FVector::ZeroVector;
			Detail = FString::Printf(TEXT("delivered loads %d -> %d, cargo now %d, bed %.0f deg, tip point in site space %s (site half size %s, in range: %s)"),
				Run->Before, Loads, Truck ? int32(Truck->GetCargo()) : -1, Truck ? Truck->GetBedAngle() : 0.f, *TipLocal.ToCompactString(),
				Site ? *Site->GetHalfSize().ToCompactString() : TEXT("-"), Site && Truck && Site->IsInDeliveryRange(Truck->GetTipPoint()) ? TEXT("yes") : TEXT("no"));
			if (Truck && Truck->IsToolActive())
			{
				Truck->DevToggleTool();
			}
			return Loads == Run->Before + 1 && Truck && Truck->GetCargo() == ELIBuildMaterial::None;
		});

		// ---- Farm animals: they are there, and a cow runs off when someone walks up to it ----
		Add(TEXT("Farm animals"), 3.f, [Run, World, GetOut, StandAt](FString& Detail)
		{
			GetOut();
			Run->Before = 0;
			for (TActorIterator<ALIFarmAnimal> It(World); It; ++It)
			{
				++Run->Before;
				if (!Run->Animal.IsValid() && It->GetSpecies() == ELIAnimalSpecies::Cow)
				{
					Run->Animal = *It;
				}
			}
			ALIFarmAnimal* Cow = Run->Animal.Get();
			if (!Cow)
			{
				return false;
			}
			Run->AnimalStart = Cow->GetActorLocation();
			StandAt(Run->AnimalStart + Cow->GetActorForwardVector() * 180.f, Run->AnimalStart);
			return true;
		}, [Run, Shot](FString& Detail)
		{
			ALIFarmAnimal* Cow = Run->Animal.Get();
			Shot(TEXT("farm_animals"));
			const float Moved = Cow ? FVector::Dist2D(Cow->GetActorLocation(), Run->AnimalStart) : 0.f;
			Detail = FString::Printf(TEXT("%d animals, the cow ran %.0f cm (fleeing: %s)"), Run->Before, Moved,
				Cow && Cow->IsFleeing() ? TEXT("yes") : TEXT("no"));
			return Run->Before >= 13 && Moved > 150.f;
		});

		// ---- Fun physics: drive the pickup through the pasture fence, then into a crate ----
		auto Ram = [Run, World, GetCharacter](const FVector& Aim, const FVector& Direction, float Back)
		{
			ALIPickupTruck* Pickup = First<ALIPickupTruck>(World);
			if (!Pickup)
			{
				return false;
			}
			Park(Pickup, GroundAt(World, Aim - Direction * Back), Direction.Rotation());
			if (ALICharacter* Character = GetCharacter())
			{
				Pickup->EnterVehicle(Character);
			}
			Pickup->GetChassis()->SetPhysicsLinearVelocity(Direction * 1100.f); // ~40 km/h
			Pickup->DevSetInput(1.f, 0.f);
			Run->SmashPoint = Aim;
			Run->Refuelled = Pickup;
			return true;
		};
		auto StopRam = [Run, GetOut]()
		{
			if (ALIVehicle* Pickup = Run->Refuelled.Get())
			{
				Pickup->DevSetInput(0.f, 0.f);
			}
			GetOut();
		};
		Add(TEXT("Smash the fence"), 2.5f, [Run, World, GetOut, Ram](FString& Detail)
		{
			GetOut();
			ALIFence* Fence = First<ALIFence>(World);
			Run->Fence = Fence;
			// Out through the third bay of the north fence line, from inside the pasture (the brick depot blocks the road side;
			// the last bay is too close to the east fence, which the pickup scrapes and glances off).
			return Fence && Ram(Fence->GetActorLocation() + Fence->GetActorForwardVector() * (Fence->GetLength() - 320.f),
				Fence->GetActorRightVector(), 700.f);
		}, [Run, Shot, StopRam](FString& Detail)
		{
			ALIFence* Fence = Run->Fence.Get();
			Shot(TEXT("fence_smashed"));
			const ALIVehicle* Pickup = Run->Refuelled.Get();
			const FVector PickupLocal = Fence && Pickup ? Fence->GetActorTransform().InverseTransformPosition(Pickup->GetActorLocation()) : FVector::ZeroVector;
			const float PickupKmh = Pickup ? Pickup->GetSpeedKmh() : -1.f;
			StopRam();
			Detail = FString::Printf(TEXT("%d of %d bays broken (pickup at %s in fence space, %.0f km/h)"), Fence ? Fence->GetBrokenBayCount() : -1,
				Fence ? Fence->GetBayCount() : 0, *PickupLocal.ToCompactString(), PickupKmh);
			return Fence && Fence->GetBrokenBayCount() > 0;
		});
		// A still look at the gap while the rails are still lying about (the drive-through shot is all motion blur).
		Add(TEXT("Fence photo"), 1.2f, [Run, StandAt](FString&)
		{
			StandAt(Run->SmashPoint + FVector(-420.f, -520.f, 0.f), Run->SmashPoint + FVector(0.f, 150.f, 0.f));
			return true;
		}, [Shot](FString&) { Shot(TEXT("fence_photo")); return true; });
		Add(TEXT("Smash a crate"), 1.5f, [Run, World, GetOut, Ram](FString& Detail)
		{
			GetOut();
			Run->Crate = nullptr;
			for (TActorIterator<ALIPhysicsProp> It(World); It; ++It)
			{
				if (It->GetType() == ELIPropType::Crate && !It->IsBroken())
				{
					Run->Crate = *It;
					break;
				}
			}
			ALIPhysicsProp* Crate = Run->Crate.Get();
			return Crate && Ram(Crate->GetActorLocation(), FVector(0.f, 1.f, 0.f), 800.f);
		}, [Run, Shot, StopRam](FString& Detail)
		{
			Shot(TEXT("crate_smashed"));
			StopRam();
			const ALIPhysicsProp* Crate = Run->Crate.Get();
			Detail = Crate ? FString::Printf(TEXT("crate broken: %s"), Crate->IsBroken() ? TEXT("yes") : TEXT("no")) : TEXT("crate broken and gone");
			return !Crate || Crate->IsBroken();
		});
		Add(TEXT("Crate photo"), 1.f, [Run, StandAt](FString&)
		{
			StandAt(Run->SmashPoint + FVector(-380.f, -120.f, 0.f), Run->SmashPoint + FVector(0.f, 250.f, 0.f));
			return true;
		}, [Shot](FString&) { Shot(TEXT("crate_photo")); return true; });

		// ---- Ground traction: the firm yard holds tyres better than soft ploughed soil ----
		Add(TEXT("Ground traction"), 0.f, NoCheck, [World](FString& Detail)
		{
			const ALIIslandGenerator* Terrain = First<ALIIslandGenerator>(World);
			const TArray<FBox2D> Fields = Terrain ? Terrain->GetFieldRects() : TArray<FBox2D>();
			if (!Terrain || Fields.Num() == 0)
			{
				Detail = TEXT("no valley terrain");
				return false;
			}
			float YardGrip = 0.f, YardDrag = 0.f, FieldGrip = 0.f, FieldDrag = 0.f;
			Terrain->GetGroundTraction(FVector2D::ZeroVector, 1.f, YardGrip, YardDrag);
			Terrain->GetGroundTraction(Fields[0].GetCenter(), 1.f, FieldGrip, FieldDrag);
			Detail = FString::Printf(TEXT("yard grip %.2f drag %.3f, field grip %.2f drag %.3f"), YardGrip, YardDrag, FieldGrip, FieldDrag);
			return YardGrip >= 1.f && FieldGrip < YardGrip && FieldDrag > YardDrag && FieldGrip > 0.5f;
		});

		// ---- Sounds: every synthesised sound is in the project ----
		Add(TEXT("Sounds"), 0.f, NoCheck, [](FString& Detail)
		{
			TArray<FString> Missing;
			for (const TCHAR* Name : { TEXT("engine_loop"), TEXT("birds_loop"), TEXT("crickets_loop"), TEXT("wind_loop"), TEXT("wood_smash"),
				TEXT("moo"), TEXT("baa0"), TEXT("baa1"), TEXT("cluck0"), TEXT("cluck1"), TEXT("cluck2"),
				TEXT("impact_metal"), TEXT("impact_plastic"), TEXT("impact_hay"), TEXT("impact_wood"), TEXT("crash_metal") })
			{
				if (!LIAudio::Get(Name)) { Missing.Add(Name); }
			}
			for (const TCHAR* Surface : { TEXT("grass"), TEXT("sand"), TEXT("wood") })
			{
				for (int32 Index = 0; Index < 3; ++Index)
				{
					const FString Name = FString::Printf(TEXT("step_%s%d"), Surface, Index);
					if (!LIAudio::Get(Name)) { Missing.Add(Name); }
				}
			}
			Detail = Missing.Num() ? TEXT("missing: ") + FString::Join(Missing, TEXT(", ")) : TEXT("25 sounds loaded");
			return Missing.Num() == 0;
		});

		// ---- Languages and menu ----
		Add(TEXT("Languages"), 0.f, [Run](FString&) { Run->Language = FLILocalization::Get().GetCurrentLanguage(); return true; },
			[Run](FString& Detail)
		{
			FLILocalization& Loc = FLILocalization::Get();
			const FText Probe = NSLOCTEXT("LIFarmField", "SiloEmpty", "Grain silo: bring the grain trailer here to unload a harvest");
			const FString English = TEXT("Grain silo: bring the grain trailer here to unload a harvest");
			TArray<FString> Untranslated;
			for (int32 Index = 0; Index < Loc.GetNumLanguages(); ++Index)
			{
				Loc.SetLanguage(Loc.GetLanguageCode(Index));
				const FString Shown = Probe.ToString();
				if (Index > 0 && Shown == English)
				{
					Untranslated.Add(Loc.GetLanguageCode(Index));
				}
			}
			Loc.SetLanguage(Run->Language);
			Detail = FString::Printf(TEXT("%d languages, untranslated probe in: %s"), Loc.GetNumLanguages(),
				Untranslated.Num() ? *FString::Join(Untranslated, TEXT(",")) : TEXT("none"));
			return Loc.GetNumLanguages() >= 2 && Untranslated.Num() == 0;
		});
		for (const TCHAR* Code : { TEXT("ro"), TEXT("ru") })
		{
			const FString LanguageCode(Code);
			Add(FString::Printf(TEXT("HUD in %s"), Code), 1.5f, [LanguageCode](FString&) { FLILocalization::Get().SetLanguage(LanguageCode); return true; },
				[Shot, LanguageCode](FString&)
			{
				Shot(FString::Printf(TEXT("hud_%s"), *LanguageCode)); // taken on the next frame: the language stays until then
				return true;
			});
		}
		Add(TEXT("Language back"), 0.f, [Run](FString&) { FLILocalization::Get().SetLanguage(Run->Language); return true; }, nullptr);
		// The open menu pauses the world, and with it this test's timer: a core ticker (which keeps running) takes the
		// screenshot and closes the menu again, then the world timer resumes and checks the result.
		Add(TEXT("Menu"), 0.5f, [WeakThis, Run, Shot](FString&)
		{
			if (!WeakThis.IsValid())
			{
				return false;
			}
			WeakThis->SetSettingsMenuOpen(true);
			Run->Before = (WeakThis->IsSettingsMenuOpen() ? 1 : 0) + (WeakThis->IsPaused() ? 2 : 0);
			const double Opened = FPlatformTime::Seconds();
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakThis, Shot, Opened, bShot = false](float) mutable
			{
				const double Elapsed = FPlatformTime::Seconds() - Opened;
				if (!bShot && Elapsed > 1.5)
				{
					bShot = true;
					Shot(TEXT("menu"));
				}
				if (Elapsed > 2.5 || !WeakThis.IsValid())
				{
					if (WeakThis.IsValid())
					{
						WeakThis->SetSettingsMenuOpen(false);
					}
					return false; // done
				}
				return true;
			}));
			return true;
		}, [WeakThis, Run](FString& Detail)
		{
			const bool bClosed = WeakThis.IsValid() && !WeakThis->IsSettingsMenuOpen() && !WeakThis->IsPaused();
			Detail = FString::Printf(TEXT("on opening: open %s, paused %s; afterwards: %s"), (Run->Before & 1) ? TEXT("yes") : TEXT("no"),
				(Run->Before & 2) ? TEXT("yes") : TEXT("no"), bClosed ? TEXT("closed, game running") : TEXT("still open or paused"));
			return Run->Before == 3 && bClosed;
		});

		// ---- Save (checked by the "verify" run) ----
		Add(TEXT("Save"), 3.f, [World, GetState](FString& Detail)
		{
			ULISaveSubsystem* Save = ULISaveSubsystem::Get(World);
			if (!Save || !Save->SaveCurrentGame())
			{
				Detail = TEXT("save failed");
				return false;
			}
			const ALIGameState* State = GetState();
			int32 Loads = 0;
			for (TActorIterator<ALIConstructionSite> It(World); It; ++It)
			{
				Loads += It->GetDeliveredLoads();
			}
			const FString Expect = FString::Printf(TEXT("%d %d %d %d %d %d"), State->GetMoney(), State->GetGrainKg(), Loads,
				TotalCells(World, ELIFieldCell::Plowed) + TotalCells(World, ELIFieldCell::Stubble), CountOf<ALIVehicle>(World), State->GetDayNumber());
			FFileHelper::SaveStringToFile(Expect, *ExpectFile());
			Detail = FString::Printf(TEXT("expect: money grain loads worked-cells vehicles day = %s"), *Expect);
			return true;
		}, [World](FString& Detail)
		{
			const ULISaveSubsystem* Save = ULISaveSubsystem::Get(World);
			Detail = Save ? FString::Printf(TEXT("slot %s exists: %s"), *Save->SlotName, Save->HasSaveGame() ? TEXT("yes") : TEXT("no")) : TEXT("");
			return Save && Save->HasSaveGame();
		});
	}
	else if (bValley && bVerify)
	{
		Add(TEXT("Loaded save"), 2.f, NoCheck, [World, GetState, GetCharacter](FString& Detail)
		{
			FString Expect;
			if (!FFileHelper::LoadFileToString(Expect, *ExpectFile()))
			{
				Detail = TEXT("no expectation file (run LIGameTest 1 on a new game first)");
				return false;
			}
			const ALIGameState* State = GetState();
			int32 Loads = 0;
			for (TActorIterator<ALIConstructionSite> It(World); It; ++It)
			{
				Loads += It->GetDeliveredLoads();
			}
			const FString Now = FString::Printf(TEXT("%d %d %d %d %d %d"), State->GetMoney(), State->GetGrainKg(), Loads,
				TotalCells(World, ELIFieldCell::Plowed) + TotalCells(World, ELIFieldCell::Stubble), CountOf<ALIVehicle>(World), State->GetDayNumber());
			const ALITractor* Tractor = First<ALITractor>(World);
			Detail = FString::Printf(TEXT("expected %s, loaded %s, tractor trailer %s, character %s"), *Expect, *Now,
				Tractor && Tractor->GetTrailer() ? TEXT("hitched") : TEXT("free"), GetCharacter() ? TEXT("spawned") : TEXT("MISSING"));
			return Expect == Now && GetCharacter();
		});
		Add(TEXT("HUD after load"), 1.f, [Shot](FString&) { Shot(TEXT("hud_loaded")); return true; }, NoCheck);
	}
	else
	{
		// ---- Survival island ----
		Add(TEXT("Island"), 0.f, NoCheck, [World, GameMode, GetCharacter](FString& Detail)
		{
			const ALIIslandGenerator* Island = GameMode ? GameMode->GetIsland() : nullptr;
			const int32 Nodes = CountOf<ALIResourceNode>(World);
			Detail = FString::Printf(TEXT("island %s, crash site %s, %d resource nodes, %d fields, %d vehicles"), Island ? TEXT("yes") : TEXT("NO"),
				Island && Island->HasCrashSite() ? TEXT("yes") : TEXT("no"), Nodes, CountOf<ALIFarmField>(World), CountOf<ALIVehicle>(World));
			return Island && !Island->IsValley() && Nodes > 10 && CountOf<ALIFarmField>(World) == 0 && CountOf<ALIVehicle>(World) == 0 && GetCharacter();
		});
		Add(TEXT("Gather"), 0.f, NoCheck, [World, GetCharacter, Use](FString& Detail)
		{
			ALICharacter* Character = GetCharacter();
			ALIResourceNode* Tree = nullptr;
			double Best = TNumericLimits<double>::Max();
			for (TActorIterator<ALITreeNode> It(World); Character && It; ++It)
			{
				const double DistSq = FVector::DistSquared(It->GetActorLocation(), Character->GetActorLocation());
				if (!It->IsDepleted() && DistSq < Best)
				{
					Best = DistSq;
					Tree = *It;
				}
			}
			ULIInventoryComponent* Inventory = Character ? Character->GetInventoryComponent() : nullptr;
			const int32 Before = Inventory ? Inventory->GetItemCount(LIItems::Wood) : 0;
			Use(Tree);
			const int32 After = Inventory ? Inventory->GetItemCount(LIItems::Wood) : 0;
			Detail = FString::Printf(TEXT("wood %d -> %d"), Before, After);
			return After > Before;
		});
		Add(TEXT("Craft and place a campfire"), 2.f, [GetCharacter, Run](FString& Detail)
		{
			ALICharacter* Character = GetCharacter();
			if (!Character)
			{
				return false;
			}
			Character->GetInventoryComponent()->AddItem(LIItems::Wood, 10);
			Character->GetInventoryComponent()->AddItem(LIItems::Stone, 10);
			Character->GetCraftingComponent()->RequestCraft(LIItems::Campfire);
			Run->Before = Character->GetInventoryComponent()->GetItemCount(LIItems::Campfire);
			Character->GetCraftingComponent()->RequestPlaceItem(LIItems::Campfire);
			return true;
		}, [World, Shot, Run](FString& Detail)
		{
			Shot(TEXT("island_campfire"));
			Detail = FString::Printf(TEXT("crafted %d campfire(s), placed in the world: %d"), Run->Before, CountOf<ALICampfire>(World));
			return Run->Before > 0 && CountOf<ALICampfire>(World) > 0;
		});
		Add(TEXT("Eat"), 0.5f, [GetCharacter](FString&)
		{
			ALICharacter* Character = GetCharacter();
			Character->GetSurvivalComponent()->SetStatValue(ELISurvivalStat::Hunger, 20.f);
			Character->GetInventoryComponent()->AddItem(LIItems::Berries, 5);
			Character->GetInventoryComponent()->RequestConsumeBest();
			return true;
		}, [GetCharacter](FString& Detail)
		{
			const float Hunger = GetCharacter()->GetSurvivalComponent()->GetStatValue(ELISurvivalStat::Hunger);
			Detail = FString::Printf(TEXT("hunger 20 -> %.1f"), Hunger);
			return Hunger > 20.f;
		});
		Add(TEXT("Death and respawn"), 0.f, [GetCharacter, Run](FString&)
		{
			ALICharacter* Character = GetCharacter();
			Run->Before = Character ? Character->GetUniqueID() : 0;
			Character->GetSurvivalComponent()->ApplyDamage(1000.f, nullptr);
			return Character->IsDead();
		}, NoCheck);
		Add(TEXT("Respawned"), 0.f, NoCheck, [GetCharacter, Run](FString& Detail)
		{
			const ALICharacter* Character = GetCharacter();
			Detail = Character ? FString::Printf(TEXT("new character %s, health %.0f"), *Character->GetName(),
				Character->GetSurvivalComponent()->GetStatValue(ELISurvivalStat::Health)) : TEXT("no character");
			return Character && !Character->IsDead() && int32(Character->GetUniqueID()) != Run->Before;
		});
		Add(TEXT("HUD on the island"), 1.f, [Shot](FString&) { Shot(TEXT("island_hud")); return true; }, NoCheck);
	}

	// "LIGameTest 0 only=Fuel+Menu" (-ExecCmds splits on commas): just the steps whose names start with one of these (set-up steps included).
	if (Mode.StartsWith(TEXT("only="), ESearchCase::IgnoreCase))
	{
		TArray<FString> Keep;
		Mode.RightChop(5).ParseIntoArray(Keep, TEXT("+"));
		Run->Steps.RemoveAll([&Keep](const FStep& Step)
		{
			return !Keep.ContainsByPredicate([&Step](const FString& Prefix) { return Step.Name.StartsWith(Prefix); });
		});
	}

	// Lane drives take as long as the lane: those result steps wait for it (set here, once the steps exist).
	for (FStep& Step : Run->Steps)
	{
		if (Step.Name == TEXT("Plough result"))
		{
			Step.Wait = -6.f; // LaneSeconds minus the 6 s of the HUD step before
		}
		else if (Step.Name == TEXT("Sow result"))
		{
			Step.Wait = -0.01f;
		}
		else if (Step.Name == TEXT("Harvest result"))
		{
			Step.Wait = -6.f;
		}
		else if (Step.Name == TEXT("Respawned"))
		{
			Step.Wait = 9.f; // RespawnDelay (6 s) and the new pawn
		}
	}

	UE_LOG(LogLostIsland, Log, TEXT("LIGameTest: starting %s (%d steps)."), bValley ? (bVerify ? TEXT("valley verify") : TEXT("valley")) : TEXT("island"), Run->Steps.Num());
	Run->StepStart = World->GetTimeSeconds();
	GetWorldTimerManager().SetTimer(GameTestTimer, FTimerDelegate::CreateWeakLambda(this, [this, Run, World]()
	{
		const double Now = World->GetTimeSeconds();
		if (Run->Index < 0)
		{
			// Wait for the pawn and for the shaders, like a player waiting for the world to load.
			const bool bShadersBusy =
#if WITH_EDITOR
				GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0;
#else
				false;
#endif
			if (!GetPawn() || Now - Run->StepStart < 3.0 || (bShadersBusy && Now - Run->StepStart < 300.0))
			{
				return;
			}
			Run->Index = 0;
		}
		if (!Run->Steps.IsValidIndex(Run->Index))
		{
			GetWorldTimerManager().ClearTimer(GameTestTimer);
			UE_LOG(LogLostIsland, Log, TEXT("LIGameTest: DONE  %d passed, %d failed%s%s"), Run->Passed, Run->Failed.Num(),
				Run->Failed.Num() ? TEXT(": ") : TEXT(""), *FString::Join(Run->Failed, TEXT(", ")));
			if (Run->bQuit)
			{
				ConsoleCommand(TEXT("quit"));
			}
			return;
		}

		FStep& Step = Run->Steps[Run->Index];
		auto Report = [Run, &Step](bool bPass, const FString& Detail)
		{
			UE_LOG(LogLostIsland, Log, TEXT("LIGameTest: %s %s: %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), *Step.Name, *Detail);
			if (bPass)
			{
				++Run->Passed;
			}
			else
			{
				Run->Failed.Add(Step.Name);
			}
		};
		if (!Run->bInStep)
		{
			FString Detail;
			Run->bInStep = true;
			Run->WaitStart = Now;
			if (Step.Begin && !Step.Begin(Detail))
			{
				Report(false, Detail.IsEmpty() ? TEXT("could not set up") : Detail);
				Run->bInStep = false;
				++Run->Index;
			}
			return;
		}
		const float Wait = Step.Wait >= 0.f ? Step.Wait : FMath::Max(0.f, Run->LaneSeconds + Step.Wait);
		if (Now - Run->WaitStart < Wait)
		{
			return;
		}
		FString Detail;
		const bool bPass = !Step.End || Step.End(Detail);
		// Set-up-only steps (no check of their own) are not counted.
		if (Step.End && (Detail.Len() > 0 || !bPass))
		{
			Report(bPass, Detail);
		}
		Run->bInStep = false;
		++Run->Index;
	}), 0.1f, true, 1.f);
#endif
}
