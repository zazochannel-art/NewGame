// Copyright LOST ISLAND Team. All Rights Reserved.

#include "World/LIIslandGenerator.h"

#include "LostIsland.h"
#include "Resources/LIResourceNode.h"
#include "World/LIWaterSource.h"
#include "World/LICrashSite.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Math/RandomStream.h"
#include "Visuals/LILowPolyMesh.h"
#include "Visuals/LIVisualAssets.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/DirectionalLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Net/UnrealNetwork.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"

ALIIslandGenerator::ALIIslandGenerator()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true; // every client needs the seed to build the terrain

	TerrainMesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("TerrainMesh"));
	SetRootComponent(TerrainMesh);
	TerrainMesh->bUseAsyncCooking = false; // collision must exist before the first pawn lands on it
	TerrainMesh->bUseComplexAsSimpleCollision = true;
	TerrainMesh->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	TerrainMesh->SetMobility(EComponentMobility::Movable); // runtime-built, no baked lighting

	WaterMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WaterMesh"));
	WaterMesh->SetupAttachment(TerrainMesh);
	WaterMesh->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	WaterMesh->SetCastShadow(false);
	WaterMesh->SetMobility(EComponentMobility::Movable);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneMesh(TEXT("/Engine/BasicShapes/Plane.Plane"));
	if (PlaneMesh.Succeeded())
	{
		WaterMesh->SetStaticMesh(PlaneMesh.Object);
	}

	// The engine's debug VertexColorMaterial is unlit and renders blown-out white, so the terrain uses the lit
	// BasicShapeMaterial with one tinted instance per colour section (see BuildTerrain).
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BasicShapeMat(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	if (BasicShapeMat.Succeeded())
	{
		TerrainMaterial = BasicShapeMat.Object;
		WaterMaterial = BasicShapeMat.Object;
	}

	// --- Self-contained environment (disabled at runtime if the level already has a sun) ---
	Sun = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("Sun"));
	Sun->SetupAttachment(TerrainMesh);
	Sun->SetMobility(EComponentMobility::Movable);
	Sun->SetRelativeRotation(FRotator(-42.f, 35.f, 0.f));
	Sun->SetAtmosphereSunLight(true);

	SkyAtmosphere = CreateDefaultSubobject<USkyAtmosphereComponent>(TEXT("SkyAtmosphere"));
	SkyAtmosphere->SetupAttachment(TerrainMesh);

	SkyLight = CreateDefaultSubobject<USkyLightComponent>(TEXT("SkyLight"));
	SkyLight->SetupAttachment(TerrainMesh);
	SkyLight->SetMobility(EComponentMobility::Movable);
	SkyLight->bRealTimeCapture = true;
	SkyLight->SetIntensity(1.f); // the fill comes from the brightened sky it captures (see SkyBrightness)

	HeightFog = CreateDefaultSubobject<UExponentialHeightFogComponent>(TEXT("HeightFog"));
	HeightFog->SetupAttachment(TerrainMesh);

	PostProcess = CreateDefaultSubobject<UPostProcessComponent>(TEXT("PostProcess"));
	PostProcess->SetupAttachment(TerrainMesh);
	PostProcess->bUnbound = true;

	// Light, distance-only haze: the far side of the island and the horizon soften without greying the scene.
	HeightFog->SetFogDensity(0.006f);
	HeightFog->SetFogHeightFalloff(0.25f);
	HeightFog->SetStartDistance(4000.f);

	// --- Cosmetic layers (built with the terrain on every machine; no collision) ---
	auto MakeCosmeticMesh = [this](const TCHAR* Name, USceneComponent* Parent) -> UProceduralMeshComponent*
	{
		UProceduralMeshComponent* Component = CreateDefaultSubobject<UProceduralMeshComponent>(Name);
		Component->SetupAttachment(Parent);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetCanEverAffectNavigation(false);
		Component->SetGenerateOverlapEvents(false);
		Component->SetMobility(EComponentMobility::Movable);
		return Component;
	};
	ShallowWaterMesh = MakeCosmeticMesh(TEXT("ShallowWaterMesh"), TerrainMesh);
	ShallowWaterMesh->SetCastShadow(false);

	CloudRoot = CreateDefaultSubobject<USceneComponent>(TEXT("CloudRoot"));
	CloudRoot->SetupAttachment(TerrainMesh);
	CloudRoot->SetMobility(EComponentMobility::Movable);
	CloudMesh = MakeCosmeticMesh(TEXT("CloudMesh"), CloudRoot);
	CloudMesh->SetCastShadow(false);

	VolumetricCloud = CreateDefaultSubobject<UVolumetricCloudComponent>(TEXT("VolumetricCloud"));
	VolumetricCloud->SetupAttachment(TerrainMesh);
	VolumetricCloud->SetVisibility(false); // enabled in SetupEnvironment when the realistic style is on

	static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeShape(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereShape(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	// Order must match ELIDecoration in BuildDecorations.
	const TCHAR* DecorationNames[] = { TEXT("DecoGrass"), TEXT("DecoForestGrass"), TEXT("DecoDryGrass"),
		TEXT("DecoFlowerWhite"), TEXT("DecoFlowerYellow"), TEXT("DecoFlowerPink"), TEXT("DecoPebble"), TEXT("DecoShell") };
	for (int32 Index = 0; Index < static_cast<int32>(UE_ARRAY_COUNT(DecorationNames)); ++Index)
	{
		UHierarchicalInstancedStaticMeshComponent* Deco = CreateDefaultSubobject<UHierarchicalInstancedStaticMeshComponent>(DecorationNames[Index]);
		Deco->SetupAttachment(TerrainMesh);
		Deco->SetMobility(EComponentMobility::Movable);
		Deco->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Deco->SetCanEverAffectNavigation(false);
		Deco->SetGenerateOverlapEvents(false);
		Deco->SetCastShadow(false);
		Deco->SetStaticMesh(Index <= 2 ? ConeShape.Object : SphereShape.Object);
		DecorationComponents.Add(Deco);
	}

	// --- Default resource rules (hard difficulty: resources are spread out) ---
	FLIResourceSpawnRule Trees;
	Trees.NodeClass = ALITreeNode::StaticClass();
	Trees.AllowedBiomes = { ELIIslandBiome::Forest };
	Trees.Count = 90;
	Trees.MinSpacing = 650.f;
	Trees.MinNormalZ = 0.85f;

	FLIResourceSpawnRule Rocks;
	Rocks.NodeClass = ALIRockNode::StaticClass();
	Rocks.AllowedBiomes = { ELIIslandBiome::Hills, ELIIslandBiome::Meadow };
	Rocks.Count = 45;
	Rocks.MinSpacing = 800.f;
	Rocks.MinNormalZ = 0.f;

	FLIResourceSpawnRule Bushes;
	Bushes.NodeClass = ALIFiberBushNode::StaticClass();
	Bushes.AllowedBiomes = { ELIIslandBiome::Forest, ELIIslandBiome::Meadow, ELIIslandBiome::Beach };
	Bushes.Count = 60;
	Bushes.MinSpacing = 450.f;
	Bushes.MinNormalZ = 0.8f;

	FLIResourceSpawnRule Berries;
	Berries.NodeClass = ALIBerryBushNode::StaticClass();
	Berries.AllowedBiomes = { ELIIslandBiome::Forest, ELIIslandBiome::Meadow };
	Berries.Count = 18;
	Berries.MinSpacing = 900.f;
	Berries.MinNormalZ = 0.85f;

	// Few, far-apart springs: water is the hardest need on this island.
	FLIResourceSpawnRule Springs;
	Springs.NodeClass = ALIWaterSource::StaticClass();
	Springs.AllowedBiomes = { ELIIslandBiome::Meadow, ELIIslandBiome::Forest, ELIIslandBiome::Hills };
	Springs.Count = 5;
	Springs.MinSpacing = 6000.f;
	Springs.MinNormalZ = 0.93f;

	CrashSiteClass = ALICrashSite::StaticClass();
	CrashSiteBiomes = { ELIIslandBiome::Beach, ELIIslandBiome::Meadow };

	FLIResourceSpawnRule Crabs;
	Crabs.NodeClass = ALICrabNode::StaticClass();
	Crabs.AllowedBiomes = { ELIIslandBiome::Beach };
	Crabs.Count = 14;
	Crabs.MinSpacing = 900.f;
	Crabs.MinNormalZ = 0.85f;

	// Few boars, far apart: the island's danger and its best meat.
	FLIResourceSpawnRule Boars;
	Boars.NodeClass = ALIBoarNode::StaticClass();
	Boars.AllowedBiomes = { ELIIslandBiome::Forest, ELIIslandBiome::Meadow };
	Boars.Count = 7;
	Boars.MinSpacing = 3000.f;
	Boars.MinNormalZ = 0.85f;

	// Order matters: springs first so their wide spacing is guaranteed, then sparse food, then the rest.
	SpawnRules = { Springs, Berries, Trees, Rocks, Bushes, Crabs, Boars }; // new rules go last: saves store nodes by index
}

void ALIIslandGenerator::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ALIIslandGenerator, Seed);
	DOREPLIFETIME(ALIIslandGenerator, bValley);
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

void ALIIslandGenerator::GenerateIsland(int32 InSeed)
{
	if (!HasAuthority())
	{
		return;
	}

	const double StartTime = FPlatformTime::Seconds();

	ClearIsland();
	Seed = InSeed;
	BuildTerrain();
	BuildSpawnPoints();
	SpawnResourceNodes();
	ForceNetUpdate();

	UE_LOG(LogLostIsland, Log, TEXT("Island generated: seed %d, %d actors, crash site %s, %.0f ms."),
		Seed, SpawnedNodes.Num(), bHasCrashSite ? *GetCrashSiteTransform().GetLocation().ToCompactString() : TEXT("none"),
		(FPlatformTime::Seconds() - StartTime) * 1000.0);
}

void ALIIslandGenerator::ClearIsland()
{
	if (!HasAuthority())
	{
		return;
	}

	for (AActor* Node : SpawnedNodes)
	{
		if (IsValid(Node))
		{
			Node->Destroy();
		}
	}
	SpawnedNodes.Reset();
	SpawnPoints.Reset();
	bHasCrashSite = false;

	TerrainMesh->ClearAllMeshSections();
	bHasBuiltTerrain = false;
}

void ALIIslandGenerator::OnRep_Seed()
{
	// Clients rebuild the identical terrain locally; resource nodes arrive via replication.
	BuildTerrain();
}

// ---------------------------------------------------------------------------
// Height / biome functions (deterministic for a given Seed)
// ---------------------------------------------------------------------------

float ALIIslandGenerator::Fbm(const FVector2D& P, int32 Octaves) const
{
	float Sum = 0.f;
	float Amplitude = 1.f;
	float Norm = 0.f;
	FVector2D Q = P;
	for (int32 Octave = 0; Octave < Octaves; ++Octave)
	{
		Sum += Amplitude * FMath::PerlinNoise2D(Q);
		Norm += Amplitude;
		Amplitude *= 0.5f;
		Q *= 2.03f;
	}
	return Norm > 0.f ? Sum / Norm : 0.f; // roughly -1..1
}

