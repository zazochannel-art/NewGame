# LOST ISLAND – Valea fermei (Rust + Bevy)

Portul jocului din Unreal Engine 5 (C++) în Rust, cu motorul [Bevy](https://bevy.org) 0.20.
Proiectul UE rămâne neatins în rădăcina repo-ului; tot ce e Rust stă în acest folder `rust/`.

## Pornire pe Windows

1. Instalează Rust de pe https://rustup.rs (alege „Default installation”). Pe Windows îți cere
   „Visual Studio C++ Build Tools”; le ai deja de la Visual Studio 2026.
2. Deschide un terminal în `C:\dev\NewGame\rust` și rulează:

   ```
   cargo run --release
   ```

   Prima compilare durează câteva minute (compilează motorul Bevy). Apoi pornește în câteva secunde.
   `rust-toolchain.toml` cere Rust stabil (Bevy 0.20 vrea cel puțin 1.97.1); `rustup` îl ia singur.

Teste (logica fermei, piața, terenul): `cargo test`.

## Comenzi

| Tastă | Ce face |
|---|---|
| Click / Esc | prinde / eliberează mouse-ul (mouse-ul rotește camera) |
| W A S D | mers pe jos sau condus tractorul |
| Shift | alergi (pe jos) / TURBO 48 km/h (tractor, cu unealta ridicată, arde de 3 ori mai multă motorină) |
| Spațiu | sari (pe jos) / frână de mână (tractor) |
| E | urcă / coboară din tractor; la siloz: descarcă buncărul tractorului, apoi vinde grâul; la pompă: plinul |
| T | schimbă unealta: plug → semănătoare → combină |
| Q | coboară / ridică unealta (coborâtă lucrează pământul, viteza maximă scade la 14 km/h) |
| Rotița | zoom cameră |
| F1 | ascunde / arată ajutorul |
| F2 | arcade (misiuni) pornit / oprit: oprit = ferma liberă |
| Enter | joc nou după „Joc terminat” |
| F8 (ținut) | timpul merge de 20 ori mai repede |
| F9 | tot grâul semănat se coace imediat (ca `LIRipenFields` din UE) |

## Arcade: misiuni

Jocul pornește în modul arcade: un șir de misiuni cu timp limită. Fiecare misiune își pregătește singură
câmpul, grâul și unealta, iar tractorul primește plinul. O săgeată portocalie deasupra ta arată ținta.

| # | Misiune | Ce faci (nivelul 1) |
|---|---|---|
| 1 | Încălzirea | treci cu tractorul prin 6 porți aurii pe drumul mare (50 s) |
| 2 | Arătura fulger | ară 30 de petice pe câmpul 1 (75 s) |
| 3 | Semănătorul grăbit | seamănă 30 de petice pe câmpul 2 (75 s) |
| 4 | Recolta de aur | recoltează 500 kg pe câmpul 3 (80 s) |
| 5 | Livrare expres | descarcă 600 kg în siloz (55 s) |
| 6 | Vânătoarea de monede | adună 10 monede de aur din vale (100 s) |
| 7 | Raliul văii | 12 porți pe drumul de centură (110 s) |

- **Scor**: puncte pentru fiecare poartă, petic, kg sau monedă; **combo** până la x5 dacă lucrezi fără
  pauze mai lungi de 3 s; la final bonus de timp și 1-3 stele. Ferma primește și monede ca premiu.
- **Vieți**: 3. Timpul expirat costă o viață și reiei misiunea; la 0 vieți jocul se termină (Enter = joc nou).
- **Niveluri**: după misiunea 7 o iei de la capăt cu nivelul următor: mai multă muncă, mai puțin timp,
  punctele se înmulțesc cu nivelul, iar tu primești o viață în plus (cel mult 5).
- **Record**: se salvează în `arcade_record.txt`, lângă `lost_island.exe`.
- Pentru capturi: `LI_MISSION=4` pornește direct de la misiunea 4; `LI_SCENE=gates` conduce singur prin porți.

## Ce e portat

- **Valea**: munți de jur împrejur, fundul văii ondulat, curtea fermei plată în mijloc, drumul de pământ
  (bucla + drumul principal cu curbă în S prin curte), cele 4 câmpuri plate de 20 × 20 m, lac în jur,
  pădure pe pante. Aceleași formule ca `ALIIslandGenerator` (mod vale), în metri.
- **Fermierul**: mers, alergat, sărit, pante, coliziune cu copaci și clădiri; cameră third-person.
- **Tractorul**: condus arcade cu suspensie pe cele 4 roți (înclinare și ruliu pe teren), pante care
  trag la vale, aderență diferită pe drum/câmp, viraj care scade cu viteza, roți care se învârt și virează,
  32 km/h pe drum, 14 km/h cu unealta coborâtă, motorină 60 L (rezervor gol = merge încet), pompă în curte.
- **Agricultura**: fiecare câmp are 10 × 10 petice. Iarbă → arat (plug) → semănat (semănătoare, 3 monede
  peticul, pe datorie dacă n-ai bani) → răsare → crește → copt (8 minute) → recoltat (combina, 25 kg) →
  miriște → arat din nou. Grâul copt lăsat 12 minute se usucă și dă doar 40 %.
- **Economia**: buncăr de 2000 kg în tractor, siloz în colțul de nord-vest al curții, preț 0,5 monede/kg
  cu piață zilnică (aceeași formulă: val lent + variație zilnică, 0,65 – 1,4), trend „crește/scade mâine”.
- **Zi și noapte**: o zi de joc = 24 de minute, soarele se mișcă, cer de seară și de noapte.

## Ce nu e portat încă

- Construcțiile (depozite de pietriș/cherestea/cărămizi, basculanta, hambar și casă pe parcele).
- Celelalte vehicule (pickup, basculantă, buggy, off-roader, buldozer) și remorca de cereale; dealerul.
- Modelele importate (Poly Pizza / Quaternius) și personajul: aici totul e făcut din forme simple în cod.
- Ploaia, salvarea jocului, meniul de setări (P), cele 8 limbi (acum doar română).
- Co-op 2-4 jucători și fizica haotică (vaci care zboară, împins cu V).
- Insula (supraviețuire, scufundări, mistreți).

## Structura codului

| Fișier | Ce conține | Echivalent UE |
|---|---|---|
| `src/valley.rs` | terenul văii, drumuri, câmpuri, aderență | `LIIslandGenerator` |
| `src/farm.rs` | petice, creștere, unelte, piață, siloz | `LIFarmField`, `LIGameState` |
| `src/tractor.rs` | tractorul și uneltele | `LIVehicle`, `LIFarmVehicles` |
| `src/player.rs` | fermierul, camera, tasta E | `LICharacter`, `LIPlayerController` |
| `src/scenery.rs` | siloz, hambar, casă, pompă, copaci, soare | `LIGameMode::SpawnFarm`, `LIFuelPump` |
| `src/hud.rs` | textele de pe ecran | `LIHUD` |
| `src/missions.rs` | modul arcade: misiuni, porți, monede, scor, combo, vieți, record | – (nou în portul Rust) |
| `src/demo.rs` | capturi automate (`LI_SHOT=poza.png LI_SCENE=field`) | `LIArtShots` |
