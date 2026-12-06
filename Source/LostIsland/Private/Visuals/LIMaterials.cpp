// Copyright LOST ISLAND Team. All Rights Reserved.

#include "Visuals/LILowPolyMesh.h"

#include "LostIsland.h"
#include "Visuals/LIVisualAssets.h"
#include "Engine/Texture.h"
#include "HAL/IConsoleManager.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "UObject/Package.h"

#if WITH_EDITOR
#include "MaterialGraph/MaterialGraphNode.h"
#include "MaterialShared.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionDepthFade.h"
#include "Materials/MaterialExpressionFresnel.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionPanner.h"
#include "Materials/MaterialExpressionTextureBase.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionUtils.h"
#include "Materials/MaterialExpressionTextureSample.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionConstant2Vector.h"
#include "Materials/MaterialExpressionCosine.h"
#include "Materials/MaterialExpressionDotProduct.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionPixelDepth.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialExpressionCameraPositionWS.h"
#include "Materials/MaterialExpressionCameraVectorWS.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#endif

/**
 * Realistic materials, built in code.
 *
 * The project has no .uasset materials, and the engine ships no lit material that reads vertex colours, so in
 * editor builds (PIE and "Standalone Game" from the editor) the two materials below are generated at startup
 * with the LIMaterialGraph helpers below and compiled like any other material. In a packaged build they don't exist and
 * every caller falls back to the tinted BasicShapeMaterial look. Once real material assets exist, point these
 * functions at them instead.
 */

static TAutoConsoleVariable<int32> CVarLIRealisticStyle(
	TEXT("li.RealisticStyle"), 1,
	TEXT("1 = smooth vertex-coloured models, translucent water and volumetric clouds (editor builds). ")
	TEXT("0 = faceted low-poly look. Takes effect for objects built after the change (e.g. LIRegenerateIsland)."),
	ECVF_Default);

namespace
{
#if WITH_EDITOR
	/**
	 * Material graph editing without UMaterialEditingLibrary. Every library call ends by notifying an open material
	 * editor through GEditor, which is null when the editor binary runs the game (-game, "Standalone Game"), so the
	 * library crashes there. These do the same graph work and skip the editor notification.
	 */
	namespace LIMaterialGraph
	{
		UMaterialExpression* CreateMaterialExpression(UMaterial* Material, TSubclassOf<UMaterialExpression> ExpressionClass, int32 X, int32 Y)
		{
			if (!Material || !ExpressionClass)
			{
				return nullptr;
			}
			UMaterialExpression* Expression = NewObject<UMaterialExpression>(Material, ExpressionClass.Get(), NAME_None, RF_Transactional);
			Material->GetExpressionCollection().AddExpression(Expression);
			Expression->Material = Material;
			Expression->MaterialExpressionEditorX = X;
			Expression->MaterialExpressionEditorY = Y;
			Expression->UpdateMaterialExpressionGuid(true, false);
			Expression->UpdateParameterGuid(true, false);
			Material->AddExpressionParameter(Expression, Material->EditorParameters);
			return Expression;
		}

		FExpressionInput* FindInput(UMaterialExpression* Expression, const FName InputName)
		{
			if (InputName.IsNone())
			{
				return Expression->GetInput(0);
			}
			for (FExpressionInputIterator It{ Expression }; It; ++It)
			{
				const FName Name = Expression->GetInputName(It.Index);
				if (Name == InputName || UMaterialGraphNode::GetShortenPinName(Name) == InputName)
				{
					return It.Input;
				}
			}
			return nullptr;
		}

		int32 FindOutputIndex(UMaterialExpression* Expression, const FName OutputName)
		{
			TArray<FExpressionOutput>& Outputs = Expression->GetOutputs();
			if (Outputs.Num() == 0)
			{
				return INDEX_NONE;
			}
			if (OutputName.IsNone())
			{
				return 0;
			}
			for (int32 Index = 0; Index < Outputs.Num(); ++Index)
			{
				const FExpressionOutput& Output = Outputs[Index];
				if (!Output.OutputName.IsNone())
				{
					if (Output.OutputName == OutputName)
					{
						return Index;
					}
					continue;
				}
				// Unnamed single-channel outputs are addressed as R / G / B / A.
				const int32 Channels = Output.MaskR + Output.MaskG + Output.MaskB + Output.MaskA;
				if (Output.Mask && Channels == 1 &&
					((Output.MaskR && OutputName == TEXT("R")) || (Output.MaskG && OutputName == TEXT("G")) ||
					 (Output.MaskB && OutputName == TEXT("B")) || (Output.MaskA && OutputName == TEXT("A"))))
				{
					return Index;
				}
			}
			return INDEX_NONE;
		}

		bool ConnectMaterialExpressions(UMaterialExpression* From, const FString& FromOutputName, UMaterialExpression* To, const FString& ToInputName)
		{
			if (!From || !To)
			{
				return false;
			}
			FExpressionInput* Input = FindInput(To, FName(*ToInputName));
			const int32 OutputIndex = FindOutputIndex(From, FName(*FromOutputName));
			if (!Input || OutputIndex == INDEX_NONE)
			{
				return false;
			}
			Input->Connect(OutputIndex, From);
			return true;
		}

		bool ConnectMaterialProperty(UMaterialExpression* From, const FString& FromOutputName, EMaterialProperty Property)
		{
			UMaterial* Material = From ? Cast<UMaterial>(From->GetOuter()) : nullptr;
			FExpressionInput* Input = Material ? Material->GetExpressionInputForProperty(Property) : nullptr;
			const int32 OutputIndex = Input ? FindOutputIndex(From, FName(*FromOutputName)) : INDEX_NONE;
			if (OutputIndex == INDEX_NONE)
			{
				return false;
			}
			Input->Connect(OutputIndex, From);
			return true;
		}

		void RecompileMaterial(UMaterial* Material)
		{
			if (!Material)
			{
				return;
			}
			FMaterialUpdateContext UpdateContext;
			UpdateContext.AddMaterial(Material);
			Material->PreEditChange(nullptr);
			Material->PostEditChange();
		}
	}

	template <typename T>
	T* AddExpression(UMaterial* Material, int32 X, int32 Y)
	{
		return Cast<T>(LIMaterialGraph::CreateMaterialExpression(Material, T::StaticClass(), X, Y));
	}

