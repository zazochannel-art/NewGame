# Mina de aur – Faza 1 (Unreal)

Ce face faza 1: o mină de blocuri (pământ, nisip, rocă moale/tare, rocă densă), cu aur, argint, cupru, fier, cărbune și diamante. Pui cu mâna în pământ, scoți minereu, îl pui în sac și îl vinzi la stație. Banii apar în sus pe ecran (când HUD-ul este legat, vezi mai jos).

## Ce e în cod

- `Source/LostIsland/Public/Mining/LIMineTypes.h`: roci, minereuri, prețuri, greutăți, duritate (toate numerele de ajustat sunt aici).
- `ALIMine` (`Mining/LIMine.*`): grila minei, generare după seed, mesh construit la runtime (ProceduralMeshComponent), săpare, raycast, distanța până la stație.
- `ULIMiningComponent` (`Mining/LIMiningComponent.*`): ține sacul și banii, sapă cât timp e apăsat butonul, vinde la stație.
- `ALICharacter`: componenta de minerit, input-ul de săpat (clic stânga ținut apăsat) și de vânzare (tasta Y).

## Cum o pui în nivel

1. Compilează proiectul (editorul trebuie închis sau folosește Live Coding).
2. În editor, din Place Actors caută `LIMine` și pune-l în nivel, în zona unde pornești.
3. Pune stația (are coordonate fixe în mină): jucătorul trebuie să fie la maxim 2 m de ea ca să vândă.
4. Pornește jocul, ține clic stânga pe o țintă, apasă Y lângă stație.

## Ce NU e încă (faza 1)

- HUD: notificările există (`OnNotice` pe componentă), dar nu sunt desenate. Următorul pas.
- Replicare (co-op): săparea e locală.
- Unelte, rafinare, mașini, transport, automatizare: fazele 2–4.
- Mesh-ul e cubic; terenul neted vine mai târziu.
- Materialul cu culori de vârf trebuie setat în editor (`CellMaterial` pe `ALIMine`); fără el, culorile pot să nu apară.
