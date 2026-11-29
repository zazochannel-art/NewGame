#!/usr/bin/env python3
"""Keep Content/Translations/LostIsland.tsv in step with the LOCTEXT texts in Source/.

Run from anywhere:  python Tools/Localization/update_translations.py

* New LOCTEXT / NSLOCTEXT texts get a row (translations empty = shown in English until filled in).
* Texts removed from the code lose their row.
* If the English of a text changed, its old translations are cleared (they no longer match) and listed.
* Placeholders ({0}, {1}, ...) that differ between English and a translation are reported.

The file is UTF-8 (with BOM, so Excel opens it correctly), tab separated:
  row 1: Namespace, Key, then one language code per column (en first)
  row 2: #Name, (empty), then each language's own name, shown in the game's menu
To add a language, add a column with its code and name; the game picks it up on the next start.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SOURCE = os.path.join(ROOT, "Source")
TABLE = os.path.join(ROOT, "Content", "Translations", "LostIsland.tsv")

STR = r'"((?:[^"\\]|\\.)*)"'
LOC = re.compile(r'\b(NSLOCTEXT|LOCTEXT)\s*\(\s*(?:' + STR + r'\s*,\s*)?' + STR + r'\s*,\s*((?:' + STR + r'\s*)+)\)', re.S)
NAMESPACE = re.compile(r'#define\s+LOCTEXT_NAMESPACE\s+"([^"]+)"')
PLACEHOLDER = re.compile(r'\{[^{}]*\}')


def unescape_cpp(text):
    return text.replace('\\"', '"').replace("\\n", "\n").replace("\\t", "\t").replace("\\\\", "\\")


def escape_cell(text):
    return text.replace("\t", "\\t").replace("\n", "\\n")


def unescape_cell(text):
    return text.replace("\\t", "\t").replace("\\n", "\n")


def extract():
    texts = {}
    for folder, _, files in os.walk(SOURCE):
        for name in files:
            if not name.endswith((".cpp", ".h")):
                continue
            path = os.path.join(folder, name)
            code = open(path, encoding="utf-8").read()
            defines = list(NAMESPACE.finditer(code))
            for match in LOC.finditer(code):
                if match.group(1) == "NSLOCTEXT":
                    namespace = match.group(2)
                else:
                    before = [d for d in defines if d.start() < match.start()]
                    if not before:
                        print(f"warning: LOCTEXT without LOCTEXT_NAMESPACE in {path}")
                        continue
                    namespace = before[-1].group(1)
                key = match.group(3)
                english = unescape_cpp("".join(re.findall(STR, match.group(4))))
                old = texts.get((namespace, key))
                if old is not None and old != english:
                    print(f"warning: {namespace}/{key} has two different English texts: '{old}' / '{english}'")
                texts[(namespace, key)] = english
    return texts


def read_table():
    codes, names, rows = ["en"], ["English"], {}
    if not os.path.exists(TABLE):
        return codes, names, rows
    with open(TABLE, encoding="utf-8-sig") as handle:
        lines = [line.rstrip("\r\n") for line in handle if line.strip()]
    for line in lines:
        cells = line.split("\t")
        if cells[0] == "Namespace":
            codes = cells[2:]
        elif cells[0] == "#Name":
            names = cells[2:]
        elif not cells[0].startswith("#") and len(cells) >= 3:
            rows[(cells[0], cells[1])] = [unescape_cell(c) for c in cells[2:]]
    names += codes[len(names):]
    return codes, names, rows


def main():
    texts = extract()
    codes, names, rows = read_table()
    width = len(codes)
    out = {}
    for key, english in sorted(texts.items()):
        cells = rows.get(key, [english] + [""] * (width - 1))
        cells = (cells + [""] * width)[:width]
        if cells[0] != english:
            if key in rows:
                print(f"changed English, translations cleared: {key[0]}/{key[1]}: '{cells[0]}' -> '{english}'")
            cells = [english] + [""] * (width - 1)
        out[key] = cells
    for key in rows:
        if key not in out:
            print(f"removed: {key[0]}/{key[1]}")
    missing = {code: 0 for code in codes[1:]}
    for (namespace, key), cells in out.items():
        wanted = sorted(PLACEHOLDER.findall(cells[0]))
        for code, text in zip(codes[1:], cells[1:]):
            if not text:
                missing[code] += 1
            elif sorted(PLACEHOLDER.findall(text)) != wanted:
                print(f"placeholders differ ({code}) {namespace}/{key}: '{text}'")
    os.makedirs(os.path.dirname(TABLE), exist_ok=True)
    with open(TABLE, "w", encoding="utf-8-sig", newline="\n") as handle:
        handle.write("\t".join(["Namespace", "Key"] + codes) + "\n")
        handle.write("\t".join(["#Name", ""] + names[:width]) + "\n")
        for (namespace, key), cells in out.items():
            handle.write("\t".join([namespace, key] + [escape_cell(c) for c in cells]) + "\n")
    print(f"{len(out)} texts, languages: {', '.join(codes)}")
    for code, count in missing.items():
        if count:
            print(f"  {code}: {count} texts not translated yet (shown in English)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
