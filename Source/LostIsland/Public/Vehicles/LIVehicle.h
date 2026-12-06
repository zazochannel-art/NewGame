// Copyright LOST ISLAND Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "Interaction/LIInteractable.h"
#include "LIVehicle.generated.h"

class ALICharacter;
class UBoxComponent;
class UCameraComponent;
class UInputAction;
class UInputMappingContext;
class UProceduralMeshComponent;
class USpringArmComponent;
class USpotLightComponent;
class UPointLightComponent;
class UInstancedStaticMeshComponent;
class UStaticMeshComponent;
struct FInputActionValue;
struct FLILowPolyMesh;

/** One wheel: where it sits on the chassis and what it does. */
USTRUCT(BlueprintType)
struct LOSTISLAND_API FLIVehicleWheel
{
	GENERATED_BODY()

	/** Suspension top (where the spring is mounted), in chassis space. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel")
	FVector MountPoint = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel", meta = (Units = "cm"))
	float Radius = 38.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel", meta = (Units = "cm"))
	float Width = 26.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel")
	bool bSteers = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel")
	bool bDriven = true;

	/** Multiplies the tyre's grip (a trailer's small jockey wheel barely holds sideways). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel", meta = (ClampMin = "0.0"))
	float GripScale = 1.f;

	// ---- Runtime (not edited) ----
	float Compression = 0.f;   // 0 = fully extended, 1 = fully compressed
	float SpinAngle = 0.f;     // degrees, cosmetic
	bool bGrounded = false;
	FVector ContactPoint = FVector::ZeroVector;
	FVector ContactNormal = FVector::UpVector;
	float NormalForce = 0.f;
	float SurfaceGrip = 1.f;       // ground under the tyre: grip multiplier (mud, sand < 1)
	float SurfaceDrag = 0.f;       // ground under the tyre: extra rolling resistance, fraction of the load
	double SurfaceCheckTime = 0.0; // the ground is sampled a few times a second, not every frame

	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> Visual;
};

/**
 * ALIVehicle
 *
 * A drivable vehicle built entirely in code (no skeletal mesh or physics asset needed): a physics-simulated box
 * chassis held up by four raycast wheels. Each wheel applies a spring/damper force, sideways tyre grip (limited by
 * how hard the wheel presses on the ground) and engine / brake force along its own heading.
 *
 * Getting in and out: the vehicle is an ILIInteractable ("E - Drive"). The server possesses the vehicle with the
 * character's controller and seats the character (hidden, attached). E again (or death of the driver) gets out on
 * the driver's side, or wherever there is room.
 *
 * Input (generated at runtime, like the character's):
 *     W / S or RT / LT     throttle / brake, reverse when stopped
 *     A / D or left stick  steer
 *     Space / B            handbrake
 *     E / X                get out
 *     R / Y                put the vehicle back on its wheels
 *     Mouse / right stick  look around (the camera drifts back behind the vehicle)
 *     Mouse wheel          camera distance
 *
 * Networking: the server simulates; the driving client sends its input with an unreliable RPC and sees the
 * replicated movement. Good enough for single player and a listen-server host; client prediction comes later.
 *
 * Subclasses set the dimensions and tuning in their constructor and override BuildBody for the model.
 */
UCLASS(Abstract)
class LOSTISLAND_API ALIVehicle : public APawn, public ILIInteractable
{
	GENERATED_BODY()

public:
	ALIVehicle();

	// ---- ILIInteractable ----
	virtual bool CanInteract_Implementation(APawn* InstigatorPawn) const override;
	virtual void Interact_Implementation(APawn* InstigatorPawn) override;
	virtual FText GetInteractionPrompt_Implementation(APawn* InstigatorPawn) const override;

	/** The seated character, or null. */
	UFUNCTION(BlueprintPure, Category = "LostIsland|Vehicle")
	ALICharacter* GetDriver() const { return Driver; }

	/** Forward speed in km/h (negative when reversing). */
	UFUNCTION(BlueprintPure, Category = "LostIsland|Vehicle")
	float GetSpeedKmh() const;

