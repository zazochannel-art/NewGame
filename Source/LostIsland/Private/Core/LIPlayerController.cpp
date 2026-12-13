// Copyright LOST ISLAND Team. All Rights Reserved.

#include "Core/LIPlayerController.h"
#include "Audio/LIAudio.h"
#include "Components/AudioComponent.h"

#include "Character/LICharacter.h"
#include "UI/LISettingsMenu.h"
#include "UI/LIGameSettings.h"
#include "Components/InputComponent.h"
#include "InputCoreTypes.h"
#include "LostIsland.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "Survival/LISurvivalComponent.h"
#include "Inventory/LIInventoryComponent.h"
#include "Core/LIGameMode.h"
#include "World/LIIslandGenerator.h"
#include "World/LIWaterSource.h"
#include "Resources/LIResourceNode.h"
#include "World/LIStorageChest.h"
#include "EngineUtils.h"
#include "Core/LIGameState.h"
#include "Farm/LIFarmField.h"
#include "Save/LISaveSubsystem.h"
#include "Crafting/LICraftingComponent.h"
#include "Resources/LIResourceNode.h"
#include "GameFramework/HUD.h"
#include "Vehicles/LIVehicle.h"
#include "Vehicles/LIFarmVehicles.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

void ALIPlayerController::BeginPlay()
{
	Super::BeginPlay();

	if (IsLocalController())
	{
		SetInputMode(FInputModeGameOnly());
		SetShowMouseCursor(false);
		FLIGameSettings::Get(); // load and apply the saved settings (render scale)

		BirdsAudio = LIAudio::MakeLoop(this, nullptr, TEXT("birds_loop"), 0.f);
		CricketsAudio = LIAudio::MakeLoop(this, nullptr, TEXT("crickets_loop"), 0.f);
		WindAudio = LIAudio::MakeLoop(this, nullptr, TEXT("wind_loop"), 0.f);
		for (UAudioComponent* Audio : { BirdsAudio.Get(), CricketsAudio.Get(), WindAudio.Get() })
		{
			if (Audio)
			{
				Audio->SetVolumeMultiplier(0.001f);
				Audio->Play();
			}
		}
		GetWorldTimerManager().SetTimer(AmbienceTimer, this, &ALIPlayerController::UpdateAmbience, 0.5f, true, 0.1f);

		// Back from a co-op game that dropped or never connected (the engine reopens the default map with these).
		if (GetWorld()->URL.HasOption(TEXT("closed")) || GetWorld()->URL.HasOption(TEXT("failed")))
		{
			ClientShowMessage(NSLOCTEXT("LICoop", "ConnectionLost", "Could not reach the co-op game, or it ended. Back on your own farm."));
		}

#if !UE_BUILD_SHIPPING
		// -LIScreenshotTour on the command line: run the visual smoke test, then quit.
		if (HasAuthority() && FParse::Param(FCommandLine::Get(), TEXT("LIScreenshotTour")))
		{
			LIScreenshotTour(1);
		}
#endif
	}
}

// --- Settings menu ---

void ALIPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	// The menu key works with any pawn (on foot or driving). Esc ends Play-In-Editor, so P works too.
	for (const FKey& Key : { EKeys::Escape, EKeys::P, EKeys::Gamepad_Special_Left })
	{
		InputComponent->BindKey(Key, IE_Pressed, this, &ALIPlayerController::ToggleSettingsMenu).bExecuteWhenPaused = true;
	}
	// V (or the right thumbstick click) on foot: shove what is in front of you.
	InputComponent->BindKey(EKeys::V, IE_Pressed, this, &ALIPlayerController::OnShovePressed);
	InputComponent->BindKey(EKeys::Gamepad_RightThumbstick, IE_Pressed, this, &ALIPlayerController::OnShovePressed);
}

void ALIPlayerController::ApplyMenuInputMode()
{
	FInputModeGameAndUI Mode;
	Mode.SetHideCursorDuringCapture(false);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(Mode);
	SetShowMouseCursor(true);
	bEnableClickEvents = true;
	bEnableMouseOverEvents = true;
}

bool ALIPlayerController::IsSettingsMenuOpen() const
{
	return SettingsMenu && SettingsMenu->IsOpen();
}

void ALIPlayerController::ToggleSettingsMenu()
{
	SetSettingsMenuOpen(!IsSettingsMenuOpen());
}

