// Copyright LOST ISLAND Team. All Rights Reserved.

#include "UI/LIHUD.h"

#include "Character/LICharacter.h"
#include "Interaction/LIInteractionComponent.h"
#include "Survival/LISurvivalComponent.h"
#include "Inventory/LIInventoryComponent.h"
#include "Mining/LIMine.h"
#include "Mining/LIMiningComponent.h"
#include "Items/LIItemRegistrySubsystem.h"
#include "Items/LIItemDefinition.h"
#include "Crafting/LICraftingComponent.h"
#include "Crafting/LIRecipeDefinition.h"
#include "Core/LIPlayerController.h"
#include "Core/LIGameState.h"
#include "Vehicles/LIVehicle.h"
#include "UI/LIGameSettings.h"
#include "UI/LILocalization.h"
#include "UI/LISettingsMenu.h"
#include "Misc/App.h"
#include "GameFramework/PlayerState.h"
#include "HAL/PlatformTime.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"

#define LOCTEXT_NAMESPACE "LIHUD"

namespace
{
	/** A plain integer for FText::Format (no thousands separator, like the old printf). */
	FText LIInt(int32 Value)
	{
		return FText::FromString(FString::FromInt(Value));
	}
}

void ALIHUD::DrawHUD()
{
	Super::DrawHUD();
	if (!Canvas)
	{
		return;
	}

	DrawGameHUD();
	DrawFpsCounter();

	// The menu goes on top of everything else.
	if (const ALIPlayerController* PC = Cast<ALIPlayerController>(GetOwningPlayerController()); PC && PC->IsSettingsMenuOpen())
	{
		PC->GetSettingsMenu()->Draw(this, Canvas);
	}
}

void ALIHUD::NotifyHitBoxClick(FName BoxName)
{
	Super::NotifyHitBoxClick(BoxName);
	if (const ALIPlayerController* PC = Cast<ALIPlayerController>(GetOwningPlayerController()); PC && PC->IsSettingsMenuOpen())
	{
		PC->GetSettingsMenu()->OnHitBoxClick(BoxName);
	}
}

void ALIHUD::NotifyHitBoxBeginCursorOver(FName BoxName)
{
	Super::NotifyHitBoxBeginCursorOver(BoxName);
	if (const ALIPlayerController* PC = Cast<ALIPlayerController>(GetOwningPlayerController()); PC && PC->IsSettingsMenuOpen())
	{
		PC->GetSettingsMenu()->OnHitBoxHover(BoxName);
	}
}

void ALIHUD::DrawCoopFeed(float Top)
{
	const UWorld* World = GetWorld();
	const ALIGameState* GameState = World ? World->GetGameState<ALIGameState>() : nullptr;
	if (!GameState)
	{
		return;
	}
	UFont* SmallFont = GEngine ? GEngine->GetSmallFont() : nullptr;
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	const float Right = Canvas->ClipX - 24.f;
	float Y = Top;

	// Who is here (co-op only), and for the host the address friends type.
	if (World->GetNetMode() == NM_ListenServer || World->GetNetMode() == NM_Client)
	{
		FString Names;
		for (const APlayerState* State : GameState->PlayerArray)
		{
			if (State)
			{
				Names += Names.IsEmpty() ? State->GetPlayerName() : TEXT(", ") + State->GetPlayerName();
			}
		}
		FText Line = FText::Format(NSLOCTEXT("LIHUD", "CoopPlayers", "CO-OP  {0}/4:  {1}"), FText::AsNumber(GameState->PlayerArray.Num()), FText::FromString(Names));
		if (World->GetNetMode() == NM_ListenServer)
		{
			Line = FText::Format(NSLOCTEXT("LIHUD", "CoopHostLine", "{0}   (join: {1})"), Line, FText::FromString(ALIPlayerController::GetLanAddress()));
		}
		const FString Text = Line.ToString();
		float W = 0.f, H = 0.f;
		GetTextSize(Text, W, H, SmallFont, 1.f);
		DrawPanel(Right - W - 12.f, Y - 4.f, W + 20.f, H + 8.f);
		DrawText(Text, FLinearColor(0.55f, 0.8f, 1.f), Right - W - 2.f, Y, SmallFont, 1.f);
		Y += H + 14.f;
	}

	// The feed: newest at the bottom, each line fades out after a few seconds.
	const double Now = FPlatformTime::Seconds();
	for (const ALIGameState::FMomentLine& Moment : GameState->GetMoments())
	{
		const double Age = Now - Moment.Time;
		if (Age > 7.0)
		{
			continue;
		}
		const float Alpha = FMath::Clamp(static_cast<float>(7.0 - Age), 0.f, 1.f);
		const float Scale = Moment.bBig ? 1.25f : 1.f;
		// A big moment pops in: a little larger for the first fraction of a second.
		const float Pop = Moment.bBig ? 1.f + 0.3f * FMath::Clamp(1.f - static_cast<float>(Age) / 0.35f, 0.f, 1.f) : 1.f;
		const FString Text = Moment.Text.ToString();
		float W = 0.f, H = 0.f;
		GetTextSize(Text, W, H, Font, Scale * Pop);
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.45f * Alpha), Right - W - 14.f, Y - 3.f, W + 22.f, H + 6.f);
		const FLinearColor Color = Moment.bBig ? FLinearColor(1.f, 0.8f, 0.25f, Alpha) : FLinearColor(0.97f, 0.95f, 0.9f, Alpha);
		DrawText(Text, Color, Right - W - 4.f, Y, Font, Scale * Pop);
		Y += H + 8.f;
	}
}

