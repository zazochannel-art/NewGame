// Copyright LOST ISLAND Team. All Rights Reserved.

#include "Character/LICharacter.h"
#include "UI/LIGameSettings.h"

#include "Interaction/LIInteractionComponent.h"
#include "Mining/LIMiningComponent.h"
#include "Survival/LISurvivalComponent.h"
#include "Inventory/LIInventoryComponent.h"
#include "Crafting/LICraftingComponent.h"
#include "Core/LIPlayerController.h"
#include "Core/LIGameMode.h"
#include "World/LIIslandGenerator.h"
#include "World/LIBuildingPiece.h"
#include "Audio/LIAudio.h"
#include "World/LIRaft.h"
#include "World/LIFence.h"
#include "World/LIPhysicsProp.h"
#include "World/LIStorageChest.h"
#include "Crafting/LICraftingComponent.h"
#include "Items/LIItemRegistrySubsystem.h"
#include "Items/LIItemDefinition.h"
#include "LostIsland.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "GameFramework/PlayerState.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/CollisionProfile.h"
#include "Engine/DamageEvents.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Net/UnrealNetwork.h"
#include "UObject/ConstructorHelpers.h"
#include "Math/RandomStream.h"
#include "ProceduralMeshComponent.h"
#include "TimerManager.h"
#include "Visuals/LILowPolyMesh.h"
#include "Visuals/LIVisualAssets.h"
#include "Visuals/LIAmbientDust.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequenceBase.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/ChildActorComponent.h"
#include "Engine/Blueprint.h"

ALICharacter::ALICharacter()
{
	// Ticks only for swimming (water depth check); everything else is event/input driven.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	PrimaryActorTick.TickInterval = 0.f;

	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.f);

	// Camera drives look; the body turns toward movement direction.
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->bOrientRotationToMovement = true;
	Movement->RotationRate = FRotator(0.f, 540.f, 0.f);
	Movement->JumpZVelocity = 480.f;
	Movement->AirControl = 0.3f;
	Movement->MaxWalkSpeed = WalkSpeed;
	Movement->MinAnalogWalkSpeed = 20.f;
	Movement->BrakingDecelerationWalking = 2000.f;
	Movement->BrakingDecelerationFalling = 1500.f;

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(RootComponent);
	CameraBoom->TargetArmLength = DefaultArmLength;
	CameraBoom->SocketOffset = FVector(0.f, 0.f, 40.f);
	CameraBoom->bUsePawnControlRotation = true;
	CameraBoom->bEnableCameraLag = true;
	CameraBoom->CameraLagSpeed = 10.f;
	// Smooth follow: a little rotation lag and a capped lag distance, so fast turns and bumps never jerk the view.
	CameraBoom->bEnableCameraRotationLag = true;
	CameraBoom->CameraRotationLagSpeed = 20.f;
	CameraBoom->CameraLagMaxDistance = 120.f;
	CameraBoom->ProbeSize = 16.f;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	FollowCamera->bUsePawnControlRotation = false;

	NamePlate = CreateDefaultSubobject<UTextRenderComponent>(TEXT("NamePlate"));
	NamePlate->SetupAttachment(RootComponent);
	NamePlate->SetRelativeLocation(FVector(0.f, 0.f, 118.f));
	NamePlate->SetHorizontalAlignment(EHTA_Center);
	NamePlate->SetVerticalAlignment(EVRTA_TextBottom);
	NamePlate->SetWorldSize(26.f);
	NamePlate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	NamePlate->SetCastShadow(false);
	NamePlate->SetVisibility(false);

	InteractionComponent = CreateDefaultSubobject<ULIInteractionComponent>(TEXT("Interaction"));
	SurvivalComponent = CreateDefaultSubobject<ULISurvivalComponent>(TEXT("Survival"));
	InventoryComponent = CreateDefaultSubobject<ULIInventoryComponent>(TEXT("Inventory"));
	MiningComponent = CreateDefaultSubobject<ULIMiningComponent>(TEXT("Mining"));
	// Dust and pollen floating around the local player's camera (visual only).
	CreateDefaultSubobject<ULIAmbientDust>(TEXT("AmbientDust"));
	CraftingComponent = CreateDefaultSubobject<ULICraftingComponent>(TEXT("Crafting"));

	// Standard UE mannequin alignment for when a skeletal mesh is assigned.
	GetMesh()->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -96.f), FRotator(0.f, -90.f, 0.f));

	PlaceholderBody = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PlaceholderBody"));
	PlaceholderBody->SetupAttachment(GetCapsuleComponent());
	PlaceholderBody->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	PlaceholderBody->SetGenerateOverlapEvents(false);
	PlaceholderBody->SetCanEverAffectNavigation(false);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (CylinderMesh.Succeeded())
	{
		// Engine cylinder is 100x100x100 cm with a centred pivot -> scale to the capsule.
		PlaceholderBody->SetStaticMesh(CylinderMesh.Object);
		PlaceholderBody->SetRelativeScale3D(FVector(0.8f, 0.8f, 1.9f));
	}

	// Low-poly survivor (see BuildBodyVisuals). Pivots: hips at Z -38, shoulders at Z +30 (capsule centre = 0).
	BodyRoot = CreateDefaultSubobject<USceneComponent>(TEXT("BodyRoot"));
	BodyRoot->SetupAttachment(GetCapsuleComponent());

	auto MakePart = [this](const TCHAR* Name, const FVector& Pivot) -> UProceduralMeshComponent*
	{
		UProceduralMeshComponent* Part = CreateDefaultSubobject<UProceduralMeshComponent>(Name);
		Part->SetupAttachment(BodyRoot);
		Part->SetRelativeLocation(Pivot);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetGenerateOverlapEvents(false);
		Part->SetCanEverAffectNavigation(false);
		return Part;
	};
	BodyVisual     = MakePart(TEXT("BodyVisual"),     FVector::ZeroVector);
	LeftArmVisual  = MakePart(TEXT("LeftArmVisual"),  FVector(0.f, -29.f, 30.f));
	RightArmVisual = MakePart(TEXT("RightArmVisual"), FVector(0.f,  29.f, 30.f));
	LeftLegVisual  = MakePart(TEXT("LeftLegVisual"),  FVector(0.f, -11.f, -38.f));
	RightLegVisual = MakePart(TEXT("RightLegVisual"), FVector(0.f,  11.f, -38.f));
}

void ALICharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ALICharacter, bIsSprinting);
	DOREPLIFETIME(ALICharacter, SeatedVehicle);
}

void ALICharacter::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	SurvivalComponent->OnExhaustedChanged.AddDynamic(this, &ALICharacter::HandleExhaustedChanged);
	SurvivalComponent->OnDeath.AddDynamic(this, &ALICharacter::HandleDeath);
}

void ALICharacter::BeginPlay()
{
	Super::BeginPlay();

	// Blueprint subclasses may have changed tuning after the constructor ran.
	CameraBoom->TargetArmLength = FMath::Clamp(DefaultArmLength, MinArmLength, MaxArmLength);
	ApplyMovementSpeed();

	// Real animated survivor (Third Person pack's mannequin) when the project has it and no Blueprint set one.
	if (GetMesh() && !GetMesh()->GetSkeletalMeshAsset())
	{
		const ULIVisualAssets& Assets = ULIVisualAssets::Get();
		USkeletalMesh* RealBody = ULIVisualAssets::LoadOptional<USkeletalMesh>(Assets.CharacterMesh);
		UClass* AnimClass = ULIVisualAssets::LoadOptional<UClass>(Assets.CharacterAnimClass);
		if (RealBody && AnimClass && AnimClass->IsChildOf(UAnimInstance::StaticClass()))
		{
			GetMesh()->SetSkeletalMeshAsset(RealBody);
			GetMesh()->SetAnimInstanceClass(AnimClass);
		}
	}

	if (GetMesh() && GetMesh()->GetSkeletalMeshAsset())
	{
		PlaceholderBody->SetVisibility(false);
		PlaceholderBody->SetHiddenInGame(true);
		BodyRoot->SetVisibility(false, /*bPropagateToChildren*/ true);
		ApplyCastawayLook();
		if (!AttachSurvivorCharacter() && !AttachCartoonCharacter())
		{
			AttachRealCharacter();
		}
	}
	else
	{
		BuildBodyVisuals();
	}
}