void ALIPlayerController::SetSettingsMenuOpen(bool bOpen)
{
	if (!IsLocalController() || bOpen == IsSettingsMenuOpen())
	{
		return;
	}
	if (!SettingsMenu)
	{
		SettingsMenu = NewObject<ULISettingsMenu>(this);
		SettingsMenu->Init(this);
	}
	if (!MenuInput)
	{
		// While open, this sits on top of the input stack and swallows everything the pawn would get.
		MenuInput = NewObject<UInputComponent>(this, TEXT("SettingsMenuInput"));
		MenuInput->bBlockInput = true;
		MenuInput->Priority = 100;
		auto Bind = [this](const FKey& Key, void (ALIPlayerController::*Handler)())
		{
			MenuInput->BindKey(Key, IE_Pressed, this, Handler).bExecuteWhenPaused = true;
		};
		for (const FKey& Key : { EKeys::Escape, EKeys::P, EKeys::Gamepad_Special_Left, EKeys::Gamepad_FaceButton_Right })
		{
			Bind(Key, &ALIPlayerController::ToggleSettingsMenu);
		}
		for (const FKey& Key : { EKeys::Up, EKeys::W, EKeys::Gamepad_DPad_Up })
		{
			Bind(Key, &ALIPlayerController::MenuUp);
		}
		for (const FKey& Key : { EKeys::Down, EKeys::S, EKeys::Gamepad_DPad_Down })
		{
			Bind(Key, &ALIPlayerController::MenuDown);
		}
		for (const FKey& Key : { EKeys::Left, EKeys::A, EKeys::Gamepad_DPad_Left })
		{
			Bind(Key, &ALIPlayerController::MenuLeft);
		}
		for (const FKey& Key : { EKeys::Right, EKeys::D, EKeys::Gamepad_DPad_Right })
		{
			Bind(Key, &ALIPlayerController::MenuRight);
		}
		for (const FKey& Key : { EKeys::Enter, EKeys::SpaceBar, EKeys::Gamepad_FaceButton_Bottom })
		{
			Bind(Key, &ALIPlayerController::MenuActivate);
		}
	}

	SettingsMenu->SetOpen(bOpen);
	if (bOpen)
	{
		PushInputComponent(MenuInput);
		ApplyMenuInputMode();
		SetIgnoreMoveInput(true);
		SetIgnoreLookInput(true);
		if (GetNetMode() == NM_Standalone)
		{
			SetPause(true); // single player: the world waits
		}
	}
	else
	{
		CloseCoopPanel();
		PopInputComponent(MenuInput);
		SetInputMode(FInputModeGameOnly());
		SetShowMouseCursor(false);
		bEnableClickEvents = false;
		bEnableMouseOverEvents = false;
		ResetIgnoreMoveInput();
		ResetIgnoreLookInput();
		if (IsPaused())
		{
			SetPause(false);
		}
	}
}

void ALIPlayerController::MenuUp() { if (SettingsMenu) { SettingsMenu->MoveSelection(-1); } }
void ALIPlayerController::MenuDown() { if (SettingsMenu) { SettingsMenu->MoveSelection(1); } }
void ALIPlayerController::MenuLeft() { if (SettingsMenu) { SettingsMenu->ChangeValue(-1); } }
void ALIPlayerController::MenuRight() { if (SettingsMenu) { SettingsMenu->ChangeValue(1); } }
void ALIPlayerController::MenuActivate() { if (SettingsMenu) { SettingsMenu->Activate(); } }

// --- Screenshot tour (visual smoke test) ---

namespace LIScreenshotTourSteps
{
	enum class ELocation : uint8 { Spring, Shore, Forest, CrashSite, Underwater };

	struct FStep
	{
		const TCHAR* Name;
		float Hours;
		ELocation Location;
	};

	static const FStep Steps[] = {
		{ TEXT("day"),    12.0f, ELocation::Spring },
		{ TEXT("beach"),  10.0f, ELocation::Shore },
		{ TEXT("forest"), 14.0f, ELocation::Forest },
		{ TEXT("wreck"),  15.0f, ELocation::CrashSite },
		{ TEXT("sunset"), 19.4f, ELocation::Shore }, // sun about 10 degrees above the horizon
		{ TEXT("underwater"), 12.0f, ELocation::Underwater },
	};

	/** Seconds to let lighting, streaming and the camera settle after each teleport. */
	constexpr double SettleSeconds = 8.0;
	/** Seconds over which the FPS is averaged. */
	constexpr double MeasureSeconds = 4.0;
	/** Upper bound on waiting for shader compilation at a step. */
	constexpr double MaxShaderWaitSeconds = 300.0;
	constexpr float PollInterval = 0.5f;

	enum class EPhase : uint8 { Settle, Measure, Capture };
	static EPhase Phase = EPhase::Settle;
	static double PhaseStartSeconds = 0.0;
}

void ALIPlayerController::LIScreenshotTour(int32 bQuitWhenDone)
{
#if !UE_BUILD_SHIPPING
	if (!HasAuthority())
	{
		UE_LOG(LogLostIsland, Warning, TEXT("LIScreenshotTour: run it on the host or in standalone."));
		return;
	}
	bScreenshotTourQuit = bQuitWhenDone != 0;
	ScreenshotTourStep = INDEX_NONE;
	ScreenshotTourResults.Reset();
	UE_LOG(LogLostIsland, Log, TEXT("LIScreenshotTour: starting (%d views)."), UE_ARRAY_COUNT(LIScreenshotTourSteps::Steps));
	GetWorldTimerManager().SetTimer(ScreenshotTourTimer, this, &ALIPlayerController::AdvanceScreenshotTour,
		LIScreenshotTourSteps::PollInterval, true, 2.f);
#endif
}