void ALIHUD::DrawFpsCounter()
{
	// Real frame time (keeps counting while the game is paused).
	SmoothedFrameSeconds = FMath::Lerp(SmoothedFrameSeconds, static_cast<float>(FMath::Max(FApp::GetDeltaTime(), 0.0001)), 0.05f);
	if (!FLIGameSettings::Get().bShowFps)
	{
		return;
	}
	const FString Fps = FString::Printf(TEXT("%d FPS  (%.1f ms)"), FMath::RoundToInt(1.f / SmoothedFrameSeconds), SmoothedFrameSeconds * 1000.f);
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	float W = 0.f, H = 0.f;
	GetTextSize(Fps, W, H, Font, 1.f);
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.4f), Canvas->ClipX - W - 28.f, 12.f, W + 16.f, H + 8.f);
	DrawText(Fps, FLinearColor(0.6f, 1.f, 0.6f), Canvas->ClipX - W - 20.f, 16.f, Font, 1.f);
}

void ALIHUD::DrawGameHUD()
{

	const float CenterX = Canvas->ClipX * 0.5f;
	const float CenterY = Canvas->ClipY * 0.5f;

	// Ending: the raft sailed. Replaces the whole HUD until the new island starts.
	if (const ALIGameState* EndState = GetWorld() ? GetWorld()->GetGameState<ALIGameState>() : nullptr; EndState && EndState->HasEscaped())
	{
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f), 0.f, 0.f, Canvas->ClipX, Canvas->ClipY);
		float TitleScale = 2.f;
		UFont* BigFont = FLILocalization::GetTitleFont(TitleScale);
		UFont* SubFont = GEngine ? GEngine->GetMediumFont() : nullptr;
		const FString Title = LOCTEXT("Escaped", "YOU ESCAPED THE ISLAND").ToString();
		const FString Sub = FText::Format(LOCTEXT("EscapedSub", "Rescued on day {0}. A new island awaits..."), FText::AsNumber(EndState->GetEscapeDay())).ToString();
		float TW = 0.f, TH = 0.f, SW = 0.f, SH = 0.f;
		GetTextSize(Title, TW, TH, BigFont, TitleScale);
		GetTextSize(Sub, SW, SH, SubFont, 1.f);
		DrawText(Title, StaminaColor, CenterX - TW * 0.5f, CenterY - TH, BigFont, TitleScale);
		DrawText(Sub, PromptColor, CenterX - SW * 0.5f, CenterY + 10.f, SubFont, 1.f);
		return;
	}

	// At the wheel the HUD shows the driver's stats plus the speedometer, without hotbar or crosshair.
	const ALIVehicle* Vehicle = Cast<ALIVehicle>(GetOwningPawn());
	const ALICharacter* Character = ALIVehicle::GetCharacterFromPawn(GetOwningPawn());
	if (!Character)
	{
		return;
	}

	DrawSurvivalBars(Character);
	if (!Vehicle)
	{
		DrawHotbar(Character);
		DrawInventoryNotices(Character);
		DrawMiningHUD(Character);
	}

	// Clock, top-left: "Day 2  21:30  Night"
	if (const ALIGameState* GameState = GetWorld() ? GetWorld()->GetGameState<ALIGameState>() : nullptr)
	{
		const float Hours = GameState->GetTimeOfDayHours();
		const int32 H = FMath::FloorToInt(Hours);
		const int32 Min = FMath::FloorToInt((Hours - H) * 60.f);
		const FString Clock = FText::Format(LOCTEXT("Clock", "Day {0}   {1}   {2}"), LIInt(GameState->GetDayNumber()),
			FText::FromString(FString::Printf(TEXT("%02d:%02d"), H, Min)),
			GameState->IsNight() ? LOCTEXT("ClockNight", "Night") : LOCTEXT("ClockDay", "Day")).ToString();
		const float Rain = GameState->GetRainAmount();
		const FString Weather = Rain > 0.6f ? TEXT("   ") + LOCTEXT("HeavyRain", "Heavy rain (crops grow faster, roads slippery)").ToString()
			: Rain > 0.15f ? TEXT("   ") + LOCTEXT("Rain", "Rain (crops grow faster)").ToString() : FString();
		UFont* InfoFont = GEngine ? GEngine->GetMediumFont() : nullptr;
		float CW = 0.f, CH = 0.f;
		GetTextSize(Clock + Weather, CW, CH, InfoFont, 1.f);
		DrawPanel(14.f, 12.f, CW + 22.f, CH + 14.f);
		DrawText(Clock + Weather, PromptColor, 24.f, 19.f, InfoFont, 1.f);
		if (GameState->IsFarmEconomyEnabled())
		{
			FString Farm = FText::Format(LOCTEXT("FarmMoney", "Coins: {0}      Grain: {1} kg"), LIInt(FMath::Max(GameState->GetMoney(), 0)), LIInt(GameState->GetGrainKg())).ToString();
			if (GameState->GetGrainPriceMultiplier() > 1.001f)
			{
				Farm += TEXT("  ") + FText::Format(LOCTEXT("BarnBonus", "(barn: +{0}% price)"), LIInt(FMath::RoundToInt((GameState->GetGrainPriceMultiplier() - 1.f) * 100.f))).ToString();
			}
			// Today's grain market: price per 100 kg and the forecast for tomorrow.
			Farm += TEXT("      ") + FText::Format(LOCTEXT("GrainPrice", "Grain price: {0} / 100 kg ({1})"), LIInt(GameState->GetGrainValue(100)), GameState->GetMarketTrendText()).ToString();
			float FW = 0.f, FH = 0.f;
			GetTextSize(Farm, FW, FH, InfoFont, 1.f);
			DrawPanel(14.f, 32.f + CH, FW + 22.f, FH + 12.f);
			DrawText(Farm, FLinearColor(1.f, 0.85f, 0.35f, 1.f), 24.f, 38.f + CH, InfoFont, 1.f);
		}
	}

	// Cold warning above the survival bars.
	if (const ULISurvivalComponent* Survival = Character->GetSurvivalComponent())
	{
		if (Survival->IsCold() && !Survival->IsDead())
		{
			const float Spacing = BarSize.Y + 14.f;
			DrawText(LOCTEXT("Cold", "COLD - get to a fire or under a roof").ToString(), ThirstColor,
				24.f, Canvas->ClipY - 24.f - Spacing * 5.f - 24.f, GEngine ? GEngine->GetSmallFont() : nullptr, 1.f);
		}
	}

	// Build mode banner (top centre).
	if (Character->IsInBuildMode())
	{
		const FString Banner = LOCTEXT("BuildMode", "BUILD MODE   [G] place   [E] dismantle   [B] exit").ToString();
		UFont* BannerFont = GEngine ? GEngine->GetMediumFont() : nullptr;
		float BW = 0.f, BH = 0.f;
		GetTextSize(Banner, BW, BH, BannerFont, 1.f);
		DrawText(Banner, StaminaColor, Canvas->ClipX * 0.5f - BW * 0.5f, 20.f, BannerFont, 1.f);
	}

	const ALIPlayerController* PC = Cast<ALIPlayerController>(GetOwningPlayerController());
	if (PC)
	{
		const FText Message = PC->GetHudMessage();
		if (!Message.IsEmpty())
		{
			UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
			const FString Text = Message.ToString();
			float W = 0.f, H = 0.f;
			GetTextSize(Text, W, H, Font, 1.f);
			DrawText(Text, PromptColor, Canvas->ClipX - W - 24.f, 24.f, Font, 1.f);
		}
	}
	DrawCoopFeed(60.f);
	if (PC && PC->IsInventoryOpen())
	{
		DrawInventoryPanel(Character);
	}

	if (Character->IsDead())
	{
		const FString Text = LOCTEXT("YouDied", "YOU DIED").ToString();
		float TitleScale = 2.f;
		UFont* Font = FLILocalization::GetTitleFont(TitleScale);
		float W = 0.f, H = 0.f;
		GetTextSize(Text, W, H, Font, TitleScale);
		DrawText(Text, HealthColor, CenterX - W * 0.5f, CenterY - H * 0.5f, Font, TitleScale);
		const FString SubText = LOCTEXT("Respawning", "Respawning... your items stay where you fell").ToString();
		UFont* SmallFont = GEngine ? GEngine->GetMediumFont() : nullptr;
		float SubW = 0.f, SubH = 0.f;
		GetTextSize(SubText, SubW, SubH, SmallFont, 1.f);
		DrawText(SubText, PromptColor, CenterX - SubW * 0.5f, CenterY + H, SmallFont, 1.f);
		return;
	}

	if (Vehicle)
	{
		DrawVehicleHUD(Vehicle);
		return;
	}

	DrawRect(CrosshairColor, CenterX - 2.f, CenterY - 2.f, 4.f, 4.f);
	DrawInteractionPrompt(Character, CenterX, CenterY);

	// "[G] Place Campfire" when carrying a placeable item.
	if (const ULICraftingComponent* Crafting = Character->GetCraftingComponent())
	{
		const FName Placeable = Crafting->FindPlaceableItem();
		if (!Placeable.IsNone())
		{
			const ULIItemRegistrySubsystem* Registry = ULIItemRegistrySubsystem::Get(this);
			const FString Hint = FText::Format(LOCTEXT("PlaceHint", "[G] Place {0}"), Registry ? Registry->GetDisplayName(Placeable) : FText::FromName(Placeable)).ToString();
			UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
			float W = 0.f, H = 0.f;
			GetTextSize(Hint, W, H, Font, 1.f);
			DrawText(Hint, PromptColor, CenterX - W * 0.5f, Canvas->ClipY - 148.f, Font, 1.f); // above the hotbar
		}
	}

	// "[F] Eat Berries (x4)" when something in the inventory would help.
	if (const ULIInventoryComponent* Inventory = Character->GetInventoryComponent())
	{
		const FName Best = Inventory->FindBestConsumable();
		if (!Best.IsNone())
		{
			const ULIItemRegistrySubsystem* Registry = ULIItemRegistrySubsystem::Get(this);
			const FText Name = Registry ? Registry->GetDisplayName(Best) : FText::FromName(Best);
			const FString Hint = FText::Format(LOCTEXT("UseHint", "[F] Use {0} (x{1})"), Name, LIInt(Inventory->GetItemCount(Best))).ToString();
			UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
			float W = 0.f, H = 0.f;
			GetTextSize(Hint, W, H, Font, 1.f);
			DrawText(Hint, PromptColor, CenterX - W * 0.5f, Canvas->ClipY - 128.f, Font, 1.f);
		}
	}
}