	UMaterialExpressionConstant* AddScalar(UMaterial* Material, float Value, int32 X, int32 Y)
	{
		UMaterialExpressionConstant* Constant = AddExpression<UMaterialExpressionConstant>(Material, X, Y);
		if (Constant)
		{
			Constant->R = Value;
		}
		return Constant;
	}

	UMaterialExpressionConstant3Vector* AddColor(UMaterial* Material, const FLinearColor& Value, int32 X, int32 Y)
	{
		UMaterialExpressionConstant3Vector* Constant = AddExpression<UMaterialExpressionConstant3Vector>(Material, X, Y);
		if (Constant)
		{
			Constant->Constant = Value;
		}
		return Constant;
	}

	UMaterialExpressionTextureSample* AddTextureSample(UMaterial* Material, UTexture* Texture, UMaterialExpression* UVs, int32 X, int32 Y)
	{
		UMaterialExpressionTextureSample* Sample = AddExpression<UMaterialExpressionTextureSample>(Material, X, Y);
		if (Sample)
		{
			Sample->Texture = Texture;
			Sample->SamplerType = MaterialExpressionUtils::GetSamplerTypeForTexture(Texture);
			if (UVs)
			{
				LIMaterialGraph::ConnectMaterialExpressions(UVs, TEXT(""), Sample, TEXT("UVs"));
			}
		}
		return Sample;
	}

	/** Sum of Inputs[i] * VertexColor.channel[i] (R, G, B, A). */
	UMaterialExpression* BlendByVertexColor(UMaterial* Material, UMaterialExpressionVertexColor* VertexColor,
		UMaterialExpression* const (&Inputs)[4], int32 X, int32 Y)
	{
		static const TCHAR* Channels[4] = { TEXT("R"), TEXT("G"), TEXT("B"), TEXT("A") };
		UMaterialExpression* Sum = nullptr;
		for (int32 Index = 0; Index < 4; ++Index)
		{
			UMaterialExpressionMultiply* Weighted = AddExpression<UMaterialExpressionMultiply>(Material, X, Y + Index * 120);
			if (!Weighted)
			{
				return nullptr;
			}
			LIMaterialGraph::ConnectMaterialExpressions(Inputs[Index], TEXT(""), Weighted, TEXT("A"));
			LIMaterialGraph::ConnectMaterialExpressions(VertexColor, Channels[Index], Weighted, TEXT("B"));
			if (!Sum)
			{
				Sum = Weighted;
				continue;
			}
			UMaterialExpressionAdd* Added = AddExpression<UMaterialExpressionAdd>(Material, X + 200, Y + Index * 120);
			if (!Added)
			{
				return nullptr;
			}
			LIMaterialGraph::ConnectMaterialExpressions(Sum, TEXT(""), Added, TEXT("A"));
			LIMaterialGraph::ConnectMaterialExpressions(Weighted, TEXT(""), Added, TEXT("B"));
			Sum = Added;
		}
		return Sum;
	}

	UMaterial* NewTransientMaterial(const TCHAR* Name)
	{
		UMaterial* Material = NewObject<UMaterial>(GetTransientPackage(), Name, RF_Transient);
		Material->AddToRoot(); // lives for the editor session; rebuilt on the next launch
		return Material;
	}

	/** Opaque, lit: BaseColor = vertex colour, rough and only slightly specular (sand, bark, leaves, stone). */
	UMaterial* BuildVertexColorMaterial()
	{
		UMaterial* Material = NewTransientMaterial(TEXT("M_LI_VertexColorLit"));

		UMaterialExpressionVertexColor* VertexColor = AddExpression<UMaterialExpressionVertexColor>(Material, -400, 0);
		UMaterialExpressionConstant* Roughness = AddScalar(Material, 0.82f, -400, 200);
		UMaterialExpressionConstant* Specular = AddScalar(Material, 0.3f, -400, 300);
		if (!VertexColor || !Roughness || !Specular)
		{
			return nullptr;
		}

		bool bOk = LIMaterialGraph::ConnectMaterialProperty(VertexColor, TEXT(""), MP_BaseColor);
		bOk &= LIMaterialGraph::ConnectMaterialProperty(Roughness, TEXT(""), MP_Roughness);
		bOk &= LIMaterialGraph::ConnectMaterialProperty(Specular, TEXT(""), MP_Specular);
		if (!bOk)
		{
			return nullptr;
		}

		LIMaterialGraph::RecompileMaterial(Material);
		return Material;
	}

