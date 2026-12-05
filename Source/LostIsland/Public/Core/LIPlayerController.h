// Copyright LOST ISLAND Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "LIPlayerController.generated.h"

class ULISettingsMenu;
class UAudioComponent;

/**
 * ALIPlayerController
 *
 * Gameplay input lives on the pawn (ALICharacter) so it travels with possession.
 * This class owns input mode, and (later) UI such as inventory and menus.
 *
 * Development console commands (ignored in Shipping builds), routed to the server:
 *     LISetStat <Health|Hunger|Thirst|Stamina> <Value>
 *     LIDamage <Amount>
 *     LIRevive
 *     LIGive <ItemId> <Quantity>
 *     LIClearInventory
 *     LIRegenerateIsland <Seed>      (0 = random)
 *     LIGoToCrashSite
 *     LIGoToSea                      (deep water off the start beach, to test swimming)
 *     LIPlace                        (same as G)
 *     LISetTime <Hours>              (e.g. 21 for night)
 *     LIRain <0..1>                  (0 = clear sky, 1 = downpour)
 *     LIRipenFields                  (every sown / growing patch becomes ripe now)
 *     LIScreenshotTour [Quit]        (day, beach, forest, wreck, sunset: screenshot + FPS each; 1 = quit after)
 *
 * Save commands (all builds):  LISave, LILoad, LINewGame   (also F5 / F9 on the character)
 */
UCLASS()
class LOSTISLAND_API ALIPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	/** Show/hide the inventory panel (HUD reads IsInventoryOpen). */
	UFUNCTION(BlueprintCallable, Category = "LostIsland|UI")
	void ToggleInventoryUI() { bInventoryOpen = !bInventoryOpen; }

	UFUNCTION(BlueprintPure, Category = "LostIsland|UI")
	bool IsInventoryOpen() const { return bInventoryOpen; }

	/** The in-game menu with the settings (Esc / P / gamepad View). Local controllers only. */
	ULISettingsMenu* GetSettingsMenu() const { return SettingsMenu; }

	UFUNCTION(BlueprintPure, Category = "LostIsland|UI")
	bool IsSettingsMenuOpen() const;

	/** Open or close the menu: mouse cursor, input focus and (standalone only) pause. */
	UFUNCTION(BlueprintCallable, Category = "LostIsland|UI")
	void SetSettingsMenuOpen(bool bOpen);

	/** Server -> owning client: short HUD message ("Game saved"). */
	UFUNCTION(Client, Unreliable)
	void ClientShowMessage(const FText& Message);

	/** Current HUD message, empty when expired. */
	FText GetHudMessage() const;

	UFUNCTION(Exec, BlueprintCallable, Category = "LostIsland|Save")
	void LISave();

	UFUNCTION(Exec, BlueprintCallable, Category = "LostIsland|Save")
	void LILoad();

	UFUNCTION(Exec, BlueprintCallable, Category = "LostIsland|Save")
	void LINewGame();

	UFUNCTION(Exec)
	void LIGive(const FString& ItemId, int32 Quantity);

	UFUNCTION(Exec)
	void LIClearInventory();

	UFUNCTION(Exec)
	void LIRegenerateIsland(int32 Seed);

	UFUNCTION(Exec)
	void LIGoToCrashSite();

	UFUNCTION(Exec)
	void LIGoToSea();

	/** Same as the G key: place the first placeable item (campfire, sleeping bag). */
	UFUNCTION(Exec)
	void LIPlace();

	/** Same as the B key: toggle build mode (piece preview). */
	UFUNCTION(Exec)
	void LIBuildMode();

	/** Craft a recipe by id without opening the inventory (e.g. LICraft CookedMeat). */
	UFUNCTION(Exec)
	void LICraft(const FString& RecipeId);

	/** Teleport next to the nearest fresh-water spring. */
	UFUNCTION(Exec)
	void LIGoToSpring();

	/** Teleport 6 m from the nearest wild boar (it will charge). */
	UFUNCTION(Exec)
	void LIGoToBoar();

	/** Take a 1280x720 screenshot after Seconds (testing animations from -ExecCmds). */
	UFUNCTION(Exec)
	void LIShotIn(float Seconds);

	/** Play a body action on the own character: LIAction gather | hit. */
	UFUNCTION(Exec)
	void LIAction(const FString& Action);

	UFUNCTION(Server, Reliable)
	void ServerDebugGoToBoar();

	UFUNCTION(Server, Reliable)
	void ServerDebugGoToSpring();

	/** Same as F: eat or drink the best consumable. */
	UFUNCTION(Exec)
	void LIConsume();

	/** Trigger the raft ending (debug). */
	UFUNCTION(Exec)
	void LIEscape();

	/** Stand on the start beach facing the sea (raft placement test). */
	UFUNCTION(Exec)
	void LIGoToShore();

	/** Nearest storage chest: LIChest store | LIChest take (same as E / R). */
	UFUNCTION(Exec)
	void LIChest(const FString& Action);

	UFUNCTION(Server, Reliable)
	void ServerDebugChest(const FString& Action);

	UFUNCTION(Server, Reliable)
	void ServerDebugGoToShore();

	UFUNCTION(Server, Reliable)
	void ServerDebugEscape();

	UFUNCTION(Exec)
	void LISetTime(float Hours);

	/** Start (or stop, with 0) a rain shower: 0..1. */
	UFUNCTION(Exec)
	void LIRain(float Amount);

	/** Debug: every sown or growing patch on every field becomes ripe now. */
	UFUNCTION(Exec)
	void LIRipenFields();

	UFUNCTION(Exec)
	void LISetStat(const FString& StatName, float Value);

	UFUNCTION(Exec)
	void LIDamage(float Amount);

	UFUNCTION(Exec)
	void LIRevive();

	/**
	 * Visual smoke test (standalone/listen server only): visits day, beach, forest, wreck and sunset views,
	 * waits for lighting to settle, logs the average FPS and saves a screenshot of each to Saved/Screenshots.
	 * Start it from the command line with: -ExecCmds="LIScreenshotTour 1"  (1 = quit when done).
	 */
	UFUNCTION(Exec)
	void LIScreenshotTour(int32 bQuitWhenDone);

	/**
	 * Wheel check (standalone/listen server only): spawns each imported-model vehicle in front of you, drives it
	 * turning left then right, logs every wheel mesh (spin, steer, which physics wheel it follows) as
	 * "LIVehicleTest:" lines and saves screenshots. -ExecCmds="LIVehicleTest 1" quits when done;
	 * a second word keeps only the vehicles whose class name contains it ("LIVehicleTest 1 Bulldozer").
	 */
	UFUNCTION(Exec)
	void LIVehicleTest(int32 bQuitWhenDone, const FString& Only);

	/**
	 * Play-test of the whole valley game (standalone only), one system after another: farming (plough, sow, grow,
	 * harvest into the trailer, unload and sell at the silo), the dealer, the fuel pump, a construction delivery,
	 * rain, every language, the menu, and a save. Each check logs "LIGameTest: PASS|FAIL <name>: <detail>" and
	 * the run ends with a summary; screenshots go to Saved/Screenshots ("LIGame_*.png").
	 * -ExecCmds="LIGameTest 1" quits when done. "LIGameTest 1 verify" (start without ?NewGame) checks that the
	 * save the first run wrote came back (money, grain, fields, building, vehicles). On ?World=Island it checks
	 * the survival island instead (gathering, crafting, placing, eating, death and respawn).
	 */
	UFUNCTION(Exec)
	void LIGameTest(int32 bQuitWhenDone, const FString& Mode);

	/**
	 * Dev: finishes every building site, then photographs each farm-yard building (sites, silo, depots, fuel pump) from
	 * a three-quarter view with the HUD off: Saved/Screenshots/.../LIArt_*.png. For checking new art (Tools/Blender).
	 */
	UFUNCTION(Exec)
	void LIArtShots(int32 bQuitWhenDone);

	/** Dev: writes every vehicle's chassis and wheel layout to Tools/Blender/vehicles.json for make_vehicles.py. */
	UFUNCTION(Exec)
	void LIDumpVehicles();

