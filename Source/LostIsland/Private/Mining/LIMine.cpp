// Copyright LOST ISLAND Team. All Rights Reserved.

#include "Mining/LIMine.h"

#include "ProceduralMeshComponent.h"
#include "Visuals/LILowPolyMesh.h"

namespace
{
	/** Stable hash to [0,1). The same inputs always give the same value, so a seed always gives the same mine. */
	float Hash(int32 X, int32 Y, int32 Z, uint32 Salt)
	{
		uint32 H = static_cast<uint32>(X) * 0x9E3779B1u ^ static_cast<uint32>(Y) * 0x85EBCA77u
			^ static_cast<uint32>(Z) * 0xC2B2AE3Du ^ Salt * 0x27D4EB2Fu;
		H ^= H >> 15;
		H *= 0x2C1B3C6Du;
		H ^= H >> 12;
		H *= 0x297A2D39u;
		H ^= H >> 15;
		return static_cast<float>(H >> 8) / 16777216.f;
	}

	struct FOreChance
	{
		ELIOre Ore;
		int32 MinDepth;
		int32 MaxDepth;
		float Chance;
	};

	/** Depth ranges and chances. Deeper rock holds the rarer ore. Diamonds only from 9 m down. */
	constexpr FOreChance OreTable[] =
	{
		{ ELIOre::Diamond, 9,  99, 0.004f },
		{ ELIOre::Gold,    4,  99, 0.020f },
		{ ELIOre::Silver,  5,  99, 0.015f },
		{ ELIOre::Copper,  3,  99, 0.030f },
		{ ELIOre::Iron,    2,  99, 0.050f },
		{ ELIOre::Coal,    1,   6, 0.050f },
	};

	/** Neighbour steps in grid space (X, row, Z). */
	const FIntVector Neighbours[6] =
	{
		FIntVector(1, 0, 0), FIntVector(-1, 0, 0),
		FIntVector(0, 1, 0), FIntVector(0, -1, 0),
		FIntVector(0, 0, 1), FIntVector(0, 0, -1),
	};

	/** Grid space (X, row, Z) to Unreal space (X, Y, Z): swaps row and Z. Used both ways, it is its own inverse. */
	FVector SwapRowAndZ(const FVector& V)
	{
		return FVector(V.X, V.Z, V.Y);
	}

	ELIRock LayerRock(int32 Depth, int32 X, int32 Z, uint32 Salt)
	{
		if (Depth == 1)
		{
			return Hash(X, 0, Z, Salt + 1) < 0.25f ? ELIRock::Sand : ELIRock::Dirt;
		}
		if (Depth == 2)
		{
			return ELIRock::Dirt;
		}
		if (Depth <= 5)
		{
			return ELIRock::SoftRock;
		}
		if (Depth <= 9)
		{
			return ELIRock::HardRock;
		}
		return ELIRock::DenseStone;
	}

	bool PickVein(int32 Depth, int32 X, int32 Row, int32 Z, uint32 Salt, FLIVein& Out)
	{
		const float Roll = Hash(X, Row, Z, Salt);
		// Deposits come in clumps: a 4-cell block is either rich or poor.
		const float Cluster = Hash(X / 4, Row / 4, Z / 4, Salt + 11) > 0.45f ? 2.2f : 0.3f;
		float Cumulative = 0.f;
		for (const FOreChance& Entry : OreTable)
		{
			if (Depth < Entry.MinDepth || Depth > Entry.MaxDepth)
			{
				continue;
			}
			Cumulative += Entry.Chance * Cluster;
			if (Roll < Cumulative)
			{
				Out.Ore = Entry.Ore;
				const float P = Hash(X, Row, Z, Salt + 3);
				Out.Purity = Entry.Ore == ELIOre::Diamond
					? 60 + FMath::FloorToInt(P * 40.f)
					: 20 + FMath::FloorToInt(P * 75.f);
				return true;
			}
		}
		return false;
	}
}

ALIMine::ALIMine()
{
	PrimaryActorTick.bCanEverTick = false;
	MeshComp = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("MineMesh"));
	RootComponent = MeshComp;
}

void ALIMine::BeginPlay()
{
	Super::BeginPlay();
	if (!CellMaterial)
	{
		CellMaterial = LIGetVertexColorMaterial(); // null outside the editor: engine default
	}
	Generate();
	RebuildMesh();
}