void ALIPlayerController::AdvanceScreenshotTour()
{
#if !UE_BUILD_SHIPPING
	using namespace LIScreenshotTourSteps;
	const double Now = FPlatformTime::Seconds();

	if (!GetPawn())
	{
		return; // still spawning; poll again
	}

	if (ScreenshotTourStep == INDEX_NONE)
	{
		if (MyHUD)
		{
			MyHUD->bShowHUD = false;
		}
		ScreenshotTourStep = 0;
		Phase = EPhase::Capture; // falls through to "set up the step" below
		PhaseStartSeconds = -1.0;
	}

	if (Phase == EPhase::Capture && PhaseStartSeconds >= 0.0)
	{
		// The screenshot was requested on the previous poll and has been written by now.
		++ScreenshotTourStep;
	}

	if (Phase == EPhase::Capture)
	{
		if (ScreenshotTourStep >= static_cast<int32>(UE_ARRAY_COUNT(Steps)))
		{
			GetWorldTimerManager().ClearTimer(ScreenshotTourTimer);
			if (MyHUD)
			{
				MyHUD->bShowHUD = true;
			}
			UE_LOG(LogLostIsland, Log, TEXT("LIScreenshotTour: done. Screenshots in %s"), *FPaths::ConvertRelativePathToFull(FPaths::ScreenShotDir()));
			for (const FString& Line : ScreenshotTourResults)
			{
				UE_LOG(LogLostIsland, Log, TEXT("LIScreenshotTour:   %s"), *Line);
			}
			ScreenshotTourStep = INDEX_NONE;
			if (bScreenshotTourQuit)
			{
				ConsoleCommand(TEXT("quit"));
			}
			return;
		}

		const FStep& Step = Steps[ScreenshotTourStep];
		ServerDebugSetTime(Step.Hours);
		ALICharacter* TourCharacter = Cast<ALICharacter>(GetPawn());
		if (TourCharacter)
		{
			TourCharacter->StopDive();
		}
		bool bPlaced = true;
		switch (Step.Location)
		{
		case ELocation::Spring:    ServerDebugGoToSpring(); break;
		case ELocation::Shore:     ServerDebugGoToShore(); break;
		case ELocation::CrashSite: ServerDebugGoToCrashSite(); break;
		case ELocation::Forest:    bPlaced = TeleportToForest(); break;
		case ELocation::Underwater:
			ServerDebugGoToSea();
			if (TourCharacter)
			{
				TourCharacter->StartDive(); // held for the settle time: about 8 s of diving
			}
			break;
		}
		if (!bPlaced)
		{
			UE_LOG(LogLostIsland, Warning, TEXT("LIScreenshotTour: no location for '%s'; capturing from where the player stands."), Step.Name);
		}
		Phase = EPhase::Settle;
		PhaseStartSeconds = Now;
		return;
	}

	if (Phase == EPhase::Settle)
	{
		bool bShadersPending = false;
#if WITH_EDITOR
		bShadersPending = GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0;
#endif
		const double Waited = Now - PhaseStartSeconds;
		if (Waited < SettleSeconds || (bShadersPending && Waited < MaxShaderWaitSeconds))
		{
			return;
		}
		Phase = EPhase::Measure;
		PhaseStartSeconds = Now;
		ScreenshotTourStartFrame = GFrameCounter;
		ScreenshotTourStartSeconds = Now;
		return;
	}

	if (Phase == EPhase::Measure && Now - PhaseStartSeconds >= MeasureSeconds)
	{
		CaptureScreenshotTourStep();
		Phase = EPhase::Capture;
		PhaseStartSeconds = Now;
	}
#endif
}

void ALIPlayerController::CaptureScreenshotTourStep()
{
#if !UE_BUILD_SHIPPING
	const LIScreenshotTourSteps::FStep& Step = LIScreenshotTourSteps::Steps[ScreenshotTourStep];
	const double Elapsed = FPlatformTime::Seconds() - ScreenshotTourStartSeconds;
	const double Fps = Elapsed > 0.0 ? static_cast<double>(GFrameCounter - ScreenshotTourStartFrame) / Elapsed : 0.0;
	const FString File = FPaths::ScreenShotDir() / FString::Printf(TEXT("LITour_%s.png"), Step.Name);
	FScreenshotRequest::RequestScreenshot(File, false, false);

	const FString Line = FString::Printf(TEXT("%-7s %5.2fh  %6.1f FPS (%.1f ms)  %s"),
		Step.Name, Step.Hours, Fps, Fps > 0.0 ? 1000.0 / Fps : 0.0, *FPaths::GetCleanFilename(File));
	ScreenshotTourResults.Add(Line);
	UE_LOG(LogLostIsland, Log, TEXT("LIScreenshotTour: %s"), *Line);
#endif
}

bool ALIPlayerController::TeleportToForest()
{
	APawn* MyPawn = GetPawn();
	if (!MyPawn)
	{
		return false;
	}

	// The tree with the most other trees within 20 m is the middle of a forest.
	TArray<FVector> Trees;
	for (TActorIterator<ALITreeNode> It(GetWorld()); It; ++It)
	{
		Trees.Add(It->GetActorLocation());
	}
	int32 Best = INDEX_NONE;
	int32 BestCount = -1;
	for (int32 Index = 0; Index < Trees.Num(); ++Index)
	{
		int32 Count = 0;
		for (const FVector& Other : Trees)
		{
			Count += FVector::DistSquared2D(Trees[Index], Other) < FMath::Square(2000.f) ? 1 : 0;
		}
		if (Count > BestCount)
		{
			BestCount = Count;
			Best = Index;
		}
	}
	if (Best == INDEX_NONE)
	{
		return false;
	}

	// Stand 5 m from that tree, looking past it into the forest.
	const FVector Tree = Trees[Best];
	const FVector Location = Tree + FVector(500.f, 0.f, 250.f);
	const float Yaw = (Tree - Location).Rotation().Yaw + 20.f;
	MyPawn->TeleportTo(Location, FRotator(0.f, Yaw, 0.f));
	SetControlRotation(FRotator(-5.f, Yaw, 0.f));
	return true;
}