float ALIIslandGenerator::GetHeightAt(const FVector2D& LocalXY) const
{
	if (bValley)
	{
		return GetValleyHeightAt(LocalXY);
	}

	const FVector2D N = LocalXY / GetIslandRadius();

	// Distance from centre, distorted by noise for an irregular coastline.
	const float Warp = Fbm(N * CoastNoiseFrequency + CoastOffset, 3) * CoastNoiseStrength;
	const float D = N.Size() + Warp;

	const float LandMask = 1.f - FMath::SmoothStep(0.7f, 1.0f, D); // 1 inland, 0 at sea
	const float Inland = 1.f - FMath::SmoothStep(0.1f, 0.8f, D);   // hills grow toward the centre

	// Tuned offline (Docs/Systems/Island.md): ~40% land, ~5% beach, hills peaking ~25-50 m.
	const float Hill = FMath::Clamp(Fbm(N * HillNoiseFrequency + HillOffset, 4) * HillContrast + 0.5f, 0.f, 1.f);
	const float Detail = Fbm(N * DetailNoiseFrequency + DetailOffset, 3);

	const float LandHeight = BaseLandHeight
		+ FMath::Pow(Hill, 1.5f) * HillHeight * (0.2f + 0.8f * Inland)
		+ Detail * DetailHeight;

	return FMath::Lerp(SeabedHeight, LandHeight, LandMask);
}

// ---------------------------------------------------------------------------
// Farm valley
// ---------------------------------------------------------------------------

float ALIIslandGenerator::GetValleyFloorAt(const FVector2D& LocalXY) const
{
	const FVector2D N = LocalXY / GetIslandRadius();
	const float Rolling = Fbm(N * 1.3f + DetailOffset * 0.5f, 2); // -1..1, wavelengths of ~100 m
	return ValleyFloorHeight + Rolling * ValleyRollingHeight;
}

float ALIIslandGenerator::GetRingRoadRadiusAt(float Angle) const
{
	// A loop that wanders a little, so it does not look drawn with a compass.
	return GetIslandRadius() * RingRoadRadius * (1.f + 0.07f * FMath::Sin(3.f * Angle + HillOffset.X) + 0.04f * FMath::Sin(5.f * Angle + HillOffset.Y));
}

float ALIIslandGenerator::GetRoadWeight(const FVector2D& LocalXY) const
{
	if (!bValley)
	{
		return 0.f;
	}
	const float Angle = static_cast<float>(FMath::Atan2(LocalXY.Y, LocalXY.X));
	const float Ring = GetRingRoadRadiusAt(Angle);
	const float RingDistance = FMath::Abs(static_cast<float>(LocalXY.Size()) - Ring);

	// Main road along X through the yard, ending on the loop on both sides; a gentle S-bend.
	float MainDistance = TNumericLimits<float>::Max();
	const float MainEnd = GetRingRoadRadiusAt(LocalXY.X >= 0.f ? 0.f : PI);
	if (FMath::Abs(LocalXY.X) < MainEnd)
	{
		const float CenterY = 900.f * FMath::Sin(static_cast<float>(LocalXY.X) / 5200.f) * FMath::SmoothStep(YardHalfSize, YardHalfSize * 2.f, static_cast<float>(FMath::Abs(LocalXY.X)));
		MainDistance = FMath::Abs(LocalXY.Y - CenterY);
	}

	const float Distance = FMath::Min(RingDistance, MainDistance);
	return 1.f - FMath::SmoothStep(RoadHalfWidth, RoadHalfWidth + 260.f, Distance);
}

void ALIIslandGenerator::GetGroundTraction(const FVector2D& LocalXY, float NormalZ, float& OutGrip, float& OutDrag) const
{
	const FLinearColor W = GetTerrainBlendWeights(LocalXY, GetHeightAt(LocalXY), NormalZ);
	const FVector2D Overlay = GetTerrainOverlayWeights(LocalXY, W); // x gravel, y mud
	const float Sum = FMath::Max(W.R + W.G + W.B + W.A, 0.01f);
	// Grass and bare rock hold well, the forest floor a little less, loose sand much less (and it drags).
	float Grip = (W.R * 1.f + W.G * 1.f + W.B * 0.74f + W.A * 0.92f) / Sum;
	float Drag = (W.B * 0.1f + W.A * 0.015f) / Sum;
	// Packed roads and the yard are firm: their ruts are only a little slippery.
	const float Firm = FMath::Clamp(GetRoadWeight(LocalXY) + GetYardWeight(LocalXY), 0.f, 1.f);
	const float Mud = Overlay.Y * (1.f - Firm * 0.6f);
	Grip *= FMath::Lerp(1.f, 0.7f, Mud) * FMath::Lerp(1.f, 0.95f, Overlay.X);
	Drag += Mud * 0.08f;
	// Ploughed field soil: soft and a little loose.
	const float Field = GetFieldWeight(LocalXY);
	Grip *= FMath::Lerp(1.f, 0.9f, Field);
	Drag += Field * 0.04f;
	OutGrip = FMath::Lerp(Grip, FMath::Max(Grip, 1.05f), Firm);
	OutDrag = Drag * (1.f - Firm * 0.8f);
}

float ALIIslandGenerator::GetYardWeight(const FVector2D& LocalXY) const
{
	if (!bValley)
	{
		return 0.f;
	}
	const float Chebyshev = static_cast<float>(FMath::Max(FMath::Abs(LocalXY.X), FMath::Abs(LocalXY.Y)));
	return 1.f - FMath::SmoothStep(YardHalfSize, YardHalfSize + 900.f, Chebyshev);
}

float ALIIslandGenerator::GetValleyHeightAt(const FVector2D& LocalXY) const
{
	const FVector2D N = LocalXY / GetIslandRadius();
	const float Warp = Fbm(N * CoastNoiseFrequency + CoastOffset, 3) * CoastNoiseStrength * 0.5f;
	const float D = N.Size() + Warp;

	const float LandMask = 1.f - FMath::SmoothStep(0.9f, 1.02f, D);
	const float Rim = FMath::SmoothStep(ValleyRimStart, 0.88f, D);

	const float Hill = FMath::Clamp(Fbm(N * HillNoiseFrequency + HillOffset, 4) * HillContrast + 0.5f, 0.f, 1.f);
	const float Detail = Fbm(N * DetailNoiseFrequency + DetailOffset, 3);

	const float Floor = GetValleyFloorAt(LocalXY);
	const float Mountains = (0.35f + 0.65f * Hill) * HillHeight * 0.8f * Rim;
	float Land = Floor + Mountains + Detail * DetailHeight * (0.25f + 0.75f * Rim);

	// Roads follow the smooth floor; the yard is one flat level (the floor height at its centre).
	Land = FMath::Lerp(Land, Floor, GetRoadWeight(LocalXY) * (1.f - Rim));
	Land = FMath::Lerp(Land, GetValleyFloorAt(FVector2D::ZeroVector), GetYardWeight(LocalXY));

	// Each field is one flat level (its centre's floor height), so the soil patches lie exactly on it.
	for (const FBox2D& Rect : GetFieldRects())
	{
		const float Dx = static_cast<float>(FMath::Max3(Rect.Min.X - LocalXY.X, 0.0, LocalXY.X - Rect.Max.X));
		const float Dy = static_cast<float>(FMath::Max3(Rect.Min.Y - LocalXY.Y, 0.0, LocalXY.Y - Rect.Max.Y));
		const float W = 1.f - FMath::SmoothStep(0.f, 600.f, FMath::Max(Dx, Dy));
		if (W > 0.f)
		{
			Land = FMath::Lerp(Land, GetValleyFloorAt(Rect.GetCenter()), W);
		}
	}

	return FMath::Lerp(SeabedHeight, Land, LandMask);
}

TArray<FBox2D> ALIIslandGenerator::GetFieldRects() const
{
	TArray<FBox2D> Rects;
	if (!bValley)
	{
		return Rects;
	}
	const float Half = FieldSize * 0.5f;
	for (const FVector2D Sign : { FVector2D(1.f, 1.f), FVector2D(-1.f, 1.f), FVector2D(-1.f, -1.f), FVector2D(1.f, -1.f) })
	{
		const FVector2D Center = Sign * FieldOffset;
		Rects.Add(FBox2D(Center - FVector2D(Half, Half), Center + FVector2D(Half, Half)));
	}
	return Rects;
}

float ALIIslandGenerator::GetFieldWeight(const FVector2D& LocalXY) const
{
	if (!bValley)
	{
		return 0.f;
	}
	float Weight = 0.f;
	for (const FBox2D& Rect : GetFieldRects())
	{
		// Distance outside the rectangle (0 inside), then a soft 6 m edge.
		const float Dx = static_cast<float>(FMath::Max3(Rect.Min.X - LocalXY.X, 0.0, LocalXY.X - Rect.Max.X));
		const float Dy = static_cast<float>(FMath::Max3(Rect.Min.Y - LocalXY.Y, 0.0, LocalXY.Y - Rect.Max.Y));
		Weight = FMath::Max(Weight, 1.f - FMath::SmoothStep(0.f, 600.f, FMath::Max(Dx, Dy)));
	}
	return Weight;
}

FVector ALIIslandGenerator::GetFieldCenterWorld(const FBox2D& Rect) const
{
	const FVector2D Center = Rect.GetCenter();
	return GetActorTransform().TransformPosition(FVector(Center.X, Center.Y, GetValleyFloorAt(Center)));
}

TArray<FTransform> ALIIslandGenerator::GetVehicleSpawnTransforms(int32 Count) const
{
	TArray<FTransform> Result;
	const float YardZ = GetValleyFloorAt(FVector2D::ZeroVector);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		// Side by side in the north half of the yard, noses toward the east end of the main road.
		const FVector Local(200.f, 700.f + Index * 500.f, YardZ + 90.f);
		Result.Add(FTransform(FRotator(0.f, 0.f, 0.f), GetActorTransform().TransformPosition(Local)));
	}
	return Result;
}

FVector ALIIslandGenerator::GetNormalAt(const FVector2D& LocalXY) const
{
	const float E = CellSize * 0.5f;
	const float Dx = GetHeightAt(LocalXY + FVector2D(E, 0.f)) - GetHeightAt(LocalXY - FVector2D(E, 0.f));
	const float Dy = GetHeightAt(LocalXY + FVector2D(0.f, E)) - GetHeightAt(LocalXY - FVector2D(0.f, E));
	return FVector(-Dx, -Dy, 2.f * E).GetSafeNormal();
}

ELIIslandBiome ALIIslandGenerator::GetBiomeAt(const FVector2D& LocalXY) const
{
	const float Height = GetHeightAt(LocalXY);
	if (Height < 0.f)
	{
		return ELIIslandBiome::Ocean;
	}
	if (Height < BeachMaxHeight)
	{
		return ELIIslandBiome::Beach;
	}
	if (Height > HillsMinHeight)
	{
		return ELIIslandBiome::Hills;
	}

	const FVector2D N = LocalXY / GetIslandRadius();
	const float ForestNoise = Fbm(N * ForestNoiseFrequency + ForestOffset, 3);
	return ForestNoise > ForestThreshold ? ELIIslandBiome::Forest : ELIIslandBiome::Meadow;
}