	/**
	 * Translucent sea: clear and turquoise over sand near the shore, deep blue-green further out (depth fade
	 * against the seabed), a white foam line where the water meets the beach, glossy with a Fresnel sheen.
	 */
	/**
	 * Moving waves without any texture: the slope of a sum of sine waves gives a tangent-space normal.
	 * For a wave H = A sin(k (D.P) + w t): dH/dP = A k D cos(...). Normal = normalize(-dH/dx, -dH/dy, 1).
	 * World XY drives the phase, so the huge water plane needs no UVs and every machine sees the same sea.
	 */
	void AddProceduralWaveNormal(UMaterial* Material)
	{
		struct FWave { FVector2D Dir; float WaveLength; float Steepness; float Speed; };
		const FWave Waves[] = {
			{ FVector2D(0.80f, 0.60f), 1700.f, 0.16f, 0.9f },  // long swell
			{ FVector2D(-0.45f, 0.89f), 620.f, 0.10f, 1.6f },  // cross chop
			{ FVector2D(0.20f, -0.98f), 260.f, 0.06f, 2.6f },  // ripples
		};

		UMaterialExpressionWorldPosition* WorldPosition = AddExpression<UMaterialExpressionWorldPosition>(Material, -2200, 1200);
		UMaterialExpressionComponentMask* XY = AddExpression<UMaterialExpressionComponentMask>(Material, -2000, 1200);
		UMaterialExpressionTime* Time = AddExpression<UMaterialExpressionTime>(Material, -2000, 1400);
		if (!WorldPosition || !XY || !Time)
		{
			return;
		}
		XY->R = true;
		XY->G = true;
		LIMaterialGraph::ConnectMaterialExpressions(WorldPosition, TEXT(""), XY, TEXT(""));

		UMaterialExpression* Slope = nullptr; // running sum of (dH/dx, dH/dy)
		int32 Row = 0;
		for (const FWave& Wave : Waves)
		{
			const float Y = 1200.f + Row++ * 260.f;
			const float K = 2.f * PI / Wave.WaveLength;
			UMaterialExpressionConstant2Vector* Dir = AddExpression<UMaterialExpressionConstant2Vector>(Material, -1800, Y);
			UMaterialExpressionDotProduct* Along = AddExpression<UMaterialExpressionDotProduct>(Material, -1600, Y);
			UMaterialExpressionMultiply* Phase = AddExpression<UMaterialExpressionMultiply>(Material, -1400, Y);
			UMaterialExpressionMultiply* TimePhase = AddExpression<UMaterialExpressionMultiply>(Material, -1600, Y + 100);
			UMaterialExpressionAdd* Total = AddExpression<UMaterialExpressionAdd>(Material, -1200, Y);
			UMaterialExpressionCosine* Cos = AddExpression<UMaterialExpressionCosine>(Material, -1000, Y);
			UMaterialExpressionMultiply* Amp = AddExpression<UMaterialExpressionMultiply>(Material, -800, Y);
			UMaterialExpressionConstant2Vector* DirScaled = AddExpression<UMaterialExpressionConstant2Vector>(Material, -1000, Y + 100);
			if (!Dir || !Along || !Phase || !TimePhase || !Total || !Cos || !Amp || !DirScaled)
			{
				return;
			}
			const FVector2D D = Wave.Dir.GetSafeNormal();
			Dir->R = D.X;
			Dir->G = D.Y;
			Phase->ConstB = K;
			TimePhase->ConstB = Wave.Speed;
			Cos->Period = 2.f * PI; // radians
			// Steepness = A * k (max slope of this wave), split along its direction.
			DirScaled->R = D.X * Wave.Steepness;
			DirScaled->G = D.Y * Wave.Steepness;

			LIMaterialGraph::ConnectMaterialExpressions(XY, TEXT(""), Along, TEXT("A"));
			LIMaterialGraph::ConnectMaterialExpressions(Dir, TEXT(""), Along, TEXT("B"));
			LIMaterialGraph::ConnectMaterialExpressions(Along, TEXT(""), Phase, TEXT("A"));
			LIMaterialGraph::ConnectMaterialExpressions(Time, TEXT(""), TimePhase, TEXT("A"));
			LIMaterialGraph::ConnectMaterialExpressions(Phase, TEXT(""), Total, TEXT("A"));
			LIMaterialGraph::ConnectMaterialExpressions(TimePhase, TEXT(""), Total, TEXT("B"));
			LIMaterialGraph::ConnectMaterialExpressions(Total, TEXT(""), Cos, TEXT(""));
			LIMaterialGraph::ConnectMaterialExpressions(Cos, TEXT(""), Amp, TEXT("A"));
			LIMaterialGraph::ConnectMaterialExpressions(DirScaled, TEXT(""), Amp, TEXT("B"));

			if (!Slope)
			{
				Slope = Amp;
			}
			else if (UMaterialExpressionAdd* Sum = AddExpression<UMaterialExpressionAdd>(Material, -600, Y))
			{
				LIMaterialGraph::ConnectMaterialExpressions(Slope, TEXT(""), Sum, TEXT("A"));
				LIMaterialGraph::ConnectMaterialExpressions(Amp, TEXT(""), Sum, TEXT("B"));
				Slope = Sum;
			}
		}

		UMaterialExpressionMultiply* Negate = AddExpression<UMaterialExpressionMultiply>(Material, -450, 1200);
		UMaterialExpressionAppendVector* Normal = AddExpression<UMaterialExpressionAppendVector>(Material, -300, 1200);
		UMaterialExpressionConstant* Up = AddScalar(Material, 1.f, -450, 1300);
		if (!Slope || !Negate || !Normal || !Up)
		{
			return;
		}
		// Fade the waves out with distance: far away they alias into a visible repeating pattern.
		UMaterialExpressionPixelDepth* PixelDepth = AddExpression<UMaterialExpressionPixelDepth>(Material, -800, 1500);
		UMaterialExpressionDivide* DepthRatio = AddExpression<UMaterialExpressionDivide>(Material, -650, 1500);
		UMaterialExpressionSaturate* DepthClamp = AddExpression<UMaterialExpressionSaturate>(Material, -550, 1500);
		UMaterialExpressionOneMinus* NearWeight = AddExpression<UMaterialExpressionOneMinus>(Material, -450, 1500);
		UMaterialExpressionMultiply* Faded = AddExpression<UMaterialExpressionMultiply>(Material, -350, 1400);
		if (PixelDepth && DepthRatio && DepthClamp && NearWeight && Faded)
		{
			DepthRatio->ConstB = 9000.f; // flat by 90 m
			LIMaterialGraph::ConnectMaterialExpressions(PixelDepth, TEXT(""), DepthRatio, TEXT("A"));
			LIMaterialGraph::ConnectMaterialExpressions(DepthRatio, TEXT(""), DepthClamp, TEXT(""));
			LIMaterialGraph::ConnectMaterialExpressions(DepthClamp, TEXT(""), NearWeight, TEXT(""));
			LIMaterialGraph::ConnectMaterialExpressions(Slope, TEXT(""), Faded, TEXT("A"));
			LIMaterialGraph::ConnectMaterialExpressions(NearWeight, TEXT(""), Faded, TEXT("B"));
			Slope = Faded;
		}
		Negate->ConstB = -1.f;
		LIMaterialGraph::ConnectMaterialExpressions(Slope, TEXT(""), Negate, TEXT("A"));
		LIMaterialGraph::ConnectMaterialExpressions(Negate, TEXT(""), Normal, TEXT("A"));
		LIMaterialGraph::ConnectMaterialExpressions(Up, TEXT(""), Normal, TEXT("B"));
		LIMaterialGraph::ConnectMaterialProperty(Normal, TEXT(""), MP_Normal);
	}