void ALIHUD::DrawVehicleHUD(const ALIVehicle* Vehicle)
{
	UFont* BigFont = GEngine ? GEngine->GetLargeFont() : nullptr;
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;

	// Speedometer, bottom right.
	const int32 Kmh = FMath::RoundToInt(FMath::Abs(Vehicle->GetSpeedKmh()));
	const FString Speed = FString::Printf(TEXT("%d"), Kmh);
	float SW = 0.f, SH = 0.f;
	GetTextSize(Speed, SW, SH, BigFont, 2.f);
	const float Right = Canvas->ClipX - 40.f;
	const float Bottom = Canvas->ClipY - 40.f;
	DrawPanel(Right - 190.f, Bottom - 110.f, 190.f, 110.f);
	DrawText(Speed, FLinearColor::White, Right - 70.f - SW, Bottom - 100.f, BigFont, 2.f);
	DrawText(LOCTEXT("Kmh", "km/h").ToString(), PromptColor, Right - 62.f, Bottom - 52.f, Font, 1.f);
	const FString Name = Vehicle->GetDisplayName().ToString();
	DrawText(Name, PromptColor, Right - 180.f, Bottom - 24.f, Font, 1.f);

	// Fuel gauge above the speedometer: green, then amber, red when nearly empty.
	if (Vehicle->UsesFuel())
	{
		const float Fraction = FMath::Clamp(Vehicle->GetFuel() / FMath::Max(1.f, Vehicle->GetFuelCapacity()), 0.f, 1.f);
		const FLinearColor Gauge = Fraction < 0.15f ? FLinearColor(0.9f, 0.15f, 0.1f)
			: Fraction < 0.35f ? FLinearColor(1.f, 0.7f, 0.15f) : FLinearColor(0.3f, 0.85f, 0.35f);
		const float GaugeTop = Bottom - 134.f;
		DrawPanel(Right - 190.f, GaugeTop, 190.f, 20.f, 0.55f, 3.f);
		DrawRect(Gauge, Right - 140.f, GaugeTop + 5.f, 132.f * Fraction, 10.f);
		const FString FuelLabel = Fraction <= 0.f ? LOCTEXT("FuelEmpty", "EMPTY").ToString()
			: FText::Format(LOCTEXT("FuelLitres", "{0} L"), LIInt(FMath::RoundToInt(Vehicle->GetFuel()))).ToString();
		DrawText(FuelLabel, Fraction < 0.15f ? Gauge : PromptColor, Right - 186.f, GaugeTop + 3.f, Font, 1.f);
	}

	// Controls, bottom centre.
	FString Help = Vehicle->IsTippedOver()
		? LOCTEXT("TippedOver", "[R] Put back on the wheels    [E] Get out").ToString()
		: LOCTEXT("DriveHelp", "[W/S] Drive / brake    [A/D] Steer    [Space] Handbrake    [E] Get out").ToString();
	if (Vehicle->HasTool() && !Vehicle->IsTippedOver())
	{
		Help += FString::Printf(TEXT("    [Q] %s"), *Vehicle->GetToolHint().ToString());
	}
	if (Vehicle->HasToolModes() && !Vehicle->IsTippedOver())
	{
		Help += TEXT("    ") + FText::Format(LOCTEXT("ToolMode", "[T] Tool: {0}"), Vehicle->GetToolModeName()).ToString();
	}
	// Both lines sit between the survival bars (left) and the speedometer (right); a line that is too long there
	// (the tractor's, in the longer languages) is shrunk instead of running over them.
	const float BandLeft = 380.f;
	const float BandRight = FMath::Max(BandLeft + 200.f, Canvas->ClipX - 250.f);
	auto DrawBandLine = [this, Font, BandLeft, BandRight](const FString& Line, const FLinearColor& Color, float Y)
	{
		float LW = 0.f, LH = 0.f;
		GetTextSize(Line, LW, LH, Font, 1.f);
		const float Room = BandRight - BandLeft;
		const float Scale = LW > Room && LW > 0.f ? FMath::Max(0.6f, Room / LW) : 1.f;
		const float Center = LW * Scale <= Canvas->ClipX - 2.f * BandLeft ? Canvas->ClipX * 0.5f : (BandLeft + BandRight) * 0.5f;
		DrawText(Line, Color, Center - LW * Scale * 0.5f, Y + LH * (1.f - Scale) * 0.5f, Font, Scale);
	};
	const FString Status = Vehicle->GetStatusText().ToString();
	if (!Status.IsEmpty())
	{
		DrawBandLine(Status, StaminaColor, Canvas->ClipY - 72.f);
	}
	DrawBandLine(Help, Vehicle->IsTippedOver() ? StaminaColor : PromptColor, Canvas->ClipY - 48.f);
}