void ALICharacter::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();

	if (APlayerController* PC = Cast<APlayerController>(Controller))
	{
		EnsureDefaultInput();

		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
		{
			if (DefaultMappingContext)
			{
				Subsystem->AddMappingContext(DefaultMappingContext, 0);
			}
		}
	}

	// Only the locally controlled player needs focus tracing.
	InteractionComponent->SetScanningEnabled(IsLocallyControlled() && IsPlayerControlled());

	// Lost control (unpossessed, menu, death...) -> stop sprinting.
	if (!Controller)
	{
		bWantsToSprint = false;
		if (HasAuthority())
		{
			SetSprinting(false);
		}
	}
}

void ALICharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	EnsureDefaultInput();

	UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (!EIC)
	{
		UE_LOG(LogLostIsland, Error,
			TEXT("%s requires the Enhanced Input component. Check DefaultInput.ini (DefaultInputComponentClass)."), *GetName());
		return;
	}

	if (JumpAction)
	{
		EIC->BindAction(JumpAction, ETriggerEvent::Started, this, &ACharacter::Jump);
		EIC->BindAction(JumpAction, ETriggerEvent::Completed, this, &ACharacter::StopJumping);
	}
	if (MoveAction)
	{
		EIC->BindAction(MoveAction, ETriggerEvent::Triggered, this, &ALICharacter::Move);
	}
	if (LookAction)
	{
		EIC->BindAction(LookAction, ETriggerEvent::Triggered, this, &ALICharacter::Look);
	}
	if (ZoomAction)
	{
		EIC->BindAction(ZoomAction, ETriggerEvent::Triggered, this, &ALICharacter::Zoom);
	}
	if (SprintAction)
	{
		EIC->BindAction(SprintAction, ETriggerEvent::Started, this, &ALICharacter::StartSprint);
		EIC->BindAction(SprintAction, ETriggerEvent::Completed, this, &ALICharacter::StopSprint);
		EIC->BindAction(SprintAction, ETriggerEvent::Canceled, this, &ALICharacter::StopSprint);
	}
	if (InteractAction)
	{
		EIC->BindAction(InteractAction, ETriggerEvent::Started, this, &ALICharacter::Interact);
	}
	if (DigAction)
	{
		EIC->BindAction(DigAction, ETriggerEvent::Started, this, &ALICharacter::DigStarted);
		EIC->BindAction(DigAction, ETriggerEvent::Completed, this, &ALICharacter::DigStopped);
		EIC->BindAction(DigAction, ETriggerEvent::Canceled, this, &ALICharacter::DigStopped);
	}
	if (SellAction)
	{
		EIC->BindAction(SellAction, ETriggerEvent::Started, this, &ALICharacter::SellAtStation);
	}
	if (InventoryAction)
	{
		EIC->BindAction(InventoryAction, ETriggerEvent::Started, this, &ALICharacter::ToggleInventory);
	}
	if (ConsumeAction)
	{
		EIC->BindAction(ConsumeAction, ETriggerEvent::Started, this, &ALICharacter::Consume);
	}
	if (PlaceAction)
	{
		EIC->BindAction(PlaceAction, ETriggerEvent::Started, this, &ALICharacter::Place);
	}
	for (UInputAction* CraftAction : CraftSlotActions)
	{
		if (CraftAction)
		{
			EIC->BindAction(CraftAction, ETriggerEvent::Started, this, &ALICharacter::CraftSlot);
		}
	}
	if (QuickSaveAction)
	{
		EIC->BindAction(QuickSaveAction, ETriggerEvent::Started, this, &ALICharacter::QuickSave);
	}
	if (QuickLoadAction)
	{
		EIC->BindAction(QuickLoadAction, ETriggerEvent::Started, this, &ALICharacter::QuickLoad);
	}
	if (BuildModeAction)
	{
		EIC->BindAction(BuildModeAction, ETriggerEvent::Started, this, &ALICharacter::ToggleBuildMode);
	}
	if (CraftPageAction)
	{
		EIC->BindAction(CraftPageAction, ETriggerEvent::Started, this, &ALICharacter::NextCraftPage);
	}
	if (TakeAllAction)
	{
		EIC->BindAction(TakeAllAction, ETriggerEvent::Started, this, &ALICharacter::TakeAllFromFocused);
	}
	if (DiveAction)
	{
		EIC->BindAction(DiveAction, ETriggerEvent::Started, this, &ALICharacter::StartDive);
		EIC->BindAction(DiveAction, ETriggerEvent::Completed, this, &ALICharacter::StopDive);
	}
}