FLinearColor ALIIslandGenerator::GetSurfaceColor(const FVector2D& LocalXY, float NormalZ) const
{
	const float Height = GetHeightAt(LocalXY);
	const ELIIslandBiome Biome = GetBiomeAt(LocalXY);

	FLinearColor Color;
	if (NormalZ < GetRockSlopeNormalZ() && Height > BeachMaxHeight)
	{
		Color = RockColor;
	}
	else
	{
		switch (Biome)
		{
		case ELIIslandBiome::Ocean:  Color = SeabedColor; break;
		case ELIIslandBiome::Beach:  Color = SandColor;   break;
		case ELIIslandBiome::Forest: Color = ForestColor; break;
		case ELIIslandBiome::Hills:
			Color = FLinearColor::LerpUsingHSV(HillsColor, RockColor,
				FMath::Clamp((Height - HillsMinHeight) / FMath::Max(1.f, HillHeight * 0.5f), 0.f, 1.f));
			break;
		case ELIIslandBiome::Meadow:
		default:                     Color = MeadowColor; break;
		}

		// Large soft patches so open ground is not one flat colour: dry, sun-bleached grass in some places,
		// lush dark grass in others; damp, darker sand along the waterline.
		const float Patch = 1.4f * FMath::PerlinNoise2D(LocalXY / 1700.f + DetailOffset * 1.37f)
			+ 0.6f * FMath::PerlinNoise2D(LocalXY / 600.f - DetailOffset * 0.71f);
		if (Biome == ELIIslandBiome::Meadow || Biome == ELIIslandBiome::Forest)
		{
			const FLinearColor Dry(0.72f, 0.68f, 0.33f);
			const FLinearColor Lush(Color.R * 0.45f, Color.G * 0.70f, Color.B * 0.40f);
			Color = Patch > 0.f
				? FLinearColor::LerpUsingHSV(Color, Dry, FMath::Clamp(Patch * (Biome == ELIIslandBiome::Forest ? 0.4f : 0.9f), 0.f, 0.75f))
				: FLinearColor::LerpUsingHSV(Color, Lush, FMath::Clamp(-Patch * 1.2f, 0.f, 0.9f));
		}
		else if (Biome == ELIIslandBiome::Beach)
		{
			const float Wet = 1.f - FMath::Clamp(Height / 70.f, 0.f, 1.f);
			Color = FLinearColor::LerpUsingHSV(Color, FLinearColor(Color.R * 0.62f, Color.G * 0.58f, Color.B * 0.5f), Wet * 0.85f);
			Color = FLinearColor::LerpUsingHSV(Color, FLinearColor(0.80f, 0.74f, 0.58f), FMath::Clamp(Patch * 0.4f, 0.f, 0.4f));
		}
	}

	// Valley: dirt road and the gravel farmyard on top of the grass.
	if (bValley && NormalZ >= GetRockSlopeNormalZ())
	{
		Color = FLinearColor::LerpUsingHSV(Color, YardColor, GetYardWeight(LocalXY) * 0.85f);
		Color = FLinearColor::LerpUsingHSV(Color, RoadColor, GetRoadWeight(LocalXY));
	}

	// Per-face brightness variation for the faceted look.
	const float Variation = 1.f + 0.10f * FMath::PerlinNoise2D(LocalXY / (CellSize * 1.7f) + DetailOffset);
	return FLinearColor(Color.R * Variation, Color.G * Variation, Color.B * Variation, 1.f);
}

// ---------------------------------------------------------------------------
// Terrain mesh (all machines)
// ---------------------------------------------------------------------------

void ALIIslandGenerator::BuildTerrain()
{
	if (bHasBuiltTerrain && BuiltSeed == Seed)
	{
		return;
	}

	// Seed -> noise offsets. FMath::PerlinNoise2D repeats every 256 units, so offsets stay in that range.
	FRandomStream Random(Seed);
	HillOffset   = FVector2D(Random.FRandRange(0.f, 256.f), Random.FRandRange(0.f, 256.f));
	DetailOffset = FVector2D(Random.FRandRange(0.f, 256.f), Random.FRandRange(0.f, 256.f));
	CoastOffset  = FVector2D(Random.FRandRange(0.f, 256.f), Random.FRandRange(0.f, 256.f));
	ForestOffset = FVector2D(Random.FRandRange(0.f, 256.f), Random.FRandRange(0.f, 256.f));

	SetupEnvironment();

	const int32 N = GridResolution;
	const int32 Stride = N + 1;
	const float Half = GetHalfExtent();

	// Heights at grid vertices.
	TArray<float> Heights;
	Heights.SetNumUninitialized(Stride * Stride);
	for (int32 Y = 0; Y <= N; ++Y)
	{
		for (int32 X = 0; X <= N; ++X)
		{
			Heights[Y * Stride + X] = GetHeightAt(FVector2D(-Half + X * CellSize, -Half + Y * CellSize));
		}
	}

	// Realistic style: one smooth, vertex-coloured mesh. Otherwise the faceted, per-colour sections below.
	const bool bSmoothTerrain = LIUseRealisticStyle() && BuildSmoothTerrain(Heights);
	if (!bSmoothTerrain)
	{
		auto GridPoint = [&](int32 X, int32 Y)
		{
			return FVector(-Half + X * CellSize, -Half + Y * CellSize, Heights[Y * Stride + X]);
		};

		// Flat shading: every triangle has its own 3 vertices and a face normal.
		// Faces are grouped into one mesh section per (approximate) surface colour so a plain lit material
		// can be tinted per section.
		struct FTerrainSection
		{
			FLinearColor Color;
			TArray<FVector> Vertices;
			TArray<int32> Triangles;
			TArray<FVector> Normals;
			TArray<FVector2D> UVs;
			TArray<FLinearColor> Colors;
		};
		TArray<FTerrainSection> Sections;
		const int32 SectionLimit = FMath::Max(1, MaxTerrainSections);

		auto FindSection = [&](const FLinearColor& Color) -> FTerrainSection&
		{
			int32 Best = INDEX_NONE;
			float BestDist = TNumericLimits<float>::Max();
			for (int32 Index = 0; Index < Sections.Num(); ++Index)
			{
				const FLinearColor& C = Sections[Index].Color;
				const float Dist = FMath::Max3(FMath::Abs(C.R - Color.R), FMath::Abs(C.G - Color.G), FMath::Abs(C.B - Color.B));
				if (Dist < BestDist)
				{
					BestDist = Dist;
					Best = Index;
				}
			}
			if (Best != INDEX_NONE && (BestDist <= TerrainColorTolerance || Sections.Num() >= SectionLimit))
			{
				return Sections[Best];
			}
			FTerrainSection& NewSection = Sections.AddDefaulted_GetRef();
			NewSection.Color = Color;
			return NewSection;
		};

		auto AddTriangle = [&](FVector A, FVector B, FVector C)
		{
			// Unreal treats a triangle as front-facing when CrossProduct(B - A, C - A) points AWAY from
			// the viewer (same convention as UKismetProceduralMeshLibrary::GenerateBoxMesh). The terrain
			// must face up, so order the vertices so that cross product points down.
			FVector Cross = FVector::CrossProduct(B - A, C - A);
			if (Cross.Z > 0.f)
			{
				Swap(B, C);
				Cross = -Cross;
			}
			const FVector FaceNormal = (-Cross).GetSafeNormal(); // upward face normal for lighting
			if (bFlipWinding)
			{
				Swap(B, C);
			}

			const FVector Centroid = (A + B + C) / 3.f;
			const FLinearColor Color = GetSurfaceColor(FVector2D(Centroid.X, Centroid.Y), FaceNormal.Z);
			FTerrainSection& Section = FindSection(Color);

			for (const FVector& V : { A, B, C })
			{
				Section.Triangles.Add(Section.Vertices.Num());
				Section.Vertices.Add(V);
				Section.Normals.Add(FaceNormal);
				Section.UVs.Add(FVector2D(V.X, V.Y) / 1000.f);
				Section.Colors.Add(Color);
			}
		};

		for (int32 Y = 0; Y < N; ++Y)
		{
			for (int32 X = 0; X < N; ++X)
			{
				const FVector P00 = GridPoint(X, Y);
				const FVector P10 = GridPoint(X + 1, Y);
				const FVector P01 = GridPoint(X, Y + 1);
				const FVector P11 = GridPoint(X + 1, Y + 1);

				// Alternate the diagonal so the facets don't line up into stripes.
				if (((X + Y) & 1) == 0)
				{
					AddTriangle(P00, P10, P11);
					AddTriangle(P00, P11, P01);
				}
				else
				{
					AddTriangle(P00, P10, P01);
					AddTriangle(P10, P11, P01);
				}
			}
		}

		TerrainMesh->ClearAllMeshSections();
		const TArray<FProcMeshTangent> NoTangents;
		for (int32 Index = 0; Index < Sections.Num(); ++Index)
		{
			FTerrainSection& Section = Sections[Index];
			TerrainMesh->CreateMeshSection_LinearColor(Index, Section.Vertices, Section.Triangles, Section.Normals,
				Section.UVs, Section.Colors, NoTangents, /*bCreateCollision*/ true, /*bSRGBConversion*/ true);
			if (TerrainMaterial)
			{
				UMaterialInstanceDynamic* SectionMID = UMaterialInstanceDynamic::Create(TerrainMaterial, this);
				SectionMID->SetVectorParameterValue(TEXT("Color"), Section.Color); // BasicShapeMaterial exposes "Color"
				TerrainMesh->SetMaterial(Index, SectionMID);
			}
		}
		UE_LOG(LogLostIsland, Verbose, TEXT("Terrain built with %d colour sections."), Sections.Num());
	}

	// Realistic water (translucent, depth-faded, with foam) replaces the opaque shallow-water overlay.
	UMaterialInterface* RealisticWater = LIUseRealisticStyle() ? LIGetWaterMaterial() : nullptr;
	if (RealisticWater)
	{
		ShallowWaterMesh->ClearAllMeshSections();
	}
	else
	{
		BuildShallowWater(Heights);
	}
	BuildDecorations(Heights);
	BuildClouds();

	// Water: engine plane is 100x100 cm; cover well past the island so the horizon reads as ocean.
	const float WaterSize = Half * 2.f * 4.f;
	WaterMesh->SetRelativeLocation(FVector::ZeroVector);
	WaterMesh->SetRelativeScale3D(FVector(WaterSize / 100.f, WaterSize / 100.f, 1.f));
	if (RealisticWater)
	{
		WaterMesh->SetMaterial(0, RealisticWater);
	}
	else if (WaterMaterial)
	{
		UMaterialInstanceDynamic* WaterMID = UMaterialInstanceDynamic::Create(WaterMaterial, this);
		WaterMID->SetVectorParameterValue(TEXT("Color"), WaterColor); // BasicShapeMaterial exposes "Color"
		WaterMesh->SetMaterial(0, WaterMID);
	}

	BuiltSeed = Seed;
	bHasBuiltTerrain = true;
}