	UMaterial* BuildWaterMaterial()
	{
		UMaterial* Material = NewTransientMaterial(TEXT("M_LI_Water"));
		Material->BlendMode = BLEND_Translucent;
		Material->TranslucencyLightingMode = TLM_SurfacePerPixelLighting;
		Material->TwoSided = true; // also visible from below while diving

		// Depth below the surface, 0 at the shore -> 1 at ~5 m of water.
		UMaterialExpressionDepthFade* Depth = AddExpression<UMaterialExpressionDepthFade>(Material, -900, 0);
		// The first ~1.6 m of water at the shore -> cartoon foam: a solid white line on the sand and bands that roll in.
		UMaterialExpressionDepthFade* Shore = AddExpression<UMaterialExpressionDepthFade>(Material, -900, 300);
		UMaterialExpressionCustom* Foam = AddExpression<UMaterialExpressionCustom>(Material, -700, 300);
		UMaterialExpressionTime* FoamTime = AddExpression<UMaterialExpressionTime>(Material, -900, 400);
		UMaterialExpressionWorldPosition* FoamPosition = AddExpression<UMaterialExpressionWorldPosition>(Material, -900, 450);
		if (Foam && FoamTime && FoamPosition)
		{
			Foam->OutputType = CMOT_Float1;
			Foam->Description = TEXT("LI cartoon shore foam");
			Foam->Code = TEXT(R"HLSL(
float wobble = sin(P.x * 0.011 + T * 0.7) * 0.08 + sin(P.y * 0.017 - T * 0.5) * 0.08;
float edge = 1.0 - smoothstep(0.16, 0.2, S + wobble * 0.5);
float wave = frac(S * 1.6 + T * 0.3 + wobble);
float band = smoothstep(0.66, 0.72, wave) * (1.0 - smoothstep(0.84, 0.9, wave)) * (1.0 - S);
return saturate(edge + band * 1.4);
)HLSL");
			Foam->Inputs.Reset();
			for (const TCHAR* Pin : { TEXT("S"), TEXT("T"), TEXT("P") })
			{
				FCustomInput Input;
				Input.InputName = Pin;
				Foam->Inputs.Add(Input);
			}
			Foam->Inputs[0].Input.Connect(0, Shore);
			Foam->Inputs[1].Input.Connect(0, FoamTime);
			Foam->Inputs[2].Input.Connect(0, FoamPosition);
		}

		UMaterialExpressionConstant3Vector* Shallow = AddColor(Material, FLinearColor(0.06f, 0.80f, 0.72f), -700, -200); // bright lagoon turquoise
		UMaterialExpressionConstant3Vector* Deep = AddColor(Material, FLinearColor(0.01f, 0.22f, 0.38f), -700, -100);
		UMaterialExpressionConstant3Vector* FoamColor = AddColor(Material, FLinearColor(0.85f, 0.90f, 0.90f), -500, -300);
		UMaterialExpressionLinearInterpolate* WaterColor = AddExpression<UMaterialExpressionLinearInterpolate>(Material, -500, -150);
		UMaterialExpressionLinearInterpolate* BaseColor = AddExpression<UMaterialExpressionLinearInterpolate>(Material, -300, -150);

		UMaterialExpressionLinearInterpolate* DepthOpacity = AddExpression<UMaterialExpressionLinearInterpolate>(Material, -500, 100);
		UMaterialExpressionLinearInterpolate* Opacity = AddExpression<UMaterialExpressionLinearInterpolate>(Material, -300, 100);
		UMaterialExpressionFresnel* Fresnel = AddExpression<UMaterialExpressionFresnel>(Material, -700, 500);
		UMaterialExpressionLinearInterpolate* Roughness = AddExpression<UMaterialExpressionLinearInterpolate>(Material, -300, 500);
		UMaterialExpressionConstant* Specular = AddScalar(Material, 0.9f, -300, 650);

		if (!Depth || !Shore || !Foam || !Shallow || !Deep || !FoamColor || !WaterColor || !BaseColor
			|| !DepthOpacity || !Opacity || !Fresnel || !Roughness || !Specular)
		{
			return nullptr;
		}

		Depth->FadeDistanceDefault = 500.f;
		Shore->FadeDistanceDefault = 160.f;
		DepthOpacity->ConstA = 0.28f; // clear over the sand
		DepthOpacity->ConstB = 0.94f; // nearly opaque in deep water
		Opacity->ConstB = 1.f;        // foam is opaque
		Roughness->ConstA = 0.04f;    // glossy facing the camera
		Roughness->ConstB = 0.12f;    // a little softer at grazing angles

		bool bOk = true;

		bOk &= LIMaterialGraph::ConnectMaterialExpressions(Shallow, TEXT(""), WaterColor, TEXT("A"));
		bOk &= LIMaterialGraph::ConnectMaterialExpressions(Deep, TEXT(""), WaterColor, TEXT("B"));
		bOk &= LIMaterialGraph::ConnectMaterialExpressions(Depth, TEXT(""), WaterColor, TEXT("Alpha"));
		bOk &= LIMaterialGraph::ConnectMaterialExpressions(WaterColor, TEXT(""), BaseColor, TEXT("A"));
		bOk &= LIMaterialGraph::ConnectMaterialExpressions(FoamColor, TEXT(""), BaseColor, TEXT("B"));
		bOk &= LIMaterialGraph::ConnectMaterialExpressions(Foam, TEXT(""), BaseColor, TEXT("Alpha"));

		bOk &= LIMaterialGraph::ConnectMaterialExpressions(Depth, TEXT(""), DepthOpacity, TEXT("Alpha"));
		bOk &= LIMaterialGraph::ConnectMaterialExpressions(DepthOpacity, TEXT(""), Opacity, TEXT("A"));
		bOk &= LIMaterialGraph::ConnectMaterialExpressions(Foam, TEXT(""), Opacity, TEXT("Alpha"));

		bOk &= LIMaterialGraph::ConnectMaterialExpressions(Fresnel, TEXT(""), Roughness, TEXT("Alpha"));

		bOk &= LIMaterialGraph::ConnectMaterialProperty(BaseColor, TEXT(""), MP_BaseColor);
		bOk &= LIMaterialGraph::ConnectMaterialProperty(Opacity, TEXT(""), MP_Opacity);
		bOk &= LIMaterialGraph::ConnectMaterialProperty(Roughness, TEXT(""), MP_Roughness);
		bOk &= LIMaterialGraph::ConnectMaterialProperty(Specular, TEXT(""), MP_Specular);

		// Moving waves: two copies of a water normal map, panned in different directions at different scales
		// (UVs from world XY so the huge water plane tiles correctly), softened toward flat.
		UTexture* WaveTexture = ULIVisualAssets::LoadOptional<UTexture>(ULIVisualAssets::Get().WaterNormalTexture);
		if (!WaveTexture)
		{
			AddProceduralWaveNormal(Material);
		}
		if (WaveTexture)
		{
			UMaterialExpressionWorldPosition* WorldPosition = AddExpression<UMaterialExpressionWorldPosition>(Material, -1500, 800);
			UMaterialExpressionComponentMask* XY = AddExpression<UMaterialExpressionComponentMask>(Material, -1300, 800);
			UMaterialExpressionDivide* LargeScale = AddExpression<UMaterialExpressionDivide>(Material, -1100, 750);
			UMaterialExpressionDivide* SmallScale = AddExpression<UMaterialExpressionDivide>(Material, -1100, 900);
			UMaterialExpressionPanner* LargePan = AddExpression<UMaterialExpressionPanner>(Material, -900, 750);
			UMaterialExpressionPanner* SmallPan = AddExpression<UMaterialExpressionPanner>(Material, -900, 900);
			UMaterialExpressionConstant3Vector* Flat = AddColor(Material, FLinearColor(0.f, 0.f, 1.f), -500, 700);
			UMaterialExpressionAdd* Waves = AddExpression<UMaterialExpressionAdd>(Material, -500, 850);
			UMaterialExpressionLinearInterpolate* Normal = AddExpression<UMaterialExpressionLinearInterpolate>(Material, -300, 800);
			if (WorldPosition && XY && LargeScale && SmallScale && LargePan && SmallPan && Flat && Waves && Normal)
			{
				XY->R = true;
				XY->G = true;
				LargeScale->ConstB = 1400.f; // one repeat per 14 m
				SmallScale->ConstB = 520.f;  // one repeat per 5.2 m
				LargePan->SpeedX = 0.012f;
				LargePan->SpeedY = 0.007f;
				SmallPan->SpeedX = -0.018f;
				SmallPan->SpeedY = 0.011f;
				Normal->ConstAlpha = 0.45f;

				LIMaterialGraph::ConnectMaterialExpressions(WorldPosition, TEXT(""), XY, TEXT(""));
				LIMaterialGraph::ConnectMaterialExpressions(XY, TEXT(""), LargeScale, TEXT("A"));
				LIMaterialGraph::ConnectMaterialExpressions(XY, TEXT(""), SmallScale, TEXT("A"));
				LIMaterialGraph::ConnectMaterialExpressions(LargeScale, TEXT(""), LargePan, TEXT("Coordinate"));
				LIMaterialGraph::ConnectMaterialExpressions(SmallScale, TEXT(""), SmallPan, TEXT("Coordinate"));
				UMaterialExpressionTextureSample* LargeWaves = AddTextureSample(Material, WaveTexture, LargePan, -700, 750);
				UMaterialExpressionTextureSample* SmallWaves = AddTextureSample(Material, WaveTexture, SmallPan, -700, 900);
				if (LargeWaves && SmallWaves)
				{
					LIMaterialGraph::ConnectMaterialExpressions(LargeWaves, TEXT(""), Waves, TEXT("A"));
					LIMaterialGraph::ConnectMaterialExpressions(SmallWaves, TEXT(""), Waves, TEXT("B"));
					LIMaterialGraph::ConnectMaterialExpressions(Flat, TEXT(""), Normal, TEXT("A"));
					LIMaterialGraph::ConnectMaterialExpressions(Waves, TEXT(""), Normal, TEXT("B"));
					LIMaterialGraph::ConnectMaterialProperty(Normal, TEXT(""), MP_Normal);
				}
			}
		}

		if (!bOk)
		{
			UE_LOG(LogLostIsland, Warning, TEXT("Water material: some connections failed; using the simple water."));
			return nullptr;
		}

		LIMaterialGraph::RecompileMaterial(Material);
		return Material;
	}

