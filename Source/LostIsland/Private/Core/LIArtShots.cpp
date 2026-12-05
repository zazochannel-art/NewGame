// Copyright LOST ISLAND Team. All Rights Reserved.

// LIArtShots: a dev command that photographs the farm-yard buildings, for checking the Blender art (Tools/Blender).

#include "Core/LIPlayerController.h"

#include "Camera/CameraActor.h"
#include "Construction/LIConstruction.h"
#include "EngineUtils.h"
#include "Farm/LIFarmField.h"
#include "GameFramework/HUD.h"
#include "LostIsland.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "Vehicles/LIFuelPump.h"
#include "Vehicles/LIVehicle.h"
#include "World/LIFarmAnimal.h"

void ALIPlayerController::LIArtShots(int32 bQuitWhenDone)
{
#if !UE_BUILD_SHIPPING
	UWorld* World = GetWorld();
	if (!World || !HasAuthority())
	{
		UE_LOG(LogLostIsland, Warning, TEXT("LIArtShots: run it on the host or in standalone."));
		return;
	}

	struct FShots
	{
		TArray<TWeakObjectPtr<AActor>> Targets;
		TWeakObjectPtr<ACameraActor> Camera;
		FTimerHandle Timer;
		int32 Index = 0;
		bool bShotPending = false;
		bool bQuit = false;
	};
	TSharedRef<FShots> Shots = MakeShared<FShots>();
	Shots->bQuit = bQuitWhenDone != 0;

	for (TActorIterator<ALIConstructionSite> It(World); It; ++It)
	{
		It->DevComplete();
		Shots->Targets.Add(*It);
	}
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->IsA<ALIGrainSilo>() || It->IsA<ALIMaterialDepot>() || It->IsA<ALIFuelPump>() || It->IsA<ALIVehicle>())
		{
			Shots->Targets.Add(*It);
		}
	}
	// One of each farm animal, held still for the photo.
	TSet<ELIAnimalSpecies> Species;
	for (TActorIterator<ALIFarmAnimal> It(World); It; ++It)
	{
		It->CustomTimeDilation = 0.f;
		if (!Species.Contains(It->GetSpecies()))
		{
			Species.Add(It->GetSpecies());
			Shots->Targets.Add(*It);
		}
	}
	Shots->Camera = World->SpawnActor<ACameraActor>(FVector::ZeroVector, FRotator::ZeroRotator);
	if (MyHUD)
	{
		MyHUD->bShowHUD = false;
	}
	UE_LOG(LogLostIsland, Log, TEXT("LIArtShots: %d buildings."), Shots->Targets.Num());

	// Every tick: take the pending shot, then frame the next building (the next tick gives it time to stream in).
	GetWorldTimerManager().SetTimer(Shots->Timer, FTimerDelegate::CreateWeakLambda(this, [this, Shots]()
	{
		ACameraActor* Camera = Shots->Camera.Get();
		if (Shots->bShotPending)
		{
			AActor* Target = Shots->Targets[Shots->Index].Get();
			const FString Name = FString::Printf(TEXT("LIArt_%02d_%s.png"), Shots->Index, Target ? *Target->GetClass()->GetName() : TEXT("gone"));
			FScreenshotRequest::RequestScreenshot(FPaths::ScreenShotDir() / Name, false, false);
			UE_LOG(LogLostIsland, Log, TEXT("LIArtShots: %s"), *Name);
			Shots->bShotPending = false;
			++Shots->Index;
			return;
		}
		if (!Camera || Shots->Index >= Shots->Targets.Num())
		{
			GetWorldTimerManager().ClearTimer(Shots->Timer);
			if (MyHUD)
			{
				MyHUD->bShowHUD = true;
			}
			SetViewTarget(GetPawn());
			UE_LOG(LogLostIsland, Log, TEXT("LIArtShots: done, in %s"), *FPaths::ConvertRelativePathToFull(FPaths::ScreenShotDir()));
			if (Shots->bQuit)
			{
				ConsoleCommand(TEXT("quit"));
			}
			return;
		}
		AActor* Target = Shots->Targets[Shots->Index].Get();
		if (!Target)
		{
			++Shots->Index;
			return;
		}
		FVector Origin, Extent;
		Target->GetActorBounds(false, Origin, Extent);
		// Three-quarter view of the front (+X), a little from above.
		const FVector Dir = Target->GetActorRotation().RotateVector(FRotator(18.f, 38.f, 0.f).Vector());
		const float Distance = FMath::Max(Extent.Size(), Target->IsA<ALIFarmAnimal>() ? 60.f : 300.f) * 2.1f;
		const FVector Location = Origin + Dir * Distance;
		Camera->SetActorLocationAndRotation(Location, (Origin - Location).Rotation());
		SetViewTarget(Camera);
		Shots->bShotPending = true;
	}), 1.5f, true, 1.f);
#endif
}

#include "Vehicles/LIFarmVehicles.h"
#include "Misc/FileHelper.h"

void ALIPlayerController::LIDumpVehicles()
{
#if !UE_BUILD_SHIPPING
	const TArray<UClass*> Classes = { ALITractor::StaticClass(), ALIPickupTruck::StaticClass(), ALIOffroader::StaticClass(),
		ALIBuggy::StaticClass(), ALIBulldozer::StaticClass(), ALIDumpTruck::StaticClass(), ALIGrainTrailer::StaticClass() };
	TArray<FString> Lines;
	for (UClass* Class : Classes)
	{
		Lines.Add(TEXT("  ") + Class->GetDefaultObject<ALIVehicle>()->DevDescribeForArt());
	}
	const FString Path = FPaths::ProjectDir() / TEXT("Tools/Blender/vehicles.json");
	FFileHelper::SaveStringToFile(TEXT("[\n") + FString::Join(Lines, TEXT(",\n")) + TEXT("\n]\n"), *Path);
	UE_LOG(LogLostIsland, Log, TEXT("LIDumpVehicles: %d vehicles -> %s"), Lines.Num(), *Path);
#endif
}