void ALIHUD::DrawInteractionPrompt(const ALICharacter* Character, float CenterX, float CenterY)
{
	const ULIInteractionComponent* Interaction = Character->GetInteractionComponent();
	if (!Interaction || !Interaction->GetFocusedActor())
	{
		return;
	}

	const FString Prompt = FString::Printf(TEXT("%s %s"), *InteractKeyLabel.ToString(), *Interaction->GetFocusedPrompt().ToString());
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;

	float TextW = 0.f;
	float TextH = 0.f;
	GetTextSize(Prompt, TextW, TextH, Font, 1.f);
	DrawText(Prompt, PromptColor, CenterX - TextW * 0.5f, CenterY + 40.f, Font, 1.f);
}

void ALIHUD::DrawSurvivalBars(const ALICharacter* Character)
{
	const ULISurvivalComponent* Survival = Character->GetSurvivalComponent();
	if (!Survival)
	{
		return;
	}

	const float X = 24.f;
	const float Spacing = BarSize.Y + 14.f;
	float Y = Canvas->ClipY - 24.f - Spacing * 4.f;

	const FString AirLabel = LOCTEXT("BarAir", "AIR").ToString();
	const FString HealthLabel = LOCTEXT("BarHealth", "HP").ToString();
	const FString FoodLabel = LOCTEXT("BarFood", "FOOD").ToString();
	const FString WaterLabel = LOCTEXT("BarWater", "WATER").ToString();
	const FString StaminaLabel = LOCTEXT("BarStamina", "STAMINA").ToString();

	// Bars start after the widest label (translated labels can be longer than the English ones).
	BarLabelWidth = 70.f;
	for (const FString* Label : { &AirLabel, &HealthLabel, &FoodLabel, &WaterLabel, &StaminaLabel })
	{
		float LW = 0.f, LH = 0.f;
		GetTextSize(*Label, LW, LH, GEngine ? GEngine->GetSmallFont() : nullptr, 1.f);
		BarLabelWidth = FMath::Max(BarLabelWidth, LW + 40.f);
	}

	// Breath only shows while it is being used (under water) or refilling.
	const float BreathPercent = Survival->GetBreathPercent();
	// One card behind the bars (it grows upward when the breath bar shows).
	const float Extra = BreathPercent < 0.999f ? Spacing : 0.f;
	DrawPanel(X - 12.f, Y - 11.f - Extra, BarLabelWidth + BarSize.X + 62.f, Spacing * 4.f + 8.f + Extra);
	if (BreathPercent < 0.999f)
	{
		DrawBar(X, Y - Spacing, BreathPercent, BreathPercent > 0.f ? ThirstColor : HealthColor, AirLabel, TEXT("Air"));
	}

	DrawBar(X, Y, Survival->GetStatPercent(ELISurvivalStat::Health), HealthColor, HealthLabel, TEXT("Health"));
	Y += Spacing;
	DrawBar(X, Y, Survival->GetStatPercent(ELISurvivalStat::Hunger), HungerColor, FoodLabel, TEXT("Food"));
	Y += Spacing;
	DrawBar(X, Y, Survival->GetStatPercent(ELISurvivalStat::Thirst), ThirstColor, WaterLabel, TEXT("Water"));
	Y += Spacing;
	DrawBar(X, Y, Survival->GetStatPercent(ELISurvivalStat::Stamina),
		Survival->IsExhausted() ? ExhaustedColor : StaminaColor, StaminaLabel, TEXT("Stamina"));
}

