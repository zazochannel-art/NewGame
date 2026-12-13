// Copyright LOST ISLAND Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "LIHUD.generated.h"

/**
 * ALIHUD
 *
 * Prototype canvas HUD: a centre dot plus the interaction prompt for whatever
 * ULIInteractionComponent is focusing. Will be replaced by UMG widgets
 * (bound to OnFocusChanged) once the UI milestone starts; kept asset-free so the
 * prototype runs out of the box.
 */
UCLASS()
class LOSTISLAND_API ALIHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
	virtual void NotifyHitBoxClick(FName BoxName) override;
	virtual void NotifyHitBoxBeginCursorOver(FName BoxName) override;

protected:
	/** Everything but the menu and the FPS counter (may stop early, e.g. during the ending). */
	void DrawGameHUD();

	/** Top right: who is in the co-op game, and the feed of funny moments (cows in orbit, rollovers, joins). */
	void DrawCoopFeed(float Top);
	void DrawFpsCounter();
	float SmoothedFrameSeconds = 1.f / 60.f;

	void DrawInteractionPrompt(const class ALICharacter* Character, float CenterX, float CenterY);
	void DrawVehicleHUD(const class ALIVehicle* Vehicle);
	void DrawSurvivalBars(const class ALICharacter* Character);
	/** Icon: optional white shape (T_LI_Icon_*) drawn in the bar's colour before the label. */
	void DrawBar(float X, float Y, float Percent, const FLinearColor& Color, const FString& Label, const TCHAR* Icon = nullptr);
	/** Translucent dark panel with softly cut corners and a faint rim (the modern HUD's cards). */
	void DrawPanel(float X, float Y, float W, float H, float Alpha = 0.55f, float Corner = 4.f);
	/** Thin outline inside a box. */
	void DrawFrame(float X, float Y, float W, float H, const FLinearColor& Color, float Thickness = 1.f);
	/** Width of the label column in front of the survival bars (measured each frame from the translated labels). */
	float BarLabelWidth = 70.f;
	void DrawInventoryPanel(const class ALICharacter* Character);
	void DrawHotbar(const class ALICharacter* Character);
	void DrawInventoryNotices(const class ALICharacter* Character);
	void DrawMiningHUD(const class ALICharacter* Character);
	void DrawCraftingPanel(const class ALICharacter* Character, float X, float Y, float Height);

	/** Inventory grid layout. */
	UPROPERTY(EditDefaultsOnly, Category = "LostIsland|HUD")
	int32 InventoryColumns = 5;

	UPROPERTY(EditDefaultsOnly, Category = "LostIsland|HUD")
	float InventorySlotSize = 72.f;

	UPROPERTY(EditDefaultsOnly, Category = "LostIsland|HUD")
	FLinearColor HealthColor = FLinearColor(0.88f, 0.28f, 0.26f, 1.f);

	UPROPERTY(EditDefaultsOnly, Category = "LostIsland|HUD")
	FLinearColor HungerColor = FLinearColor(0.95f, 0.64f, 0.24f, 1.f);

	UPROPERTY(EditDefaultsOnly, Category = "LostIsland|HUD")
	FLinearColor ThirstColor = FLinearColor(0.30f, 0.64f, 0.95f, 1.f);

	UPROPERTY(EditDefaultsOnly, Category = "LostIsland|HUD")
	FLinearColor StaminaColor = FLinearColor(0.50f, 0.84f, 0.40f, 1.f);

	UPROPERTY(EditDefaultsOnly, Category = "LostIsland|HUD")
	FLinearColor ExhaustedColor = FLinearColor(0.45f, 0.45f, 0.45f, 1.f);

	UPROPERTY(EditDefaultsOnly, Category = "LostIsland|HUD")
	FVector2D BarSize = FVector2D(140.f, 8.f);

	UPROPERTY(EditDefaultsOnly, Category = "LostIsland|HUD")
	FLinearColor PromptColor = FLinearColor(1.f, 0.95f, 0.8f, 1.f);

	UPROPERTY(EditDefaultsOnly, Category = "LostIsland|HUD")
	FLinearColor CrosshairColor = FLinearColor(1.f, 1.f, 1.f, 0.6f);

	/** Key label shown before the prompt. Will come from input settings later. */
	UPROPERTY(EditDefaultsOnly, Category = "LostIsland|HUD")
	FText InteractKeyLabel = NSLOCTEXT("LIHUD", "InteractKey", "[E]");
};