void ALIIslandGenerator::SetupEnvironment()
{
	bool bUseOwnEnvironment = bCreateEnvironmentIfMissing;
	if (bUseOwnEnvironment && GetWorld())
	{
		for (TActorIterator<ADirectionalLight> It(GetWorld()); It; ++It)
		{
			bUseOwnEnvironment = false; // the level provides its own lighting
			break;
		}
	}

	bOwnEnvironmentActive = bUseOwnEnvironment;
	Sun->SetVisibility(bUseOwnEnvironment);
	SkyAtmosphere->SetVisibility(bUseOwnEnvironment);
	SkyLight->SetVisibility(bUseOwnEnvironment);
	HeightFog->SetVisibility(bUseOwnEnvironment);

	// Brighten the sky itself instead of only boosting the sky light: the visible sky (and the sunset colours in it)
	// then matches the lit ground, and the sky light's capture of it keeps the same ambient fill.
	if (bUseOwnEnvironment)
	{
		const float Brightness = FMath::Max(1.f, SkyBrightness);
		SkyAtmosphere->SetSkyLuminanceFactor(FLinearColor(Brightness, Brightness, Brightness));
		AppliedSkyLuminance = Brightness;
		SkyLight->SetIntensity(SkyLightIntensity);

		// Natural daylight: a sun disc of real angular size gives soft shadow edges (penumbrae) that sharpen at
		// contact; screen-space contact shadows ground small things (grass, wheels, hooves) that the shadow map misses.
		Sun->LightSourceAngle = 0.9f;
		Sun->SetShadowAmount(1.f);
		Sun->ContactShadowLength = 0.04f;
		Sun->ContactShadowCastingIntensity = 1.f;
		Sun->ContactShadowNonCastingIntensity = 0.f;
		Sun->bCastShadowsOnClouds = true;
		Sun->MarkRenderStateDirty();
		// Atmospheric perspective: distant hills fade into the sky's colour; a light volumetric fog catches the sun.
		HeightFog->SetVolumetricFog(true);
		HeightFog->SetVolumetricFogScatteringDistribution(0.6f);
		HeightFog->SetVolumetricFogExtinctionScale(0.6f);
		HeightFog->SetVolumetricFogDistance(12000.f);
		HeightFog->SetFogInscatteringColor(FLinearColor(0.42f, 0.55f, 0.72f));
		SkyAtmosphere->SetAerialPespectiveViewDistanceScale(2.f);
	}

	// Realistic sky: the engine's volumetric clouds, lit by the sun and the sky atmosphere.
	bool bVolumetricClouds = false;
	if (bUseOwnEnvironment && bGenerateClouds && LIUseRealisticStyle())
	{
		if (UMaterialInterface* CloudMaterial = LoadObject<UMaterialInterface>(nullptr,
			TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst")))
		{
			VolumetricCloud->SetMaterial(CloudMaterial);
			bVolumetricClouds = true;
		}
	}
	if (bVolumetricClouds)
	{
		// The visible sky is boosted by SkyBrightness; light the clouds by the same factor so they read white,
		// not dark grey, against it. Softer bottom occlusion keeps their undersides from going black.
		const float CloudBrightness = FMath::Max(1.f, SkyBrightness);
		Sun->CloudScatteredLuminanceScale = FLinearColor(CloudBrightness, CloudBrightness, CloudBrightness); // no setter in UE 5.8
		Sun->MarkRenderStateDirty();
		VolumetricCloud->SetSkyLightCloudBottomOcclusion(0.2f);
	}
	VolumetricCloud->SetVisibility(bVolumetricClouds);
	CloudMesh->SetVisibility(!bVolumetricClouds);

	// Manual exposure: the project disables auto exposure, and with the default EV the 10 lux sun washes
	// the low-poly colours out to white. A fixed compensation keeps day bright and night dark.
	PostProcess->bEnabled = bUseOwnEnvironment;
	FPostProcessSettings& Settings = PostProcess->Settings;
	Settings.bOverride_AutoExposureMethod = true;
	Settings.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
	Settings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
	Settings.AutoExposureApplyPhysicalCameraExposure = false;
	Settings.bOverride_AutoExposureBias = true;
	Settings.AutoExposureBias = ExposureCompensation;

	// Stylised look: a little more colour and contrast, soft bloom on bright sky and fire, a gentle vignette,
	// and ambient occlusion so low-poly shapes sit on the ground.
	Settings.bOverride_ColorSaturation = true;
	Settings.ColorSaturation = FVector4(LookSaturation, LookSaturation, LookSaturation, 1.f);
	Settings.bOverride_ColorContrast = true;
	Settings.ColorContrast = FVector4(LookContrast, LookContrast, LookContrast, 1.f);
	Settings.bOverride_BloomIntensity = true;
	Settings.BloomIntensity = LookBloomIntensity;
	Settings.bOverride_VignetteIntensity = true;
	Settings.VignetteIntensity = LookVignetteIntensity;
	Settings.bOverride_AmbientOcclusionIntensity = true;
	Settings.AmbientOcclusionIntensity = LookAmbientOcclusion;
	Settings.bOverride_AmbientOcclusionRadius = true;
	Settings.AmbientOcclusionRadius = 120.f;

	// Natural colour grading: slightly cool shadows and warm highlights (as in daylight photos), a gentle filmic
	// shoulder so bright sky and white walls roll off instead of clipping, and Lumen at its higher quality.
	Settings.bOverride_ColorGainShadows = true;
	Settings.ColorGainShadows = FVector4(0.97f, 0.99f, 1.04f, 1.f);
	Settings.bOverride_ColorGainHighlights = true;
	Settings.ColorGainHighlights = FVector4(1.03f, 1.01f, 0.97f, 1.f);
	Settings.bOverride_FilmShoulder = true;
	Settings.FilmShoulder = 0.3f;
	Settings.bOverride_FilmToe = true;
	Settings.FilmToe = 0.58f;
	Settings.bOverride_LumenFinalGatherQuality = true;
	Settings.LumenFinalGatherQuality = 1.5f;
	Settings.bOverride_LumenSceneDetail = true;
	Settings.LumenSceneDetail = 1.5f;
	Settings.bOverride_SceneFringeIntensity = true;
	Settings.SceneFringeIntensity = 0.f;

	// Cartoon ink lines around shapes (editor builds; the material is generated at startup).
	Settings.WeightedBlendables.Array.Reset();
	if (bCartoonOutline)
	{
		if (UMaterialInterface* Outline = LIGetOutlineMaterial())
		{
			Settings.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, Outline));
		}
	}
}

// ---------------------------------------------------------------------------
// Resources (server)
// ---------------------------------------------------------------------------

void ALIIslandGenerator::ApplyTimeOfDay(float Hours, float SunriseHours, float SunsetHours, float Rain)
{
	Rain = FMath::Clamp(Rain, 0.f, 1.f);
	// Clouds drift with the clock (same time on every machine -> same sky), even with a level-provided sun.
	if (CloudRoot)
	{
		CloudRoot->SetRelativeRotation(FRotator(0.f, Hours / 24.f * 360.f * CloudTurnsPerDay, 0.f));
	}

	if (!bOwnEnvironmentActive || !Sun)
	{
		return;
	}

	// The sun crosses the sky (0 -> 180 deg) between sunrise and sunset; the moon crosses it during
	// the rest of the day. Sunrise/sunset come from the game state's night window, so it gets dark
	// exactly when gameplay "night" (cold) begins.
	const float DayLength = FMath::Clamp(FMath::Fmod(SunsetHours - SunriseHours + 24.f, 24.f), 1.f, 23.f);
	const float SinceSunrise = FMath::Fmod(Hours - SunriseHours + 48.f, 24.f);
	const bool bSunUp = SinceSunrise < DayLength;

	float Elevation;
	float Intensity;
	FLinearColor Color;
	float Warmth = 0.f; // 0 = noon light, 1 = sunset
	if (bSunUp)
	{
		Elevation = FMath::Clamp(SinceSunrise / DayLength * 180.f, 2.f, 178.f);
		const float Height01 = FMath::Sin(FMath::DegreesToRadians(Elevation)); // 0 at horizon, 1 at noon
		Intensity = SunIntensity * FMath::Clamp(Height01 * 1.5f, 0.05f, 1.f);
		// Golden hour: warm light from about 35 degrees down to the horizon, deepest orange right at sunset.
		Warmth = 1.f - FMath::SmoothStep(0.f, 0.6f, Height01);
		Color = FLinearColor::LerpUsingHSV(NoonColor, SunsetColor, Warmth);
	}
	else
	{
		const float MoonElevation = (SinceSunrise - DayLength) / (24.f - DayLength) * 180.f;
		Elevation = FMath::Clamp(MoonElevation, 10.f, 170.f);
		Intensity = MoonIntensity;
		Color = MoonColor;
	}

	// Rain: overcast light (weaker, cooler sun) and a duller sky.
	Intensity *= FMath::Lerp(1.f, 0.3f, Rain);
	Color = FLinearColor::LerpUsingHSV(Color, FLinearColor(0.75f, 0.8f, 0.9f), Rain * 0.6f);
	Warmth *= 1.f - Rain;

	// Deeper night sky: the boosted daytime sky would otherwise stay dusk-blue all night.
	if (SkyAtmosphere)
	{
		bSkyWasDay = bSunUp;
		const float Brightness = FMath::Max(1.f, SkyBrightness) * (bSunUp ? 1.f : NightSkyFactor) * FMath::Lerp(1.f, 0.45f, Rain);
		if (!FMath::IsNearlyEqual(Brightness, AppliedSkyLuminance, 0.02f))
		{
			AppliedSkyLuminance = Brightness;
			SkyAtmosphere->SetSkyLuminanceFactor(FLinearColor(Brightness, Brightness, Brightness));
		}
	}

	// Rain haze: thicker fog that starts close, so the far side of the valley greys out.
	if (HeightFog && !FMath::IsNearlyEqual(Rain, AppliedFogRain, 0.01f))
	{
		AppliedFogRain = Rain;
		HeightFog->SetFogDensity(FMath::Lerp(0.006f, 0.035f, Rain));
		HeightFog->SetStartDistance(FMath::Lerp(4000.f, 500.f, Rain));
	}

	// A directional light shines along its forward vector: pitch down by the elevation.
	// Past 90 degrees the light comes from the opposite side of the sky.
	const float Yaw = Elevation <= 90.f ? SunYaw : SunYaw + 180.f;
	const float Pitch = Elevation <= 90.f ? -Elevation : -(180.f - Elevation);
	Sun->SetWorldRotation(FRotator(Pitch, Yaw, 0.f));
	Sun->SetIntensity(Intensity);
	Sun->SetLightColor(Color);

	// Warm the whole picture with the light (white balance) so sunsets read as sunsets, not just a lower sun.
	if (PostProcess)
	{
		PostProcess->Settings.bOverride_WhiteTemp = true;
		PostProcess->Settings.WhiteTemp = 6500.f + GoldenHourWarmth * Warmth;
		PostProcess->Settings.bOverride_ColorSaturation = true;
		const float Saturation = LookSaturation * (1.f + 0.12f * Warmth) * FMath::Lerp(1.f, 0.75f, Rain);
		PostProcess->Settings.ColorSaturation = FVector4(Saturation, Saturation, Saturation, 1.f);
	}
}

FTransform ALIIslandGenerator::GetCrashSiteTransform() const
{
	return CrashSiteLocalTransform * GetActorTransform();
}