	/**
	 * Photo-textured ground: grass, rock, sand and forest floor (colour + normal maps) blended by the terrain's
	 * vertex colour weights, tiled in world space, with optional large-scale variation against visible tiling.
	 */
	UMaterial* BuildTexturedTerrainMaterial()
	{
		const ULIVisualAssets& Assets = ULIVisualAssets::Get();
		// Order = vertex colour channel: R grass, G rock, B sand, A forest floor.
		UTexture* Colors[4] = {
			ULIVisualAssets::LoadOptional<UTexture>(Assets.GrassColorTexture),
			ULIVisualAssets::LoadOptional<UTexture>(Assets.RockColorTexture),
			ULIVisualAssets::LoadOptional<UTexture>(Assets.SandColorTexture),
			ULIVisualAssets::LoadOptional<UTexture>(Assets.ForestFloorColorTexture) };
		UTexture* Normals[4] = {
			ULIVisualAssets::LoadOptional<UTexture>(Assets.GrassNormalTexture),
			ULIVisualAssets::LoadOptional<UTexture>(Assets.RockNormalTexture),
			ULIVisualAssets::LoadOptional<UTexture>(Assets.SandNormalTexture),
			ULIVisualAssets::LoadOptional<UTexture>(Assets.ForestFloorNormalTexture) };
		for (int32 Index = 0; Index < 4; ++Index)
		{
			if (!Colors[Index] || !Normals[Index])
			{
				return nullptr; // ground textures (Content/Art/Terrain) not in the project
			}
		}

		UMaterial* Material = NewTransientMaterial(TEXT("M_LI_TerrainTextured"));
		UMaterialExpressionVertexColor* VertexColor = AddExpression<UMaterialExpressionVertexColor>(Material, -1400, 0);
		UMaterialExpressionTextureCoordinate* UV = AddExpression<UMaterialExpressionTextureCoordinate>(Material, -1400, -300);
		if (!VertexColor || !UV)
		{
			return nullptr;
		}
		// Terrain UVs are world XY / 1000 cm, i.e. one UV unit = 10 m.
		const float Tiling = 10.f / FMath::Max(0.5f, Assets.TerrainTextureTileMeters);
		UV->UTiling = Tiling;
		UV->VTiling = Tiling;

		UMaterialExpression* ColorSamples[4];
		UMaterialExpression* NormalSamples[4];
		for (int32 Index = 0; Index < 4; ++Index)
		{
			ColorSamples[Index] = AddTextureSample(Material, Colors[Index], UV, -1100, -600 + Index * 250);
			NormalSamples[Index] = AddTextureSample(Material, Normals[Index], UV, -1100, 500 + Index * 250);
			if (!ColorSamples[Index] || !NormalSamples[Index])
			{
				return nullptr;
			}
		}

		UMaterialExpression* BaseColor = BlendByVertexColor(Material, VertexColor, ColorSamples, -800, -600);
		UMaterialExpression* Normal = BlendByVertexColor(Material, VertexColor, NormalSamples, -800, 500);
		if (!BaseColor || !Normal)
		{
			return nullptr;
		}

		// No visible tiling: the same textures again at a larger, unrelated scale (x 1/3.4), mixed in a little up close
		// and more with distance, so a field or hillside never shows a repeating grid.
		UMaterialExpressionTextureCoordinate* FarUV = AddExpression<UMaterialExpressionTextureCoordinate>(Material, -1400, -1500);
		UMaterialExpressionPixelDepth* Depth = AddExpression<UMaterialExpressionPixelDepth>(Material, -1100, -1600);
		UMaterialExpressionCustom* Mix = AddExpression<UMaterialExpressionCustom>(Material, -600, -1200);
		if (FarUV && Depth && Mix)
		{
			FarUV->UTiling = Tiling / 3.4f;
			FarUV->VTiling = Tiling / 3.4f;
			UMaterialExpression* FarSamples[4];
			bool bFar = true;
			for (int32 Index = 0; Index < 4 && bFar; ++Index)
			{
				FarSamples[Index] = AddTextureSample(Material, Colors[Index], FarUV, -1100, -1500 - Index * 250);
				bFar = FarSamples[Index] != nullptr;
			}
			UMaterialExpression* FarColor = bFar ? BlendByVertexColor(Material, VertexColor, FarSamples, -800, -1400) : nullptr;
			if (FarColor)
			{
				Mix->Description = TEXT("LI anti-tiling");
				Mix->OutputType = CMOT_Float3;
				Mix->Code = TEXT("return lerp(Near, Far, 0.25 + 0.5 * saturate((D - 800.0) / 6000.0));");
				Mix->Inputs.Reset();
				for (const TPair<const TCHAR*, UMaterialExpression*>& Pin : { TPair<const TCHAR*, UMaterialExpression*>(TEXT("Near"), BaseColor),
					TPair<const TCHAR*, UMaterialExpression*>(TEXT("Far"), FarColor), TPair<const TCHAR*, UMaterialExpression*>(TEXT("D"), Depth) })
				{
					FCustomInput Input;
					Input.InputName = Pin.Key;
					Input.Input.Connect(0, Pin.Value);
					Mix->Inputs.Add(Input);
				}
				BaseColor = Mix;
			}
		}

		// Gravel and mud laid over the base grounds by the mesh's UV1 weights (x = gravel, y = mud), each with its own
		// relief and roughness: dusty matte gravel, mud glossy where it is wet (its darkest parts).
		UMaterialExpression* Roughness = AddScalar(Material, 0.9f, -300, 300);
		{
			UTexture* GravelD = ULIVisualAssets::LoadOptional<UTexture>(Assets.GravelColorTexture);
			UTexture* GravelN = ULIVisualAssets::LoadOptional<UTexture>(Assets.GravelNormalTexture);
			UTexture* MudD = ULIVisualAssets::LoadOptional<UTexture>(Assets.MudColorTexture);
			UTexture* MudN = ULIVisualAssets::LoadOptional<UTexture>(Assets.MudNormalTexture);
			UMaterialExpressionTextureCoordinate* Weights = AddExpression<UMaterialExpressionTextureCoordinate>(Material, -1400, 1700);
			UMaterialExpressionCustom* Overlay = AddExpression<UMaterialExpressionCustom>(Material, -500, 1500);
			UMaterialExpression* Samples[4] = {
				GravelD ? AddTextureSample(Material, GravelD, UV, -1100, 1500) : nullptr,
				GravelN ? AddTextureSample(Material, GravelN, UV, -1100, 1750) : nullptr,
				MudD ? AddTextureSample(Material, MudD, UV, -1100, 2000) : nullptr,
				MudN ? AddTextureSample(Material, MudN, UV, -1100, 2250) : nullptr };
			if (Weights && Overlay && Samples[0] && Samples[1] && Samples[2] && Samples[3])
			{
				Weights->CoordinateIndex = 1;
				Overlay->Description = TEXT("LI gravel and mud");
				Overlay->OutputType = CMOT_Float3;
				Overlay->Code = TEXT(R"HLSL(
float g = saturate(W.x);
float m = saturate(W.y);
/* sharpen the edge of a patch with the texture itself: stones poke out first, mud fills hollows first */
float gl = dot(GD, float3(0.33, 0.33, 0.33));
float ml = dot(MD, float3(0.33, 0.33, 0.33));
g = saturate((g - 0.5) * 2.2 + 0.5 + (gl - 0.5) * 1.2 * (1.0 - abs(g * 2.0 - 1.0)));
m = saturate((m - 0.5) * 2.2 + 0.5 + (0.32 - ml) * 2.0 * (1.0 - abs(m * 2.0 - 1.0)));
float3 c = lerp(lerp(C, GD, g), MD, m);
Nout = normalize(lerp(lerp(N, GN, g), MN, m));  /* samples are already unpacked normals */
float wet = saturate((0.30 - ml) * 6.0);
Rough = lerp(lerp(0.9, 0.86, g), lerp(0.78, 0.38, wet), m);
return c;
)HLSL");
				Overlay->Inputs.Reset();
				const TPair<const TCHAR*, UMaterialExpression*> Pins[] = {
					{ TEXT("C"), BaseColor }, { TEXT("N"), Normal }, { TEXT("W"), Weights },
					{ TEXT("GD"), Samples[0] }, { TEXT("GN"), Samples[1] }, { TEXT("MD"), Samples[2] }, { TEXT("MN"), Samples[3] } };
				for (const TPair<const TCHAR*, UMaterialExpression*>& Pin : Pins)
				{
					FCustomInput Input;
					Input.InputName = Pin.Key;
					Input.Input.Connect(0, Pin.Value);
					Overlay->Inputs.Add(Input);
				}
				Overlay->AdditionalOutputs.Reset();
				for (const TCHAR* Name : { TEXT("Nout"), TEXT("Rough") })
				{
					FCustomOutput Out;
					Out.OutputName = Name;
					Out.OutputType = FCString::Strcmp(Name, TEXT("Nout")) == 0 ? CMOT_Float3 : CMOT_Float1;
					Overlay->AdditionalOutputs.Add(Out);
				}
				Overlay->RebuildOutputs();
				BaseColor = Overlay;
				// Additional outputs follow the main one: 1 = Nout, 2 = Rough. Wrapped in pass-through nodes so the
				// property connections below can keep using output 0.
				UMaterialExpressionMultiply* NormalOut = AddExpression<UMaterialExpressionMultiply>(Material, -300, 1500);
				UMaterialExpressionMultiply* RoughOut = AddExpression<UMaterialExpressionMultiply>(Material, -300, 1650);
				if (NormalOut && RoughOut)
				{
					NormalOut->A.Connect(1, Overlay);
					NormalOut->ConstB = 1.f;
					RoughOut->A.Connect(2, Overlay);
					RoughOut->ConstB = 1.f;
					Normal = NormalOut;
					Roughness = RoughOut;
				}
			}
		}

		// Break up tiling with a large, slow brightness variation.
		if (UTexture* Macro = ULIVisualAssets::LoadOptional<UTexture>(Assets.MacroVariationTexture))
		{
			UMaterialExpressionTextureCoordinate* MacroUV = AddExpression<UMaterialExpressionTextureCoordinate>(Material, -1400, -900);
			UMaterialExpressionLinearInterpolate* Variation = AddExpression<UMaterialExpressionLinearInterpolate>(Material, -500, -900);
			UMaterialExpressionMultiply* Varied = AddExpression<UMaterialExpressionMultiply>(Material, -300, -700);
			if (MacroUV && Variation && Varied)
			{
				MacroUV->UTiling = 0.25f; // one repeat per 40 m
				MacroUV->VTiling = 0.25f;
				Variation->ConstA = 0.8f;
				Variation->ConstB = 1.15f;
				if (UMaterialExpressionTextureSample* MacroSample = AddTextureSample(Material, Macro, MacroUV, -1100, -900))
				{
					LIMaterialGraph::ConnectMaterialExpressions(MacroSample, TEXT("R"), Variation, TEXT("Alpha"));
					LIMaterialGraph::ConnectMaterialExpressions(BaseColor, TEXT(""), Varied, TEXT("A"));
					LIMaterialGraph::ConnectMaterialExpressions(Variation, TEXT(""), Varied, TEXT("B"));
					BaseColor = Varied;
				}
			}
		}

		UMaterialExpressionConstant* Specular = AddScalar(Material, 0.25f, -300, 400);
		bool bOk = Roughness && Specular;
		bOk = bOk && LIMaterialGraph::ConnectMaterialProperty(BaseColor, TEXT(""), MP_BaseColor);
		bOk = bOk && LIMaterialGraph::ConnectMaterialProperty(Normal, TEXT(""), MP_Normal);
		bOk = bOk && LIMaterialGraph::ConnectMaterialProperty(Roughness, TEXT(""), MP_Roughness);
		bOk = bOk && LIMaterialGraph::ConnectMaterialProperty(Specular, TEXT(""), MP_Specular);
		if (!bOk)
		{
			UE_LOG(LogLostIsland, Warning, TEXT("Textured terrain material: connections failed; using vertex colours."));
			return nullptr;
		}

		LIMaterialGraph::RecompileMaterial(Material);
		return Material;
	}

