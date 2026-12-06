// Copyright LOST ISLAND Team. All Rights Reserved.

#include "Visuals/LIVisualAssets.h"

#include "LostIsland.h"
#include "Misc/PackageName.h"

ULIVisualAssets::ULIVisualAssets()
{
	// Own tileable ground and water textures, painted in Blender (Tools/Blender/make_textures.py).
	const TCHAR* Textures = TEXT("/Game/Art/Terrain/");
	auto Texture = [Textures](const TCHAR* Name)
	{
		return FSoftObjectPath(FString::Printf(TEXT("%s%s.%s"), Textures, Name, Name));
	};
	GrassColorTexture        = Texture(TEXT("T_LI_Grass_D"));
	GrassNormalTexture       = Texture(TEXT("T_LI_Grass_N"));
	ForestFloorColorTexture  = Texture(TEXT("T_LI_ForestFloor_D"));
	ForestFloorNormalTexture = Texture(TEXT("T_LI_ForestFloor_N"));
	RockColorTexture         = Texture(TEXT("T_LI_Rock_D"));
	RockNormalTexture        = Texture(TEXT("T_LI_Rock_N"));
	SandColorTexture         = Texture(TEXT("T_LI_Sand_D"));
	SandNormalTexture        = Texture(TEXT("T_LI_Sand_N"));
	GravelColorTexture       = Texture(TEXT("T_LI_Gravel_D"));
	GravelNormalTexture      = Texture(TEXT("T_LI_Gravel_N"));
	MudColorTexture          = Texture(TEXT("T_LI_Mud_D"));
	MudNormalTexture         = Texture(TEXT("T_LI_Mud_N"));
	MacroVariationTexture    = Texture(TEXT("T_LI_Macro"));
	WaterNormalTexture       = Texture(TEXT("T_LI_Water_N"));

	// Starter Content (Add Feature or Content Pack -> Content -> Starter Content), optional.
	const TCHAR* Materials = TEXT("/Game/StarterContent/Materials/");
	auto Material = [Materials](const TCHAR* Name)
	{
		return FSoftObjectPath(FString::Printf(TEXT("%s%s.%s"), Materials, Name, Name));
	};
	WoodMaterial     = Material(TEXT("M_Wood_Pine"));
	DarkWoodMaterial = Material(TEXT("M_Wood_Walnut"));
	MetalMaterial    = Material(TEXT("M_Metal_Brushed_Nickel"));
	RustMaterial     = Material(TEXT("M_Metal_Rust"));

	// Own low-poly nature pack, built in Blender (Tools/Blender/make_nature.py, imported by import_art.py).
	const TCHAR* Nature = TEXT("/Game/Art/Nature/");
	auto NatureMesh = [Nature](const TCHAR* Name)
	{
		return FSoftObjectPath(FString::Printf(TEXT("%sSM_%s.SM_%s"), Nature, Name, Name));
	};
	for (const TCHAR* Name : { TEXT("Tree_Round"), TEXT("Tree_RoundB"), TEXT("Tree_Pine"), TEXT("Tree_Birch") })
	{
		TreeMeshes.Add(NatureMesh(Name));
	}
	for (const TCHAR* Name : { TEXT("Rock_Boulder"), TEXT("Rock_Flat"), TEXT("Rock_Tall") })
	{
		RockMeshes.Add(NatureMesh(Name));
	}
	BushMeshes.Add(NatureMesh(TEXT("Bush_Round")));
	BushMeshes.Add(NatureMesh(TEXT("Bush_Wide")));
	GrassMeshes.Add(NatureMesh(TEXT("Grass_Clump")));

	// Third Person (Add Feature or Content Pack -> Blueprint -> Third Person). In UE 5.8 the files come from
	// Templates/TemplateResources/High/Characters/Content (mounted as /Game/Characters); paths verified on 5.8.4.
	CharacterMesh = FSoftObjectPath(TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
	CharacterAnimClass = FSoftClassPath(TEXT("/Game/Characters/Mannequins/Anims/Unarmed/ABP_Unarmed.ABP_Unarmed_C"));
}

UObject* ULIVisualAssets::LoadOptional(const FSoftObjectPath& Path)
{
	if (Path.IsNull())
	{
		return nullptr;
	}

	static TMap<FSoftObjectPath, TWeakObjectPtr<UObject>> Loaded;
	static TSet<FSoftObjectPath> Missing;

	if (const TWeakObjectPtr<UObject>* Found = Loaded.Find(Path))
	{
		if (Found->IsValid())
		{
			return Found->Get();
		}
	}
	if (Missing.Contains(Path))
	{
		return nullptr;
	}

	// Check the package first so missing optional content doesn't spam "failed to load" warnings.
	UObject* Asset = nullptr;
	if (FPackageName::DoesPackageExist(Path.GetLongPackageName()))
	{
		Asset = Path.TryLoad();
	}
	if (!Asset)
	{
		Missing.Add(Path);
		UE_LOG(LogLostIsland, Log, TEXT("Optional visual asset not in the project: %s"), *Path.ToString());
		return nullptr;
	}

	Loaded.Add(Path, Asset);
	return Asset;
}
