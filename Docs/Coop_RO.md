# Co-op și fizică haotică

## Ce e nou

- **Co-op pentru 2-4 jucători** pe aceeași fermă: unul ară cu tractorul, altul cară cu camionul, altul construiește.
  Gazda (host) ține lumea și salvarea; prietenii intră prin adresă (IP).
- **Fizică haotică** (pornită implicit, se poate opri din meniul P, doar gazda):
  - vacile, oile și găinile lovite de un vehicul mai repede de ~14 km/h zboară prin aer, se rostogolesc și sar de 1-2 ori;
  - un jucător pe jos lovit de un vehicul e aruncat în aer (fără pagube);
  - baloții de fân, butoaiele și conurile sar în aer când le lovești;
  - vehiculele se răstoarnă mai ușor, sar la ciocniri tari și se controlează mai greu în aer (R le pune înapoi pe roți);
  - **V** pe jos împinge ce e în fața ta: un animal, un obiect sau alt jucător.
- **Fluxul de momente** (dreapta sus), văzut de toți, în limba fiecăruia: „Ana a trimis o vacă în zbor 23 m!”,
  „RECORD NOU!”, „Ion s-a răsturnat!”, „X a venit la fermă”. Bun pentru clipuri.
- Numele fiecărui jucător plutește deasupra lui (cu o culoare proprie).

## Cum joci cu prietenii

1. **P** → rândul **Co-op: găzduiește sau intră la prieteni** → Enter.
2. Scrie-ți numele.
3. Gazda apasă **Găzduiește joc co-op**. Jocul se salvează și ferma se redeschide pentru prieteni (câteva secunde).
   În dreapta sus apare adresa la care intră prietenii.
4. Prietenii: în aceeași fereastră scriu adresa gazdei la **Adresa gazdei** și apasă **Intră**.
5. Pentru a ieși: aceeași fereastră → **Ieși** (prietenul se întoarce la ferma lui) sau **Oprește găzduirea** (gazda).

Comenzi în consolă (tasta ~): `LIHost`, `LIJoin 192.168.1.20`, `LILeave`, `LIName Igor`, `LIChaosMode 0|1`.

### Prin internet

Jocul folosește rețeaua Unreal pe **portul UDP 7777**:
- **Aceeași rețea (LAN)**: adresa din fereastră (de ex. 192.168.1.5) e de ajuns.
- **Internet, cel mai simplu**: toți instalați **ZeroTier** sau **Radmin VPN**, intrați în aceeași rețea virtuală
  și folosiți adresa gazdei din acea rețea.
- **Internet, fără VPN**: gazda deschide (port forwarding) portul UDP 7777 pe router către PC-ul ei și le dă prietenilor
  IP-ul public.
- La prima găzduire Windows întreabă de firewall: alege **Permite**.

Prietenii au nevoie de aceeași versiune a jocului (un build împachetat: în editor, Platforms → Windows → Package Project).

## Testare pe un singur PC

Varianta rapidă, în editor: lângă butonul Play → **Number of Players: 2**, **Net Mode: Play As Listen Server** → Play.
Se deschid două ferestre, deja conectate.

Varianta reală (cu fereastra Co-op), două jocuri separate:

```
"D:\Instal\UE_5.8\Engine\Binaries\Win64\UnrealEditor.exe" "C:\dev\NewGame\LostIsland.uproject" -game -windowed -ResX=1280 -ResY=720
```

Pornește comanda de două ori. În prima: P → Co-op → Găzduiește. În a doua: P → Co-op → adresa `127.0.0.1` → Intră.

## Ce se sincronizează

Totul e calculat de gazdă și trimis prietenilor: vehiculele (cu remorca), câmpurile (arat, semănat, recoltat),
silozul, banii, construcțiile, depozitele, animalele, obiectele din curte, gardurile rupte, ora și ploaia.
Terenul și clădirile fixe se construiesc pe fiecare PC din aceeași „sămânță”. Doar gazda poate salva;
autosalvarea merge la 5 minute.

## Limitări cunoscute (de îmbunătățit)

- Fără Steam încă (invitații din lista de prieteni Steam ar fi pasul următor).
- Un singur loc în vehicul (fără pasager).
- Un prieten care iese își păstrează inventarul doar dacă a prins o salvare (autosalvare / F5 la gazdă).