void ALICharacter::EnsureDefaultInput()
{
	auto MakeAction = [this](const TCHAR* Name, EInputActionValueType ValueType) -> UInputAction*
	{
		UInputAction* Action = NewObject<UInputAction>(this, FName(Name), RF_Transient);
		Action->ValueType = ValueType;
		return Action;
	};

	if (!MoveAction)     { MoveAction     = MakeAction(TEXT("IA_Move_Runtime"),     EInputActionValueType::Axis2D); }
	if (!LookAction)     { LookAction     = MakeAction(TEXT("IA_Look_Runtime"),     EInputActionValueType::Axis2D); }
	if (!JumpAction)     { JumpAction     = MakeAction(TEXT("IA_Jump_Runtime"),     EInputActionValueType::Boolean); }
	if (!SprintAction)   { SprintAction   = MakeAction(TEXT("IA_Sprint_Runtime"),   EInputActionValueType::Boolean); }
	if (!InteractAction) { InteractAction = MakeAction(TEXT("IA_Interact_Runtime"), EInputActionValueType::Boolean); }
	if (!ZoomAction)     { ZoomAction     = MakeAction(TEXT("IA_Zoom_Runtime"),     EInputActionValueType::Axis1D); }
	if (!InventoryAction) { InventoryAction = MakeAction(TEXT("IA_Inventory_Runtime"), EInputActionValueType::Boolean); }
	if (!ConsumeAction)   { ConsumeAction   = MakeAction(TEXT("IA_Consume_Runtime"),   EInputActionValueType::Boolean); }
	if (!PlaceAction)     { PlaceAction     = MakeAction(TEXT("IA_Place_Runtime"),     EInputActionValueType::Boolean); }
	if (!DigAction)       { DigAction       = MakeAction(TEXT("IA_Dig_Runtime"),       EInputActionValueType::Boolean); }
	if (!SellAction)      { SellAction      = MakeAction(TEXT("IA_Sell_Runtime"),      EInputActionValueType::Boolean); }

	const bool bGenerateCraftActions = CraftSlotActions.Num() == 0;
	if (bGenerateCraftActions)
	{
		for (int32 Index = 0; Index < 10; ++Index) // keys 1-9, then 0
		{
			const FString Name = FString::Printf(TEXT("IA_Craft%d_Runtime"), Index + 1);
			CraftSlotActions.Add(MakeAction(*Name, EInputActionValueType::Boolean));
		}
	}
	if (!QuickSaveAction) { QuickSaveAction = MakeAction(TEXT("IA_QuickSave_Runtime"), EInputActionValueType::Boolean); }
	if (!QuickLoadAction) { QuickLoadAction = MakeAction(TEXT("IA_QuickLoad_Runtime"), EInputActionValueType::Boolean); }
	if (!BuildModeAction) { BuildModeAction = MakeAction(TEXT("IA_BuildMode_Runtime"), EInputActionValueType::Boolean); }
	if (!CraftPageAction) { CraftPageAction = MakeAction(TEXT("IA_CraftPage_Runtime"), EInputActionValueType::Boolean); }
	if (!TakeAllAction)   { TakeAllAction   = MakeAction(TEXT("IA_TakeAll_Runtime"),   EInputActionValueType::Boolean); }
	if (!DiveAction)      { DiveAction      = MakeAction(TEXT("IA_Dive_Runtime"),      EInputActionValueType::Boolean); }

	if (DefaultMappingContext)
	{
		return; // Designer-authored mapping context takes precedence.
	}

	UInputMappingContext* IMC = NewObject<UInputMappingContext>(this, TEXT("IMC_Default_Runtime"), RF_Transient);

	auto Swizzle = [IMC]()
	{
		return NewObject<UInputModifierSwizzleAxis>(IMC); // Default order YXZ: maps a 1D key onto the Y axis.
	};
	auto Negate = [IMC](bool bX, bool bY, bool bZ)
	{
		UInputModifierNegate* Mod = NewObject<UInputModifierNegate>(IMC);
		Mod->bX = bX;
		Mod->bY = bY;
		Mod->bZ = bZ;
		return Mod;
	};
	auto DeadZone = [IMC]()
	{
		return NewObject<UInputModifierDeadZone>(IMC);
	};

	// Move: X = right, Y = forward.
	IMC->MapKey(MoveAction, EKeys::W).Modifiers.Add(Swizzle());
	{
		FEnhancedActionKeyMapping& S = IMC->MapKey(MoveAction, EKeys::S);
		S.Modifiers.Add(Swizzle());
		S.Modifiers.Add(Negate(true, true, true));
	}
	IMC->MapKey(MoveAction, EKeys::A).Modifiers.Add(Negate(true, true, true));
	IMC->MapKey(MoveAction, EKeys::D);
	IMC->MapKey(MoveAction, EKeys::Gamepad_Left2D).Modifiers.Add(DeadZone());

	// Look: invert Y so moving the mouse up looks up.
	IMC->MapKey(LookAction, EKeys::Mouse2D).Modifiers.Add(Negate(false, true, false));
	{
		FEnhancedActionKeyMapping& Stick = IMC->MapKey(LookAction, EKeys::Gamepad_Right2D);
		Stick.Modifiers.Add(DeadZone());
		Stick.Modifiers.Add(Negate(false, true, false));
	}

	IMC->MapKey(JumpAction, EKeys::SpaceBar);
	IMC->MapKey(JumpAction, EKeys::Gamepad_FaceButton_Bottom);

	IMC->MapKey(SprintAction, EKeys::LeftShift);
	IMC->MapKey(SprintAction, EKeys::Gamepad_LeftThumbstick);

	IMC->MapKey(InteractAction, EKeys::E);
	IMC->MapKey(InteractAction, EKeys::Gamepad_FaceButton_Left);

	// Mining: hold the left mouse button to dig; Y sells at the station.
	IMC->MapKey(DigAction, EKeys::LeftMouseButton);
	IMC->MapKey(SellAction, EKeys::Y);

	IMC->MapKey(ZoomAction, EKeys::MouseWheelAxis);

	IMC->MapKey(InventoryAction, EKeys::Tab);
	IMC->MapKey(InventoryAction, EKeys::Gamepad_Special_Right);

	const FKey NumberKeys[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine, EKeys::Zero };
	for (int32 Index = 0; Index < CraftSlotActions.Num() && Index < static_cast<int32>(UE_ARRAY_COUNT(NumberKeys)); ++Index)
	{
		if (CraftSlotActions[Index])
		{
			IMC->MapKey(CraftSlotActions[Index], NumberKeys[Index]);
		}
	}

	IMC->MapKey(PlaceAction, EKeys::G);
	IMC->MapKey(PlaceAction, EKeys::Gamepad_DPad_Down);

	IMC->MapKey(ConsumeAction, EKeys::F);
	IMC->MapKey(ConsumeAction, EKeys::Gamepad_DPad_Up);

	IMC->MapKey(QuickSaveAction, EKeys::F5);
	IMC->MapKey(QuickLoadAction, EKeys::F9);
	IMC->MapKey(BuildModeAction, EKeys::B);
	IMC->MapKey(CraftPageAction, EKeys::Q);
	IMC->MapKey(TakeAllAction, EKeys::R);
	IMC->MapKey(DiveAction, EKeys::C);
	IMC->MapKey(DiveAction, EKeys::Gamepad_RightShoulder);
	IMC->MapKey(TakeAllAction, EKeys::Gamepad_FaceButton_Top);
	IMC->MapKey(BuildModeAction, EKeys::Gamepad_DPad_Left);

	DefaultMappingContext = IMC;

	UE_LOG(LogLostIsland, Log, TEXT("%s: no InputMappingContext assigned, using generated default bindings."), *GetName());
}

void ALICharacter::Move(const FInputActionValue& Value)
{
	const FVector2D Input = Value.Get<FVector2D>();
	if (!Controller || Input.IsNearlyZero())
	{
		return;
	}

	const FRotator YawRotation(0.f, Controller->GetControlRotation().Yaw, 0.f);
	const FRotationMatrix YawMatrix(YawRotation);
	AddMovementInput(YawMatrix.GetUnitAxis(EAxis::X), Input.Y);
	AddMovementInput(YawMatrix.GetUnitAxis(EAxis::Y), Input.X);
}

void ALICharacter::Look(const FInputActionValue& Value)
{
	const FVector2D Input = Value.Get<FVector2D>();
	if (!Controller)
	{
		return;
	}

	const FLIGameSettings& Settings = FLIGameSettings::Get();
	AddControllerYawInput(Input.X * Settings.MouseSensitivity);
	AddControllerPitchInput(Input.Y * Settings.MouseSensitivity * (Settings.bInvertY ? -1.f : 1.f));
}

void ALICharacter::Zoom(const FInputActionValue& Value)
{
	const float Axis = Value.Get<float>();
	if (FMath::IsNearlyZero(Axis))
	{
		return;
	}

	// Scroll up (positive) zooms in.
	CameraBoom->TargetArmLength = FMath::Clamp(CameraBoom->TargetArmLength - Axis * ZoomStep, MinArmLength, MaxArmLength);
}

void ALICharacter::StartSprint()
{
	bWantsToSprint = true;
	if (CanSprint())
	{
		SetSprinting(true);
	}
}

void ALICharacter::StopSprint()
{
	bWantsToSprint = false;
	SetSprinting(false);
}

void ALICharacter::ForceStopSprinting()
{
	bWantsToSprint = false;
	SetSprinting(false);
}

void ALICharacter::Interact()
{
	if (IsDead())
	{
		return;
	}

	InteractionComponent->TryInteract();
}

void ALICharacter::DigStarted()
{
	if (!IsDead() && MiningComponent)
	{
		MiningComponent->SetDigHeld(true);
	}
}

void ALICharacter::DigStopped()
{
	if (MiningComponent)
	{
		MiningComponent->SetDigHeld(false);
	}
}

void ALICharacter::SellAtStation()
{
	if (!IsDead() && MiningComponent)
	{
		MiningComponent->SellAtStation();
	}
}

void ALICharacter::ToggleInventory()
{
	if (ALIPlayerController* PC = Cast<ALIPlayerController>(Controller))
	{
		PC->ToggleInventoryUI();
	}
}

void ALICharacter::Consume()
{
	if (IsDead())
	{
		return;
	}
	// The selected hotbar slot wins when it holds something edible or usable; otherwise the best choice.
	const ULIItemDefinition* Selected = GetSelectedHotbarItem();
	if (Selected && Selected->IsConsumable())
	{
		InventoryComponent->RequestConsumeSlot(SelectedHotbarSlot);
	}
	else
	{
		InventoryComponent->RequestConsumeBest();
	}
}

