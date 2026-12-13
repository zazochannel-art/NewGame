# Mina de aur – Faza 1 (Unreal)

Ce face faza 1: o mină de blocuri (pământ, nisip, rocă moale/tare, rocă densă), cu aur, argint, cupru, fier, cărbune și diamante. Pui cu mâna în pământ, scoți minereu, îl pui în sac și îl vinzi la stație. Banii apar în sus pe ecran (când HUD-ul este legat, vezi mai jos).

## Ce e în cod

- `Source/LostIsland/Public/Mining/LIMineTypes.h`: roci, minereuri, prețuri, greutăți, duritate (toate numerele de ajustat sunt aici).
- `ALIMine` (`Mining/LIMine.*`): grila minei, generare după seed, mesh construit la runtime (ProceduralMeshComponent), săpare, raycast, distanța până la stație.
- `ULIMiningComponent` (`Mining/LIMiningComponent.*`): ține sacul și banii, sapă cât timp e apăsat butonul, vinde la stație.
- `ALICharacter`: componenta de minerit, input-ul de săpat (clic stânga ținut apăsat) și de vânzare (tasta Y).

## Cum o pornești

1. Compilează proiectul pe PC (vezi mai jos).
2. Pornești jocul. Dacă nivelul nu are o mină, se creează una la nivelul pământului, lângă jucător, cu suprafața deasupra celui mai înalt punct al terenului de sub ea (`ULIMiningComponent::bSpawnMineIfMissing`, `HighestGroundUnderMine`). Jucătorul este dus pe suprafața minei, lângă stația de vânzare. Terenul nu o mai ascunde, pentru că suprafața e ridicată peste el.
3. Ții clic stânga pe o țintă ca să sapi. Mesajele apar deasupra țintei, banii și sacul sunt în colțul din stânga sus.
4. Ca să vinzi, stai lângă stație și apeși Y.

Dacă vrei o mină pusă de tine în nivel, adaug-o din Place Actors (`LIMine`). Componenta o găsește și nu mai creează una.

## Ce NU e încă (faza 1)

- HUD: desenat în cod (`ALIHUD::DrawMiningHUD`). Compilează, dar nu e încă testat în joc.
- Animalele de fermă (vaci, oi, găini) sunt oprite: `bSpawnFarmAnimals = false` în `LIGameMode.cpp`, funcția `SpawnYardProps`.
- Replicare (co-op): săparea e locală.
- Unelte, rafinare, mașini, transport, automatizare: fazele 2–4.
- Mesh-ul e cubic; terenul neted vine mai târziu.
- Culorile de vârf vin din `LIGetVertexColorMaterial()` (doar în editor). În jocul împachetat mina apare gri.