// --- HUD messages ---

void ALIPlayerController::ClientShowMessage_Implementation(const FText& Message)
{
	HudMessage = Message;
	HudMessageExpireTime = GetWorld()->GetTimeSeconds() + 2.5;
}

FText ALIPlayerController::GetHudMessage() const
{
	return GetWorld() && GetWorld()->GetTimeSeconds() < HudMessageExpireTime ? HudMessage : FText::GetEmpty();
}

// --- Save commands (host only: in co-op the host owns the world save) ---

void ALIPlayerController::LISave() { ServerSaveGame(); }
void ALIPlayerController::LILoad() { ServerLoadGame(); }
void ALIPlayerController::LINewGame() { ServerNewGame(); }

void ALIPlayerController::ServerSaveGame_Implementation()
{
	if (!IsLocalController())
	{
		return; // only the host may save the shared world
	}
	if (ULISaveSubsystem* SaveSubsystem = ULISaveSubsystem::Get(this))
	{
		SaveSubsystem->SaveCurrentGame();
	}
}

void ALIPlayerController::ServerLoadGame_Implementation()
{
	if (!IsLocalController())
	{
		return;
	}
	ULISaveSubsystem* SaveSubsystem = ULISaveSubsystem::Get(this);
	if (SaveSubsystem && !SaveSubsystem->LoadAndRestart())
	{
		ClientShowMessage(NSLOCTEXT("LISave", "NoSave", "No save found"));
	}
}

void ALIPlayerController::ServerNewGame_Implementation()
{
	if (!IsLocalController())
	{
		return;
	}
	if (ULISaveSubsystem* SaveSubsystem = ULISaveSubsystem::Get(this))
	{
		SaveSubsystem->NewGameAndRestart();
	}
}

// --- Debug commands (client entry points) ---

void ALIPlayerController::LISetStat(const FString& StatName, float Value) { ServerDebugSetStat(StatName, Value); }
void ALIPlayerController::LIDamage(float Amount) { ServerDebugDamage(Amount); }
void ALIPlayerController::LIRevive() { ServerDebugRevive(); }
void ALIPlayerController::LIGive(const FString& ItemId, int32 Quantity) { ServerDebugGive(ItemId, Quantity); }
void ALIPlayerController::LIClearInventory() { ServerDebugClearInventory(); }
void ALIPlayerController::LIRegenerateIsland(int32 Seed) { ServerDebugRegenerateIsland(Seed); }
void ALIPlayerController::LIGoToCrashSite() { ServerDebugGoToCrashSite(); }
void ALIPlayerController::LIGoToSea() { ServerDebugGoToSea(); }
void ALIPlayerController::LISetTime(float Hours) { ServerDebugSetTime(Hours); }
void ALIPlayerController::LIRain(float Amount) { ServerDebugRain(Amount); }
void ALIPlayerController::LIRipenFields() { ServerDebugRipenFields(); }

// --- Debug commands (server) ---

void ALIPlayerController::ServerDebugSetStat_Implementation(const FString& StatName, float Value)
{
#if !UE_BUILD_SHIPPING
	const ALICharacter* LICharacter = Cast<ALICharacter>(GetPawn());
	ULISurvivalComponent* Survival = LICharacter ? LICharacter->GetSurvivalComponent() : nullptr;
	if (!Survival)
	{
		return;
	}

	const UEnum* StatEnum = StaticEnum<ELISurvivalStat>();
	const int64 EnumValue = StatEnum->GetValueByNameString(StatName);
	if (EnumValue == INDEX_NONE)
	{
		UE_LOG(LogLostIsland, Warning, TEXT("LISetStat: unknown stat '%s' (use Health, Hunger, Thirst or Stamina)."), *StatName);
		return;
	}

	Survival->SetStatValue(static_cast<ELISurvivalStat>(EnumValue), Value);
#endif
}

void ALIPlayerController::ServerDebugDamage_Implementation(float Amount)
{
#if !UE_BUILD_SHIPPING
	if (const ALICharacter* LICharacter = Cast<ALICharacter>(GetPawn()))
	{
		LICharacter->GetSurvivalComponent()->ApplyDamage(Amount, this);
	}
#endif
}

void ALIPlayerController::ServerDebugRevive_Implementation()
{
#if !UE_BUILD_SHIPPING
	// Immediate respawn (sleeping bag or beach) with fresh stats.
	if (ALIGameMode* GameMode = GetWorld()->GetAuthGameMode<ALIGameMode>())
	{
		GameMode->RespawnPlayer(this);
	}
#endif
}

void ALIPlayerController::ServerDebugGive_Implementation(const FString& ItemId, int32 Quantity)
{
#if !UE_BUILD_SHIPPING
	if (const ALICharacter* LICharacter = Cast<ALICharacter>(GetPawn()))
	{
		const int32 Added = LICharacter->GetInventoryComponent()->AddItem(FName(*ItemId), Quantity);
		UE_LOG(LogLostIsland, Log, TEXT("LIGive: added %d/%d %s."), Added, Quantity, *ItemId);
	}
#endif
}

