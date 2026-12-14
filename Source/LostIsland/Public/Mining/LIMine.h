// Copyright LOST ISLAND Team. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Mining/LIMineTypes.h"
#include "LIMine.generated.h"

class UMaterialInterface;
class UProceduralMeshComponent;

/** One block of the mine. */
struct FLIMineCell
{
	ELIRock Rock = ELIRock::Air;
	bool bHasVein = false;
	FLIVein Vein;
	/** Ore is only visible once a cave or a dug tunnel exposes it. Seen ore counts as discovered. */
	bool bSeen = false;
};

/** What one dig produced. */
struct FLIDigResult
{
	bool bDug = false;
	FLIMineCell Removed;
	/** Ore that became visible because this block was removed. */
	TArray<FLIVein> Revealed;
};

/**
 * A block mine: a grid of soil, rock, ore and caves that the player digs out, with a sell station on the surface.
 * The mesh is built at runtime with ProceduralMeshComponent, so nothing has to be imported.
 *
 * Phase 1 limits: one fixed grid per level, bare hands only, digging is local (not replicated yet).
 * Place one ALIMine in a level; the mining component finds it.
 */
UCLASS(BlueprintType)
class LOSTISLAND_API ALIMine : public AActor
{
	GENERATED_BODY()

public:
	/** Grid size in cells. X and Z run across the ground, Y is the row (0 = the bottom). */
	static constexpr int32 SizeX = 40;
	static constexpr int32 SizeZ = 40;
	static constexpr int32 Height = 24;
	/** Solid ground is below this row; the top of the ground is at this row. */
	static constexpr int32 SurfaceRow = 12;
	/** Sell station footprint, in cells, max values exclusive. */
	static constexpr int32 StationMinX = 25;
	static constexpr int32 StationMaxX = 31;
	static constexpr int32 StationMinZ = 3;
	static constexpr int32 StationMaxZ = 9;
	/** Cell size in centimetres. */
	static constexpr float CellCm = 100.f;
	/** Where a player who spawns the mine starts, in cells (X, Z) on the surface. Within reach of the station. */
	static constexpr float StartX = 23.5f;
	static constexpr float StartZ = 6.f;

	ALIMine();

	/** Same seed, same mine. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mining")
	int32 Seed = 2026;

	/** A material that reads vertex colour. Set it in the editor; empty falls back to the engine default. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mining")
	TObjectPtr<UMaterialInterface> CellMaterial;

	virtual void BeginPlay() override;

	/** Removes the block at a cell if it can be dug. Returns what came out and which ore was revealed. */
	FLIDigResult DigCell(FIntVector Cell);

	/** First solid block along a world-space ray. OutNormal points back toward the ray origin. */
	bool Raycast(const FVector& WorldStart, const FVector& WorldDir, float MaxCm, FIntVector& OutCell, FIntVector& OutNormal) const;

	/** The cell, or null when the cell is outside the mine. */
	const FLIMineCell* GetCell(FIntVector Cell) const;

	bool IsInside(FIntVector Cell) const;

	/** Distance in cm from a world point to the sell station's footprint. Zero when above it. */
	float DistanceToStation(const FVector& WorldPoint) const;

	/** Whole metres below the ground for a row. */
	static int32 DepthOfRow(int32 Row) { return SurfaceRow - Row; }

	/** Metres below the ground at a world point (0 on or above the ground). */
	int32 DepthAt(const FVector& WorldPoint) const;

	/** Colour of the highest solid block in column (X, Z), for the minimap. Sky colour when nothing is solid. */
	FLinearColor GetTopColor(int32 X, int32 Z) const;

	/** Grid column (X, Z) under a world point. False when the point is outside the mine footprint. */
	bool WorldToColumn(const FVector& WorldPoint, int32& OutX, int32& OutZ) const;

	/** Mine origin that puts a standing player (feet at WorldFeet) on the surface at the start cell. */
	static FVector OriginFromStartFeet(const FVector& WorldFeet)
	{
		return WorldFeet - FVector(StartX * CellCm, StartZ * CellCm, SurfaceRow * CellCm);
	}

private:
	void Generate();
	void RebuildMesh();
	void RebuildTopColors();
	int32 IndexOf(FIntVector Cell) const;
	bool Occludes(FIntVector Cell) const;

	TArray<FLIMineCell> Cells;

	/** Minimap colours, one per column, index X + Z * SizeX. Rebuilt with the mesh. */
	TArray<FLinearColor> TopColors;

	UPROPERTY(VisibleAnywhere, Category = "Mining")
	TObjectPtr<UProceduralMeshComponent> MeshComp;
};
