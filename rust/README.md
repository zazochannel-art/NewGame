# Șoricelul – misiuni în casa stăpânului (Rust + Bevy)

Ești un șoricel. Intri în casă prin gaura din perete, furi bunătăți și le duci în cuib, iar stăpânul casei
umblă prin camere cu mătura și încearcă să te prindă. Joc făcut în Rust cu motorul [Bevy](https://bevy.org) 0.20.
(Acest folder a început ca portul fermei LOST ISLAND; ferma și misiunile ei arcade sunt în istoricul git.
Proiectul Unreal din rădăcina repo-ului rămâne neatins.)

## Pornire pe Windows

```
cd C:\dev\NewGame\rust
cargo run --release
```

Prima compilare durează câteva minute. Exe-ul e `target\release\lost_island.exe` (numele vechi, ca să meargă
scurtătura de pe Desktop). Teste: `cargo test`.

## Comenzi

| Tastă | Ce face |
|---|---|
| W A S D | fugi (direcția camerei) |
| Shift | sprint, dar faci zgomot: stăpânul te aude de la 4 m |
| Spațiu | sari (60 cm: de pe podea pe scaun, de pe scaun pe masă) |
| E | iei / lași jos un lucru |
| Click / Esc | prinde / eliberează mouse-ul (mouse-ul rotește camera) |
| Rotița | zoom |
| F1 | ascunde ajutorul |

## Misiuni

1. **Intră în casă**: găsește gaura de șoarece din peretele de sud.
2. **Cașcavalul**: scaun → masa din bucătărie, ia cașcavalul (E), du-l în cuib (lângă gaură).
3. **Firimiturile**: 6 firimituri prin sufragerie (pe jos, pe canapea, pe fotoliu, pe comoda TV).
4. **Biscuitul de pe raft**: în dormitor, cutia de jucării → comoda → raftul de cărți.
5. **Cheia stăpânului**: de pe măsuța din sufragerie, cu stăpânul mai rapid și mai atent.

## Stăpânul

- Patrulează prin bucătărie, dormitor și sufragerie, trece prin uși.
- Vede în fața lui (120°, 7,5 m), nu prin pereți și nu sub mese, scaune sau măsuțe: acolo te ascunzi.
- Lumina de deasupra lui: galben = a observat ceva și se oprește să se uite, roșu = te fugărește cu mătura,
  portocaliu = te caută unde te-a văzut ultima dată. După câteva secunde fără să te vadă renunță.
- Te prinde dacă ajunge lângă tine (și pe masă!). Nu încape prin gaura de șoarece: grădina e sigură.
- Capcane de șoareci pe jos: sari peste ele.
- 3 vieți. Prins = pierzi lucrul cărat (se întoarce la locul lui) și o iei de la grădină. La 0 vieți reîncepi
  misiunea. Cu fiecare misiune stăpânul devine mai rapid.

## Codul

| Fișier | Ce conține |
|---|---|
| `src/house.rs` | casa, mobila, coliziunile, camerele și ușile |
| `src/player.rs` | șoricelul și camera |
| `src/owner.rs` | stăpânul: vedere, auz, patrulare, urmărire, căutare |
| `src/game.rs` | misiuni, lucruri de furat, capcane, vieți, texte pe ecran |
| `src/demo.rs` | capturi automate: `LI_SHOT=poza.png LI_SCENE=garden\|kitchen\|living\|run` |
