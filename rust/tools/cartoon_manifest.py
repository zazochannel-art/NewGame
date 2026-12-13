"""Print `name<TAB>source` for every model in the baker's MAP (tools/bake_models.py), for blender_cartoon.py."""
import ast
import sys

src = open(sys.argv[1]).read()
tree = ast.parse(src)
mp = next(n.value for n in tree.body if isinstance(n, ast.Assign) and any(getattr(t, "id", "") == "MAP" for t in n.targets))
for k, v in zip(mp.keys, mp.values):
    print(f"{k.value}\t{sys.argv[2]}/{v.elts[0].value}")
