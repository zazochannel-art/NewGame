// Copyright LOST ISLAND Team. All Rights Reserved.

// Co-op for ALIPlayerController: host / join / leave, player names, the co-op window and the V shove.
//
// How it works: the host's game reopens the same world as a listen server (Unreal's built-in networking, UDP port
// 7777) after saving, so the farm comes back exactly as it was. Friends connect by address (LAN IP, a public IP with
// the port forwarded, or a virtual LAN such as ZeroTier / Radmin VPN). The world itself (terrain, buildings) is built
// on every machine from the replicated seed; vehicles, fields, building sites, animals, props, money and the clock
// replicate from the host. Leaving puts a friend back on their own farm.

#include "Core/LIPlayerController.h"

#include "Character/LICharacter.h"
#include "Core/LIChaos.h"
#include "Core/LIGameMode.h"
#include "Core/LIGameState.h"
#include "LostIsland.h"
#include "Save/LISaveSubsystem.h"
#include "UI/LIGameSettings.h"
#include "Vehicles/LIVehicle.h"

#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerState.h"
#include "GameMapsSettings.h"
#include "IPAddress.h"
#include "Kismet/GameplayStatics.h"
#include "SocketSubsystem.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "LICoop"

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------

void ALIPlayerController::LIHost()
{
	if (GetNetMode() == NM_ListenServer)
	{
		ClientShowMessage(FText::Format(LOCTEXT("AlreadyHosting", "You are already hosting. Friends join with: {0}"), FText::FromString(GetLanAddress())));
		return;
	}
	if (GetNetMode() != NM_Standalone)
	{
		ClientShowMessage(LOCTEXT("LeaveFirst", "You are in a friend's game. Leave it first (P menu, Co-op)."));
		return;
	}
	CloseCoopPanel();
	ULISaveSubsystem* SaveSubsystem = ULISaveSubsystem::Get(this);
	if (!SaveSubsystem || !SaveSubsystem->ReopenWorld(TEXT("listen")))
	{
		ClientShowMessage(LOCTEXT("HostFailed", "Could not start hosting."));
	}
}

void ALIPlayerController::LIJoin(const FString& Address)
{
	const FString Target = Address.TrimStartAndEnd();
	if (Target.IsEmpty() || Target.Contains(TEXT(" ")))
	{
		ClientShowMessage(LOCTEXT("NeedAddress", "Type the host's address, e.g. 192.168.1.20"));
		return;
	}
	FLIGameSettings& Settings = FLIGameSettings::Get();
	Settings.LastJoinAddress = Target;
	Settings.Save();

	// Playing alone (or hosting): keep our own farm safe before leaving it.
	if (HasAuthority())
	{
		if (ULISaveSubsystem* SaveSubsystem = ULISaveSubsystem::Get(this))
		{
			SaveSubsystem->SaveCurrentGame();
		}
	}
	CloseCoopPanel();
	SetSettingsMenuOpen(false);
	UE_LOG(LogLostIsland, Log, TEXT("Joining co-op game at %s."), *Target);
	ClientTravel(Target, TRAVEL_Absolute);
}

void ALIPlayerController::LILeave()
{
	CloseCoopPanel();
	if (GetNetMode() == NM_ListenServer)
	{
		// Stop hosting: the friends drop back to their own farms, this world reopens for one player.
		if (ULISaveSubsystem* SaveSubsystem = ULISaveSubsystem::Get(this))
		{
			SaveSubsystem->ReopenWorld(FString());
		}
		return;
	}
	if (GetNetMode() == NM_Client)
	{
		SetSettingsMenuOpen(false);
		UGameplayStatics::OpenLevel(this, FName(*UGameMapsSettings::GetGameDefaultMap()), true);
		return;
	}
	ClientShowMessage(LOCTEXT("NotInCoop", "You are not in a co-op game."));
}

void ALIPlayerController::LIName(const FString& Name)
{
	const FString Clean = FLIGameSettings::SanitizePlayerName(Name);
	if (Clean.IsEmpty())
	{
		ClientShowMessage(LOCTEXT("BadName", "Names use letters, digits, spaces, - and _ (up to 20)."));
		return;
	}
	FLIGameSettings& Settings = FLIGameSettings::Get();
	Settings.PlayerName = Clean;
	Settings.Save();
	ServerSetPlayerName(Clean);
}

void ALIPlayerController::LIChaosMode(int32 bOn)
{
	if (!HasAuthority())
	{
		ClientShowMessage(LOCTEXT("HostOnlyChaos", "Only the host can change the chaos physics."));
		return;
	}
	FLIGameSettings& Settings = FLIGameSettings::Get();
	Settings.bChaosPhysics = bOn != 0;
	Settings.Save();
	ServerSetChaosPhysics(Settings.bChaosPhysics);
}