void ALIMine::Generate()
{
	Cells.Init(FLIMineCell(), SizeX * SizeZ * Height);
	const uint32 Salt = static_cast<uint32>(Seed);

	// Ground below the surface: layers by depth, ore in the rock, and some natural caves.
	for (int32 Row = 0; Row < SurfaceRow; ++Row)
	{
		for (int32 Z = 0; Z < SizeZ; ++Z)
		{
			for (int32 X = 0; X < SizeX; ++X)
			{
				const int32 Depth = DepthOfRow(Row);
				FLIMineCell& Cell = Cells[IndexOf(FIntVector(X, Row, Z))];
				Cell.Rock = LayerRock(Depth, X, Z, Salt);
				if (Cell.Rock != ELIRock::Dirt && Cell.Rock != ELIRock::Sand)
				{
					Cell.bHasVein = PickVein(Depth, X, Row, Z, Salt, Cell.Vein);
				}
				if (Depth >= 2 && Hash(X / 3, Row / 3, Z / 3, Salt + 5) > 0.93f)
				{
					Cell = FLIMineCell();
				}
			}
		}
	}

	// The sell station: concrete walls with a bright roof, standing on the ground.
	for (int32 Row = SurfaceRow; Row < SurfaceRow + 3; ++Row)
	{
		for (int32 Z = StationMinZ; Z < StationMaxZ; ++Z)
		{
			for (int32 X = StationMinX; X < StationMaxX; ++X)
			{
				FLIMineCell& Cell = Cells[IndexOf(FIntVector(X, Row, Z))];
				Cell = FLIMineCell();
				Cell.Rock = Row == SurfaceRow + 2 ? ELIRock::Station : ELIRock::Concrete;
			}
		}
	}

	// Ore that touches open air is visible from the start.
	for (int32 Row = 0; Row < Height; ++Row)
	{
		for (int32 Z = 0; Z < SizeZ; ++Z)
		{
			for (int32 X = 0; X < SizeX; ++X)
			{
				const FIntVector Cell(X, Row, Z);
				FLIMineCell& Block = Cells[IndexOf(Cell)];
				if (!Block.bHasVein)
				{
					continue;
				}
				for (const FIntVector& Step : Neighbours)
				{
					const FIntVector N = Cell + Step;
					if (IsInside(N) && Cells[IndexOf(N)].Rock == ELIRock::Air)
					{
						Block.bSeen = true;
						break;
					}
				}
			}
		}
	}
}

int32 ALIMine::IndexOf(FIntVector Cell) const
{
	return (Cell.Y * SizeZ + Cell.Z) * SizeX + Cell.X;
}

bool ALIMine::IsInside(FIntVector Cell) const
{
	return Cell.X >= 0 && Cell.X < SizeX && Cell.Y >= 0 && Cell.Y < Height && Cell.Z >= 0 && Cell.Z < SizeZ;
}

const FLIMineCell* ALIMine::GetCell(FIntVector Cell) const
{
	return IsInside(Cell) ? &Cells[IndexOf(Cell)] : nullptr;
}

FLIDigResult ALIMine::DigCell(FIntVector Cell)
{
	FLIDigResult Result;
	if (!IsInside(Cell))
	{
		return Result;
	}

	FLIMineCell& Block = Cells[IndexOf(Cell)];
	if (LIMining::Hardness(Block.Rock) < 0.f)
	{
		return Result; // air, concrete or the station roof
	}

	Result.bDug = true;
	Result.Removed = Block;
	Block = FLIMineCell();

	// The new hole exposes the ore next to it.
	for (const FIntVector& Step : Neighbours)
	{
		const FIntVector N = Cell + Step;
		if (!IsInside(N))
		{
			continue;
		}
		FLIMineCell& Near = Cells[IndexOf(N)];
		if (Near.bHasVein && !Near.bSeen)
		{
			Near.bSeen = true;
			Result.Revealed.Add(Near.Vein);
		}
	}

	RebuildMesh();
	return Result;
}