void ALIHUD::DrawBar(float X, float Y, float Percent, const FLinearColor& Color, const FString& Label, const TCHAR* Icon)
{
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	const float LabelWidth = BarLabelWidth;
	const float Pct = FMath::Clamp(Percent, 0.f, 1.f);
	float TW = 0.f, TH = 0.f;
	GetTextSize(Label, TW, TH, Font, 1.f);
	const float BarY = Y + (TH - BarSize.Y) * 0.5f; // the bar is centred on its label

	// Colour key, label, slim track with a two-tone fill (lighter upper half), and the value on the right.
	// The stat's icon in its colour (heart, apple, drop, bolt, bubbles); a colour key when the icon art is missing.
	UTexture2D* IconTexture = nullptr;
	if (Icon)
	{
		static TMap<FString, TWeakObjectPtr<UTexture2D>> IconCache;
		TWeakObjectPtr<UTexture2D>& Cached = IconCache.FindOrAdd(Icon);
		if (!Cached.IsValid())
		{
			const FString Name = FString::Printf(TEXT("T_LI_Icon_%s"), Icon);
			Cached = LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("/Game/Art/UI/%s.%s"), *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		}
		IconTexture = Cached.Get();
	}
	const float IconSize = 18.f;
	if (IconTexture)
	{
		const float IconY = Y + (TH - IconSize) * 0.5f;
		DrawTexture(IconTexture, X + 1.f, IconY + 1.f, IconSize, IconSize, 0.f, 0.f, 1.f, 1.f, FLinearColor(0.f, 0.f, 0.f, 0.5f)); // soft drop shadow
		DrawTexture(IconTexture, X, IconY, IconSize, IconSize, 0.f, 0.f, 1.f, 1.f, FLinearColor::LerpUsingHSV(Color, FLinearColor::White, 0.15f));
	}
	else
	{
		DrawRect(Color, X, BarY + 1.f, 3.f, BarSize.Y - 2.f);
	}
	DrawText(Label, FLinearColor(1.f, 1.f, 1.f, 0.85f), X + (IconTexture ? IconSize + 7.f : 9.f), Y, Font, 1.f);
	const float TrackX = X + LabelWidth;
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.45f), TrackX, BarY, BarSize.X, BarSize.Y);
	DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.06f), TrackX, BarY, BarSize.X, 1.f);
	const float FillW = BarSize.X * Pct;
	if (FillW > 0.5f)
	{
		const FLinearColor Low = Pct < 0.2f ? FLinearColor::LerpUsingHSV(Color, FLinearColor(1.f, 0.2f, 0.15f), 0.5f) : Color;
		DrawRect(Low * FLinearColor(0.88f, 0.88f, 0.88f, 1.f), TrackX, BarY, FillW, BarSize.Y);
		DrawRect(FLinearColor::LerpUsingHSV(Low, FLinearColor::White, 0.08f), TrackX, BarY, FillW, BarSize.Y * 0.5f);
	}
	const FString Value = FString::Printf(TEXT("%d"), FMath::RoundToInt(Pct * 100.f));
	float VW = 0.f, VH = 0.f;
	GetTextSize(Value, VW, VH, Font, 1.f);
	DrawText(Value, FLinearColor(1.f, 1.f, 1.f, 0.7f), TrackX + BarSize.X + 34.f - VW, Y, Font, 1.f);
}

void ALIHUD::DrawPanel(float X, float Y, float W, float H, float Alpha, float Corner)
{
	// Three rects that do not overlap (so the translucency is even) leave the four corners cut.
	const float C = FMath::Clamp(Corner, 0.f, FMath::Min(W, H) * 0.5f);
	const FLinearColor Fill(0.03f, 0.035f, 0.04f, Alpha);
	DrawRect(Fill, X + C, Y, W - 2.f * C, H);
	DrawRect(Fill, X, Y + C, C, H - 2.f * C);
	DrawRect(Fill, X + W - C, Y + C, C, H - 2.f * C);
	DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.08f), X + C, Y, W - 2.f * C, 1.f); // faint rim catching the light
}

void ALIHUD::DrawFrame(float X, float Y, float W, float H, const FLinearColor& Color, float Thickness)
{
	DrawRect(Color, X, Y, W, Thickness);
	DrawRect(Color, X, Y + H - Thickness, W, Thickness);
	DrawRect(Color, X, Y + Thickness, Thickness, H - 2.f * Thickness);
	DrawRect(Color, X + W - Thickness, Y + Thickness, Thickness, H - 2.f * Thickness);
}