void ALIIslandGenerator::ChooseCrashSite()
{
	bHasCrashSite = false;
	if (!CrashSiteClass || bValley)
	{
		return;
	}

	FRandomStream Random(static_cast<int32>(HashCombine(GetTypeHash(Seed), 0xC4A5Eu)));
	const float Radius = GetIslandRadius();
	const FVector2D SpawnXY = [this]()
	{
		const FVector Local = GetActorTransform().InverseTransformPosition(FindPlayerSpawnTransform().GetLocation());
		return FVector2D(Local.X, Local.Y);
	}();

	// Relax the distance-from-spawn requirement if a small island has no valid spot far enough away.
	for (const float DistanceScale : { 1.f, 0.5f, 0.f })
	{
		const float MinSpawnDistSq = FMath::Square(CrashSiteMinDistanceFromSpawn * DistanceScale);
		for (int32 Attempt = 0; Attempt < 600; ++Attempt)
		{
			const FVector2D XY(Random.FRandRange(-Radius, Radius), Random.FRandRange(-Radius, Radius));
			const float Yaw = Random.FRandRange(0.f, 360.f);

			if (!CrashSiteBiomes.Contains(GetBiomeAt(XY)) || FVector2D::DistSquared(XY, SpawnXY) < MinSpawnDistSq)
			{
				continue;
			}

			// The whole footprint must be dry and reasonably flat.
			const FVector2D Forward(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)));
			const FVector2D Right(-Forward.Y, Forward.X);
			const FVector2D Samples[] =
			{
				XY, XY + Forward * CrashSiteFootprint, XY - Forward * CrashSiteFootprint * 2.f, // debris trail behind
				XY + Right * CrashSiteFootprint, XY - Right * CrashSiteFootprint,
			};

			bool bValid = true;
			float MinHeight = TNumericLimits<float>::Max();
			for (const FVector2D& Sample : Samples)
			{
				const float Height = GetHeightAt(Sample);
				MinHeight = FMath::Min(MinHeight, Height);
				if (Height < 60.f || GetNormalAt(Sample).Z < 0.88f)
				{
					bValid = false;
					break;
				}
			}
			if (!bValid)
			{
				continue;
			}

			// Sit on the lowest sampled point so nothing floats; the wreck is "dug in" anyway.
			CrashSiteLocalTransform = FTransform(FRotator(0.f, Yaw, 0.f), FVector(XY.X, XY.Y, FMath::Min(GetHeightAt(XY), MinHeight)));
			bHasCrashSite = true;
			return;
		}
	}

	UE_LOG(LogLostIsland, Warning, TEXT("Island seed %d: no valid crash site location found."), Seed);
}

void ALIIslandGenerator::BuildSpawnPoints()
{
	SpawnPoints.Reset();
	ChooseCrashSite();
	const FVector2D CrashXY(CrashSiteLocalTransform.GetLocation().X, CrashSiteLocalTransform.GetLocation().Y);
	const float CrashClearanceSq = FMath::Square(CrashSiteClearance);

	// Different stream from the terrain offsets, still derived from the seed.
	FRandomStream Random(static_cast<int32>(HashCombine(GetTypeHash(Seed), 0x2C1B3C6Du)));
	const float Radius = GetIslandRadius();

	for (const FLIResourceSpawnRule& Rule : SpawnRules)
	{
		if (!Rule.NodeClass || Rule.Count <= 0)
		{
			continue;
		}
		// The farm valley keeps trees, rocks, bushes, berries and springs; no crabs or charging boars.
		if (bValley && (Rule.NodeClass->IsChildOf(ALICrabNode::StaticClass()) || Rule.NodeClass->IsChildOf(ALIBoarNode::StaticClass())))
		{
			continue;
		}

		const float MinSpacingSq = FMath::Square(Rule.MinSpacing);
		const int32 MaxAttempts = Rule.Count * 40;
		int32 Placed = 0;

		for (int32 Attempt = 0; Attempt < MaxAttempts && Placed < Rule.Count; ++Attempt)
		{
			const FVector2D XY(Random.FRandRange(-Radius, Radius), Random.FRandRange(-Radius, Radius));
			const float Yaw = Random.FRandRange(0.f, 360.f); // always consume, keeps the sequence stable

			const ELIIslandBiome Biome = GetBiomeAt(XY);
			if (!Rule.AllowedBiomes.Contains(Biome))
			{
				continue;
			}
			if (GetNormalAt(XY).Z < Rule.MinNormalZ)
			{
				continue;
			}
			if (bHasCrashSite && FVector2D::DistSquared(XY, CrashXY) < CrashClearanceSq)
			{
				continue;
			}
			// Keep the roads and the farmyard (plus a margin) clear for driving.
			if (bValley && (FMath::Max(FMath::Abs(XY.X), FMath::Abs(XY.Y)) < YardHalfSize + 1700.f || GetRoadWeight(XY) > 0.f
				|| GetFieldWeight(XY + FVector2D(500.f, 500.f)) > 0.f || GetFieldWeight(XY - FVector2D(500.f, 500.f)) > 0.f
				|| GetFieldWeight(XY + FVector2D(500.f, -500.f)) > 0.f || GetFieldWeight(XY - FVector2D(500.f, -500.f)) > 0.f
				|| GetRoadWeight(XY + FVector2D(400.f, 0.f)) > 0.f || GetRoadWeight(XY - FVector2D(400.f, 0.f)) > 0.f
				|| GetRoadWeight(XY + FVector2D(0.f, 400.f)) > 0.f || GetRoadWeight(XY - FVector2D(0.f, 400.f)) > 0.f))
			{
				continue;
			}

			// Same-type points use the rule's spacing; other types only need a small clearance.
			bool bTooClose = false;
			for (const FLIResourceSpawnPoint& Existing : SpawnPoints)
			{
				const float RequiredSq = Existing.NodeClass == Rule.NodeClass ? MinSpacingSq : FMath::Square(OtherTypeClearance);
				if (FVector2D::DistSquared(FVector2D(Existing.Location.X, Existing.Location.Y), XY) < RequiredSq)
				{
					bTooClose = true;
					break;
				}
			}
			if (bTooClose)
			{
				continue;
			}

			FLIResourceSpawnPoint& Point = SpawnPoints.AddDefaulted_GetRef();
			Point.Location = FVector(XY.X, XY.Y, GetHeightAt(XY) - 10.f); // sink slightly so slopes don't show gaps
			Point.Rotation = FRotator(0.f, Yaw, 0.f);
			Point.Biome = Biome;
			Point.NodeClass = Rule.NodeClass;
			++Placed;
		}

		if (Placed < Rule.Count)
		{
			UE_LOG(LogLostIsland, Verbose, TEXT("Island: placed %d/%d %s (not enough valid space)."),
				Placed, Rule.Count, *GetNameSafe(Rule.NodeClass));
		}
	}
}