	/**
	 * Cartoon ink lines, after tonemapping: darkens pixels where the depth jumps (silhouettes) or the surface normal
	 * turns sharply (hard edges), fading out with distance so far hills and dense grass don't turn into scribbles.
	 */
	UMaterial* BuildOutlineMaterial()
	{
		UMaterial* Material = NewTransientMaterial(TEXT("M_LI_Outline"));
		Material->MaterialDomain = MD_PostProcess;
		Material->BlendableLocation = BL_SceneColorAfterTonemapping;

		UMaterialExpressionSceneTexture* Scene = AddExpression<UMaterialExpressionSceneTexture>(Material, -600, 0);
		UMaterialExpressionCustom* Ink = AddExpression<UMaterialExpressionCustom>(Material, -300, 0);
		if (!Scene || !Ink)
		{
			return nullptr;
		}
		Scene->SceneTextureId = PPI_PostProcessInput0;

		Ink->Description = TEXT("LI cartoon outline");
		Ink->OutputType = CMOT_Float3;
		Ink->Code = TEXT(R"HLSL(
float d  = SceneTextureFetchFunc(Parameters, PPI_SceneDepth,  0,  0).r;
float dl = SceneTextureFetchFunc(Parameters, PPI_SceneDepth, -1,  0).r;
float dr = SceneTextureFetchFunc(Parameters, PPI_SceneDepth,  1,  0).r;
float du = SceneTextureFetchFunc(Parameters, PPI_SceneDepth,  0, -1).r;
float dd = SceneTextureFetchFunc(Parameters, PPI_SceneDepth,  0,  1).r;
float depthEdge = abs(dl + dr + du + dd - 4.0 * d) / max(d, 1.0);
float3 n  = SceneTextureFetchFunc(Parameters, PPI_WorldNormal,  0,  0).xyz;
float normalEdge = length(n - SceneTextureFetchFunc(Parameters, PPI_WorldNormal, -1,  0).xyz)
                 + length(n - SceneTextureFetchFunc(Parameters, PPI_WorldNormal,  1,  0).xyz)
                 + length(n - SceneTextureFetchFunc(Parameters, PPI_WorldNormal,  0, -1).xyz)
                 + length(n - SceneTextureFetchFunc(Parameters, PPI_WorldNormal,  0,  1).xyz);
float edge = max(smoothstep(0.05, 0.15, depthEdge), smoothstep(1.8, 2.8, normalEdge));
edge *= 1.0 - smoothstep(2500.0, 6000.0, d);
// the sea is translucent and not in the depth buffer: no lines on the seabed seen from above the water
edge *= (C.z > 0.0 && P.z < -10.0) ? 0.0 : 1.0;
return lerp(Color.rgb, Color.rgb * 0.22, edge * 0.85);
)HLSL");
		Ink->Inputs.Reset();
		FCustomInput ColorInput;
		ColorInput.InputName = TEXT("Color");
		Ink->Inputs.Add(ColorInput);
		Ink->Inputs[0].Input.Connect(0, Scene); // the scene texture's Color output
		UMaterialExpressionWorldPosition* PixelPosition = AddExpression<UMaterialExpressionWorldPosition>(Material, -600, 200);
		UMaterialExpressionCameraPositionWS* CameraPosition = AddExpression<UMaterialExpressionCameraPositionWS>(Material, -600, 300);
		if (!PixelPosition || !CameraPosition)
		{
			return nullptr;
		}
		for (const TPair<const TCHAR*, UMaterialExpression*>& Pin : { TPair<const TCHAR*, UMaterialExpression*>(TEXT("P"), PixelPosition),
			TPair<const TCHAR*, UMaterialExpression*>(TEXT("C"), CameraPosition) })
		{
			FCustomInput Input;
			Input.InputName = Pin.Key;
			Input.Input.Connect(0, Pin.Value);
			Ink->Inputs.Add(Input);
		}

		if (!LIMaterialGraph::ConnectMaterialProperty(Ink, TEXT(""), MP_EmissiveColor))
		{
			UE_LOG(LogLostIsland, Warning, TEXT("Outline material: connection failed."));
			return nullptr;
		}
		LIMaterialGraph::RecompileMaterial(Material);
		return Material;
	}

