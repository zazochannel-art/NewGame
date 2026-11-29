# Farming

The farm loop in the valley: **plough, sow, wait, harvest, sell**.

## Fields (`ALIFarmField`)

- Four fields of 20 x 20 m, one in each corner around the farmyard, marked by wooden corner posts. The valley generator flattens them (`GetFieldRects`, `GetFieldWeight`) and keeps grass, trees and rocks off them.
- Each field is a grid of 2 m patches (10 x 10). A patch goes:
  Grass -> **Plowed** (plough) -> **Sown** (seeder) -> Sprout -> Growing -> **Ripe** (time) -> **Stubble** (harvester, gives grain) -> plough again.
- **Seed costs coins**: the seeder pays `SeedCostPerCell` (3 coins) for every patch it sows. With too few coins it stops sowing and says so. If the farm is broke *and* has no grain anywhere (silo or trailer), the seed comes on credit (free), so you can never get stuck.
- **Ripe wheat does not wait forever**: after `RipeHoldSeconds` (12 real minutes) a ripe patch **withers** (grey-brown, bent stalks). The harvester still cuts it, but it gives only 40% of the grain (`WitheredYieldFraction`). The HUD field line warns "withered X% (harvest soon!)".
- Growing from sowing to ripe takes `GrowthSeconds` (8 real minutes by default), up to 50% faster while it rains (see [Weather.md](Weather.md)). Ploughing destroys whatever grows.
- The server owns the state; the per-patch states replicate as one byte array, and every machine rebuilds the look (soil and furrows as a procedural mesh, wheat as instanced cones) at most 4 times a second.

## Tractor implements

The tractor carries one implement on its hitch:

| Key | Action |
|---|---|
| **T** (gamepad LB) | switch implement: Plough, Seeder, Harvester (only while raised) |
| **Q** (gamepad RB) | lower / raise the implement |

With the implement lowered the tractor is limited to 14 km/h, and every patch under the implement's 3.2 m width is worked as you drive. The HUD shows the field under the tractor ("Field 2: ploughed 40% growing 30% ripe 0%").

## Selling

Harvested grain goes into the **grain trailer** (2000 kg), which starts hitched behind the tractor, behind the implement. Without a hitched trailer, or with a full one, the harvester does not cut (a message says why). The tractor HUD shows the trailer's load.

- Hitch / unhitch: get out, look at the trailer and press E. To hitch, the tractor's coupling (behind the implement) must be within about 4 m of the trailer's drawbar; the trailer then lines up behind the tractor. Unhitched, it stands on its brakes. It also lets go if the tractor is reset with R.
- Unloading: park the loaded trailer within about 18 m of the **grain silo** (north-west corner of the yard), walk up to the silo and press E ("Unload 1800 kg grain into the silo"). The grain stays in the silo (and in the save) until you sell it.
- Selling: with no loaded trailer next to it, E at the silo sells everything in it at **today's price** ("Sell 1800 kg grain for 950 coins (today 52 coins / 100 kg, rising tomorrow)"). A finished barn pays 25% more.

## Grain market

The grain price changes every in-game day (`ALIGameState::GetMarketMultiplierForDay`): between about 65% and 140% of the base price, a slow swell over a few days plus a daily wobble. It is computed from the day number alone, so every machine agrees and a loaded save has the same prices. The HUD shows "Grain price: 52 / 100 kg (rising tomorrow)"; the forecast for tomorrow is always right, so keeping grain in the silo for a better day pays off.

The farm starts with 500 coins; coins pay for building materials (see [Construction.md](Construction.md)). The trailer's load is not saved yet (vehicles are not saved).

Saving: coins, grain and every field's patches (state and growth) are saved with the valley game.

## Test checklist (PIE)

1. Four fields with corner posts around the yard; no grass blades or trees on them.
2. Tractor: T cycles Plough / Seeder / Harvester (the model behind changes). Q lowers it, the speed drops to ~14 km/h.
3. Drive over a field with the plough: brown furrows appear behind the tractor; the HUD line shows the ploughed percentage.
4. Seeder over ploughed ground: darker sown soil. After ~1 minute green shoots, later tall green wheat, after 8 minutes golden wheat.
5. Harvester over ripe wheat with the trailer hitched: it turns to stubble and the trailer fills (grain visible in the bin). Unhitched: nothing is cut and a message says to hitch the trailer.
6. Tow the trailer to the silo: it follows through turns without jitter. E at the silo empties it, coins go up, a "Sold grain" message appears.
7. F5 save, F9 load: fields, coins and grain are as they were.
8. Seeder: coins drop by 3 for every patch sown; the tractor HUD says "Seed: 3 coins per patch".
9. `LIRipenFields` in the console makes every growing patch ripe. Wait 12 minutes (or lower `RipeHoldSeconds`): the wheat turns grey-brown and bends; harvesting it gives less grain.
10. E at the silo with the loaded trailer only unloads; E again sells. The HUD price changes at midnight (`LISetTime 23.9` to check).