void ALIPlayerController::ServerSetPlayerName_Implementation(const FString& Name)
{
	const FString Clean = FLIGameSettings::SanitizePlayerName(Name);
	AGameModeBase* GameMode = GetWorld()->GetAuthGameMode();
	if (!Clean.IsEmpty() && GameMode)
	{
		GameMode->ChangeName(this, Clean, false);
	}
	// The first name a friend sends is their arrival.
	if (!bNameAnnounced && !IsLocalController())
	{
		bNameAnnounced = true;
		LIChaos::Report(this, ELIMoment::Joined, PlayerState ? PlayerState->GetPlayerName() : Clean);
	}
}

void ALIPlayerController::ServerSetChaosPhysics_Implementation(bool bOn)
{
	if (!IsLocalController())
	{
		return; // only the host
	}
	if (ALIGameState* GameState = GetWorld()->GetGameState<ALIGameState>())
	{
		GameState->SetChaosPhysics(bOn);
	}
}

void ALIPlayerController::OnShovePressed()
{
	if (IsSettingsMenuOpen() || IsCoopPanelOpen() || !Cast<ALICharacter>(GetPawn()))
	{
		return;
	}
	ServerShove();
}

void ALIPlayerController::ServerShove_Implementation()
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - LastShoveTime < 0.5)
	{
		return;
	}
	LastShoveTime = Now;
	LIChaos::Shove(Cast<ALICharacter>(GetPawn()));
}

void ALIPlayerController::PawnLeavingGame()
{
	// A friend who leaves while driving: get out first, so the tractor stays on the farm (the engine destroys the
	// leaving player's pawn, which would otherwise be the vehicle).
	if (ALIVehicle* Vehicle = Cast<ALIVehicle>(GetPawn()))
	{
		Vehicle->ExitVehicle();
	}
	Super::PawnLeavingGame();
}

void ALIPlayerController::ReceivedPlayer()
{
	Super::ReceivedPlayer();
	// Now this machine's player is attached (and, on a friend's machine, the connection to the host is ready):
	// tell the server the name to show. The URL's ?Name= would be replaced by the platform nickname.
	if (IsLocalController())
	{
		ServerSetPlayerName(FLIGameSettings::Get().PlayerName);
	}
}

void ALIPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CloseCoopPanel(); // viewport widgets outlive the level
	Super::EndPlay(EndPlayReason);
}

FString ALIPlayerController::GetLanAddress()
{
	static FString Cached;
	if (Cached.IsEmpty())
	{
		if (ISocketSubsystem* Sockets = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM))
		{
			bool bCanBindAll = false;
			const TSharedRef<FInternetAddr> Address = Sockets->GetLocalHostAddr(*GLog, bCanBindAll);
			if (Address->IsValid())
			{
				Cached = Address->ToString(false);
			}
		}
		if (Cached.IsEmpty())
		{
			Cached = TEXT("127.0.0.1");
		}
	}
	return Cached;
}

// ---------------------------------------------------------------------------
// The co-op window (Slate, on top of the P menu)
// ---------------------------------------------------------------------------