void ALICharacter::Place()
{
	if (IsDead())
	{
		return;
	}
	const ULIItemDefinition* Selected = GetSelectedHotbarItem();
	if (Selected && Selected->PlaceableActorClass)
	{
		CraftingComponent->RequestPlaceItem(Selected->ItemId);
	}
	else
	{
		CraftingComponent->RequestPlace();
	}
}

void ALICharacter::CraftSlot(const FInputActionInstance& Instance)
{
	// Number keys: craft while the inventory is open, otherwise select a hotbar slot.
	const ALIPlayerController* PC = Cast<ALIPlayerController>(Controller);
	if (!PC || IsDead())
	{
		return;
	}
	const UInputAction* Source = Instance.GetSourceAction();
	for (int32 Index = 0; Index < CraftSlotActions.Num(); ++Index)
	{
		if (CraftSlotActions[Index].Get() == Source)
		{
			if (!PC->IsInventoryOpen())
			{
				if (Index < HotbarSize)
				{
					SelectHotbarSlot(Index);
				}
				return;
			}
			CraftingComponent->RequestCraftByIndex(CraftPage * CraftKeysPerPage + Index);
			return;
		}
	}
}

void ALICharacter::QuickSave()
{
	if (ALIPlayerController* PC = Cast<ALIPlayerController>(Controller))
	{
		PC->LISave();
	}
}

void ALICharacter::QuickLoad()
{
	if (ALIPlayerController* PC = Cast<ALIPlayerController>(Controller))
	{
		PC->LILoad();
	}
}

bool ALICharacter::CanSprint_Implementation() const
{
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	return Movement && !Movement->IsCrouching() && !bIsSwimmingLocal && SurvivalComponent && SurvivalComponent->CanSprint();
}

bool ALICharacter::IsDead() const
{
	return SurvivalComponent && SurvivalComponent->IsDead();
}

float ALICharacter::TakeDamage(float DamageAmount, FDamageEvent const& DamageEvent, AController* EventInstigator, AActor* DamageCauser)
{
	const float Incoming = Super::TakeDamage(DamageAmount, DamageEvent, EventInstigator, DamageCauser);
	return SurvivalComponent ? SurvivalComponent->ApplyDamage(Incoming, EventInstigator) : 0.f;
}

void ALICharacter::HandleExhaustedChanged(bool bIsExhausted)
{
	if (bIsExhausted)
	{
		ForceStopSprinting();
	}
}

void ALICharacter::BuildBodyVisuals()
{
	const FLinearColor Skin(0.88f, 0.66f, 0.50f);
	const FLinearColor Hair(0.18f, 0.11f, 0.06f);
	const FLinearColor Shoes(0.20f, 0.15f, 0.11f);
	const FLinearColor Pack(0.34f, 0.37f, 0.20f);
	const FLinearColor Bedroll(0.62f, 0.52f, 0.36f);
	const FLinearColor Black(0.03f, 0.03f, 0.03f);
	FRandomStream Random(1847); // same survivor everywhere; only the facet jitter uses it

	// Torso, head, backpack (forward = +X).
	FLILowPolyMesh Body;
	Body.AddBox(FTransform(FVector(0.f, 0.f, -33.f)), FVector(12.f, 19.f, 8.f), TrousersColor);           // pelvis
	Body.AddFrustum(FTransform(FVector(0.f, 0.f, -28.f)), 7, 20.f, 24.f, 62.f, ShirtColor);               // torso
	Body.AddFrustum(FTransform(FVector(0.f, 0.f, 33.f)), 6, 7.f, 6.5f, 11.f, Skin);                       // neck
	Body.AddBlob(FTransform(FVector(0.f, 0.f, 56.f)), FVector(14.f, 13.f, 16.f), 0.05f, Random, Skin, &Hair, 0.25f); // head + hair
	Body.AddBlob(FTransform(FVector(-4.f, 0.f, 57.f)), FVector(13.f, 13.5f, 13.f), 0.06f, Random, Hair, nullptr, 0.7f, 0); // back of the head
	Body.AddBox(FTransform(FVector(14.f, 0.f, 54.f)), FVector(3.f, 2.f, 3.f), Skin);                       // nose
	Body.AddBox(FTransform(FVector(12.5f, -5.f, 59.f)), FVector(1.f, 1.6f, 1.6f), Black);                  // eyes
	Body.AddBox(FTransform(FVector(12.5f, 5.f, 59.f)), FVector(1.f, 1.6f, 1.6f), Black);
	Body.AddBox(FTransform(FVector(-27.f, 0.f, 8.f)), FVector(7.f, 15.f, 20.f), Pack);                    // backpack
	Body.AddBox(FTransform(FVector(-25.f, 0.f, 32.f)), FVector(6.5f, 17.f, 5.5f), Bedroll);               // bedroll on top
	Body.AddBox(FTransform(FVector(6.f, -15.f, 8.f)), FVector(19.f, 2.f, 26.f), Pack);                    // straps over the chest
	Body.AddBox(FTransform(FVector(6.f, 15.f, 8.f)), FVector(19.f, 2.f, 26.f), Pack);

	// Limbs hang down from their pivot (local Z 0).
	FLILowPolyMesh Arm;
	Arm.AddBox(FTransform(FVector(0.f, 0.f, -14.f)), FVector(6.5f, 6.5f, 14.f), ShirtColor);              // sleeve
	Arm.AddBox(FTransform(FVector(0.f, 0.f, -39.f)), FVector(5.f, 5.f, 11.f), Skin);                      // forearm
	Arm.AddBlob(FTransform(FVector(1.f, 0.f, -53.f)), FVector(5.5f, 5.f, 6.5f), 0.05f, Random, Skin, nullptr, 0.7f, 0); // hand

	FLILowPolyMesh Leg;
	Leg.AddBox(FTransform(FVector(0.f, 0.f, -25.f)), FVector(8.f, 8.f, 25.f), TrousersColor);             // trousers
	Leg.AddBox(FTransform(FVector(4.f, 0.f, -54.f)), FVector(11.f, 8.f, 4.f), Shoes);                     // shoe: foot bottom at Z -96

	bBodyVisualsBuilt = Body.ApplyTo(BodyVisual)
		&& Arm.ApplyTo(LeftArmVisual) && Arm.ApplyTo(RightArmVisual)
		&& Leg.ApplyTo(LeftLegVisual) && Leg.ApplyTo(RightLegVisual);
	if (!bBodyVisualsBuilt)
	{
		return; // keep the cylinder
	}

	PlaceholderBody->SetHiddenInGame(true);
	GetWorldTimerManager().SetTimer(BodyAnimTimerHandle, this, &ALICharacter::UpdateBodyAnimation, 1.f / 30.f, true);
}

