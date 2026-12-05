# Credits

## Vehicle models

Low-poly models from [Poly Pizza](https://poly.pizza), imported into `Content/Vehicles` with
`Tools/VehicleModels/import_vehicles.py`. The `.glb` files in `Tools/VehicleModels` are the originals with their
node transforms baked into a single mesh (`flatten_glb.py`); the geometry and textures are unchanged.

| In game | Model | Author | Licence |
| --- | --- | --- | --- |
| Tractor | [Tractor](https://poly.pizza/m/5TGoA5N14c5) | Poly by Google | [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/) |
| Pickup | [Pickup Truck](https://poly.pizza/m/qn4grQgHm8) | Quaternius | [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) |
| Bulldozer | [Bulldozer](https://poly.pizza/m/eY1N7Rz9Drr) | Poly by Google | [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/) |
| Buggy | [Buggy](https://poly.pizza/m/eZ_13w7qZh7) | Nick Slough | [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/) |
| Off-roader | [SUV model on Poly Pizza](https://poly.pizza/m/8zk4o6nALW) | IvOfficial | [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/) |

Changes for CC BY models: scaled, rotated and merged into one mesh; used as vehicle bodies.

## Own art made in Blender

The nature pack (`Content/Art/Nature`: trees, rocks, bushes, grass) and the farm-yard buildings
(`Content/Art/Buildings`: finished barn and farmhouse, grain silo, gravel/timber/brick depots, fuel pump) are original
models generated from code by `Tools/Blender/make_nature.py` and `make_buildings.py` (Blender 5.3, fixed seeds,
shared helpers in `li_blender.py`). The code-built models stay as the fallback when the assets are missing.
To change them, edit a script, then run (editor closed):

```
D:\Instal\blender.exe --background --factory-startup --python Tools\Blender\make_nature.py -- --preview
D:\Instal\blender.exe --background --factory-startup --python Tools\Blender\make_buildings.py -- --preview
UnrealEditor-Cmd.exe LostIsland.uproject -run=pythonscript -script="Tools\Blender\import_art.py" -unattended -nosplash
```

In game, the console command `LIArtShots 1` finishes the building sites and photographs every yard building.