	/**
	 * Dust and pollen motes: unlit, additive, soft round glow on a small sphere (bright in the middle, gone at the rim),
	 * faded out right at the camera and in the distance. Brightness (a parameter) follows the daylight.
	 */
	UMaterial* BuildDustMaterial()
	{
		UMaterial* Material = NewTransientMaterial(TEXT("M_LI_Dust"));
		Material->BlendMode = BLEND_Additive;
		Material->SetShadingModel(MSM_Unlit);
		Material->bUsedWithInstancedStaticMeshes = true;
		UMaterialExpressionVertexNormalWS* Normal = AddExpression<UMaterialExpressionVertexNormalWS>(Material, -900, 0);
		UMaterialExpressionCameraVectorWS* View = AddExpression<UMaterialExpressionCameraVectorWS>(Material, -900, 100);
		UMaterialExpressionPixelDepth* Depth = AddExpression<UMaterialExpressionPixelDepth>(Material, -900, 200);
		UMaterialExpressionScalarParameter* Brightness = AddExpression<UMaterialExpressionScalarParameter>(Material, -900, 300);
		UMaterialExpressionCustom* Glow = AddExpression<UMaterialExpressionCustom>(Material, -500, 100);
		if (!Normal || !View || !Depth || !Brightness || !Glow)
		{
			return nullptr;
		}
		Brightness->ParameterName = TEXT("Brightness");
		Brightness->DefaultValue = 1.f;
		Glow->Description = TEXT("LI dust mote");
		Glow->OutputType = CMOT_Float3;
		Glow->Code = TEXT(R"HLSL(
float f = saturate(dot(normalize(N), normalize(V)));
f = f * f * f * f;
float fade = saturate((D - 40.0) / 160.0) * (1.0 - saturate((D - 400.0) / 450.0));
return float3(1.0, 0.9, 0.72) * (0.35 * f * fade * B);
)HLSL");
		Glow->Inputs.Reset();
		const TPair<const TCHAR*, UMaterialExpression*> Pins[] = { { TEXT("N"), Normal }, { TEXT("V"), View }, { TEXT("D"), Depth }, { TEXT("B"), Brightness } };
		for (const TPair<const TCHAR*, UMaterialExpression*>& Pin : Pins)
		{
			FCustomInput Input;
			Input.InputName = Pin.Key;
			Input.Input.Connect(0, Pin.Value);
			Glow->Inputs.Add(Input);
		}
		if (!LIMaterialGraph::ConnectMaterialProperty(Glow, TEXT(""), MP_EmissiveColor))
		{
			return nullptr;
		}
		LIMaterialGraph::RecompileMaterial(Material);
		return Material;
	}
#endif // WITH_EDITOR
}