protected:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;

private:
	FTimerHandle VehicleTestTimer;
	FTimerHandle GameTestTimer;

	UFUNCTION(Server, Reliable)
	void ServerDebugSetStat(const FString& StatName, float Value);

	UFUNCTION(Server, Reliable)
	void ServerDebugDamage(float Amount);

	UFUNCTION(Server, Reliable)
	void ServerDebugRevive();

	UFUNCTION(Server, Reliable)
	void ServerDebugGive(const FString& ItemId, int32 Quantity);

	UFUNCTION(Server, Reliable)
	void ServerDebugClearInventory();

	UFUNCTION(Server, Reliable)
	void ServerDebugRegenerateIsland(int32 Seed);

	UFUNCTION(Server, Reliable)
	void ServerDebugGoToCrashSite();

	UFUNCTION(Server, Reliable)
	void ServerDebugGoToSea();

	UFUNCTION(Server, Reliable)
	void ServerDebugSetTime(float Hours);

	UFUNCTION(Server, Reliable)
	void ServerDebugRain(float Amount);

	UFUNCTION(Server, Reliable)
	void ServerDebugRipenFields();

	UFUNCTION(Server, Reliable)
	void ServerSaveGame();

	UFUNCTION(Server, Reliable)
	void ServerLoadGame();

	UFUNCTION(Server, Reliable)
	void ServerNewGame();

	bool bInventoryOpen = false;

	// LIScreenshotTour state.
	void AdvanceScreenshotTour();
	void CaptureScreenshotTourStep();
	bool TeleportToForest();
	FTimerHandle ScreenshotTourTimer;
	int32 ScreenshotTourStep = INDEX_NONE;
	bool bScreenshotTourQuit = false;
	uint64 ScreenshotTourStartFrame = 0;
	double ScreenshotTourStartSeconds = 0.0;
	TArray<FString> ScreenshotTourResults;

	FText HudMessage;
	double HudMessageExpireTime = 0.0;

	// ---- Settings menu (local) ----
	void ToggleSettingsMenu();
	void MenuUp();
	void MenuDown();
	void MenuLeft();
	void MenuRight();
	void MenuActivate();

	UPROPERTY(Transient)
	TObjectPtr<ULISettingsMenu> SettingsMenu;

	/** Pushed on top of the input stack while the menu is open; blocks the pawn's input. */
	UPROPERTY(Transient)
	TObjectPtr<UInputComponent> MenuInput;

	// Ambience for the local player: birds by day, crickets at night, a breath of wind (2D loops, see Audio/LIAudio.h).
	void UpdateAmbience();
	FTimerHandle AmbienceTimer;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> BirdsAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> CricketsAudio;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> WindAudio;
};