void ALIPlayerController::ServerDebugClearInventory_Implementation()
{
#if !UE_BUILD_SHIPPING
	if (const ALICharacter* LICharacter = Cast<ALICharacter>(GetPawn()))
	{
		LICharacter->GetInventoryComponent()->ClearInventory();
	}
#endif
}

void ALIPlayerController::ServerDebugRegenerateIsland_Implementation(int32 Seed)
{
#if !UE_BUILD_SHIPPING
	if (ALIGameMode* GameMode = GetWorld()->GetAuthGameMode<ALIGameMode>())
	{
		GameMode->RegenerateIsland(Seed);
	}
#endif
}

void ALIPlayerController::ServerDebugGoToCrashSite_Implementation()
{
#if !UE_BUILD_SHIPPING
	const ALIGameMode* GameMode = GetWorld()->GetAuthGameMode<ALIGameMode>();
	const ALIIslandGenerator* Island = GameMode ? GameMode->GetIsland() : nullptr;
	APawn* MyPawn = GetPawn();
	if (!Island || !Island->HasCrashSite() || !MyPawn)
	{
		return;
	}

	// Stand 10 m to the side of the wreck, a little above ground, looking at it.
	const FTransform Wreck = Island->GetCrashSiteTransform();
	const FVector Location = Wreck.GetLocation() + Wreck.GetRotation().GetRightVector() * -750.f + Wreck.GetRotation().GetForwardVector() * 300.f + FVector(0.f, 0.f, 300.f); // front three-quarter view
	const FRotator LookAt = (Wreck.GetLocation() - Location).Rotation();
	MyPawn->TeleportTo(Location, FRotator(0.f, LookAt.Yaw, 0.f));
	SetControlRotation(FRotator(-10.f, LookAt.Yaw, 0.f));
#endif
}

void ALIPlayerController::ServerDebugSetTime_Implementation(float Hours)
{
#if !UE_BUILD_SHIPPING
	if (ALIGameState* GameState = GetWorld()->GetGameState<ALIGameState>())
	{
		GameState->SetTime(GameState->GetDayNumber(), FMath::Fmod(FMath::Max(0.f, Hours), 24.f));
	}
#endif
}

void ALIPlayerController::ServerDebugRain_Implementation(float Amount)
{
#if !UE_BUILD_SHIPPING
	if (ALIGameState* GameState = GetWorld()->GetGameState<ALIGameState>())
	{
		GameState->SetRain(Amount, 8.f);
	}
#endif
}

void ALIPlayerController::ServerDebugRipenFields_Implementation()
{
#if !UE_BUILD_SHIPPING
	for (TActorIterator<ALIFarmField> It(GetWorld()); It; ++It)
	{
		It->DebugRipenAll();
	}
#endif
}

void ALIPlayerController::ServerDebugGoToSea_Implementation()
{
#if !UE_BUILD_SHIPPING
	const ALIGameMode* GameMode = GetWorld()->GetAuthGameMode<ALIGameMode>();
	const ALIIslandGenerator* Island = GameMode ? GameMode->GetIsland() : nullptr;
	APawn* MyPawn = GetPawn();
	if (!Island || !MyPawn)
	{
		return;
	}

	// Walk outward from the island centre through the start beach until the seabed is at least 5 m deep.
	const FVector Center = Island->GetActorLocation();
	const FVector Spawn = Island->FindPlayerSpawnTransform().GetLocation();
	const FVector Outward = FVector(Spawn.X - Center.X, Spawn.Y - Center.Y, 0.f).GetSafeNormal();
	FVector Location = Spawn;
	for (int32 Step = 0; Step < 100; ++Step)
	{
		Location += Outward * 200.f;
		const FVector Local = Island->GetActorTransform().InverseTransformPosition(Location);
		if (Island->GetHeightAt(FVector2D(Local.X, Local.Y)) < -500.f)
		{
			break;
		}
	}
	Location.Z = Center.Z + 50.f;
	MyPawn->TeleportTo(Location, FRotator(0.f, (-Outward).Rotation().Yaw, 0.f));
	SetControlRotation(FRotator(-10.f, (-Outward).Rotation().Yaw, 0.f));
#endif
}

void ALIPlayerController::LIPlace()
{
	if (const ALICharacter* LICharacter = Cast<ALICharacter>(GetPawn()))
	{
		if (ULICraftingComponent* Crafting = LICharacter->GetCraftingComponent())
		{
			Crafting->RequestPlace();
		}
	}
}

void ALIPlayerController::LIBuildMode()
{
	if (ALICharacter* LICharacter = Cast<ALICharacter>(GetPawn()))
	{
		LICharacter->ToggleBuildMode();
	}
}

void ALIPlayerController::LICraft(const FString& RecipeId)
{
	if (const ALICharacter* LICharacter = Cast<ALICharacter>(GetPawn()))
	{
		if (ULICraftingComponent* Crafting = LICharacter->GetCraftingComponent())
		{
			Crafting->RequestCraft(FName(*RecipeId));
		}
	}
}

void ALIPlayerController::LIGoToSpring() { ServerDebugGoToSpring(); }

