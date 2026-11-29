# Limbile jocului

Jocul are acum 8 limbi: engleză, română, rusă, ucraineană, germană, franceză, spaniolă și italiană.

## Cum schimbi limba
1. În joc apasă **P** (sau Esc când nu ești în editor) ca să deschizi meniul.
2. Al doilea rând e **Limbă (Language)**. Apasă stânga/dreapta (sau click pe săgeți) ca să alegi limba.
3. Toate textele se schimbă imediat (HUD, meniu, mesaje, obiecte). Alegerea se ține minte în `GameUserSettings.ini`.

La prima pornire jocul alege singur limba Windows-ului, dacă o are (de exemplu română sau rusă); altfel engleza.

## Unde sunt traducerile
Fișierul `Content/Translations/LostIsland.tsv` (UTF-8, separat prin TAB). Se deschide în Excel / LibreOffice sau în orice editor de text.
- Rândul 1: codurile limbilor (`en`, `ro`, `ru`, ...). Rândul 2: numele limbii, așa cum apare în meniu.
- Fiecare rând următor e un text din joc; coloana `en` e originalul din cod.
- O celulă goală = textul apare în engleză. `{0}`, `{1}` sunt locuri pentru numere/nume și trebuie păstrate.
- Ca să adaugi o limbă nouă, adaugă o coloană (cod + nume) și completează traducerile. Nu trebuie recompilat; ajunge să repornești jocul.

## Când apar texte noi în cod
Rulează `python Tools/Localization/update_translations.py`. Adaugă rândurile noi (goale), scoate textele șterse și îți spune ce lipsește.