void ALIHUD::DrawInventoryPanel(const ALICharacter* Character)
{
	const ULIInventoryComponent* Inventory = Character->GetInventoryComponent();
	if (!Inventory)
	{
		return;
	}

	const ULIItemRegistrySubsystem* Registry = ULIItemRegistrySubsystem::Get(this);
	const TArray<FLIInventorySlot>& Slots = Inventory->GetSlots();

	const int32 Columns = FMath::Max(1, InventoryColumns);
	const int32 Rows = FMath::DivideAndRoundUp(Slots.Num(), Columns);
	const float Gap = 6.f;
	const float Padding = 14.f;
	const float HeaderHeight = 28.f;
	const float PanelW = Columns * InventorySlotSize + (Columns - 1) * Gap + Padding * 2.f;
	const float PanelH = Rows * InventorySlotSize + FMath::Max(0, Rows - 1) * Gap + Padding * 2.f + HeaderHeight;
	const float PanelX = (Canvas->ClipX - PanelW) * 0.5f;
	const float PanelY = (Canvas->ClipY - PanelH) * 0.5f;

	UFont* SmallFont = GEngine ? GEngine->GetSmallFont() : nullptr;
	UFont* MediumFont = GEngine ? GEngine->GetMediumFont() : nullptr;

	DrawRect(FLinearColor(0.05f, 0.04f, 0.03f, 0.85f), PanelX, PanelY, PanelW, PanelH);
	DrawText(LOCTEXT("InventoryTitle", "INVENTORY").ToString(), PromptColor, PanelX + Padding, PanelY + 8.f, MediumFont, 1.f);

	for (int32 Index = 0; Index < Slots.Num(); ++Index)
	{
		const int32 Col = Index % Columns;
		const int32 Row = Index / Columns;
		const float X = PanelX + Padding + Col * (InventorySlotSize + Gap);
		const float Y = PanelY + Padding + HeaderHeight + Row * (InventorySlotSize + Gap);

		const FLIInventorySlot& Slot = Slots[Index];
		DrawRect(Slot.IsEmpty() ? FLinearColor(1.f, 1.f, 1.f, 0.06f) : FLinearColor(0.85f, 0.7f, 0.45f, 0.25f),
			X, Y, InventorySlotSize, InventorySlotSize);

		if (Slot.IsEmpty())
		{
			continue;
		}

		const FString Name = Registry ? Registry->GetDisplayName(Slot.ItemId).ToString() : Slot.ItemId.ToString();
		DrawText(Name, FLinearColor::White, X + 5.f, Y + 5.f, SmallFont, 1.f);

		const ULIItemDefinition* Def = Registry ? Registry->FindItem(Slot.ItemId) : nullptr;
		if (Def && Def->MaxDurability > 0)
		{
			// Durability bar instead of a quantity for tools.
			const float Pct = FMath::Clamp(static_cast<float>(Slot.Durability) / Def->MaxDurability, 0.f, 1.f);
			const FLinearColor BarColor = Pct > 0.3f ? StaminaColor : HealthColor;
			DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.5f), X + 5.f, Y + InventorySlotSize - 10.f, InventorySlotSize - 10.f, 5.f);
			DrawRect(BarColor, X + 5.f, Y + InventorySlotSize - 10.f, (InventorySlotSize - 10.f) * Pct, 5.f);
		}
		else
		{
			const FString Qty = FString::Printf(TEXT("x%d"), Slot.Quantity);
			float W = 0.f, H = 0.f;
			GetTextSize(Qty, W, H, SmallFont, 1.f);
			DrawText(Qty, PromptColor, X + InventorySlotSize - W - 5.f, Y + InventorySlotSize - H - 4.f, SmallFont, 1.f);
		}
	}

	DrawCraftingPanel(Character, PanelX + PanelW + 12.f, PanelY, PanelH);
}