void ALIIslandGenerator::SpawnResourceNodes()
{
	UWorld* World = GetWorld();
	if (!World || !HasAuthority())
	{
		return;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	const FTransform& ActorTransform = GetActorTransform();
	SpawnedNodes.Reserve(SpawnPoints.Num() + 1);

	if (bHasCrashSite && CrashSiteClass)
	{
		if (AActor* Wreck = World->SpawnActor<AActor>(CrashSiteClass, GetCrashSiteTransform(), Params))
		{
			SpawnedNodes.Add(Wreck);
		}
	}

	for (const FLIResourceSpawnPoint& Point : SpawnPoints)
	{
		const FVector WorldLocation = ActorTransform.TransformPosition(Point.Location);
		const FRotator WorldRotation = ActorTransform.TransformRotation(Point.Rotation.Quaternion()).Rotator();
		if (AActor* Node = World->SpawnActor<AActor>(Point.NodeClass, WorldLocation, WorldRotation, Params))
		{
			SpawnedNodes.Add(Node);
		}
	}
}

FTransform ALIIslandGenerator::FindPlayerSpawnTransform() const
{
	if (bValley)
	{
		// In the farmyard, facing the parked vehicles.
		const FVector Local(-300.f, -400.f, GetValleyFloorAt(FVector2D::ZeroVector) + 120.f);
		return FTransform(FRotator(0.f, 73.f, 0.f), GetActorTransform().TransformPosition(Local));
	}

	FRandomStream Random(static_cast<int32>(HashCombine(GetTypeHash(Seed), 0x51A7u)));
	const float Radius = GetIslandRadius();

	for (int32 Attempt = 0; Attempt < 48; ++Attempt)
	{
		const float Angle = Random.FRandRange(0.f, 2.f * PI);
		const FVector2D Dir(FMath::Cos(Angle), FMath::Sin(Angle));

		// Walk outward from inland until we hit dry, flat beach.
		for (float T = 0.4f; T <= 1.3f; T += 0.01f)
		{
			const FVector2D XY = Dir * (T * Radius);
			const float Height = GetHeightAt(XY);
			if (Height > 50.f && Height < BeachMaxHeight && GetNormalAt(XY).Z > 0.9f)
			{
				const FVector Local(XY.X, XY.Y, Height + 120.f);
				const FRotator FaceInland(0.f, FMath::RadiansToDegrees(FMath::Atan2(-Dir.Y, -Dir.X)), 0.f);
				return FTransform(FaceInland, GetActorTransform().TransformPosition(Local));
			}
		}
	}

	// Fallback: island centre.
	return FTransform(FRotator::ZeroRotator, GetActorTransform().TransformPosition(FVector(0.f, 0.f, GetHeightAt(FVector2D::ZeroVector) + 200.f)));
}

// ---------------------------------------------------------------------------
// Cosmetic layers (all machines, deterministic for the seed)
// ---------------------------------------------------------------------------

float ALIIslandGenerator::GetMeshHeightAt(const TArray<float>& Heights, const FVector2D& LocalXY) const
{
	const int32 N = GridResolution;
	const int32 Stride = N + 1;
	const float Half = GetHalfExtent();
	const float GX = (LocalXY.X + Half) / CellSize;
	const float GY = (LocalXY.Y + Half) / CellSize;
	const int32 X = FMath::Clamp(FMath::FloorToInt(GX), 0, N - 1);
	const int32 Y = FMath::Clamp(FMath::FloorToInt(GY), 0, N - 1);
	const float U = FMath::Clamp(GX - X, 0.f, 1.f);
	const float V = FMath::Clamp(GY - Y, 0.f, 1.f);

	const float H00 = Heights[Y * Stride + X];
	const float H10 = Heights[Y * Stride + X + 1];
	const float H01 = Heights[(Y + 1) * Stride + X];
	const float H11 = Heights[(Y + 1) * Stride + X + 1];

	// Same alternating diagonal as BuildTerrain.
	if (((X + Y) & 1) == 0)
	{
		return U >= V
			? H00 + U * (H10 - H00) + V * (H11 - H10)
			: H00 + V * (H01 - H00) + U * (H11 - H01);
	}
	return U + V <= 1.f
		? H00 + U * (H10 - H00) + V * (H01 - H00)
		: H11 + (1.f - U) * (H01 - H11) + (1.f - V) * (H10 - H11);
}

void ALIIslandGenerator::BuildShallowWater(const TArray<float>& Heights)
{
	ShallowWaterMesh->ClearAllMeshSections();

	const int32 N = GridResolution;
	const int32 Stride = N + 1;
	const float Half = GetHalfExtent();
	const float SurfaceZ = 2.f; // just above the deep-water plane (Z 0) to avoid z-fighting

	FLILowPolyMesh Water;
	for (int32 Y = 0; Y < N; ++Y)
	{
		for (int32 X = 0; X < N; ++X)
		{
			const float H[4] = {
				Heights[Y * Stride + X], Heights[Y * Stride + X + 1],
				Heights[(Y + 1) * Stride + X], Heights[(Y + 1) * Stride + X + 1] };
			const float MinH = FMath::Min(FMath::Min(H[0], H[1]), FMath::Min(H[2], H[3]));
			const float MaxH = FMath::Max(FMath::Max(H[0], H[1]), FMath::Max(H[2], H[3]));
			const float Depth = -(H[0] + H[1] + H[2] + H[3]) * 0.25f;
			if (MinH >= SurfaceZ || Depth > MidWaterDepth)
			{
				continue; // dry land, or deep water (the big plane shows through)
			}

			FLinearColor Color;
			if (MaxH > -25.f)
			{
				Color = FoamColor;          // the cell touches the shore
			}
			else if (Depth < ShallowWaterDepth)
			{
				Color = ShallowWaterColor;
			}
			else
			{
				Color = MidWaterColor;
			}

			const float X0 = -Half + X * CellSize;
			const float Y0 = -Half + Y * CellSize;
			const FVector P00(X0, Y0, SurfaceZ);
			const FVector P10(X0 + CellSize, Y0, SurfaceZ);
			const FVector P01(X0, Y0 + CellSize, SurfaceZ);
			const FVector P11(X0 + CellSize, Y0 + CellSize, SurfaceZ);
			const FVector Below(X0 + CellSize * 0.5f, Y0 + CellSize * 0.5f, SurfaceZ - 100.f); // faces point up
			Water.AddTri(P00, P10, P11, Color, Below);
			Water.AddTri(P00, P11, P01, Color, Below);
		}
	}
	Water.ApplyTo(ShallowWaterMesh);
}

namespace
{
	/** Order must match DecorationNames in the constructor. */
	enum class ELIDecoration : uint8 { Grass, ForestGrass, DryGrass, FlowerWhite, FlowerYellow, FlowerPink, Pebble, Shell, Count };

	const FLinearColor DecorationColors[] = {
		FLinearColor(0.38f, 0.62f, 0.22f),  // Grass
		FLinearColor(0.24f, 0.50f, 0.18f),  // ForestGrass
		FLinearColor(0.70f, 0.68f, 0.36f),  // DryGrass
		FLinearColor(0.95f, 0.95f, 0.90f),  // FlowerWhite
		FLinearColor(0.98f, 0.82f, 0.18f),  // FlowerYellow
		FLinearColor(0.92f, 0.45f, 0.65f),  // FlowerPink
		FLinearColor(0.50f, 0.48f, 0.45f),  // Pebble
		FLinearColor(0.96f, 0.86f, 0.80f),  // Shell
	};
}

void ALIIslandGenerator::BuildDecorations(const TArray<float>& Heights)
{
	constexpr int32 KindCount = static_cast<int32>(ELIDecoration::Count);
	for (UHierarchicalInstancedStaticMeshComponent* Deco : DecorationComponents)
	{
		if (Deco)
		{
			Deco->ClearInstances();
		}
	}
	if (!bGenerateDecorations || DecorationComponents.Num() < KindCount || DecorationDensity <= 0.f)
	{
		return;
	}

	TArray<FTransform> Instances[KindCount];
	FRandomStream Random(static_cast<int32>(HashCombine(GetTypeHash(Seed), 0xDEC0u)));

	// Real grass meshes (ULIVisualAssets::GrassMeshes) replace the cone blades when present.
	UStaticMesh* GrassAsset = ULIVisualAssets::PickOptional<UStaticMesh>(ULIVisualAssets::Get().GrassMeshes, Seed);
	// Modelled flowers (~22 cm, pivot at the stem's foot) and a flat stone (1 m across, pivot at its base) replace the
	// tinted spheres when the Blender nature pack is imported.
	UStaticMesh* const FlowerAssets[3] = {
		ULIVisualAssets::LoadOptional<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Art/Nature/SM_Flower_White.SM_Flower_White"))),
		ULIVisualAssets::LoadOptional<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Art/Nature/SM_Flower_Yellow.SM_Flower_Yellow"))),
		ULIVisualAssets::LoadOptional<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Art/Nature/SM_Flower_Pink.SM_Flower_Pink"))) };
	UStaticMesh* const PebbleAsset = ULIVisualAssets::LoadOptional<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Art/Nature/SM_Pebble.SM_Pebble")));

	// Engine cone and sphere: 100 cm, centred pivot. A blade of grass is a thin, leaning cone.
	auto AddBlade = [&Instances, &Random, GrassAsset](ELIDecoration Kind, const FVector& Ground, float MinHeight, float MaxHeight)
	{
		if (GrassAsset)
		{
			// One real grass clump per blade call (a flower then sits in a small clump).
			const float Scale = Random.FRandRange(0.7f, 1.3f);
			Instances[static_cast<int32>(Kind)].Add(FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f),
				Ground - FVector(0.f, 0.f, 2.f), FVector(Scale)));
			return;
		}
		const float Height = Random.FRandRange(MinHeight, MaxHeight);
		const FRotator Rotation(Random.FRandRange(-16.f, 16.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-16.f, 16.f));
		const FVector Scale(0.06f, 0.06f, Height / 100.f);
		const FVector Center = Ground + Rotation.RotateVector(FVector(0.f, 0.f, Height * 0.5f - 3.f));
		Instances[static_cast<int32>(Kind)].Add(FTransform(Rotation, Center, Scale));
	};
	auto AddRound = [&Instances, &Random, PebbleAsset](ELIDecoration Kind, const FVector& Center, const FVector& Size)
	{
		const FRotator Rotation(Random.FRandRange(-10.f, 10.f), Random.FRandRange(0.f, 360.f), 0.f);
		// The modelled stone sits on its base: sink it a little instead of centring it on the ground like the sphere.
		const FVector Offset = (Kind == ELIDecoration::Pebble && PebbleAsset) ? FVector(0.f, 0.f, -0.1f * Size.Z) : FVector::ZeroVector;
		Instances[static_cast<int32>(Kind)].Add(FTransform(Rotation, Center + Offset, Size / 100.f));
	};
	// A modelled flower stands on the ground; without the art a stem blade carries a round head.
	auto AddFlower = [&Instances, &Random, &FlowerAssets, &AddBlade, &AddRound](const FVector& Ground)
	{
		const int32 Colour = Random.RandRange(0, 2);
		const ELIDecoration Kind = static_cast<ELIDecoration>(static_cast<int32>(ELIDecoration::FlowerWhite) + Colour);
		const float StemHeight = Random.FRandRange(16.f, 30.f);
		if (FlowerAssets[Colour])
		{
			const FRotator Rotation(Random.FRandRange(-6.f, 6.f), Random.FRandRange(0.f, 360.f), Random.FRandRange(-6.f, 6.f));
			Instances[static_cast<int32>(Kind)].Add(FTransform(Rotation, Ground - FVector(0.f, 0.f, 1.f), FVector(StemHeight / 22.f)));
			return;
		}
		AddBlade(ELIDecoration::Grass, Ground, StemHeight, StemHeight);
		AddRound(Kind, Ground + FVector(0.f, 0.f, StemHeight), FVector(9.f, 9.f, 6.f));
	};

	const int32 N = GridResolution;
	const float Half = GetHalfExtent();
	// ~3 candidates per 9 m^2 at density 1, whatever the cell size (fractional parts are rolled per cell).
	const float CandidatesPerCell = 3.f * DecorationDensity * FMath::Square(CellSize / 300.f);

	for (int32 Y = 0; Y < N; ++Y)
	{
		for (int32 X = 0; X < N; ++X)
		{
			const FVector2D CellCenter(-Half + (X + 0.5f) * CellSize, -Half + (Y + 0.5f) * CellSize);
			const ELIIslandBiome Biome = GetBiomeAt(CellCenter);
			if (Biome == ELIIslandBiome::Ocean)
			{
				continue;
			}
			const bool bSteep = GetNormalAt(CellCenter).Z < GetRockSlopeNormalZ();

			const int32 Candidates = FMath::FloorToInt(CandidatesPerCell) + (Random.FRand() < FMath::Frac(CandidatesPerCell) ? 1 : 0);
			for (int32 Candidate = 0; Candidate < Candidates; ++Candidate)
			{
				const FVector2D XY = CellCenter + FVector2D(Random.FRandRange(-0.5f, 0.5f), Random.FRandRange(-0.5f, 0.5f)) * CellSize;
				const float Roll = Random.FRand();
				const float Height = GetMeshHeightAt(Heights, XY);
				if (Height < 15.f)
				{
					continue; // keep the waterline clean
				}
				const FVector Ground(XY.X, XY.Y, Height);
				if (bValley && (GetRoadWeight(XY) > 0.35f || GetYardWeight(XY) > 0.5f || GetFieldWeight(XY) > 0.05f))
				{
					continue; // bare earth on the roads and in the yard
				}

				if (bSteep)
				{
					if (Roll < 0.12f)
					{
						const float R = Random.FRandRange(10.f, 22.f);
						AddRound(ELIDecoration::Pebble, Ground, FVector(R * 2.f, R * 1.7f, R));
					}
					continue;
				}

				switch (Biome)
				{
				case ELIIslandBiome::Beach:
					if (Roll < 0.04f)
					{
						const float R = Random.FRandRange(8.f, 16.f);
						AddRound(ELIDecoration::Pebble, Ground, FVector(R * 2.f, R * 1.6f, R * 0.9f));
					}
					else if (Roll < 0.08f)
					{
						AddRound(ELIDecoration::Shell, Ground + FVector(0.f, 0.f, 1.f), FVector(9.f, 6.f, 3.f));
					}
					else if (Roll < 0.16f && Height > BeachMaxHeight * 0.6f)
					{
						for (int32 Blade = 0; Blade < 3; ++Blade)
						{
							AddBlade(ELIDecoration::DryGrass, Ground + FVector(Random.FRandRange(-8.f, 8.f), Random.FRandRange(-8.f, 8.f), 0.f), 25.f, 45.f);
						}
					}
					break;

				case ELIIslandBiome::Meadow:
					if (Roll < 0.09f)
					{
						// A small patch of flowers, wild flowers grow in groups.
						const int32 Count = Random.RandRange(1, 4);
						for (int32 Flower = 0; Flower < Count; ++Flower)
						{
							AddFlower(Ground + FVector(Random.FRandRange(-30.f, 30.f), Random.FRandRange(-30.f, 30.f), 0.f));
						}
						AddBlade(ELIDecoration::Grass, Ground, 22.f, 40.f);
					}
					else if (Roll < 0.85f)
					{
						for (int32 Blade = 0; Blade < 2; ++Blade)
						{
							AddBlade(ELIDecoration::Grass, Ground + FVector(Random.FRandRange(-9.f, 9.f), Random.FRandRange(-9.f, 9.f), 0.f), 22.f, 48.f);
						}
					}
					break;

				case ELIIslandBiome::Forest:
					if (Roll < 0.55f)
					{
						for (int32 Blade = 0; Blade < 2; ++Blade)
						{
							AddBlade(ELIDecoration::ForestGrass, Ground + FVector(Random.FRandRange(-9.f, 9.f), Random.FRandRange(-9.f, 9.f), 0.f), 25.f, 55.f);
						}
					}
					break;

				case ELIIslandBiome::Hills:
					if (Roll < 0.15f)
					{
						const float R = Random.FRandRange(10.f, 24.f);
						AddRound(ELIDecoration::Pebble, Ground, FVector(R * 2.f, R * 1.7f, R));
					}
					else if (Roll < 0.40f)
					{
						for (int32 Blade = 0; Blade < 2; ++Blade)
						{
							AddBlade(ELIDecoration::DryGrass, Ground + FVector(Random.FRandRange(-8.f, 8.f), Random.FRandRange(-8.f, 8.f), 0.f), 20.f, 38.f);
						}
					}
					break;

				default:
					break;
				}
			}
		}
	}

	int32 Total = 0;
	for (int32 Kind = 0; Kind < KindCount; ++Kind)
	{
		UHierarchicalInstancedStaticMeshComponent* Deco = DecorationComponents[Kind];
		if (!Deco)
		{
			continue;
		}
		const bool bRealGrass = GrassAsset && Kind <= static_cast<int32>(ELIDecoration::DryGrass);
		const int32 FlowerIndex = Kind - static_cast<int32>(ELIDecoration::FlowerWhite);
		UStaticMesh* ArtMesh = (FlowerIndex >= 0 && FlowerIndex < 3) ? FlowerAssets[FlowerIndex]
			: (Kind == static_cast<int32>(ELIDecoration::Pebble) ? PebbleAsset : nullptr);
		if (ArtMesh)
		{
			// Modelled art keeps its own materials (petals, stem and the stone's light top and dark underside).
			Deco->SetStaticMesh(ArtMesh);
			Deco->EmptyOverrideMaterials();
		}
		else if (bRealGrass)
		{
			Deco->SetStaticMesh(GrassAsset);
			// One colour per kind (green, forest, dry) on the shared art material, swaying in the wind.
			UMaterialInterface* Tint = LIGetWindyMaterial(DecorationColors[Kind], 9.f, 70.f);
			for (int32 Slot = 0; Slot < FMath::Max(1, GrassAsset->GetStaticMaterials().Num()); ++Slot)
			{
				Deco->SetMaterial(Slot, Tint);
			}
		}
		else if (UMaterialInterface* Material = LIGetTintedMaterial(DecorationColors[Kind]))
		{
			Deco->SetMaterial(0, Material);
		}
		const int32 Fade = FMath::RoundToInt(DecorationCullDistance);
		Deco->SetCullDistances(FMath::RoundToInt(Fade * 0.8f), Fade);
		if (Instances[Kind].Num() > 0)
		{
			Deco->AddInstances(Instances[Kind], /*bShouldReturnIndices*/ false, /*bWorldSpace*/ false);
			Total += Instances[Kind].Num();
		}
	}
	UE_LOG(LogLostIsland, Log, TEXT("Island decoration: %d instances."), Total);
	BuildBackdrop(Heights);
}