void ALICharacter::UpdateBodyAnimation()
{
	const float Dt = 1.f / 30.f;
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	const float Speed = GetVelocity().Size2D();
	const float Alpha = FMath::Clamp(Speed / FMath::Max(1.f, WalkSpeed), 0.f, 1.4f);

	float LegSwing = 0.f;
	float ArmSwing = 0.f;
	float ArmRaise = 0.f;   // arms lifted sideways (roll)
	float ArmForward = 0.f; // both arms forward (pitch)
	float Bob = 0.f;

	if (IsSwimming())
	{
		// Alternating front crawl with the arms, quick flutter kick.
		WalkPhase = FMath::Fmod(WalkPhase + Dt * 5.f, 2.f * PI);
		ArmForward = 70.f;
		ArmSwing = FMath::Sin(WalkPhase) * 55.f;
		LegSwing = FMath::Sin(WalkPhase * 2.f) * 14.f;
	}
	else if (Movement && Movement->IsFalling())
	{
		ArmRaise = 55.f;
		LegSwing = 12.f;
	}
	else
	{
		// One stride (two steps) per ~1.6 m travelled; amplitude grows with speed.
		WalkPhase = FMath::Fmod(WalkPhase + Dt * Speed / 26.f, 2.f * PI);
		const float Amplitude = 34.f * FMath::Min(Alpha, 1.3f);
		LegSwing = FMath::Sin(WalkPhase) * Amplitude;
		ArmSwing = -FMath::Sin(WalkPhase) * Amplitude * 0.85f;
		Bob = FMath::Abs(FMath::Sin(WalkPhase)) * 2.5f * Alpha;
		if (Alpha < 0.05f)
		{
			WalkPhase = 0.f; // standing: limbs settle straight
		}
	}

	LeftLegVisual->SetRelativeRotation(FRotator(LegSwing, 0.f, 0.f));
	RightLegVisual->SetRelativeRotation(FRotator(-LegSwing, 0.f, 0.f));
	LeftArmVisual->SetRelativeRotation(FRotator(ArmForward + ArmSwing, 0.f, -ArmRaise));
	RightArmVisual->SetRelativeRotation(FRotator(ArmForward - ArmSwing, 0.f, ArmRaise));
	BodyRoot->SetRelativeLocation(FVector(0.f, 0.f, Bob));
}

void ALICharacter::HandleDeath(AController* Killer)
{
	if (HasAuthority())
	{
		if (ALIGameMode* GameMode = GetWorld()->GetAuthGameMode<ALIGameMode>())
		{
			GameMode->HandlePlayerDeath(this);
		}
	}

	ForceStopSprinting();
	InteractionComponent->SetScanningEnabled(false);
	GetCharacterMovement()->DisableMovement();

	// Low-poly body: stop animating and lie down on the back.
	if (bBodyVisualsBuilt)
	{
		GetWorldTimerManager().ClearTimer(BodyAnimTimerHandle);
		for (UProceduralMeshComponent* Limb : { LeftArmVisual.Get(), RightArmVisual.Get(), LeftLegVisual.Get(), RightLegVisual.Get() })
		{
			Limb->SetRelativeRotation(FRotator::ZeroRotator);
		}
		BodyRoot->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -74.f), FRotator(-84.f, 0.f, 0.f));
	}
	else if (UAnimSequenceBase* Death = LoadCharacterAnim(TEXT("Death/MM_Death_Front_01.MM_Death_Front_01")))
	{
		// Mannequin: play the fall once and hold the last frame (the anim blueprint is bypassed).
		GetMesh()->PlayAnimation(Death, /*bLooping*/ false);
	}

	if (APlayerController* PC = Cast<APlayerController>(Controller))
	{
		DisableInput(PC);
	}

	BP_OnDied();
}

void ALICharacter::SetSprinting(bool bNewSprinting)
{
	if (bIsSprinting == bNewSprinting)
	{
		return;
	}

	// Apply locally right away for responsiveness, then let the server confirm.
	bIsSprinting = bNewSprinting;
	ApplyMovementSpeed();
	SurvivalComponent->SetSprinting(bIsSprinting);
	OnSprintStateChanged.Broadcast(bIsSprinting);

	if (!HasAuthority())
	{
		ServerSetSprinting(bNewSprinting);
	}
}

void ALICharacter::ServerSetSprinting_Implementation(bool bNewSprinting)
{
	const bool bAccepted = bNewSprinting && CanSprint();
	SetSprinting(bAccepted);

	// The client already applied bNewSprinting. If the server ended up with something else, tell it
	// explicitly: bIsSprinting may not have changed on the server, so replication would stay silent.
	if (bAccepted != bNewSprinting)
	{
		ClientCorrectSprinting(bIsSprinting);
	}
}

void ALICharacter::ClientCorrectSprinting_Implementation(bool bServerSprinting)
{
	if (!bServerSprinting)
	{
		bWantsToSprint = false;
	}
	ApplySprintStateLocal(bServerSprinting);
}

void ALICharacter::OnRep_IsSprinting()
{
	ApplyMovementSpeed();
	SurvivalComponent->SetSprinting(bIsSprinting);
	OnSprintStateChanged.Broadcast(bIsSprinting);
}

void ALICharacter::ApplySprintStateLocal(bool bNewSprinting)
{
	if (bIsSprinting == bNewSprinting)
	{
		return;
	}
	bIsSprinting = bNewSprinting;
	OnRep_IsSprinting();
}

void ALICharacter::ApplyMovementSpeed()
{
	if (UCharacterMovementComponent* Movement = GetCharacterMovement())
	{
		Movement->MaxWalkSpeed = bIsSprinting ? SprintSpeed : WalkSpeed;
	}
}

// ---------------------------------------------------------------------------
// Swimming
// ---------------------------------------------------------------------------

void ALICharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateFootsteps(DeltaSeconds);
	if (GetNetMode() != NM_DedicatedServer)
	{
		UpdateNamePlate();
	}

	// Field of view from the settings menu (local camera only).
	if (IsLocallyControlled() && FollowCamera)
	{
		const float WantedFov = FLIGameSettings::Get().FieldOfView;
		if (!FMath::IsNearlyEqual(FollowCamera->FieldOfView, WantedFov, 0.01f))
		{
			FollowCamera->SetFieldOfView(WantedFov);
		}
	}

	// Server and owning client run the same depth test; simulated proxies get the movement mode replicated.
	if (HasAuthority() || IsLocallyControlled())
	{
		UpdateSwimming(DeltaSeconds);
	}
	if (IsLocallyControlled())
	{
		UpdateBuildPreview();
		UpdateUnderwaterView();
	}
}

float ALICharacter::GetSeaLevelZ()
{
	if (!bSearchedIsland || (!CachedIsland.IsValid() && GetWorld()))
	{
		bSearchedIsland = true;
		for (TActorIterator<ALIIslandGenerator> It(GetWorld()); It; ++It)
		{
			CachedIsland = *It;
			break;
		}
	}
	// The island's water plane sits at the generator's origin.
	return CachedIsland.IsValid() ? CachedIsland->GetActorLocation().Z : DefaultSeaLevelZ;
}

void ALICharacter::UpdateSwimming(float DeltaSeconds)
{
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (!Movement || IsDead() || SeatedVehicle)
	{
		return; // a seated driver never swims (the vehicle owns the movement)
	}

	const float SeaLevel = GetSeaLevelZ();
	const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FVector Location = GetActorLocation();
	const float FeetDepth = SeaLevel - (Location.Z - HalfHeight);

	const bool bWasSwimming = bIsSwimmingLocal;
	if (!bIsSwimmingLocal && FeetDepth > SwimStartDepth)
	{
		bIsSwimmingLocal = true;
	}
	else if (bIsSwimmingLocal && FeetDepth < SwimStartDepth - 30.f)
	{
		bIsSwimmingLocal = false;
	}

	if (bIsSwimmingLocal != bWasSwimming)
	{
		UE_LOG(LogLostIsland, Log, TEXT("%s: %s swimming (depth %.0f cm)."), *GetName(), bIsSwimmingLocal ? TEXT("started") : TEXT("stopped"), FeetDepth);
	}
	if (bIsSwimmingLocal != bWasSwimming)
	{
		if (bIsSwimmingLocal)
		{
			if (bIsSprinting)
			{
				ForceStopSprinting();
			}
			// Flying = free 3D movement without gravity; Z is driven below (no water volume exists).
			Movement->MaxFlySpeed = SwimSpeed;
			Movement->BrakingDecelerationFlying = 600.f;
			Movement->SetMovementMode(MOVE_Flying);
		}
		else if (Movement->MovementMode == MOVE_Flying)
		{
			Movement->SetMovementMode(MOVE_Falling); // lands and switches to walking by itself
		}
	}

	const bool bExhausted = SurvivalComponent && SurvivalComponent->IsExhausted();
	if (bIsSwimmingLocal && Movement->MovementMode == MOVE_Flying)
	{
		// Float with the head above water; an exhausted swimmer slowly sinks.
		if (bWantsToDive && !bExhausted)
		{
			Movement->Velocity.Z = -DiveSpeed; // hold C: swim down (the seabed stops you)
		}
		else
		{
		const float TargetZ = bExhausted ? SeaLevel - HalfHeight * 2.f - 100.f : SeaLevel - FloatDepth;
		const float MaxVertical = bExhausted ? 60.f : 150.f;
		Movement->Velocity.Z = FMath::Clamp((TargetZ - Location.Z) * 2.f, -MaxVertical, MaxVertical);
		}
	}

	// Breath: the head (top of the capsule, minus a little) is under the surface.
	const bool bSubmerged = (Location.Z + HalfHeight * 0.8f) < SeaLevel;
	if (SurvivalComponent && HasAuthority())
	{
		SurvivalComponent->SetWaterState(bIsSwimmingLocal, bSubmerged);
	}
}