bool ALIMine::Raycast(const FVector& WorldStart, const FVector& WorldDir, float MaxCm, FIntVector& OutCell, FIntVector& OutNormal) const
{
	// Work in cell units, grid space. Walk the cells the ray crosses (Amanatides and Woo).
	const FVector Origin = SwapRowAndZ(WorldStart - GetActorLocation()) / CellCm;
	const FVector Dir = SwapRowAndZ(WorldDir).GetSafeNormal();
	if (Dir.IsNearlyZero())
	{
		return false;
	}
	const float MaxSteps = MaxCm / CellCm;

	const float O[3] = { static_cast<float>(Origin.X), static_cast<float>(Origin.Y), static_cast<float>(Origin.Z) };
	const float D[3] = { static_cast<float>(Dir.X), static_cast<float>(Dir.Y), static_cast<float>(Dir.Z) };
	int32 Cell[3] = { FMath::FloorToInt(O[0]), FMath::FloorToInt(O[1]), FMath::FloorToInt(O[2]) };
	int32 Step[3];
	float TMax[3];
	float TDelta[3];
	for (int32 A = 0; A < 3; ++A)
	{
		Step[A] = D[A] > 0.f ? 1 : (D[A] < 0.f ? -1 : 0);
		if (Step[A] == 0)
		{
			TMax[A] = BIG_NUMBER;
			TDelta[A] = BIG_NUMBER;
		}
		else
		{
			const float Boundary = Cell[A] + (Step[A] > 0 ? 1.f : 0.f);
			TMax[A] = (Boundary - O[A]) / D[A];
			TDelta[A] = FMath::Abs(1.f / D[A]);
		}
	}

	for (int32 Iter = 0; Iter < 256; ++Iter)
	{
		int32 A = 0;
		if (TMax[1] < TMax[A]) { A = 1; }
		if (TMax[2] < TMax[A]) { A = 2; }
		if (TMax[A] > MaxSteps)
		{
			return false;
		}
		Cell[A] += Step[A];
		TMax[A] += TDelta[A];

		const FIntVector Hit(Cell[0], Cell[1], Cell[2]);
		if (!IsInside(Hit))
		{
			// Outside the grid so far: keep walking, the ray may enter the mine later.
			continue;
		}
		if (LIMining::IsSolid(Cells[IndexOf(Hit)].Rock))
		{
			int32 N[3] = { 0, 0, 0 };
			N[A] = -Step[A];
			OutCell = Hit;
			OutNormal = FIntVector(N[0], N[1], N[2]);
			return true;
		}
	}
	return false;
}

float ALIMine::DistanceToStation(const FVector& WorldPoint) const
{
	const FVector G = SwapRowAndZ(WorldPoint - GetActorLocation()) / CellCm;
	const double DX = FMath::Max(0.0, FMath::Max(static_cast<double>(StationMinX) - G.X, G.X - static_cast<double>(StationMaxX)));
	const double DZ = FMath::Max(0.0, FMath::Max(static_cast<double>(StationMinZ) - G.Z, G.Z - static_cast<double>(StationMaxZ)));
	return static_cast<float>(FMath::Sqrt(DX * DX + DZ * DZ) * CellCm);
}

int32 ALIMine::DepthAt(const FVector& WorldPoint) const
{
	const FVector G = SwapRowAndZ(WorldPoint - GetActorLocation()) / CellCm;
	return FMath::Max(0, DepthOfRow(FMath::FloorToInt(G.Y)));
}

bool ALIMine::Occludes(FIntVector Cell) const
{
	if (Cell.Y < 0)
	{
		return true; // the floor of the mine
	}
	if (!IsInside(Cell))
	{
		return false; // open sides and open sky
	}
	return LIMining::IsSolid(Cells[IndexOf(Cell)].Rock);
}

void ALIMine::RebuildTopColors()
{
	TopColors.SetNumUninitialized(SizeX * SizeZ);
	for (int32 Z = 0; Z < SizeZ; ++Z)
	{
		for (int32 X = 0; X < SizeX; ++X)
		{
			FLinearColor Color(0.05f, 0.07f, 0.10f); // sky: nothing solid above
			for (int32 Row = Height - 1; Row >= 0; --Row)
			{
				const FLIMineCell& Cell = Cells[IndexOf(FIntVector(X, Row, Z))];
				if (LIMining::IsSolid(Cell.Rock))
				{
					Color = (Cell.bHasVein && Cell.bSeen) ? LIMining::OreColor(Cell.Vein.Ore) : LIMining::RockColor(Cell.Rock);
					break;
				}
			}
			TopColors[X + Z * SizeX] = Color;
		}
	}
}

FLinearColor ALIMine::GetTopColor(int32 X, int32 Z) const
{
	if (X < 0 || X >= SizeX || Z < 0 || Z >= SizeZ || !TopColors.IsValidIndex(X + Z * SizeX))
	{
		return FLinearColor::Black;
	}
	return TopColors[X + Z * SizeX];
}

bool ALIMine::WorldToColumn(const FVector& WorldPoint, int32& OutX, int32& OutZ) const
{
	const FVector G = SwapRowAndZ(WorldPoint - GetActorLocation()) / CellCm;
	OutX = FMath::FloorToInt(G.X);
	OutZ = FMath::FloorToInt(G.Z);
	return OutX >= 0 && OutX < SizeX && OutZ >= 0 && OutZ < SizeZ;
}