void ALIPlayerController::OpenCoopPanel()
{
	UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr;
	if (!IsLocalController() || CoopPanel.IsValid() || !Viewport)
	{
		return;
	}

	const FLIGameSettings& Settings = FLIGameSettings::Get();
	const FSlateFontInfo TitleFont = FCoreStyle::GetDefaultFontStyle("Bold", 24);
	const FSlateFontInfo SectionFont = FCoreStyle::GetDefaultFontStyle("Bold", 13);
	const FSlateFontInfo BodyFont = FCoreStyle::GetDefaultFontStyle("Regular", 13);
	const FSlateFontInfo SmallFont = FCoreStyle::GetDefaultFontStyle("Regular", 11);
	const FLinearColor Accent(1.f, 0.78f, 0.25f);
	const FLinearColor Section(0.55f, 0.8f, 1.f);
	const FLinearColor Dim(0.7f, 0.7f, 0.68f);
	const FLinearColor Text(0.95f, 0.93f, 0.86f);

	const TSharedRef<SEditableTextBox> NameBox = SNew(SEditableTextBox)
		.Text(FText::FromString(Settings.PlayerName))
		.Font(BodyFont)
		.MinDesiredWidth(260.f);
	const TSharedRef<SEditableTextBox> AddressBox = SNew(SEditableTextBox)
		.Text(FText::FromString(Settings.LastJoinAddress))
		.Font(BodyFont)
		.MinDesiredWidth(260.f);

	TWeakObjectPtr<ALIPlayerController> WeakThis(this);
	// Every button first keeps the name the player typed.
	auto KeepName = [WeakThis, NameBox]()
	{
		const FString Clean = FLIGameSettings::SanitizePlayerName(NameBox->GetText().ToString());
		if (WeakThis.IsValid() && !Clean.IsEmpty() && Clean != FLIGameSettings::Get().PlayerName)
		{
			WeakThis->LIName(Clean);
		}
	};
	auto MakeButton = [&BodyFont](const FText& ButtonText, TFunction<void()> OnClick)
	{
		return SNew(SButton)
			.HAlign(HAlign_Center)
			.ContentPadding(FMargin(16.f, 7.f))
			.OnClicked_Lambda([OnClick]() { OnClick(); return FReply::Handled(); })
			[
				SNew(STextBlock).Text(ButtonText).Font(BodyFont)
			];
	};
	auto Label = [&](const FText& InText, const FSlateFontInfo& Font, const FLinearColor& Color)
	{
		return SNew(STextBlock).Text(InText).Font(Font).ColorAndOpacity(Color).AutoWrapText(true);
	};

	TSharedPtr<SVerticalBox> Content;
	const TSharedRef<SWidget> Panel =
		SNew(SBox)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SBorder)
			.BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.05f, 0.06f, 0.07f, 0.97f))
			.Padding(FMargin(30.f, 24.f))
			[
				SNew(SBox)
				.WidthOverride(560.f)
				[
					SAssignNew(Content, SVerticalBox)
				]
			]
		];

	auto AddRow = [&Content](const TSharedRef<SWidget>& Widget, float Bottom)
	{
		Content->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, Bottom)[Widget];
	};

	AddRow(Label(LOCTEXT("Title", "CO-OP"), TitleFont, Accent), 4.f);
	AddRow(Label(LOCTEXT("Intro", "Play this farm with up to 3 friends: one ploughs, one drives the truck, one builds. Chaos included."), SmallFont, Dim), 16.f);

	AddRow(SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 12.f, 0.f)
		[
			Label(LOCTEXT("YourName", "Your name"), BodyFont, Text)
		]
		+ SHorizontalBox::Slot().FillWidth(1.f)
		[
			NameBox
		], 18.f);

	const ENetMode NetMode = GetNetMode();
	if (NetMode == NM_Standalone)
	{
		AddRow(Label(LOCTEXT("HostSection", "HOST THIS FARM"), SectionFont, Section), 4.f);
		AddRow(Label(FText::Format(LOCTEXT("HostHelp",
			"Friends on the same network type: {0}\nOver the internet: give them your public IP and forward UDP port 7777 on the router, or all join one virtual LAN (ZeroTier, Radmin VPN) and use that address."),
			FText::FromString(GetLanAddress())), SmallFont, Dim), 8.f);
		AddRow(MakeButton(LOCTEXT("HostButton", "Host co-op game"), [WeakThis, KeepName]()
		{
			KeepName();
			if (WeakThis.IsValid())
			{
				WeakThis->LIHost();
			}
		}), 18.f);

		AddRow(Label(LOCTEXT("JoinSection", "JOIN A FRIEND"), SectionFont, Section), 6.f);
		AddRow(SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 12.f, 0.f)
			[
				Label(LOCTEXT("Address", "Host's address"), BodyFont, Text)
			]
			+ SHorizontalBox::Slot().FillWidth(1.f)
			[
				AddressBox
			], 8.f);
		AddRow(MakeButton(LOCTEXT("JoinButton", "Join"), [WeakThis, KeepName, AddressBox]()
		{
			KeepName();
			if (WeakThis.IsValid())
			{
				WeakThis->LIJoin(AddressBox->GetText().ToString());
			}
		}), 18.f);
	}
	else
	{
		const bool bHost = NetMode == NM_ListenServer;
		AddRow(Label(bHost
			? FText::Format(LOCTEXT("HostingNow", "You are hosting. Friends join with: {0} (UDP port 7777)."), FText::FromString(GetLanAddress()))
			: LOCTEXT("JoinedNow", "You are on a friend's farm."), BodyFont, Text), 10.f);
		AddRow(MakeButton(LOCTEXT("SaveName", "Use this name"), KeepName), 10.f);
		AddRow(MakeButton(bHost ? LOCTEXT("StopHosting", "Stop hosting (friends go back to their own farms)") : LOCTEXT("LeaveGame", "Leave and go back to my farm"),
			[WeakThis]()
			{
				if (WeakThis.IsValid())
				{
					WeakThis->LILeave();
				}
			}), 18.f);
	}

	AddRow(MakeButton(LOCTEXT("Close", "Close"), [WeakThis, KeepName]()
	{
		KeepName();
		if (WeakThis.IsValid())
		{
			WeakThis->CloseCoopPanel();
		}
	}), 0.f);

	CoopPanel = Panel;
	Viewport->AddViewportWidgetContent(Panel, 50);

	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(NameBox);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(Mode);
	SetShowMouseCursor(true);
}

void ALIPlayerController::CloseCoopPanel()
{
	if (!CoopPanel.IsValid())
	{
		return;
	}
	const TSharedRef<SWidget> Panel = CoopPanel.ToSharedRef();
	CoopPanel.Reset();
	if (UGameViewportClient* Viewport = GetWorld() ? GetWorld()->GetGameViewport() : nullptr)
	{
		Viewport->RemoveViewportWidgetContent(Panel);
	}
	if (IsSettingsMenuOpen())
	{
		ApplyMenuInputMode(); // back to the P menu
	}
	else
	{
		SetInputMode(FInputModeGameOnly());
		SetShowMouseCursor(false);
	}
}

#undef LOCTEXT_NAMESPACE