void ALIHUD::DrawCraftingPanel(const ALICharacter* Character, float X, float Y, float PanelHeight)
{
	const ULIItemRegistrySubsystem* Registry = ULIItemRegistrySubsystem::Get(this);
	const ULICraftingComponent* Crafting = Character->GetCraftingComponent();
	const ULIInventoryComponent* Inventory = Character->GetInventoryComponent();
	if (!Registry || !Crafting || !Inventory)
	{
		return;
	}

	UFont* SmallFont = GEngine ? GEngine->GetSmallFont() : nullptr;
	UFont* MediumFont = GEngine ? GEngine->GetMediumFont() : nullptr;
	const float Width = 300.f;
	const float Padding = 14.f;
	const float RowHeight = 40.f;
	const int32 PerPage = ALICharacter::CraftKeysPerPage;
	const int32 NumRecipes = Registry->GetRecipes().Num();
	const int32 NumPages = FMath::Max(1, FMath::DivideAndRoundUp(NumRecipes, PerPage));
	const int32 Page = FMath::Clamp(Character->GetCraftPage(), 0, NumPages - 1);
	const int32 FirstRecipe = Page * PerPage;
	const int32 NumRows = FMath::Min(NumRecipes - FirstRecipe, PerPage);
	const float Height = FMath::Max(PanelHeight, 40.f + NumRows * RowHeight + 30.f); // grow to fit every recipe

	DrawRect(FLinearColor(0.05f, 0.04f, 0.03f, 0.85f), X, Y, Width, Height);
	DrawText(NumPages > 1 ? FText::Format(LOCTEXT("CraftingTitlePages", "CRAFTING  {0}/{1}  [Q] next page"), LIInt(Page + 1), LIInt(NumPages)).ToString() : LOCTEXT("CraftingTitle", "CRAFTING").ToString(), PromptColor, X + Padding, Y + 8.f, MediumFont, 1.f);

	const TArray<TObjectPtr<ULIRecipeDefinition>>& Recipes = Registry->GetRecipes();
	float RowY = Y + 40.f;
	for (int32 Index = FirstRecipe; Index < Recipes.Num() && Index < FirstRecipe + PerPage; ++Index)
	{
		const ULIRecipeDefinition* Recipe = Recipes[Index];
		if (!Recipe || RowY + RowHeight > Y + Height)
		{
			break;
		}

		const bool bCanCraft = Crafting->CanCraft(Recipe->RecipeId);
		const FString Name = !Recipe->DisplayName.IsEmpty()
			? Recipe->DisplayName.ToString()
			: Registry->GetDisplayName(Recipe->Output.ItemId).ToString();
		const FString Station = Recipe->bRequiresFire ? TEXT("  ") + LOCTEXT("AtFire", "(at a fire)").ToString()
			: Recipe->bRequiresWater ? TEXT("  ") + LOCTEXT("AtSpring", "(at a spring)").ToString() : FString();
		DrawText(FString::Printf(TEXT("[%d] %s%s"), (Index - FirstRecipe + 1) % 10, *Name, *Station), bCanCraft ? FLinearColor::White : FLinearColor(0.6f, 0.6f, 0.6f, 1.f),
			X + Padding, RowY, SmallFont, 1.f);

		// Ingredients: "3/3 Wood  1/2 Stone" (red when missing).
		float IngredientX = X + Padding + 18.f;
		for (const FLIItemQuantity& Ingredient : Recipe->Ingredients)
		{
			const int32 Have = Inventory->GetItemCount(Ingredient.ItemId);
			const FString Text = FString::Printf(TEXT("%d/%d %s  "), FMath::Min(Have, Ingredient.Quantity), Ingredient.Quantity,
				*Registry->GetDisplayName(Ingredient.ItemId).ToString());
			float W = 0.f, H = 0.f;
			GetTextSize(Text, W, H, SmallFont, 1.f);
			DrawText(Text, Have >= Ingredient.Quantity ? StaminaColor : HealthColor, IngredientX, RowY + 16.f, SmallFont, 1.f);
			IngredientX += W;
		}
		RowY += RowHeight;
	}

	DrawText(LOCTEXT("CraftHint", "Press the number to craft").ToString(), FLinearColor(0.7f, 0.7f, 0.7f, 1.f),
		X + Padding, Y + Height - 22.f, SmallFont, 1.f);
}

void ALIHUD::DrawMiningHUD(const ALICharacter* Character)
{
	ULIMiningComponent* Mining = Character->GetMiningComponent();
	if (!Mining)
	{
		return;
	}

	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	const float CenterX = Canvas->ClipX * 0.5f;
	const float CenterY = Canvas->ClipY * 0.5f;

	// Money, sack and depth, top-left under the clock.
	const float PanelX = 16.f;
	const float PanelY = 150.f;
	DrawPanel(PanelX - 8.f, PanelY - 6.f, 300.f, 92.f);
	const int32 Depth = Mining->GetMine() ? Mining->GetMine()->DepthAt(Character->GetActorLocation()) : 0;
	DrawText(FString::Printf(TEXT("Bani: %d lei"), Mining->GetMoney()), PromptColor, PanelX, PanelY, Font, 1.f);
	DrawText(FString::Printf(TEXT("Sac: %.1f / %.0f kg (%d buc.)"), Mining->GetSackWeightKg(), Mining->SackCapacityKg, Mining->GetSackCount()),
		FLinearColor(0.85f, 0.9f, 1.f), PanelX, PanelY + 26.f, Font, 1.f);
	DrawText(FString::Printf(TEXT("Adâncime: %d m"), Depth), FLinearColor(0.75f, 0.75f, 0.75f), PanelX, PanelY + 52.f, Font, 1.f);

	// Dig progress under the crosshair.
	const float Progress = Mining->GetDigProgress();
	if (Progress > 0.f)
	{
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.5f), CenterX - 70.f, CenterY + 40.f, 140.f, 10.f);
		DrawRect(StaminaColor, CenterX - 70.f, CenterY + 40.f, 140.f * FMath::Clamp(Progress, 0.f, 1.f), 10.f);
	}

	// Diagnostic: why the dig does or does not start. Shown only while the button is held.
	const FString& DigStatus = Mining->GetDigStatus();
	if (!DigStatus.IsEmpty())
	{
		DrawText(DigStatus, PromptColor, CenterX - 200.f, CenterY + 60.f, Font, 1.f);
	}

	// Minimap, bottom-right: the mine seen from above, your position as a white square.
	if (const ALIMine* Mine = Mining->GetMine())
	{
		const float MapSize = 180.f;
		const float CellPx = MapSize / ALIMine::SizeX;
		const float MapX = Canvas->ClipX - MapSize - 24.f;
		const float MapY = Canvas->ClipY - MapSize - 24.f;
		DrawPanel(MapX - 6.f, MapY - 6.f, MapSize + 12.f, MapSize + 12.f);
		for (int32 Z = 0; Z < ALIMine::SizeZ; ++Z)
		{
			for (int32 X = 0; X < ALIMine::SizeX; ++X)
			{
				DrawRect(Mine->GetTopColor(X, Z), MapX + X * CellPx, MapY + Z * CellPx, CellPx, CellPx);
			}
		}
		int32 PlayerX = 0;
		int32 PlayerZ = 0;
		if (Mine->WorldToColumn(Character->GetActorLocation(), PlayerX, PlayerZ))
		{
			DrawRect(FLinearColor::White, MapX + PlayerX * CellPx - 3.f, MapY + PlayerZ * CellPx - 3.f, 6.f, 6.f);
		}
		DrawText(FString(TEXT("Mina")), PromptColor, MapX, MapY - 26.f, Font, 1.f);
	}

	// The latest message, centred above the crosshair.
	if (Mining->GetNoticeTimeLeft() > 0.f)
	{
		const FString Notice = Mining->GetLastNotice();
		float W = 0.f, H = 0.f;
		GetTextSize(Notice, W, H, Font, 1.f);
		DrawText(Notice, PromptColor, CenterX - W * 0.5f, CenterY - 140.f, Font, 1.f);
	}

	// Sell hint when standing at the station.
	if (Mining->IsNearStation())
	{
		const FString Hint = TEXT("[Y] Vinde la stație");
		float W = 0.f, H = 0.f;
		GetTextSize(Hint, W, H, Font, 1.f);
		DrawText(Hint, StaminaColor, CenterX - W * 0.5f, CenterY + 60.f, Font, 1.f);
	}
}