void ALIPlayerController::ServerDebugGoToSpring_Implementation()
{
#if !UE_BUILD_SHIPPING
	APawn* MyPawn = GetPawn();
	const ALIWaterSource* Nearest = nullptr;
	float BestDistSq = TNumericLimits<float>::Max();
	for (TActorIterator<ALIWaterSource> It(GetWorld()); MyPawn && It; ++It)
	{
		const float DistSq = FVector::DistSquared(It->GetActorLocation(), MyPawn->GetActorLocation());
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Nearest = *It;
		}
	}
	if (Nearest)
	{
		MyPawn->TeleportTo(Nearest->GetActorLocation() + FVector(200.f, 0.f, 120.f), FRotator(0.f, 180.f, 0.f));
		SetControlRotation(FRotator(-10.f, 180.f, 0.f)); // camera behind the player, looking at the pond
	}
#endif
}

void ALIPlayerController::LIConsume()
{
	if (const ALICharacter* LICharacter = Cast<ALICharacter>(GetPawn()))
	{
		LICharacter->GetInventoryComponent()->RequestConsumeBest();
	}
}

void ALIPlayerController::LIEscape() { ServerDebugEscape(); }

void ALIPlayerController::ServerDebugEscape_Implementation()
{
#if !UE_BUILD_SHIPPING
	if (ALIGameState* GameState = GetWorld()->GetGameState<ALIGameState>())
	{
		GameState->SetEscaped();
	}
#endif
}

void ALIPlayerController::LIGoToShore() { ServerDebugGoToShore(); }

void ALIPlayerController::ServerDebugGoToShore_Implementation()
{
#if !UE_BUILD_SHIPPING
	const ALIGameMode* GameMode = GetWorld()->GetAuthGameMode<ALIGameMode>();
	const ALIIslandGenerator* Island = GameMode ? GameMode->GetIsland() : nullptr;
	APawn* MyPawn = GetPawn();
	if (!Island || !MyPawn)
	{
		return;
	}
	// Walk outward from the start beach to the last dry point before the water.
	const FVector Center = Island->GetActorLocation();
	const FVector Spawn = Island->FindPlayerSpawnTransform().GetLocation();
	const FVector Outward = FVector(Spawn.X - Center.X, Spawn.Y - Center.Y, 0.f).GetSafeNormal();
	FVector Dry = Spawn;
	for (int32 Step = 1; Step < 200; ++Step)
	{
		const FVector Candidate = Spawn + Outward * (Step * 50.f);
		const FVector Local = Island->GetActorTransform().InverseTransformPosition(Candidate);
		const float Height = Island->GetHeightAt(FVector2D(Local.X, Local.Y));
		if (Height < 20.f)
		{
			break;
		}
		Dry = FVector(Candidate.X, Candidate.Y, Center.Z + Height);
	}
	const float Yaw = Outward.Rotation().Yaw;
	MyPawn->TeleportTo(Dry + FVector(0.f, 0.f, 110.f), FRotator(0.f, Yaw, 0.f));
	SetControlRotation(FRotator(-10.f, Yaw, 0.f));
#endif
}

void ALIPlayerController::LIChest(const FString& Action) { ServerDebugChest(Action); }

void ALIPlayerController::ServerDebugChest_Implementation(const FString& Action)
{
#if !UE_BUILD_SHIPPING
	const ALICharacter* LICharacter = Cast<ALICharacter>(GetPawn());
	ALIStorageChest* Nearest = nullptr;
	float BestDistSq = TNumericLimits<float>::Max();
	for (TActorIterator<ALIStorageChest> It(GetWorld()); LICharacter && It; ++It)
	{
		const float DistSq = FVector::DistSquared(It->GetActorLocation(), LICharacter->GetActorLocation());
		if (DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Nearest = *It;
		}
	}
	if (!Nearest)
	{
		return;
	}
	if (Action.Equals(TEXT("take"), ESearchCase::IgnoreCase))
	{
		Nearest->TakeAllInto(LICharacter->GetInventoryComponent());
	}
	else
	{
		Nearest->StoreFrom(LICharacter->GetInventoryComponent());
	}
#endif
}

void ALIPlayerController::LIGoToBoar() { ServerDebugGoToBoar(); }

void ALIPlayerController::ServerDebugGoToBoar_Implementation()
{
#if !UE_BUILD_SHIPPING
	APawn* MyPawn = GetPawn();
	const ALIBoarNode* Nearest = nullptr;
	float BestDistSq = TNumericLimits<float>::Max();
	for (TActorIterator<ALIBoarNode> It(GetWorld()); MyPawn && It; ++It)
	{
		const float DistSq = FVector::DistSquared(It->GetActorLocation(), MyPawn->GetActorLocation());
		if (!It->IsDepleted() && DistSq < BestDistSq)
		{
			BestDistSq = DistSq;
			Nearest = *It;
		}
	}
	if (Nearest)
	{
		MyPawn->TeleportTo(Nearest->GetActorLocation() + FVector(600.f, 0.f, 150.f), FRotator(0.f, 180.f, 0.f));
		UE_LOG(LogLostIsland, Log, TEXT("LIGoToBoar: next to %s."), *Nearest->GetName());
	}
#endif
}