// ---------------------------------------------------------------------------
// Build mode (local preview only; placement itself stays server-side via G)
// ---------------------------------------------------------------------------

void ALICharacter::ToggleBuildMode()
{
	bBuildMode = !bBuildMode;
	if (!bBuildMode)
	{
		DestroyBuildPreview();
	}
}

void ALICharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	DestroyBuildPreview();
	Super::EndPlay(EndPlayReason);
}

void ALICharacter::DestroyBuildPreview()
{
	if (IsValid(BuildPreview))
	{
		BuildPreview->Destroy();
		BuildPreview = nullptr;
	}
}

void ALICharacter::UpdateBuildPreview()
{
	// The piece G would place right now, if it is a building piece.
	TSubclassOf<ALIBuildingPiece> PieceClass;
	if (bBuildMode && !IsDead() && CraftingComponent)
	{
		const ULIItemRegistrySubsystem* Registry = ULIItemRegistrySubsystem::Get(this);
		const ULIItemDefinition* Def = Registry ? Registry->FindItem(CraftingComponent->FindPlaceableItem()) : nullptr;
		if (Def && Def->PlaceableActorClass && Def->PlaceableActorClass->IsChildOf(ALIBuildingPiece::StaticClass()))
		{
			PieceClass = Def->PlaceableActorClass.Get();
		}
	}
	if (!PieceClass)
	{
		DestroyBuildPreview();
		return;
	}

	if (!IsValid(BuildPreview) || BuildPreview->GetClass() != PieceClass)
	{
		DestroyBuildPreview();
		BuildPreview = ALIBuildingPiece::SpawnPreview(GetWorld(), PieceClass);
		if (!BuildPreview)
		{
			return;
		}
	}

	FTransform Transform;
	const bool bValid = ALIBuildingPiece::ComputePlacement(GetWorld(), PieceClass, GetActorLocation(),
		GetControlRotation().Vector(), this, Transform);
	BuildPreview->SetActorHiddenInGame(!bValid);
	if (bValid)
	{
		BuildPreview->SetActorTransform(Transform);
	}
}

void ALICharacter::NextCraftPage()
{
	const ALIPlayerController* PC = Cast<ALIPlayerController>(Controller);
	const ULIItemRegistrySubsystem* Registry = ULIItemRegistrySubsystem::Get(this);
	if (!PC || !PC->IsInventoryOpen() || !Registry)
	{
		return;
	}
	const int32 NumPages = FMath::Max(1, FMath::DivideAndRoundUp(Registry->GetRecipes().Num(), CraftKeysPerPage));
	CraftPage = (CraftPage + 1) % NumPages;
}

// ---------------------------------------------------------------------------
// Storage chest: R takes everything from the chest in focus
// ---------------------------------------------------------------------------

void ALICharacter::TakeAllFromFocused()
{
	if (IsDead() || !InteractionComponent)
	{
		return;
	}
	if (ALIStorageChest* Chest = Cast<ALIStorageChest>(InteractionComponent->GetFocusedActor()))
	{
		ServerTakeAllFromChest(Chest);
	}
}

void ALICharacter::ServerTakeAllFromChest_Implementation(ALIStorageChest* Chest)
{
	// Same reach rule as interaction, with some slack for latency.
	if (Chest && !IsDead() && FVector::DistSquared(Chest->GetActorLocation(), GetActorLocation()) < FMath::Square(450.f))
	{
		Chest->TakeAllInto(InventoryComponent);
	}
}

// ---------------------------------------------------------------------------
// Diving and the underwater look
// ---------------------------------------------------------------------------

void ALICharacter::StartDive()
{
	bWantsToDive = true;
	if (!HasAuthority())
	{
		ServerSetWantsToDive(true);
	}
}

void ALICharacter::StopDive()
{
	bWantsToDive = false;
	if (!HasAuthority())
	{
		ServerSetWantsToDive(false);
	}
}

void ALICharacter::ServerSetWantsToDive_Implementation(bool bNewWantsToDive)
{
	bWantsToDive = bNewWantsToDive;
}

void ALICharacter::UpdateUnderwaterView()
{
	// Local only: when the camera is below the sea, tint and soften the view like murky water.
	const bool bUnderwater = FollowCamera && FollowCamera->GetComponentLocation().Z < GetSeaLevelZ() - 5.f;
	if (bUnderwater == bCameraUnderwater || !FollowCamera)
	{
		return;
	}
	bCameraUnderwater = bUnderwater;

	FPostProcessSettings& Settings = FollowCamera->PostProcessSettings;
	Settings.bOverride_SceneColorTint = true;
	Settings.SceneColorTint = FLinearColor(0.35f, 0.72f, 0.80f);
	Settings.bOverride_ColorSaturation = true;
	Settings.ColorSaturation = FVector4(0.7f, 0.7f, 0.7f, 1.f);
	Settings.bOverride_VignetteIntensity = true;
	Settings.VignetteIntensity = 0.9f;
	Settings.bOverride_DepthOfFieldFocalDistance = true;
	Settings.DepthOfFieldFocalDistance = 250.f; // things beyond a few metres blur away
	Settings.bOverride_DepthOfFieldFstop = true;
	Settings.DepthOfFieldFstop = 0.8f;
	Settings.bOverride_BloomIntensity = true;
	Settings.BloomIntensity = 1.2f;
	FollowCamera->PostProcessBlendWeight = bUnderwater ? 1.f : 0.f;
}

// ---------------------------------------------------------------------------
// Mannequin look and one-shot actions (gather swing, hit reaction, death)
// ---------------------------------------------------------------------------

UAnimSequenceBase* ALICharacter::LoadCharacterAnim(const TCHAR* RelativePath)
{
	// Third Person pack animations (mounted under /Game/Characters/Mannequins/Anims); optional.
	return LoadObject<UAnimSequenceBase>(nullptr, *FString::Printf(TEXT("/Game/Characters/Mannequins/Anims/%s"), RelativePath),
		nullptr, LOAD_NoWarn | LOAD_Quiet);
}

void ALICharacter::ApplyCastawayLook()
{
	// The mannequin material exposes "Paint Tint": weathered shirt-and-trousers tones instead of grey plastic.
	USkeletalMeshComponent* Body = GetMesh();
	if (!Body)
	{
		return;
	}
	const FLinearColor Tints[] = { FLinearColor(0.62f, 0.46f, 0.30f), FLinearColor(0.20f, 0.24f, 0.30f) };
	for (int32 Slot = 0; Slot < Body->GetNumMaterials(); ++Slot)
	{
		if (UMaterialInterface* Base = Body->GetMaterial(Slot))
		{
			if (UMaterialInstanceDynamic* MID = Body->CreateDynamicMaterialInstance(Slot, Base))
			{
				MID->SetVectorParameterValue(TEXT("Paint Tint"), Tints[Slot % UE_ARRAY_COUNT(Tints)]);
			}
		}
	}
}