UMaterialInterface* LIGetDustMaterial()
{
#if WITH_EDITOR
	static TWeakObjectPtr<UMaterial> Cached;
	static bool bTried = false;
	if (!bTried)
	{
		bTried = true;
		Cached = BuildDustMaterial();
		UE_LOG(LogLostIsland, Log, TEXT("Dust material %s."), Cached.IsValid() ? TEXT("built") : TEXT("unavailable"));
	}
	return Cached.Get();
#else
	return nullptr;
#endif
}

UMaterialInterface* LIGetOutlineMaterial()
{
#if WITH_EDITOR
	static TWeakObjectPtr<UMaterial> Cached;
	static bool bTried = false;
	if (!bTried)
	{
		bTried = true;
		Cached = BuildOutlineMaterial();
		UE_LOG(LogLostIsland, Log, TEXT("Outline material %s."), Cached.IsValid() ? TEXT("built") : TEXT("unavailable"));
	}
	return Cached.Get();
#else
	return nullptr;
#endif
}

UMaterialInterface* LIGetVertexColorMaterial()
{
#if WITH_EDITOR
	static TWeakObjectPtr<UMaterial> Cached;
	static bool bTried = false;
	if (!bTried)
	{
		bTried = true;
		Cached = BuildVertexColorMaterial();
		UE_LOG(LogLostIsland, Log, TEXT("Vertex-colour material %s."), Cached.IsValid() ? TEXT("built") : TEXT("unavailable"));
	}
	return Cached.Get();
#else
	return nullptr;
#endif
}

UMaterialInterface* LIGetWaterMaterial()
{
#if WITH_EDITOR
	static TWeakObjectPtr<UMaterial> Cached;
	static bool bTried = false;
	if (!bTried)
	{
		bTried = true;
		Cached = BuildWaterMaterial();
		UE_LOG(LogLostIsland, Log, TEXT("Water material %s."), Cached.IsValid() ? TEXT("built") : TEXT("unavailable"));
	}
	return Cached.Get();
#else
	return nullptr;
#endif
}

UMaterialInterface* LIGetTexturedTerrainMaterial()
{
#if WITH_EDITOR
	static TWeakObjectPtr<UMaterial> Cached;
	static bool bTried = false;
	if (!bTried)
	{
		bTried = true;
		Cached = BuildTexturedTerrainMaterial();
		UE_LOG(LogLostIsland, Log, TEXT("Textured terrain material %s."),
			Cached.IsValid() ? TEXT("built") : TEXT("unavailable (import the ground textures: Tools/Blender/import_art.py)"));
	}
	return Cached.Get();
#else
	return nullptr;
#endif
}

bool LIUseRealisticStyle()
{
	return CVarLIRealisticStyle.GetValueOnGameThread() != 0 && LIGetVertexColorMaterial() != nullptr;
}
