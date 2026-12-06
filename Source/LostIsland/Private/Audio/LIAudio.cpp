// Copyright LOST ISLAND Team. All Rights Reserved.

#include "Audio/LIAudio.h"

#include "Visuals/LIVisualAssets.h"

#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "UObject/Package.h"

namespace LIAudio
{
	static bool IsSilent(const UObject* WorldContext)
	{
		const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
		return !World || World->GetNetMode() == NM_DedicatedServer;
	}

	USoundBase* Get(const FString& Name)
	{
		static TMap<FString, TWeakObjectPtr<USoundBase>> Cache;
		if (const TWeakObjectPtr<USoundBase>* Found = Cache.Find(Name))
		{
			if (Found->IsValid())
			{
				return Found->Get();
			}
		}
		USoundBase* Sound = ULIVisualAssets::LoadOptional<USoundBase>(FSoftObjectPath(FString::Printf(TEXT("/Game/Audio/SW_%s.SW_%s"), *Name, *Name)));
		Cache.Add(Name, Sound);
		return Sound;
	}

	USoundAttenuation* GetAttenuation(float Radius)
	{
		static TMap<int32, TObjectPtr<USoundAttenuation>> Cache;
		const int32 Key = FMath::RoundToInt(Radius);
		if (TObjectPtr<USoundAttenuation>* Found = Cache.Find(Key))
		{
			return *Found;
		}
		USoundAttenuation* Attenuation = NewObject<USoundAttenuation>(GetTransientPackage());
		Attenuation->AddToRoot(); // shared for the whole session
		FSoundAttenuationSettings& Settings = Attenuation->Attenuation;
		Settings.bAttenuate = true;
		Settings.bSpatialize = true;
		Settings.AttenuationShape = EAttenuationShape::Sphere;
		Settings.AttenuationShapeExtents = FVector(Radius * 0.1f, 0.f, 0.f);
		Settings.FalloffDistance = Radius * 0.9f;
		Settings.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
		Cache.Add(Key, Attenuation);
		return Attenuation;
	}

	void PlayAt(const UObject* WorldContext, const FString& Name, const FVector& Location, float Volume, float Pitch, float Radius)
	{
		if (IsSilent(WorldContext))
		{
			return;
		}
		if (USoundBase* Sound = Get(Name))
		{
			UGameplayStatics::PlaySoundAtLocation(WorldContext, Sound, Location, FRotator::ZeroRotator, Volume, Pitch, 0.f, GetAttenuation(Radius));
		}
	}

	UAudioComponent* MakeLoop(AActor* Owner, USceneComponent* Parent, const FString& Name, float Radius)
	{
		USoundBase* Sound = IsSilent(Owner) ? nullptr : Get(Name);
		if (!Sound)
		{
			return nullptr;
		}
		UAudioComponent* Audio = NewObject<UAudioComponent>(Owner);
		Audio->SetupAttachment(Parent ? Parent : Owner->GetRootComponent());
		Audio->bAutoActivate = false;
		Audio->SetSound(Sound);
		if (Radius > 0.f)
		{
			Audio->AttenuationSettings = GetAttenuation(Radius);
		}
		else
		{
			Audio->bAllowSpatialization = false;
			Audio->bIsUISound = false;
		}
		Audio->RegisterComponent();
		return Audio;
	}
}