void ALIPlayerController::LIVehicleTest(int32 bQuitWhenDone, const FString& Only)
{
#if !UE_BUILD_SHIPPING
	if (!HasAuthority())
	{
		UE_LOG(LogLostIsland, Warning, TEXT("LIVehicleTest: run it on the host or in standalone."));
		return;
	}

	// One vehicle at a time: wait for shaders, spawn and get in, drive turning left, then right, then the next.
	struct FState
	{
		TArray<TSubclassOf<ALIVehicle>> Classes;
		int32 Index = -1;
		int32 Phase = 0; // 0 wait, 1 spawned (turning left), 2 turning right
		double PhaseStart = 0.0;
		TWeakObjectPtr<ALIVehicle> Vehicle;
		TWeakObjectPtr<ALICharacter> Character;
		bool bQuit = false;
		bool bLoggedStraight = false;
	};
	TSharedRef<FState> State = MakeShared<FState>();
	State->Classes = { ALITractor::StaticClass(), ALIPickupTruck::StaticClass(), ALIBulldozer::StaticClass(),
		ALIBuggy::StaticClass(), ALIOffroader::StaticClass() };
	if (!Only.IsEmpty()) // LIVehicleTest 1 Bulldozer: just the vehicles whose class name contains it
	{
		State->Classes.RemoveAll([&Only](const TSubclassOf<ALIVehicle>& Class) { return !Class->GetName().Contains(Only); });
	}
	State->bQuit = bQuitWhenDone != 0;
	State->Character = ALIVehicle::GetCharacterFromPawn(GetPawn());
	State->PhaseStart = GetWorld()->GetTimeSeconds();
	UE_LOG(LogLostIsland, Log, TEXT("LIVehicleTest: starting (%d vehicles)."), State->Classes.Num());

	GetWorldTimerManager().SetTimer(VehicleTestTimer, FTimerDelegate::CreateWeakLambda(this, [this, State]()
	{
		UWorld* World = GetWorld();
		const double Now = World->GetTimeSeconds();
		const double InPhase = Now - State->PhaseStart;
		auto Shot = [this, State](const TCHAR* Suffix)
		{
			const FString File = FPaths::ScreenShotDir() / FString::Printf(TEXT("LIVehicle_%d_%s_%s.png"), State->Index,
				*State->Classes[State->Index]->GetName(), Suffix);
			FScreenshotRequest::RequestScreenshot(File, false, false);
		};
		auto Finish = [this, State]()
		{
			if (ALIVehicle* Vehicle = State->Vehicle.Get())
			{
				Vehicle->ExitVehicle();
				Vehicle->Destroy();
			}
			State->Vehicle.Reset();
		};

		if (State->Phase == 0)
		{
#if WITH_EDITOR
			const bool bShadersBusy = GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0;
#else
			const bool bShadersBusy = false; // the shader compiler manager is editor-only
#endif
			if (InPhase < 3.0 || (bShadersBusy && InPhase < 300.0))
			{
				return;
			}
			++State->Index;
			if (!State->Classes.IsValidIndex(State->Index))
			{
				GetWorldTimerManager().ClearTimer(VehicleTestTimer);
				UE_LOG(LogLostIsland, Log, TEXT("LIVehicleTest: done."));
				if (State->bQuit)
				{
					ConsoleCommand(TEXT("quit"));
				}
				return;
			}
			if (!State->Character.IsValid())
			{
				State->Character = ALIVehicle::GetCharacterFromPawn(GetPawn()); // -ExecCmds can run before the first pawn
			}
			ALICharacter* Character = State->Character.Get();
			if (!Character)
			{
				--State->Index; // try again in a moment
				if (InPhase > 120.0)
				{
					UE_LOG(LogLostIsland, Warning, TEXT("LIVehicleTest: no character to drive with."));
					GetWorldTimerManager().ClearTimer(VehicleTestTimer);
				}
				return;
			}
			// Open ground: the first heading (every 30 degrees) with nothing in a 40 m lane ahead of a spot 12 m away.
			FCollisionObjectQueryParams Obstacles(ECC_WorldStatic);
			Obstacles.AddObjectTypesToQuery(ECC_WorldDynamic);
			Obstacles.AddObjectTypesToQuery(ECC_PhysicsBody);
			Obstacles.AddObjectTypesToQuery(ECC_Vehicle);
			Obstacles.AddObjectTypesToQuery(ECC_Pawn);
			FCollisionQueryParams IgnoreCharacter(SCENE_QUERY_STAT(LIVehicleTest), false, Character);
			auto GroundAt = [World](FVector Point)
			{
				FHitResult Hit;
				if (World->LineTraceSingleByObjectType(Hit, Point + FVector(0.f, 0.f, 3000.f), Point - FVector(0.f, 0.f, 3000.f),
					FCollisionObjectQueryParams(ECC_WorldStatic)))
				{
					Point.Z = Hit.ImpactPoint.Z;
				}
				return Point;
			};
			FRotator Facing(0.f, Character->GetActorRotation().Yaw, 0.f);
			FVector Location = GroundAt(Character->GetActorLocation() + Facing.Vector() * 900.f);
			for (int32 Try = 0; Try < 12; ++Try)
			{
				const FRotator Heading(0.f, Character->GetActorRotation().Yaw + 30.f * Try, 0.f);
				const FVector Start = GroundAt(Character->GetActorLocation() + Heading.Vector() * 1200.f);
				const FVector End = GroundAt(Start + Heading.Vector() * 4000.f);
				const FCollisionShape Lane = FCollisionShape::MakeBox(FVector(10.f, 350.f, 150.f));
				const bool bBlocked = World->SweepTestByObjectType(Start + FVector(0.f, 0.f, 250.f), End + FVector(0.f, 0.f, 250.f),
					Heading.Quaternion(), Obstacles, Lane, IgnoreCharacter);
				if (!bBlocked && FMath::Abs(End.Z - Start.Z) < 600.f)
				{
					Facing = Heading;
					Location = Start;
					break;
				}
			}
			Location.Z += 150.f;
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
			ALIVehicle* Vehicle = World->SpawnActor<ALIVehicle>(State->Classes[State->Index], Location, Facing, Params);
			if (!Vehicle || !Vehicle->EnterVehicle(Character))
			{
				UE_LOG(LogLostIsland, Warning, TEXT("LIVehicleTest: could not spawn or enter %s."), *State->Classes[State->Index]->GetName());
				if (Vehicle)
				{
					Vehicle->Destroy();
				}
				State->PhaseStart = Now;
				return;
			}
			State->Vehicle = Vehicle;
			State->bLoggedStraight = false;
			Vehicle->DevSetInput(0.f, 0.f);
			UE_LOG(LogLostIsland, Log, TEXT("LIVehicleTest: parked  %s"), *Vehicle->DevDescribeModelWheels());
			State->Phase = 1;
			State->PhaseStart = Now;
			return;
		}

		ALIVehicle* Vehicle = State->Vehicle.Get();
		if (!Vehicle)
		{
			State->Phase = 0;
			State->PhaseStart = Now;
			return;
		}
		if (State->Phase == 1)
		{
			if (InPhase > 1.0 && InPhase < 1.6)
			{
				Vehicle->DevSetInput(1.f, 0.f); // pull away straight
			}
			else if (InPhase > 3.0 && InPhase < 3.6)
			{
				if (!State->bLoggedStraight)
				{
					State->bLoggedStraight = true;
					UE_LOG(LogLostIsland, Log, TEXT("LIVehicleTest: straight %s"), *Vehicle->DevDescribeModelWheels());
				}
				Vehicle->DevSetInput(1.f, -1.f); // then full lock left, full throttle
			}
			if (InPhase >= 5.0)
			{
				UE_LOG(LogLostIsland, Log, TEXT("LIVehicleTest: left    %s"), *Vehicle->DevDescribeModelWheels());
				Shot(TEXT("left"));
				Vehicle->DevSetInput(1.f, 1.f);
				State->Phase = 2;
				State->PhaseStart = Now;
			}
			return;
		}
		if (State->Phase == 2 && InPhase >= 3.0)
		{
			UE_LOG(LogLostIsland, Log, TEXT("LIVehicleTest: right  %s"), *Vehicle->DevDescribeModelWheels());
			Shot(TEXT("right"));
			Vehicle->DevSetInput(0.f, 0.f);
			State->Phase = 3;
			State->PhaseStart = Now;
			return;
		}
		if (State->Phase == 3 && InPhase >= 0.5)
		{
			Finish();
			State->Phase = 0;
			State->PhaseStart = Now;
		}
	}), 0.25f, true, 1.f);
#endif
}