void ALIIslandGenerator::BuildBackdrop(const TArray<float>& Heights)
{
	for (UHierarchicalInstancedStaticMeshComponent* Component : BackdropComponents)
	{
		if (Component)
		{
			Component->DestroyComponent();
		}
	}
	BackdropComponents.Reset();
	if (!bGenerateDecorations || BackdropTreeDensity <= 0.f)
	{
		return;
	}

	// The Blender nature pack: four trees, two bushes, three rocks (each keeps its own materials and wind sway).
	static const TCHAR* MeshNames[] = { TEXT("Tree_Pine"), TEXT("Tree_Round"), TEXT("Tree_RoundB"), TEXT("Tree_Birch"),
		TEXT("Bush_Round"), TEXT("Bush_Wide"), TEXT("Rock_Boulder"), TEXT("Rock_Tall"), TEXT("Rock_Flat") };
	constexpr int32 MeshCount = UE_ARRAY_COUNT(MeshNames);
	UStaticMesh* Meshes[MeshCount];
	for (int32 Index = 0; Index < MeshCount; ++Index)
	{
		Meshes[Index] = ULIVisualAssets::LoadOptional<UStaticMesh>(FSoftObjectPath(
			FString::Printf(TEXT("/Game/Art/Nature/SM_%s.SM_%s"), MeshNames[Index], MeshNames[Index])));
		if (!Meshes[Index])
		{
			return; // art not in the project
		}
	}

	TArray<FTransform> Instances[MeshCount];
	FRandomStream Random(static_cast<int32>(HashCombine(GetTypeHash(Seed), 0xF0E57u)));
	const float Half = GetHalfExtent();
	const float Step = 10000.f / FMath::Sqrt(BackdropTreeDensity); // grid spacing in cm for that many per hectare
	const FVector2D WoodsOffset = DetailOffset * 0.37f + FVector2D(41.f, 17.f);

	for (float Y = -Half; Y < Half; Y += Step)
	{
		for (float X = -Half; X < Half; X += Step)
		{
			const FVector2D XY(X + Random.FRandRange(-0.45f, 0.45f) * Step, Y + Random.FRandRange(-0.45f, 0.45f) * Step);
			const float Roll = Random.FRand();
			const float Pick = Random.FRand();
			const float Height = GetMeshHeightAt(Heights, XY);
			const ELIIslandBiome Biome = GetBiomeAt(XY);
			if (Biome == ELIIslandBiome::Ocean || Biome == ELIIslandBiome::Beach || Height < 60.f)
			{
				continue;
			}
			if (bValley && (FMath::Max(FMath::Abs(XY.X), FMath::Abs(XY.Y)) < YardHalfSize + 2500.f
				|| GetRoadWeight(XY) > 0.f || GetFieldWeight(XY) > 0.f))
			{
				continue; // keep the farm, the roads and the fields open
			}
			if (!bValley && Height < HillsMinHeight)
			{
				continue; // the island's own forests and meadows are the harvestable ones
			}
			const float NormalZ = GetNormalAt(XY).Z;
			const float Woods = FMath::PerlinNoise2D(XY / 3200.f + WoodsOffset) + 0.5f * FMath::PerlinNoise2D(XY / 1100.f - WoodsOffset);
			const FVector Ground(XY.X, XY.Y, Height);
			const float Yaw = Random.FRandRange(0.f, 360.f);

			if (NormalZ < 0.62f)
			{
				// Steep: rock outcrops, half buried, the odd one leaning out of the slope.
				if (Roll < 0.35f)
				{
					const int32 Kind = 6 + Random.RandRange(0, 2);
					const float Scale = Random.FRandRange(1.2f, 3.2f);
					Instances[Kind].Add(FTransform(FRotator(Random.FRandRange(-15.f, 15.f), Yaw, Random.FRandRange(-15.f, 15.f)),
						Ground - FVector(0.f, 0.f, 40.f * Scale), FVector(Scale)));
				}
				continue;
			}
			if (Woods > 0.05f && Roll < 0.9f)
			{
				// Woods: pines up high and on the cooler slopes, broadleaf lower down, birch at the edges.
				const float HighUp = FMath::Clamp((Height - HillsMinHeight) / FMath::Max(1.f, HillHeight * 0.5f), 0.f, 1.f);
				int32 Kind = Pick < 0.25f + 0.6f * HighUp ? 0 : (Pick < 0.85f ? 1 + Random.RandRange(0, 1) : 3);
				if (Woods < 0.15f && Pick < 0.5f)
				{
					Kind = 3;
				}
				const float Scale = Random.FRandRange(0.8f, 1.35f);
				Instances[Kind].Add(FTransform(FRotator(0.f, Yaw, 0.f), Ground - FVector(0.f, 0.f, 15.f), FVector(Scale)));
				if (Roll < 0.3f) // undergrowth
				{
					const FVector2D Off = FVector2D(Random.FRandRange(-1.f, 1.f), Random.FRandRange(-1.f, 1.f)) * Step * 0.4f;
					const float BushScale = Random.FRandRange(0.8f, 1.6f);
					Instances[4 + Random.RandRange(0, 1)].Add(FTransform(FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f),
						FVector(XY + Off, GetMeshHeightAt(Heights, XY + Off) - 10.f), FVector(BushScale)));
				}
			}
			else if (Woods > -0.15f && Roll < 0.35f)
			{
				// Thickets and lone trees along the edges of the woods.
				const int32 Kind = Roll < 0.12f ? 1 + Random.RandRange(0, 2) : 4 + Random.RandRange(0, 1);
				const float Scale = Random.FRandRange(0.8f, 1.5f);
				Instances[Kind].Add(FTransform(FRotator(0.f, Yaw, 0.f), Ground - FVector(0.f, 0.f, 10.f), FVector(Scale)));
			}
			else if (Roll < 0.03f)
			{
				const float Scale = Random.FRandRange(0.8f, 1.8f);
				Instances[6 + Random.RandRange(0, 2)].Add(FTransform(FRotator(0.f, Yaw, 0.f), Ground - FVector(0.f, 0.f, 30.f * Scale), FVector(Scale)));
			}
		}
	}

	int32 Total = 0;
	for (int32 Index = 0; Index < MeshCount; ++Index)
	{
		if (Instances[Index].Num() == 0)
		{
			continue;
		}
		UHierarchicalInstancedStaticMeshComponent* Component = NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
		Component->SetupAttachment(TerrainMesh);
		Component->SetStaticMesh(Meshes[Index]);
		Component->SetMobility(EComponentMobility::Movable);
		// Trunks and rocks are solid (their mesh collision); small bushes are not.
		const bool bSolid = Index < 4 || Index >= 6;
		Component->SetCollisionEnabled(bSolid ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
		Component->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		Component->SetCanEverAffectNavigation(false);
		Component->SetCullDistances(Index < 4 ? 0 : 14000, Index < 4 ? 0 : 18000); // trees stay to the horizon
		Component->bAffectDistanceFieldLighting = true;
		Component->RegisterComponent();
		Component->AddInstances(Instances[Index], /*bShouldReturnIndices*/ false, /*bWorldSpace*/ false);
		BackdropComponents.Add(Component);
		Total += Instances[Index].Num();
	}
	UE_LOG(LogLostIsland, Log, TEXT("Island backdrop: %d trees, bushes and rocks."), Total);
}