	UFUNCTION(BlueprintPure, Category = "LostIsland|Vehicle")
	FText GetDisplayName() const { return DisplayName; }

	/** Server: put Character in the driver's seat (possesses the vehicle with the character's controller). */
	bool EnterVehicle(ALICharacter* Character);

	/** Server: the driver gets out. Returns false if there was nobody driving. */
	bool ExitVehicle();

	/** Dev check (LIVehicleTest): drive with this input as if the driver held the keys (server). */
	void DevSetInput(float InThrottle, float InSteer)
	{
		ThrottleInput = FMath::Clamp(InThrottle, -1.f, 1.f);
		SteerInput = FMath::Clamp(InSteer, -1.f, 1.f);
		bHandbrake = false;
	}

	/** Dev checks (LIGameTest): the Q and T keys as if the driver pressed them (server). */
	void DevToggleTool() { if (HasTool()) { ToggleTool(); } }
	void DevCycleTool() { if (HasToolModes()) { CycleTool(); } }

	/** Dev check: speed, steer and one entry per imported wheel mesh (physics wheel it follows, spin, steer yaw). */
	FString DevDescribeModelWheels() const;

	/** The character behind a pawn: the pawn itself, or the driver of a vehicle. */
	static ALICharacter* GetCharacterFromPawn(APawn* Pawn);

	/** Server: back on the wheels, facing the same way, a little above the ground. */
	void ResetUpright();

	/** Whether this vehicle has a working part on Q (dump bed, later the plough). */
	UFUNCTION(BlueprintPure, Category = "LostIsland|Vehicle")
	virtual bool HasTool() const { return false; }

	/** HUD hint for Q, e.g. "Raise bed". Empty without a tool. */
	virtual FText GetToolHint() const { return FText::GetEmpty(); }

	/** Whether T switches between several tools (the tractor's implements). */
	virtual bool HasToolModes() const { return false; }

	/** Name of the current tool for the HUD ("Plough"). */
	virtual FText GetToolModeName() const { return FText::GetEmpty(); }

	/** One line of status for the HUD (e.g. the field under the tractor). Empty = none. */
	virtual FText GetStatusText() const { return FText::GetEmpty(); }

	/** The Q toggle (bed raised, plough lowered...). Replicated. */
	UFUNCTION(BlueprintPure, Category = "LostIsland|Vehicle")
	bool IsToolActive() const { return bToolActive; }

	/** Save: vehicle specific state (implement, cargo, grain). */
	virtual void GetSaveState(uint8& OutMode, int32& OutAmount, bool& bOutHitched) const {}

	/** Server, after spawning from a save. */
	virtual void ApplySaveState(uint8 Mode, int32 Amount) {}

	/** The physics body (the root). */
	UBoxComponent* GetChassis() const { return Chassis; }

	// ---- Fuel ----
	/** Litres in the tank (replicated). */
	UFUNCTION(BlueprintPure, Category = "LostIsland|Vehicle|Fuel")
	float GetFuel() const { return FMath::Max(Fuel, 0.f); }

	UFUNCTION(BlueprintPure, Category = "LostIsland|Vehicle|Fuel")
	float GetFuelCapacity() const { return FuelCapacity; }

	/** Whether this vehicle has an engine that burns fuel (the trailer does not). */
	bool UsesFuel() const { return FuelCapacity > 0.f; }

	/** Server: add litres (clamped to the tank). Returns how much went in. */
	float AddFuel(float Litres);

	/** Server: set the tank from a save (negative = full). */
	void SetFuel(float Litres);

	/** Lying on its side or roof (the HUD suggests R). */
	UFUNCTION(BlueprintPure, Category = "LostIsland|Vehicle")
	bool IsTippedOver() const;

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void NotifyControllerChanged() override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Whether the brakes hold the vehicle (by default: nobody is driving). A towed trailer rolls freely. */
	virtual bool IsParked() const { return GetDriver() == nullptr; }