void ALIPlayerController::LIShotIn(float Seconds)
{
#if !UE_BUILD_SHIPPING
	FTimerHandle Handle;
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		ConsoleCommand(TEXT("HighResShot 1280x720"));
	}), FMath::Max(0.1f, Seconds), false);
#endif
}

void ALIPlayerController::LIAction(const FString& Action)
{
#if !UE_BUILD_SHIPPING
	if (ALICharacter* LICharacter = Cast<ALICharacter>(GetPawn()))
	{
		LICharacter->MulticastPlayAction(Action.Equals(TEXT("hit"), ESearchCase::IgnoreCase)
			? ELICharacterAction::HitReact : ELICharacterAction::Gather);
	}
#endif
}

void ALIPlayerController::UpdateAmbience()
{
	// Birds from dawn to dusk, crickets through the night, crossfading over an hour or so either side.
	const ALIGameState* State = GetWorld() ? GetWorld()->GetGameState<ALIGameState>() : nullptr;
	const float Hour = State ? State->GetTimeOfDayHours() : 12.f;
	const float Day = FMath::Clamp((Hour - 5.f) / 1.2f, 0.f, 1.f) * FMath::Clamp((20.5f - Hour) / 1.2f, 0.f, 1.f);
	const float Night = 1.f - FMath::Clamp((Hour - 4.5f) / 1.2f, 0.f, 1.f) * FMath::Clamp((21.f - Hour) / 1.2f, 0.f, 1.f);
	const float Menu = IsSettingsMenuOpen() ? 0.3f : 1.f;
	auto Fade = [](UAudioComponent* Audio, float Volume)
	{
		if (Audio)
		{
			Audio->AdjustVolume(0.5f, FMath::Max(Volume, 0.001f));
		}
	};
	Fade(BirdsAudio, 0.45f * Day * Menu);
	Fade(CricketsAudio, 0.35f * Night * Menu);
	Fade(WindAudio, 0.22f * Menu);
}