void ALIMine::RebuildMesh()
{
	RebuildTopColors();

	// One quad per exposed side. Corners are in grid space, counter-clockwise seen from outside.
	struct FFace
	{
		FIntVector Step;
		FVector Normal;
		FVector Corners[4];
		float Shade;
	};
	static const FFace Faces[6] =
	{
		{ FIntVector(1, 0, 0),  FVector(1, 0, 0),  { FVector(1, 0, 0), FVector(1, 1, 0), FVector(1, 1, 1), FVector(1, 0, 1) }, 0.80f },
		{ FIntVector(-1, 0, 0), FVector(-1, 0, 0), { FVector(0, 0, 1), FVector(0, 1, 1), FVector(0, 1, 0), FVector(0, 0, 0) }, 0.80f },
		{ FIntVector(0, 1, 0),  FVector(0, 1, 0),  { FVector(0, 1, 0), FVector(0, 1, 1), FVector(1, 1, 1), FVector(1, 1, 0) }, 1.00f },
		{ FIntVector(0, -1, 0), FVector(0, -1, 0), { FVector(0, 0, 0), FVector(1, 0, 0), FVector(1, 0, 1), FVector(0, 0, 1) }, 0.50f },
		{ FIntVector(0, 0, 1),  FVector(0, 0, 1),  { FVector(1, 0, 1), FVector(1, 1, 1), FVector(0, 1, 1), FVector(0, 0, 1) }, 0.90f },
		{ FIntVector(0, 0, -1), FVector(0, 0, -1), { FVector(0, 0, 0), FVector(0, 1, 0), FVector(1, 1, 0), FVector(1, 0, 0) }, 0.90f },
	};

	// Ambient occlusion: a corner with solid blocks next to it is darker, so pits and corners read as depth.
	auto SetAxis = [](FIntVector& Vec, int32 Axis, int32 Value)
	{
		if (Axis == 0) { Vec.X = Value; }
		else if (Axis == 1) { Vec.Y = Value; }
		else { Vec.Z = Value; }
	};
	auto CornerOcclusion = [this, &SetAxis](const FIntVector& Layer, const FVector& Corner, int32 AxisB, int32 AxisC) -> float
	{
		FIntVector DB(0, 0, 0);
		FIntVector DC(0, 0, 0);
		SetAxis(DB, AxisB, Corner[AxisB] > 0.5 ? 1 : -1);
		SetAxis(DC, AxisC, Corner[AxisC] > 0.5 ? 1 : -1);
		const int32 Side1 = Occludes(Layer + DB) ? 1 : 0;
		const int32 Side2 = Occludes(Layer + DC) ? 1 : 0;
		const int32 Diagonal = Occludes(Layer + DB + DC) ? 1 : 0;
		const int32 Light = (Side1 && Side2) ? 0 : 3 - (Side1 + Side2 + Diagonal);
		return 0.42f + 0.58f * (Light / 3.f);
	};

	TArray<FVector> Vertices;
	TArray<int32> Triangles;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	const uint32 Salt = static_cast<uint32>(Seed);

	for (int32 Row = 0; Row < Height; ++Row)
	{
		for (int32 Z = 0; Z < SizeZ; ++Z)
		{
			for (int32 X = 0; X < SizeX; ++X)
			{
				const FIntVector Cell(X, Row, Z);
				const FLIMineCell& Block = Cells[IndexOf(Cell)];
				if (!LIMining::IsSolid(Block.Rock))
				{
					continue;
				}
				// Ore is only shown once discovered; before that the block looks like plain rock.
				const FLinearColor Base = (Block.bHasVein && Block.bSeen)
					? LIMining::OreColor(Block.Vein.Ore)
					: LIMining::RockColor(Block.Rock);
				const float Variation = 0.92f + 0.16f * Hash(X, Row, Z, Salt + 9);

				for (const FFace& Face : Faces)
				{
					if (Occludes(Cell + Face.Step))
					{
						continue;
					}
					const int32 First = Vertices.Num();
					const FLinearColor Shaded = Base * (Variation * Face.Shade);
					const int32 Axis = Face.Step.X != 0 ? 0 : (Face.Step.Y != 0 ? 1 : 2);
					const int32 AxisB = (Axis + 1) % 3;
					const int32 AxisC = (Axis + 2) % 3;
					for (const FVector& Corner : Face.Corners)
					{
						const float Ao = CornerOcclusion(Cell + Face.Step, Corner, AxisB, AxisC);
						Vertices.Add(SwapRowAndZ(FVector(X + Corner.X, Row + Corner.Y, Z + Corner.Z)) * CellCm);
						Normals.Add(SwapRowAndZ(Face.Normal));
						UVs.Add(FVector2D(0.f, 0.f));
						Colors.Add(FLinearColor(Shaded.R * Ao, Shaded.G * Ao, Shaded.B * Ao, 1.f));
						Tangents.Add(FProcMeshTangent(1.f, 0.f, 0.f));
					}
					// Unreal treats clockwise as the front face, so the order is reversed here.
					Triangles.Append({ First, First + 2, First + 1, First, First + 3, First + 2 });
				}
			}
		}
	}

	MeshComp->ClearAllMeshSections();
	MeshComp->CreateMeshSection_LinearColor(0, Vertices, Triangles, Normals, UVs, Colors, Tangents, true);
	if (CellMaterial)
	{
		MeshComp->SetMaterial(0, CellMaterial);
	}
}