	/** Model of the body (chassis space, origin at the centre of the collision box). Wheels are built separately. */
	virtual void BuildBody(FLILowPolyMesh& Mesh) const;

	/** Model of one wheel, centred on the origin, axle along Y. */
	virtual void BuildWheel(FLILowPolyMesh& Mesh, const FLIVehicleWheel& Wheel) const;

	// ---- Components ----
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UBoxComponent> Chassis;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UProceduralMeshComponent> BodyMesh;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UCameraComponent> Camera;

	/** Headlight beam, on at night. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<USpotLightComponent> Headlight;

	/** Red glow at the back: dim at night, bright while braking. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UPointLightComponent> TailLight;

	/** Dust kicked up by the tyres (world-space instances, cosmetic, every machine). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> DustPuffs;

	/** Exhaust smoke while the engine runs (world-space instances, cosmetic). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> ExhaustSmoke;

	/** Tyre marks left in the dirt (world-space instances, cosmetic, fade after a while). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UInstancedStaticMeshComponent> TyreTracks;

	// ---- Setup ----
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle")
	FText DisplayName;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle", meta = (ClampMin = "100.0", Units = "kg"))
	float Mass = 1600.f;

	/** Centre of mass offset from the box centre. Low = hard to roll over. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle")
	FVector CenterOfMassOffset = FVector(0.f, 0.f, -45.f);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle")
	TArray<FLIVehicleWheel> Wheels;

	/** Half size of the collision box (the chassis). Subclasses set it in their constructor with SetChassisExtent. */
	UPROPERTY(VisibleDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle")
	FVector BoxExtent = FVector(240.f, 95.f, 45.f);

	void SetChassisExtent(const FVector& InExtent);

	/** Server: Q was pressed. Toggles bToolActive by default; subclasses may refuse (e.g. while moving fast). */
	virtual void ToggleTool();

	/** Server: T was pressed. */
	virtual void CycleTool() {}

	UPROPERTY(Replicated)
	bool bToolActive = false;

	/** Where the character gets out, in chassis space (driver's side first, then the other side). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle")
	FVector ExitOffset = FVector(0.f, -220.f, 0.f);

	/** Where the (hidden) driver sits, in chassis space. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle")
	FVector SeatOffset = FVector(20.f, -40.f, 40.f);

	// ---- Suspension ----
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Suspension", meta = (Units = "cm"))
	float SuspensionLength = 40.f;

	/** Fraction of the travel used when standing still (sets the spring stiffness from the weight). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Suspension", meta = (ClampMin = "0.1", ClampMax = "0.9"))
	float RestCompression = 0.45f;

	/** Fraction of critical damping. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Suspension", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float DampingRatio = 0.55f;

	// ---- Fuel ----
	/** Tank size in litres. 0 = no engine (trailers). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Fuel", meta = (ClampMin = "0.0"))
	float FuelCapacity = 60.f;

	/** Litres per second with the engine idling while someone sits at the wheel. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Fuel", meta = (ClampMin = "0.0"))
	float FuelBurnIdle = 0.01f;

	/** Extra litres per second at full throttle. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Fuel", meta = (ClampMin = "0.0"))
	float FuelBurnFull = 0.1f;

	/** With an empty tank the engine limps on the last drops: this fraction of the power, up to EmptyMaxKmh. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Fuel", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float EmptyPowerFraction = 0.25f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Fuel", meta = (Units = "km/h"))
	float EmptyMaxKmh = 12.f;

	// ---- Drive ----
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Drive", meta = (Units = "km/h"))
	float MaxSpeedKmh = 95.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Drive", meta = (Units = "km/h"))
	float MaxReverseKmh = 22.f;

	/** Acceleration from standstill at full throttle (m/s^2). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Drive", meta = (ClampMin = "0.1"))
	float Acceleration = 4.5f;

	/** Braking deceleration (m/s^2). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Drive", meta = (ClampMin = "0.1"))
	float BrakeDeceleration = 9.f;

	/** Engine braking / rolling resistance with no throttle (m/s^2). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Drive", meta = (ClampMin = "0.0"))
	float CoastDeceleration = 1.2f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Drive", meta = (ClampMin = "1.0", ClampMax = "60.0"))
	float MaxSteerAngle = 34.f;

	/** Steering lock at top speed, as a fraction of MaxSteerAngle (keeps fast driving stable). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Drive", meta = (ClampMin = "0.05", ClampMax = "1.0"))
	float HighSpeedSteerFactor = 0.35f;

	/** Tyre friction coefficient (sideways grip = this x the load on the wheel). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Drive", meta = (ClampMin = "0.1"))
	float TyreGrip = 1.1f;

	/** Rear grip multiplier while the handbrake is held (lets the back slide). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Drive", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float HandbrakeRearGrip = 0.35f;

	/** Anti-roll bar per axle, as a fraction of the spring rate: keeps the body flat in corners. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Suspension", meta = (ClampMin = "0.0", ClampMax = "2.0"))
	float AntiRoll = 0.7f;

	/** Drag area (Cd x frontal area, m^2): air resistance that grows with the square of the speed. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Drive", meta = (ClampMin = "0.0"))
	float DragArea = 0.9f;

	/** While airborne, how strongly the vehicle levels itself (a little help to land on the wheels). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Drive", meta = (ClampMin = "0.0"))
	float AirControl = 0.6f;

	// ---- Lights and effects ----
	/** Headlight position in chassis space. Zero = front centre of the box. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Effects")
	FVector HeadlightOffset = FVector::ZeroVector;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Effects")
	FLinearColor DustColor = FLinearColor(0.62f, 0.52f, 0.38f);

	/** Puffs per second per driven wheel at full dust (speed and surface scale it). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Effects", meta = (ClampMin = "0.0"))
	float DustRate = 14.f;

	/** Exhaust pipe outlet in chassis space. Zero = no smoke (e.g. trailers). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Effects")
	FVector ExhaustOffset = FVector::ZeroVector;

	/** Direction the exhaust blows, in chassis space (up for a stack, back for a tailpipe). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Effects")
	FVector ExhaustDirection = FVector::UpVector;

	/** Diesel soot: bigger, darker puffs (tractor, dump truck). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Effects", meta = (ClampMin = "0.1"))
	float ExhaustSize = 1.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Effects")
	FLinearColor TyreTrackColor = FLinearColor(0.24f, 0.19f, 0.13f);

	/** Seconds a tyre mark stays before it fades out. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Effects", meta = (ClampMin = "1.0"))
	float TyreTrackLifetime = 45.f;

	// ---- Imported model (optional) ----
	/**
	 * Static mesh drawn instead of the code-built body (e.g. /Game/Vehicles/Pickup/...). When it loads it is fitted
	 * to the chassis: turned by ModelYaw, scaled to ModelLength, centred on ModelOffset and stood on the wheels'
	 * ground line. Missing = the code-built model, as before.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Model")
	FSoftObjectPath ModelMesh;

	/** Turns the model so its front faces +X. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Model")
	float ModelYaw = 0.f;

	/** Bumper to bumper length the model is scaled to. 0 = the chassis length. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Model", meta = (Units = "cm"))
	float ModelLength = 0.f;

	/** Shift of the fitted model in chassis space (Z: above the ground line). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Model")
	FVector ModelOffset = FVector::ZeroVector;

	/** The model has its own wheels: hide the code-built ones (the physics wheels stay). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Model")
	bool bModelHasWheels = true;

	/**
	 * The model's wheels as separate meshes, in the same coordinates as ModelMesh (Tools/VehicleModels/split_wheels.py).
	 * Each one spins, steers and follows the suspension of the nearest physics wheel, around its own axle.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Model")
	TArray<FSoftObjectPath> ModelWheelMeshes;

	/** Used (without moving wheels) when ModelMesh is missing, e.g. the parts were not imported yet. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Model")
	FSoftObjectPath ModelMeshFallback;

	/** Point ModelMesh and ModelWheelMeshes at the split parts in /Game/Vehicles/<Name>/Parts (keeps the merged ModelMesh as fallback). */
	void UseModelParts(const FString& Name, int32 NumWheels);

	/** The imported wheels, once they loaded (same order as ModelWheels). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> ModelWheelComponents;

	/** The imported model, once it loaded. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category = "Components")
	TObjectPtr<UStaticMeshComponent> ModelComponent;

	/** Whether the imported model replaced the code-built body. */
	bool HasImportedModel() const { return ModelComponent != nullptr; }

	/** Height of the ground under the wheels at rest, in chassis space. */
	float GetRestGroundZ() const;

	// ---- Camera ----
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Camera", meta = (Units = "cm"))
	float CameraDistance = 900.f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LostIsland|Vehicle|Camera", meta = (Units = "cm"))
	float CameraHeight = 220.f;

private:
	// ---- Input ----
	void EnsureDefaultInput();
	void OnThrottle(const FInputActionValue& Value);
	void OnBrake(const FInputActionValue& Value);
	void OnSteer(const FInputActionValue& Value);
	void OnHandbrake(const FInputActionValue& Value);
	void OnLook(const FInputActionValue& Value);
	void OnZoom(const FInputActionValue& Value);
	void OnExitPressed();
	void OnResetPressed();
	void OnToolPressed();
	void OnCycleToolPressed();

	UFUNCTION(Server, Reliable)
	void ServerCycleTool();

	UFUNCTION(Server, Reliable)
	void ServerToggleTool();
	void SendInputIfChanged();

	UFUNCTION(Server, Unreliable)
	void ServerSetInput(float InThrottle, float InSteer, bool bInHandbrake);

	UFUNCTION(Server, Reliable)
	void ServerExit();

	UFUNCTION(Server, Reliable)
	void ServerReset();

	UPROPERTY(Transient) TObjectPtr<UInputMappingContext> MappingContext;
	UPROPERTY(Transient) TObjectPtr<UInputAction> ThrottleAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> BrakeAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> SteerAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> HandbrakeAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> LookAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> ZoomAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> ExitAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> ResetAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> ToolAction;
	UPROPERTY(Transient) TObjectPtr<UInputAction> CycleToolAction;

	/** Local controller the mapping context was added to (removed again when control is lost). */
	TWeakObjectPtr<class APlayerController> InputOwner;

	// Raw local input (keys and triggers combine).
	float LocalThrottle = 0.f;
	float LocalBrake = 0.f;
	float LocalSteer = 0.f;
	bool bLocalHandbrake = false;
	float SentThrottle = 0.f;
	float SentSteer = 0.f;
	bool bSentHandbrake = false;

	// Input the simulation uses. Set by the driving client locally, sent to the server, and replicated to the
	// other machines (which run the same suspension so the replicated physics only needs small corrections).
	// Throttle: -1 (brake / reverse) .. 1.
	/** Litres in the tank; -1 until BeginPlay fills it. */
	UPROPERTY(Replicated)
	float Fuel = -1.f;

	/** Server: burn fuel while driven, warn the driver when it runs low / out. */
	void UpdateFuel(float DeltaSeconds);
	uint8 FuelWarningLevel = 0; // 0 ok, 1 low warned, 2 empty warned

	UPROPERTY(Replicated) float ThrottleInput = 0.f;

	/** Engine sound (local, every machine): pitch follows speed, volume follows the throttle. */
	UPROPERTY(Transient) TObjectPtr<class UAudioComponent> EngineAudio;
	float EngineLoad = 0.f;
	void UpdateEngineSound(float DeltaSeconds);
	UPROPERTY(Replicated) float SteerInput = 0.f;
	UPROPERTY(Replicated) bool bHandbrake = false;
	double LastInputSendTime = 0.0;
	float SmoothedSteer = 0.f;

	// ---- Camera state (local) ----
	float LookYawOffset = 0.f;
	float LookPitchOffset = 0.f;
	double LastLookTime = 0.0;
	float CameraZoom = 1.f;

	// ---- Effects (local) ----
	struct FDustPuff
	{
		FVector Location = FVector::ZeroVector;
		FVector Velocity = FVector::ZeroVector;
		float Age = 0.f;
		float Life = 1.f;
		float Size = 1.f;
	};
	TArray<FDustPuff> Puffs;
	float DustAccumulator = 0.f;

	/** Hard hits on the body: a crash sound for everyone near, a camera jolt for the driver. */
	UFUNCTION()
	void OnChassisHit(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);
	float LastCrashTime = -10.f;

	// ---- Chaos physics and the feed (server) ----
	/** Big air, rollovers and (with chaos physics) people on foot thrown out of the way. */
	void UpdateChaosServer(float DeltaSeconds);
	float AirTime = 0.f;
	bool bWasTipped = false;
	float ChaosHitTimer = 0.f;
	TMap<TWeakObjectPtr<ALICharacter>, double> RecentlyLaunched;
	/** Camera jolt left from the last crash (cm of shake), decays in UpdateCamera. */
	float CrashShake = 0.f;
	TArray<FDustPuff> SmokePuffs;
	float SmokeAccumulator = 0.f;
	void UpdateExhaust(float DeltaSeconds);

	struct FTyreMark
	{
		FTransform Transform;
		float Age = 0.f;
	};
	TArray<FTyreMark> TyreMarks;   // ring buffer
	int32 NextTyreMark = 0;
	TArray<FVector> LastMarkPoints; // per wheel; ZeroVector = no previous point (airborne / just landed)
	float TyreTrackRefresh = 0.f;
	bool bTyreTracksDirty = false;
	void UpdateTyreTracks(float DeltaSeconds);
	float LightCheckTimer = 0.f;
	bool bLightsOn = false;
	void UpdateEffects(float DeltaSeconds);
	void UpdateLights(float DeltaSeconds);

	// ---- Simulation ----
	void SimulatePhysics(float DeltaSeconds);
	void UpdateWheelVisuals(float DeltaSeconds);
	void UpdateCamera(float DeltaSeconds);
	void BuildVisuals();
	void ApplyImportedModel();
	void UpdateModelWheels();

	/** Per imported wheel: which physics wheel drives it and where its axle sits (chassis space, at rest). */
	struct FModelWheel
	{
		int32 WheelIndex = INDEX_NONE;
		FVector RestCenter = FVector::ZeroVector;
		/** Axle centre in the turned, scaled model (before the model's own offset). */
		FVector LocalCenter = FVector::ZeroVector;
		/** Physics wheel radius / model wheel radius, so the tread rolls at ground speed. */
		float SpinScale = 1.f;
	};
	TArray<FModelWheel> ModelWheels;
	FQuat ModelTurn = FQuat::Identity;
	float ModelScale = 1.f;

	UPROPERTY(Replicated)
	TObjectPtr<ALICharacter> Driver;

};

/** Small farm pickup: quick, light, a cargo bed in the back. The first vehicle in the valley. */
UCLASS()
class LOSTISLAND_API ALIPickupTruck : public ALIVehicle
{
	GENERATED_BODY()

public:
	ALIPickupTruck();

protected:
	virtual void BuildBody(FLILowPolyMesh& Mesh) const override;
};

/** Crawler bulldozer: very heavy, slow, grips everywhere. Pushes bales, crates and drums out of the way. */
UCLASS()
class LOSTISLAND_API ALIBulldozer : public ALIVehicle
{
	GENERATED_BODY()

public:
	ALIBulldozer();
};

/** Light dune buggy: the fastest thing in the valley. */
UCLASS()
class LOSTISLAND_API ALIBuggy : public ALIVehicle
{
	GENERATED_BODY()

public:
	ALIBuggy();
};

/** Four-wheel-drive off-roader with a roof rack and a spare wheel. */
UCLASS()
class LOSTISLAND_API ALIOffroader : public ALIVehicle
{
	GENERATED_BODY()

public:
	ALIOffroader();
};
