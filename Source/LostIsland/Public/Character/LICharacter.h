// Copyright LOST ISLAND Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "LICharacter.generated.h"

class UCameraComponent;
class UAnimSequenceBase;
class UInputAction;
class UInputMappingContext;
class ULIInteractionComponent;
class ULIMiningComponent;
class ULISurvivalComponent;
class ULIInventoryComponent;
class ULICraftingComponent;
class USpringArmComponent;
class UStaticMeshComponent;
class UProceduralMeshComponent;
struct FInputActionValue;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FLIOnSprintStateChanged, bool, bIsSprinting);

/** One-shot body animations shown to every player. */
UENUM(BlueprintType)
enum class ELICharacterAction : uint8
{
	Gather,   // chopping, mining, picking, spearing
	HitReact  // bitten or struck
};

/**
 * ALICharacter
 *
 * Third-person survivor. Milestone 1 scope:
 *  - Camera-relative movement, mouse/gamepad look, scroll-wheel camera zoom.
 *  - Jump (ACharacter), hold-to-sprint (replicated, server-validated).
 *  - Interaction via ULIInteractionComponent.
 *
 * Input: uses Enhanced Input. If no InputMappingContext / InputActions are assigned
 * (e.g. in a Blueprint subclass), sensible defaults are created at runtime so the
 * project is playable without any .uasset content:
 *     WASD / Left stick     Move           Mouse / Right stick   Look
 *     Space / Face bottom   Jump           Left Shift / L3       Sprint (hold)
 *     E / Face left         Interact       Mouse wheel           Camera zoom
 *     Tab / Special right   Inventory      F5 / F9               Quick save / load
 *     F / D-pad up          Eat / drink / heal (best consumable)
 *     1..9 (inventory open) Craft recipe N
 *     G / D-pad down        Place campfire (placeable item)
 *
 * Visuals: assign a Skeletal Mesh + Anim Blueprint (parented to ULIAnimInstance)
 * in a Blueprint subclass. Until then a placeholder capsule-sized cylinder is shown.
 *
 * Extension points for later milestones:
 *  - CanSprint() is a BlueprintNativeEvent; the stamina system will gate it.
 *  - OnSprintStateChanged lets the survival component start/stop stamina drain
 *    without polling.
 */