void ALICharacter::MulticastPlayAction_Implementation(ELICharacterAction Action)
{
	if (IsDead() || !GetMesh() || !GetMesh()->GetAnimInstance())
	{
		return;
	}
	const TCHAR* Path = nullptr;
	float Rate = 1.f;
	switch (Action)
	{
	case ELICharacterAction::Gather:
	{
		static const TCHAR* Swings[] = { TEXT("Unarmed/Attack/MM_Attack_01.MM_Attack_01"), TEXT("Unarmed/Attack/MM_Attack_02.MM_Attack_02"),
			TEXT("Unarmed/Attack/MM_Attack_03.MM_Attack_03") };
		Path = Swings[FMath::RandRange(0, 2)];
		Rate = 1.4f; // gathering is quicker than a full combat swing
		break;
	}
	case ELICharacterAction::HitReact:
		Path = TEXT("Rifle/HitReact/MM_HitReact_Front_Lgt_01.MM_HitReact_Front_Lgt_01");
		break;
	}
	if (UAnimSequenceBase* Anim = Path ? LoadCharacterAnim(Path) : nullptr)
	{
		GetMesh()->GetAnimInstance()->PlaySlotAnimationAsDynamicMontage(Anim, TEXT("DefaultSlot"), 0.1f, 0.2f, Rate);
	}
}

// ---------------------------------------------------------------------------
// Hotbar: inventory slots 0..HotbarSize-1, selected with the number keys
// ---------------------------------------------------------------------------

void ALICharacter::SelectHotbarSlot(int32 SlotIndex)
{
	SelectedHotbarSlot = FMath::Clamp(SlotIndex, 0, HotbarSize - 1);
}

const ULIItemDefinition* ALICharacter::GetSelectedHotbarItem() const
{
	const ULIItemRegistrySubsystem* Registry = ULIItemRegistrySubsystem::Get(this);
	const TArray<FLIInventorySlot>* Slots = InventoryComponent ? &InventoryComponent->GetSlots() : nullptr;
	if (!Registry || !Slots || !Slots->IsValidIndex(SelectedHotbarSlot) || (*Slots)[SelectedHotbarSlot].IsEmpty())
	{
		return nullptr;
	}
	return Registry->FindItem((*Slots)[SelectedHotbarSlot].ItemId);
}

// ---------------------------------------------------------------------------
// Real character (MetaHuman) worn over the animated mannequin
// ---------------------------------------------------------------------------