void ALIIslandGenerator::BuildClouds()
{
	CloudMesh->ClearAllMeshSections();
	if (!bGenerateClouds || CloudCount <= 0)
	{
		return;
	}

	FRandomStream Random(static_cast<int32>(HashCombine(GetTypeHash(Seed), 0xC10Du)));
	const FLinearColor Top(0.97f, 0.97f, 0.98f);
	const FLinearColor Under(0.80f, 0.83f, 0.88f);
	const float Spread = GetIslandRadius() * 1.5f;

	FLILowPolyMesh Clouds;
	for (int32 Index = 0; Index < CloudCount; ++Index)
	{
		const float Angle = Random.FRandRange(0.f, 2.f * PI);
		const float Distance = FMath::Sqrt(Random.FRand()) * Spread;
		const FVector Center(FMath::Cos(Angle) * Distance, FMath::Sin(Angle) * Distance, Random.FRandRange(12000.f, 17000.f));
		const float Size = Random.FRandRange(0.7f, 1.4f);
		const FVector2D Axis(FMath::Cos(Angle + 1.3f), FMath::Sin(Angle + 1.3f)); // clusters stretch sideways

		const int32 Puffs = Random.RandRange(3, 6);
		for (int32 Puff = 0; Puff < Puffs; ++Puff)
		{
			const float Along = (Puff - (Puffs - 1) * 0.5f) * 650.f * Size;
			const FVector Offset(Axis.X * Along + Random.FRandRange(-250.f, 250.f), Axis.Y * Along + Random.FRandRange(-250.f, 250.f), Random.FRandRange(-120.f, 220.f));
			const float R = Random.FRandRange(550.f, 900.f) * Size * (Puff == Puffs / 2 ? 1.25f : 1.f);
			Clouds.AddBlob(FTransform(Center + Offset), FVector(R, R * 0.85f, R * 0.45f), 0.15f, Random, Under, &Top, -0.1f);
		}
	}
	Clouds.ApplyTo(CloudMesh);
}

bool ALIIslandGenerator::BuildSmoothTerrain(const TArray<float>& Heights)
{
	// Photo textures (Starter Content) when available: vertex colours then hold blend weights, not colours.
	UMaterialInterface* TexturedMaterial = LIGetTexturedTerrainMaterial();
	UMaterialInterface* Material = TexturedMaterial ? TexturedMaterial : LIGetVertexColorMaterial();
	if (!Material)
	{
		return false;
	}

	const int32 N = GridResolution;
	const int32 Stride = N + 1;
	const float Half = GetHalfExtent();

	TArray<FVector> Vertices;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FVector2D> Overlay; // UV1: gravel and mud weights (textured material only)
	TArray<int32> Triangles;
	Vertices.Reserve(Stride * Stride);
	Normals.Reserve(Stride * Stride);
	UVs.Reserve(Stride * Stride);
	Colors.Reserve(Stride * Stride);
	Triangles.Reserve(N * N * 6);

	// Shared grid vertices: smooth normals from the neighbouring heights, colour per vertex so biomes blend.
	for (int32 Y = 0; Y <= N; ++Y)
	{
		for (int32 X = 0; X <= N; ++X)
		{
			const int32 X0 = FMath::Max(X - 1, 0);
			const int32 X1 = FMath::Min(X + 1, N);
			const int32 Y0 = FMath::Max(Y - 1, 0);
			const int32 Y1 = FMath::Min(Y + 1, N);
			const float SlopeX = (Heights[Y * Stride + X1] - Heights[Y * Stride + X0]) / ((X1 - X0) * CellSize);
			const float SlopeY = (Heights[Y1 * Stride + X] - Heights[Y0 * Stride + X]) / ((Y1 - Y0) * CellSize);
			const FVector Normal = FVector(-SlopeX, -SlopeY, 1.f).GetSafeNormal();

			const float Height = Heights[Y * Stride + X];
			const FVector2D XY(-Half + X * CellSize, -Half + Y * CellSize);
			Vertices.Add(FVector(XY.X, XY.Y, Height));
			Normals.Add(Normal);
			UVs.Add(XY / 1000.f);

			if (TexturedMaterial)
			{
				const FLinearColor Weights = GetTerrainBlendWeights(XY, Height, Normal.Z);
				Colors.Add(Weights);
				Overlay.Add(GetTerrainOverlayWeights(XY, Weights));
			}
			else if (Height < 0.f)
			{
				// Seabed: wet sand at the waterline darkening with depth (seen through the translucent sea).
				const float DepthAlpha = FMath::Clamp(-Height / 700.f, 0.f, 1.f);
				const FLinearColor WetSand(SandColor.R * 0.78f, SandColor.G * 0.76f, SandColor.B * 0.70f, 1.f);
				Colors.Add(FMath::Lerp(WetSand, DeepSeabedColor, DepthAlpha));
			}
			else
			{
				Colors.Add(GetSurfaceColor(XY, Normal.Z));
			}
		}
	}

	// Same alternating diagonal as the faceted mesh and GetMeshHeightAt; Unreal front faces point up when
	// CrossProduct(B - A, C - A) points down.
	auto AddTriangle = [&](int32 A, int32 B, int32 C)
	{
		const FVector Cross = FVector::CrossProduct(Vertices[B] - Vertices[A], Vertices[C] - Vertices[A]);
		if ((Cross.Z > 0.f) != bFlipWinding)
		{
			Swap(B, C);
		}
		Triangles.Add(A);
		Triangles.Add(B);
		Triangles.Add(C);
	};
	for (int32 Y = 0; Y < N; ++Y)
	{
		for (int32 X = 0; X < N; ++X)
		{
			const int32 I00 = Y * Stride + X;
			const int32 I10 = I00 + 1;
			const int32 I01 = I00 + Stride;
			const int32 I11 = I01 + 1;
			if (((X + Y) & 1) == 0)
			{
				AddTriangle(I00, I10, I11);
				AddTriangle(I00, I11, I01);
			}
			else
			{
				AddTriangle(I00, I10, I01);
				AddTriangle(I10, I11, I01);
			}
		}
	}

	TerrainMesh->ClearAllMeshSections();
	const TArray<FProcMeshTangent> NoTangents;
	if (Overlay.Num() == UVs.Num())
	{
		const TArray<FVector2D> NoUVs;
		TerrainMesh->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, UVs, Overlay, NoUVs, NoUVs, Colors, NoTangents,
			/*bCreateCollision*/ true, /*bSRGBConversion*/ false);
	}
	else
	{
		TerrainMesh->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, UVs, Colors, NoTangents,
			/*bCreateCollision*/ true, /*bSRGBConversion*/ false);
	}
	TerrainMesh->SetMaterial(0, Material);
	UE_LOG(LogLostIsland, Verbose, TEXT("Smooth terrain: %d vertices, %d triangles."), Vertices.Num(), Triangles.Num() / 3);
	return true;
}

FVector2D ALIIslandGenerator::GetTerrainOverlayWeights(const FVector2D& LocalXY, const FLinearColor& BaseWeights) const
{
	auto Noise = [this, &LocalXY](float Scale, float Seed)
	{
		return FMath::PerlinNoise2D(LocalXY / Scale + DetailOffset * Seed); // about -0.5..0.5
	};
	// Scree: loose stones where bare rock meets the ground below it (the rock/ground transition band).
	float Gravel = FMath::Clamp(BaseWeights.G * (1.f - BaseWeights.G) * 4.f, 0.f, 1.f) * FMath::Clamp(0.55f + Noise(600.f, 0.71f) * 1.2f, 0.f, 1.f);
	// Wet hollows on the forest floor.
	float Mud = BaseWeights.A * FMath::Clamp(Noise(520.f, 1.37f) * 1.8f - 0.3f, 0.f, 0.75f);
	if (bValley)
	{
		const float Road = GetRoadWeight(LocalXY);
		const float Yard = GetYardWeight(LocalXY);
		// The yard: packed gravel with worn, dusty patches; the tracks: gravel in streaks and muddy ruts.
		Gravel = FMath::Max(Gravel, Yard * FMath::Clamp(0.7f + Noise(700.f, 2.13f) * 1.3f, 0.f, 1.f));
		Gravel = FMath::Max(Gravel, Road * FMath::Clamp(0.25f + Noise(450.f, 0.37f) * 1.4f, 0.f, 0.9f));
		Mud = FMath::Max(Mud, Road * FMath::Clamp(0.15f + Noise(380.f, 3.03f) * 1.6f, 0.f, 0.85f));
		Mud = FMath::Max(Mud, Yard * FMath::Clamp(Noise(330.f, 1.11f) * 1.4f - 0.25f, 0.f, 0.4f));
	}
	return FVector2D(Gravel, Mud);
}

FLinearColor ALIIslandGenerator::GetTerrainBlendWeights(const FVector2D& LocalXY, float Height, float NormalZ) const
{
	// R = grass, G = rock, B = sand, A = forest floor (see LIGetTexturedTerrainMaterial).
	float Rock = 1.f - FMath::SmoothStep(GetRockSlopeNormalZ() - 0.06f, GetRockSlopeNormalZ() + 0.08f, NormalZ); // steep -> rock
	if (Height > HillsMinHeight)
	{
		// High ground: grass with outcrops of bare rock in patches (not one grey cap over every hill).
		const float HighGround = FMath::SmoothStep(HillsMinHeight, HillsMinHeight + HillHeight * 0.35f, Height);
		const float Outcrop = FMath::Clamp(0.25f + 0.9f * FMath::PerlinNoise2D(LocalXY / 2300.f + DetailOffset * 0.53f)
			+ 0.4f * FMath::PerlinNoise2D(LocalXY / 700.f - DetailOffset * 0.29f), 0.f, 1.f);
		Rock = FMath::Max(Rock, HighGround * Outcrop * 0.75f);
	}
	if (Height < -250.f)
	{
		Rock = FMath::Max(Rock, FMath::SmoothStep(250.f, 900.f, -Height) * 0.7f); // deep seabed: stony
	}

	const float Sand = Height < BeachMaxHeight
		? 1.f - FMath::SmoothStep(BeachMaxHeight * 0.55f, BeachMaxHeight, Height)
		: 0.f;

	const FVector2D N = LocalXY / GetIslandRadius();
	const float ForestNoise = Fbm(N * ForestNoiseFrequency + ForestOffset, 3);
	const float Forest = FMath::SmoothStep(ForestThreshold - 0.06f, ForestThreshold + 0.06f, ForestNoise);

	const float Land = (1.f - Rock) * (1.f - Sand);
	// Worn patches of bare soil in open grass, so meadows are not one even carpet.
	const float Worn = FMath::Clamp(FMath::PerlinNoise2D(LocalXY / 900.f + DetailOffset * 1.91f) * 1.6f - 0.35f, 0.f, 0.45f);
	const float Grass = Land * (1.f - Forest) * (1.f - Worn);
	FLinearColor Weights(Grass, Rock, (1.f - Rock) * Sand, Land * Forest + Land * (1.f - Forest) * Worn);
	if (bValley)
	{
		// Roads read as bare forest-floor earth, the yard as packed earth and gravel.
		const float Road = GetRoadWeight(LocalXY);
		const float Yard = GetYardWeight(LocalXY) * 0.8f;
		const float Bare = FMath::Max(Road, Yard);
		Weights = FMath::Lerp(Weights, FLinearColor(0.f, Yard * 0.3f, 0.35f, 0.65f - Yard * 0.3f), Bare); // packed earth: dirt, some sand, gravel in the yard
	}
	const float Sum = Weights.R + Weights.G + Weights.B + Weights.A;
	if (Sum > KINDA_SMALL_NUMBER)
	{
		Weights.R /= Sum;
		Weights.G /= Sum;
		Weights.B /= Sum;
		Weights.A /= Sum;
	}
	return Weights;
}