UCLASS(Blueprintable)
class LOSTISLAND_API ALICharacter : public ACharacter
{
	GENERATED_BODY()
	friend class ALIPlayerController; // debug commands (LIBuildMode)

public:
	ALICharacter();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category = "LostIsland|Movement")
	bool IsSprinting() const { return bIsSprinting; }

	/** True while in deep water (local state, computed the same way on server and owning client). */
	UFUNCTION(BlueprintPure, Category = "LostIsland|Movement")
	bool IsSwimming() const { return bIsSwimmingLocal; }

	/** Hotbar = the first HotbarSize inventory slots, shown at the bottom centre; keys 1-8 select one. */
	static constexpr int32 HotbarSize = 8;

	int32 GetSelectedHotbarSlot() const { return SelectedHotbarSlot; }

	/** Item definition in the selected hotbar slot, or null if it is empty. */
	const class ULIItemDefinition* GetSelectedHotbarItem() const;

	/** Local: choose the hotbar slot F (eat/use) and G (place) act on. */
	void SelectHotbarSlot(int32 SlotIndex);

	/** Server -> everyone: play a short body animation (mannequin only; the low-poly body ignores it). */
	UFUNCTION(NetMulticast, Unreliable)
	void MulticastPlayAction(ELICharacterAction Action);

	/** Local: build mode is on (preview of the next building piece). */
	UFUNCTION(BlueprintPure, Category = "LostIsland|Building")
	bool IsInBuildMode() const { return bBuildMode; }

	/** Recipes per crafting page (number keys 1-9, 0). */
	static constexpr int32 CraftKeysPerPage = 10;

	/** Local: which page of recipes the number keys craft from (Q cycles while the inventory is open). */
	int32 GetCraftPage() const { return CraftPage; }

	/** Whether the character is currently allowed to sprint. Stamina will override this. */
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "LostIsland|Movement")
	bool CanSprint() const;

	/** Force sprinting to stop (e.g. stamina depleted). Safe to call on server or owning client. */
	UFUNCTION(BlueprintCallable, Category = "LostIsland|Movement")
	void ForceStopSprinting();

	UFUNCTION(BlueprintPure, Category = "LostIsland|Movement")
	float GetWalkSpeed() const { return WalkSpeed; }

	UFUNCTION(BlueprintPure, Category = "LostIsland|Movement")
	float GetSprintSpeed() const { return SprintSpeed; }

	USpringArmComponent* GetCameraBoom() const { return CameraBoom; }
	UCameraComponent* GetFollowCamera() const { return FollowCamera; }
	ULIInteractionComponent* GetInteractionComponent() const { return InteractionComponent; }

	ULIMiningComponent* GetMiningComponent() const { return MiningComponent; }

	UFUNCTION(BlueprintPure, Category = "LostIsland|Survival")
	ULISurvivalComponent* GetSurvivalComponent() const { return SurvivalComponent; }

	UFUNCTION(BlueprintPure, Category = "LostIsland|Inventory")
	ULIInventoryComponent* GetInventoryComponent() const { return InventoryComponent; }

	UFUNCTION(BlueprintPure, Category = "LostIsland|Crafting")
	ULICraftingComponent* GetCraftingComponent() const { return CraftingComponent; }

	UFUNCTION(BlueprintPure, Category = "LostIsland|Survival")
	bool IsDead() const;

	/** Routes engine damage (ApplyDamage, damage volumes...) into the survival component. */
	virtual float TakeDamage(float DamageAmount, struct FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	/**
	 * Server: seat the character in a vehicle (hidden, no collision, attached to the vehicle) or, with null, put it
	 * back on foot. Replicates, so every machine hides / shows the body (including the MetaHuman).
	 */
	void SetSeatedVehicle(AActor* Vehicle);

	/** The vehicle this character is driving, or null on foot. */
	UFUNCTION(BlueprintPure, Category = "LostIsland|Vehicle")
	AActor* GetSeatedVehicle() const { return SeatedVehicle; }

	/** Fired on server and all clients whenever sprint state changes. */
	UPROPERTY(BlueprintAssignable, Category = "LostIsland|Movement")
	FLIOnSprintStateChanged OnSprintStateChanged;

protected:
	virtual void PostInitializeComponents() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void BeginPlay() override;
	virtual void NotifyControllerChanged() override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

	// ---- Input handlers ----
	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void Zoom(const FInputActionValue& Value);
	void StartSprint();
	void StopSprint();
	void Interact();
	void DigStarted();
	void DigStopped();
	void SellAtStation();
	void ToggleInventory();
	void Consume();
	void Place();
	void CraftSlot(const struct FInputActionInstance& Instance);
	void QuickSave();
	void QuickLoad();
	void ToggleBuildMode();
	void NextCraftPage();
	void TakeAllFromFocused();
	void StartDive();
	void StopDive();

	UFUNCTION(Server, Reliable)
	void ServerSetWantsToDive(bool bNewWantsToDive);

	void UpdateUnderwaterView();

	/** Weathered colours on the mannequin material ("Paint Tint"). */
	void ApplyCastawayLook();

	/** Wears a MetaHuman (see ULIVisualAssets::CharacterBlueprint) over the animated mannequin, if one exists. */
	void AttachRealCharacter();
	static UClass* FindRealCharacterClass();

	/** Hangs LOST ISLAND's own cartoon castaway (/Game/Art/Character, Tools/Blender/make_character.py) on the
	 *  animated mannequin's bones, one rigid piece per bone, and hides the mannequin. False when the art is missing. */
	bool AttachCartoonCharacter();

	/** Dresses the animated mannequin as LOST ISLAND's survivor (/Game/Art/Character/SKM_Survivor, Tools/Character):
	 *  a skinned mesh on the same skeleton that follows the mannequin's pose. False when the art is missing. */
	bool AttachSurvivorCharacter();

	UPROPERTY(Transient)
	TObjectPtr<class USkeletalMeshComponent> SurvivorBody;

	UPROPERTY(Transient)
	TObjectPtr<class UChildActorComponent> RealCharacter;

	UPROPERTY(Transient)
	TArray<TObjectPtr<class UStaticMeshComponent>> CartoonParts;

	UPROPERTY(ReplicatedUsing = OnRep_SeatedVehicle)
	TObjectPtr<AActor> SeatedVehicle;

	UFUNCTION()
	void OnRep_SeatedVehicle() { ApplySeatedState(); }

	/** Hides / shows the body and switches collision for the current SeatedVehicle (all machines). */
	void ApplySeatedState();

	/** Loads a Third Person pack animation by path under /Game/Characters/Mannequins/Anims (null if missing). */
	static UAnimSequenceBase* LoadCharacterAnim(const TCHAR* RelativePath);

	UFUNCTION(Server, Reliable)
	void ServerTakeAllFromChest(class ALIStorageChest* Chest);

	// ---- Components ----
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCameraComponent> FollowCamera;

	/** Co-op: the player's name floating above the head, seen by the others (never by the player). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class UTextRenderComponent> NamePlate;

	FString NamePlateText;
	void UpdateNamePlate();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<ULIInteractionComponent> InteractionComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<ULIMiningComponent> MiningComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<ULISurvivalComponent> SurvivalComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<ULIInventoryComponent> InventoryComponent;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<ULICraftingComponent> CraftingComponent;

	/** Blueprint hook for death presentation (ragdoll, camera, UI). Runs on all machines. */
	UFUNCTION(BlueprintImplementableEvent, Category = "LostIsland|Survival", meta = (DisplayName = "On Died"))
	void BP_OnDied();

	/** Visible stand-in body until a skeletal mesh is assigned. Hidden automatically at BeginPlay if one is. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> PlaceholderBody;

	/**
	 * Low-poly survivor built in code (used until a skeletal mesh is assigned). Torso, head and backpack are one
	 * mesh; arms and legs are separate meshes pivoting at the shoulders and hips, swung by a light procedural
	 * walk / swim / fall animation (30 Hz timer, every machine, cosmetic only).
	 */
	UPROPERTY(VisibleAnywhere, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> BodyRoot;

	UPROPERTY(VisibleAnywhere, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UProceduralMeshComponent> BodyVisual;

	UPROPERTY(VisibleAnywhere, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UProceduralMeshComponent> LeftArmVisual;

	UPROPERTY(VisibleAnywhere, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UProceduralMeshComponent> RightArmVisual;

	UPROPERTY(VisibleAnywhere, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UProceduralMeshComponent> LeftLegVisual;

	UPROPERTY(VisibleAnywhere, Category = "Components", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UProceduralMeshComponent> RightLegVisual;

	/** Shirt colour of the low-poly survivor. */
	UPROPERTY(EditDefaultsOnly, Category = "LostIsland|Visuals")
	FLinearColor ShirtColor = FLinearColor(0.17f, 0.42f, 0.55f);

	UPROPERTY(EditDefaultsOnly, Category = "LostIsland|Visuals")
	FLinearColor TrousersColor = FLinearColor(0.55f, 0.47f, 0.32f);

	// ---- Input assets (optional; runtime defaults are generated when left empty) ----
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputMappingContext> DefaultMappingContext;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> LookAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> JumpAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> SprintAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> InteractAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> DigAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> SellAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> ZoomAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> InventoryAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> ConsumeAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> PlaceAction;

	/** Number keys 1..9 while the inventory is open: craft recipe N. One action per key (index = array position). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TArray<TObjectPtr<UInputAction>> CraftSlotActions;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> QuickSaveAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> QuickLoadAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> BuildModeAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> CraftPageAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> TakeAllAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Input")
	TObjectPtr<UInputAction> DiveAction;

	// ---- Movement tuning ----
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Movement", meta = (ClampMin = "0.0", Units = "cm/s"))
	float WalkSpeed = 380.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Movement", meta = (ClampMin = "0.0", Units = "cm/s"))
	float SprintSpeed = 650.f;

	// ---- Swimming (no water volume: the island sea level is a plane, so depth is computed directly) ----
	/** Horizontal swim speed. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Swimming", meta = (ClampMin = "0.0", Units = "cm/s"))
	float SwimSpeed = 260.f;

	/** Downward speed while holding the dive key (C) in deep water. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Swimming", meta = (ClampMin = "0.0", Units = "cm/s"))
	float DiveSpeed = 180.f;

	/** Water depth at the feet (cm) above which the character starts swimming. Leaves with 30 cm of hysteresis. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Swimming", meta = (ClampMin = "0.0", Units = "cm"))
	float SwimStartDepth = 130.f;

	/** While swimming, the capsule centre floats this far below the surface (head stays above). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Swimming", meta = (Units = "cm"))
	float FloatDepth = 55.f;

	/** Sea level used when no island generator exists. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Swimming", meta = (Units = "cm"))
	float DefaultSeaLevelZ = 0.f;

	// ---- Camera tuning ----
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Camera", meta = (ClampMin = "50.0", Units = "cm"))
	float DefaultArmLength = 400.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Camera", meta = (ClampMin = "50.0", Units = "cm"))
	float MinArmLength = 150.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Camera", meta = (ClampMin = "50.0", Units = "cm"))
	float MaxArmLength = 700.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Camera", meta = (ClampMin = "0.0", Units = "cm"))
	float ZoomStep = 50.f;

private:
	// Footsteps (every machine, from the actual movement): grass, sand or gravel, wood.
	void UpdateFootsteps(float DeltaSeconds);
	float StepDistance = 0.f;
	int32 StepCount = 0;

	/** Builds the low-poly survivor and starts its animation timer (skipped when a skeletal mesh is assigned). */
	void BuildBodyVisuals();
	void UpdateBodyAnimation();
	FTimerHandle BodyAnimTimerHandle;
	float WalkPhase = 0.f;
	bool bBodyVisualsBuilt = false;

	/** Creates runtime input actions / mapping context for anything not assigned. Idempotent. */
	void EnsureDefaultInput();

	void SetSprinting(bool bNewSprinting);
	void ApplyMovementSpeed();

	/** Enters/leaves swimming from the water depth, keeps the body floating (or sinking when exhausted). */
	void UpdateSwimming(float DeltaSeconds);
	float GetSeaLevelZ();

	TWeakObjectPtr<AActor> CachedIsland;
	bool bSearchedIsland = false;
	bool bIsSwimmingLocal = false;
	bool bWantsToDive = false;
	int32 SelectedHotbarSlot = 0;
	bool bCameraUnderwater = false;

	/** Local only: build mode shows a preview of the building piece G would place. */
	void UpdateBuildPreview();
	void DestroyBuildPreview();
	bool bBuildMode = false;
	int32 CraftPage = 0;

	UPROPERTY(Transient)
	TObjectPtr<class ALIBuildingPiece> BuildPreview;

	UFUNCTION(Server, Reliable)
	void ServerSetSprinting(bool bNewSprinting);

	/**
	 * Server -> owning client: the server rejected a predicted sprint change. Needed because the
	 * replicated bIsSprinting does not change (and so never replicates) when the server simply
	 * keeps its old value, which would leave the client running at the wrong speed.
	 */
	UFUNCTION(Client, Reliable)
	void ClientCorrectSprinting(bool bServerSprinting);

	/** Applies a sprint state locally without sending an RPC (replication / correction paths). */
	void ApplySprintStateLocal(bool bNewSprinting);

	UFUNCTION()
	void OnRep_IsSprinting();

	UFUNCTION()
	void HandleExhaustedChanged(bool bIsExhausted);

	UFUNCTION()
	void HandleDeath(AController* Killer);

	UPROPERTY(ReplicatedUsing = OnRep_IsSprinting)
	bool bIsSprinting = false;

	/** True while the sprint input is held on the owning client. */
	bool bWantsToSprint = false;
};