void ALIHUD::DrawInventoryNotices(const ALICharacter* Character)
{
	ULIInventoryComponent* Inventory = Character->GetInventoryComponent();
	if (!Inventory)
	{
		return;
	}

	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	float Y = Canvas->ClipY * 0.5f + 80.f;
	for (const FLIInventoryNotice& Notice : Inventory->GetActiveNotices())
	{
		const FString Text = Notice.Text.ToString();
		float W = 0.f, H = 0.f;
		GetTextSize(Text, W, H, Font, 1.f);
		DrawText(Text, Notice.bIsWarning ? HealthColor : StaminaColor, Canvas->ClipX * 0.5f - W * 0.5f, Y, Font, 1.f);
		Y += H + 2.f;
	}
}

#undef LOCTEXT_NAMESPACE

void ALIHUD::DrawHotbar(const ALICharacter* Character)
{
	// Bottom centre: the first HotbarSize inventory slots; keys 1-8 select, F uses and G places the selection.
	const ULIInventoryComponent* Inventory = Character->GetInventoryComponent();
	if (!Inventory || Character->IsDead())
	{
		return;
	}
	const ULIItemRegistrySubsystem* Registry = ULIItemRegistrySubsystem::Get(this);
	const TArray<FLIInventorySlot>& Slots = Inventory->GetSlots();
	const int32 Count = FMath::Min(ALICharacter::HotbarSize, Slots.Num());
	const float Size = 64.f;
	const float Gap = 6.f;
	const float TotalW = Count * Size + (Count - 1) * Gap;
	const float StartX = (Canvas->ClipX - TotalW) * 0.5f;
	const float Y = Canvas->ClipY - Size - 16.f;
	UFont* SmallFont = GEngine ? GEngine->GetSmallFont() : nullptr;

	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float X = StartX + Index * (Size + Gap);
		const bool bSelected = Index == Character->GetSelectedHotbarSlot();
		if (Index == 0)
		{
			DrawPanel(StartX - 8.f, Y - 8.f, TotalW + 16.f, Size + 16.f, 0.45f, 5.f); // one card behind the whole bar
		}
		// Slot: a faint glass tile with a thin rim; the selected one is lit and framed in the accent colour.
		DrawRect(bSelected ? FLinearColor(1.f, 0.86f, 0.5f, 0.16f) : FLinearColor(1.f, 1.f, 1.f, 0.05f), X, Y, Size, Size);
		DrawFrame(X, Y, Size, Size, bSelected ? FLinearColor(1.f, 0.82f, 0.38f, 0.95f) : FLinearColor(1.f, 1.f, 1.f, 0.12f), bSelected ? 2.f : 1.f);
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.35f), X + 3.f, Y + 3.f, 14.f, 14.f); // key badge
		DrawText(FString::FromInt(Index + 1), bSelected ? FLinearColor(1.f, 0.86f, 0.45f) : FLinearColor(1.f, 1.f, 1.f, 0.65f), X + 6.f, Y + 2.f, SmallFont, 1.f);

		const FLIInventorySlot& Slot = Slots[Index];
		if (Slot.IsEmpty())
		{
			continue;
		}
		// Item name, wrapped to two short lines.
		FString Name = Registry ? Registry->GetDisplayName(Slot.ItemId).ToString() : Slot.ItemId.ToString();
		FString First = Name, Second;
		Name.Split(TEXT(" "), &First, &Second);
		if (First.IsEmpty())
		{
			First = Name;
		}
		DrawText(First, FLinearColor::White, X + 5.f, Y + 18.f, SmallFont, 1.f);
		if (!Second.IsEmpty())
		{
			DrawText(Second, FLinearColor::White, X + 5.f, Y + 31.f, SmallFont, 1.f);
		}

		const ULIItemDefinition* Def = Registry ? Registry->FindItem(Slot.ItemId) : nullptr;
		if (Def && Def->MaxDurability > 0)
		{
			const float Pct = FMath::Clamp(static_cast<float>(Slot.Durability) / Def->MaxDurability, 0.f, 1.f);
			DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.5f), X + 5.f, Y + Size - 9.f, Size - 10.f, 4.f);
			DrawRect(Pct > 0.3f ? StaminaColor : HealthColor, X + 5.f, Y + Size - 9.f, (Size - 10.f) * Pct, 4.f);
		}
		else if (Slot.Quantity > 1)
		{
			const FString Qty = FString::Printf(TEXT("x%d"), Slot.Quantity);
			float W = 0.f, H = 0.f;
			GetTextSize(Qty, W, H, SmallFont, 1.f);
			DrawText(Qty, PromptColor, X + Size - W - 4.f, Y + Size - H - 3.f, SmallFont, 1.f);
		}
	}
}