UClass* ALICharacter::FindRealCharacterClass()
{
	const ULIVisualAssets& Assets = ULIVisualAssets::Get();
	if (UClass* Explicit = ULIVisualAssets::LoadOptional<UClass>(Assets.CharacterBlueprint))
	{
		return Explicit;
	}
	if (Assets.MetaHumanSearchPath.IsEmpty())
	{
		return nullptr;
	}

	// First blueprint named BP_* under the MetaHumans folder (the MetaHuman Creator's assembled output).
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	// In editor builds the registry scans in the background; make sure this folder is known before asking.
	Registry.ScanPathsSynchronous({ Assets.MetaHumanSearchPath }, /*bForceRescan*/ false);
	TArray<FAssetData> Found;
	FARFilter Filter;
	Filter.PackagePaths.Add(FName(*Assets.MetaHumanSearchPath));
	Filter.bRecursivePaths = true;
	Filter.ClassPaths.Add(UBlueprint::StaticClass()->GetClassPathName());
	Registry.GetAssets(Filter, Found);
	Found.Sort([](const FAssetData& A, const FAssetData& B) { return A.AssetName.LexicalLess(B.AssetName); });
	for (const FAssetData& Asset : Found)
	{
		if (!Asset.AssetName.ToString().StartsWith(TEXT("BP_")))
		{
			continue;
		}
		const FString ClassPath = Asset.GetObjectPathString() + TEXT("_C");
		if (UClass* Class = LoadClass<AActor>(nullptr, *ClassPath, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			UE_LOG(LogLostIsland, Log, TEXT("Real character: using %s."), *ClassPath);
			return Class;
		}
	}
	return nullptr;
}

void ALICharacter::AttachRealCharacter()
{
	UClass* RealClass = FindRealCharacterClass();
	USkeletalMeshComponent* Mannequin = GetMesh();
	if (!RealClass || !Mannequin)
	{
		return;
	}

	RealCharacter = NewObject<UChildActorComponent>(this, TEXT("RealCharacter"));
	RealCharacter->SetupAttachment(Mannequin);
	RealCharacter->SetChildActorClass(RealClass);
	RealCharacter->RegisterComponent();

	AActor* Body = RealCharacter->GetChildActor();
	if (!Body)
	{
		RealCharacter->DestroyComponent();
		RealCharacter = nullptr;
		return;
	}
	Body->SetActorEnableCollision(false);

	// Every skeletal mesh of the MetaHuman (body, face, clothes...) follows the mannequin's animated bones.
	int32 Driven = 0;
	TArray<USkeletalMeshComponent*> Meshes;
	Body->GetComponents<USkeletalMeshComponent>(Meshes);
	for (USkeletalMeshComponent* Part : Meshes)
	{
		Part->SetLeaderPoseComponent(Mannequin);
		++Driven;
	}
	if (Driven == 0)
	{
		RealCharacter->DestroyComponent();
		RealCharacter = nullptr;
		return;
	}

	// Keep the mannequin animating (it drives the bones) but do not draw it.
	Mannequin->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Mannequin->SetRenderInMainPass(false);
	Mannequin->SetRenderInDepthPass(false);
	Mannequin->SetCastShadow(false);
	UE_LOG(LogLostIsland, Log, TEXT("Real character: %d skeletal meshes follow the mannequin."), Driven);
}

bool ALICharacter::AttachSurvivorCharacter()
{
	USkeletalMeshComponent* Mannequin = GetMesh();
	USkeletalMesh* Survivor = ULIVisualAssets::LoadOptional<USkeletalMesh>(FSoftObjectPath(TEXT("/Game/Art/Character/SKM_Survivor.SKM_Survivor")));
	if (!Mannequin || !Mannequin->GetSkeletalMeshAsset() || !Survivor)
	{
		return false;
	}
	SurvivorBody = NewObject<USkeletalMeshComponent>(this, TEXT("SurvivorBody"));
	SurvivorBody->SetupAttachment(Mannequin);
	SurvivorBody->SetSkeletalMeshAsset(Survivor);
	SurvivorBody->SetLeaderPoseComponent(Mannequin);
	// The one material that reads skin, cloth, leather, hair and metal from the vertex colours (the import can leave the
	// slot on the engine's grid material, so it is set here as well).
	if (UMaterialInterface* SurvivorMaterial = ULIVisualAssets::LoadOptional<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/Art/Character/M_Survivor.M_Survivor"))))
	{
		for (int32 Slot = 0; Slot < FMath::Max(1, SurvivorBody->GetNumMaterials()); ++Slot)
		{
			SurvivorBody->SetMaterial(Slot, SurvivorMaterial);
		}
	}
	SurvivorBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SurvivorBody->SetCanEverAffectNavigation(false);
	SurvivorBody->RegisterComponent();

	// Keep the mannequin animating (it drives the bones) but do not draw it.
	Mannequin->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Mannequin->SetRenderInMainPass(false);
	Mannequin->SetRenderInDepthPass(false);
	Mannequin->SetCastShadow(false);
	UE_LOG(LogLostIsland, Log, TEXT("Survivor character: skinned mesh follows the mannequin."));
	return true;
}

bool ALICharacter::AttachCartoonCharacter()
{
	USkeletalMeshComponent* Mannequin = GetMesh();
	const USkeletalMesh* MeshAsset = Mannequin ? Mannequin->GetSkeletalMeshAsset() : nullptr;
	if (!MeshAsset || !ULIVisualAssets::LoadOptional<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Art/Character/SM_Char_head.SM_Char_head"))))
	{
		return false;
	}

	// Same list as CHARACTER_BONES in Tools/Blender/import_art.py.
	static const TCHAR* Bones[] = {
		TEXT("head"), TEXT("neck_01"), TEXT("spine_03"), TEXT("pelvis"),
		TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("thigh_l"), TEXT("calf_l"), TEXT("foot_l"),
		TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), TEXT("thigh_r"), TEXT("calf_r"), TEXT("foot_r") };

	// Each piece was modelled in the skeletal mesh's own space around the reference pose, so it hangs on its bone with
	// the inverse of that bone's reference transform: in the reference pose it sits exactly where it was modelled.
	const FReferenceSkeleton& RefSkeleton = MeshAsset->GetRefSkeleton();
	const TArray<FTransform>& RefPose = RefSkeleton.GetRefBonePose();
	auto ComponentSpaceRef = [&RefSkeleton, &RefPose](int32 BoneIndex)
	{
		FTransform Result = FTransform::Identity;
		for (int32 Index = BoneIndex; Index != INDEX_NONE; Index = RefSkeleton.GetParentIndex(Index))
		{
			Result = Result * RefPose[Index];
		}
		return Result;
	};

	int32 Attached = 0;
	for (const TCHAR* Bone : Bones)
	{
		const int32 BoneIndex = RefSkeleton.FindBoneIndex(FName(Bone));
		const FString Path = FString::Printf(TEXT("/Game/Art/Character/SM_Char_%s.SM_Char_%s"), Bone, Bone);
		UStaticMesh* Piece = ULIVisualAssets::LoadOptional<UStaticMesh>(FSoftObjectPath(Path));
		if (BoneIndex == INDEX_NONE || !Piece)
		{
			continue;
		}
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this);
		Part->SetupAttachment(Mannequin, FName(Bone));
		Part->SetStaticMesh(Piece);
		Part->SetRelativeTransform(ComponentSpaceRef(BoneIndex).Inverse());
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCanEverAffectNavigation(false);
		Part->RegisterComponent();
		CartoonParts.Add(Part);
		++Attached;
	}
	if (Attached == 0)
	{
		return false;
	}

	// Keep the mannequin animating (its bones carry the pieces) but do not draw it.
	Mannequin->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Mannequin->SetRenderInMainPass(false);
	Mannequin->SetRenderInDepthPass(false);
	Mannequin->SetCastShadow(false);
	UE_LOG(LogLostIsland, Log, TEXT("Cartoon character: %d pieces on the mannequin's bones."), Attached);
	return true;
}

// ---------------------------------------------------------------------------
// Vehicles
// ---------------------------------------------------------------------------

void ALICharacter::UpdateNamePlate()
{
	UWorld* World = GetWorld();
	const APlayerState* State = GetPlayerState();
	const bool bShow = World && World->GetNetMode() != NM_Standalone && !IsLocallyControlled() && State && !IsHidden() && !IsDead();
	if (NamePlate->IsVisible() != bShow)
	{
		NamePlate->SetVisibility(bShow);
	}
	if (!bShow)
	{
		return;
	}
	const FString Name = State->GetPlayerName();
	if (Name != NamePlateText)
	{
		NamePlateText = Name;
		NamePlate->SetText(FText::FromString(Name));
		// Each name gets its own bright colour, so friends tell each other apart at a glance.
		NamePlate->SetTextRenderColor(FLinearColor::MakeFromHSV8(static_cast<uint8>(GetTypeHash(Name) % 256), 150, 255).ToFColor(true));
	}
	// Turn it toward this machine's camera.
	if (const APlayerController* Viewer = World->GetFirstPlayerController(); Viewer && Viewer->PlayerCameraManager)
	{
		const FVector ToCamera = Viewer->PlayerCameraManager->GetCameraLocation() - NamePlate->GetComponentLocation();
		NamePlate->SetWorldRotation(FRotator(0.f, ToCamera.Rotation().Yaw, 0.f));
	}
}

void ALICharacter::SetSeatedVehicle(AActor* Vehicle)
{
	if (!HasAuthority() || SeatedVehicle == Vehicle)
	{
		return;
	}
	SeatedVehicle = Vehicle;

	UCharacterMovementComponent* Movement = GetCharacterMovement();
	if (Vehicle)
	{
		bWantsToSprint = false;
		SetSprinting(false);
		Movement->StopMovementImmediately();
		Movement->DisableMovement();
		AttachToActor(Vehicle, FAttachmentTransformRules::KeepWorldTransform);
	}
	else
	{
		DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
		SetActorRotation(FRotator(0.f, GetActorRotation().Yaw, 0.f));
		Movement->SetMovementMode(MOVE_Walking);
	}
	ApplySeatedState();
	ForceNetUpdate();
}

void ALICharacter::ApplySeatedState()
{
	const bool bSeated = SeatedVehicle != nullptr;
	SetActorHiddenInGame(bSeated);
	SetActorEnableCollision(!bSeated);
	if (RealCharacter)
	{
		if (AActor* Body = RealCharacter->GetChildActor())
		{
			Body->SetActorHiddenInGame(bSeated);
		}
	}
	InteractionComponent->SetScanningEnabled(!bSeated && IsLocallyControlled() && IsPlayerControlled());
}

void ALICharacter::UpdateFootsteps(float DeltaSeconds)
{
	const UCharacterMovementComponent* Movement = GetCharacterMovement();
	const float Speed = GetVelocity().Size2D();
	if (GetNetMode() == NM_DedicatedServer || !Movement || !Movement->IsMovingOnGround() || SeatedVehicle || IsDead() || Speed < 40.f)
	{
		StepDistance = FMath::Min(StepDistance, 40.f); // the first step comes soon after starting to walk
		return;
	}
	const float Stride = Speed > 400.f ? 150.f : 90.f;
	StepDistance += Speed * DeltaSeconds;
	if (StepDistance < Stride)
	{
		return;
	}
	StepDistance -= Stride;

	// What is underfoot: boards (built floors, the raft, crates, fences), sand or gravel (beach, roads), else grass.
	const FVector Feet = GetActorLocation() - FVector(0.f, 0.f, GetSimpleCollisionHalfHeight());
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(LIFootstep), false, this);
	FString Surface = TEXT("grass");
	if (GetWorld()->LineTraceSingleByChannel(Hit, Feet + FVector(0.f, 0.f, 30.f), Feet - FVector(0.f, 0.f, 60.f), ECC_Visibility, Params))
	{
		const AActor* Ground = Hit.GetActor();
		if (Ground && (Ground->IsA<ALIBuildingPiece>() || Ground->IsA<ALIRaft>() || Ground->IsA<ALIFence>() || Ground->IsA<ALIPhysicsProp>()))
		{
			Surface = TEXT("wood");
		}
		else if (const ALIIslandGenerator* Island = Cast<ALIIslandGenerator>(Ground))
		{
			const FVector Local = Island->GetActorTransform().InverseTransformPosition(Hit.ImpactPoint);
			const FVector2D XY(Local.X, Local.Y);
			if (Island->IsValley() ? Island->GetRoadWeight(XY) > 0.4f : Island->GetBiomeAt(XY) == ELIIslandBiome::Beach)
			{
				Surface = TEXT("sand");
			}
		}
	}
	const float Volume = FMath::GetMappedRangeValueClamped(FVector2D(100.f, 600.f), FVector2D(0.35f, 0.8f), Speed);
	LIAudio::PlayAt(this, FString::Printf(TEXT("step_%s%d"), *Surface, (StepCount++ + FMath::RandRange(0, 1)) % 3), Feet,
		Volume, FMath::FRandRange(0.92f, 1.08f), 1500.f);
}
