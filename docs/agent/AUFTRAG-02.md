# Arbeitsauftrag 02 für OpenCode – erster spielbarer Tag auf dem Gerät

Kontext wie in Auftrag 01: Der Code entsteht woanders (Claude). Du testest
auf Lens PC und auf dem RG35XX SP. Neu: pocketteaspeech **spielt jetzt
Tag 1** (Bar, Figuren, Dialog-Leiste, Platzhalter-Brühmenü).

## Grundregeln (wie Auftrag 01, plus Geräteschonung)

1. Keine Quelltexte ändern. Ausnahme: zweites Startskript in Teil C.
2. Spieldaten, Screenshots und Logs mit Spieltext nur ins Ergebnis-ZIP, nie in ein Git-Repo.
3. Auf dem Gerät nur in `…/ports/coffeetalk/` und in Startskripten dieses Ports schreiben.
4. **Geräteschonung (wegen des Hängers in Auftrag 01):**
   - Immer nur **ein** pocketteaspeech-Prozess gleichzeitig. Vor jedem Start prüfen: `pidof pocketteaspeech` muss leer sein.
   - Kein `kill -9`, keine Start/Stop-Serien. Ein hängender Lauf wird nach 120 s von `timeout` beendet; danach 10 s warten.
   - Läuft das Spiel aus dem Ports-Menü, beendet es Len mit **Select+Start**, nicht per SSH.
   - Reagiert das Gerät nicht mehr: aufhören, Len Bescheid geben, im Bericht notieren, was zuletzt lief.
5. SSH: Falls wieder Passwort-Login nötig ist, darfst du den `sshdev`-Wrapper aus Auftrag 01 weiterverwenden.

## Inhalt des ZIPs

- `pocketteaspeech/` – Repo-Stand (Commit in `VERSION.txt`), inkl. fertigem aarch64-Binary in `dist/`
- dieser Auftrag

## A. Installer neu laufen lassen (neuer Schritt `components`)

```
python3 pocketteaspeech/tools/brewkit-py/brewkit.py "<Pfad>/CoffeeTalk_Data" ~/pocketteaspeech-baked 2>&1 | tee brewkit.log
python3 pocketteaspeech/tools/brewkit-py/validate.py ~/pocketteaspeech-baked 2>&1 | tee validate.log
```

Erwartet zusätzlich zu Auftrag 01: Zeile
`components: {'Camera': 19, 'Animator': 42, 'Canvas': 54, 'CanvasGroup': 202, 'Light': 16, 'SpriteRenderer': 127, ...}`,
`manifest: 1866 files`, validate `errors: 0`. Abweichungen ins Protokoll.

Zusätzlich am PC (ohne Gerät), Story-Test:
```
cd pocketteaspeech && cmake -S . -B build && cmake --build build -j
./build/pocketteaspeech --story-test --baked ~/pocketteaspeech-baked --strategy best,worst,random --runs 50 --playthroughs 2 | tail -8
```
Erwartet: `coverage: 265 of 269 blocks visited`, alle Läufe `ending yes`, `errors 0`.
(Falls cmake/pkg-config fehlen: diesen Schritt überspringen und notieren.)

## B. Automatische Tests auf dem RG35XX SP

Nach dem Neuaufsetzen zuerst `probe` und prüfen, ob Ordner und SSH wie vorher sind.

```
cd pocketteaspeech
scripts/device.sh <ip> probe
scripts/device.sh <ip> deploy
scripts/device.sh <ip> deploy-baked ~/pocketteaspeech-baked      # ca. 110 MB, dauert etwas
OUT=$PWD/device-out/rg35xxsp scripts/device.sh <ip> all 2>&1 | tee device-out/rg35xxsp.txt
```

`all` macht jetzt zusätzlich `playtest`: Tag 1 spielt sich selbst
(deutsch, Layout „pixelgenau“, 90 s; dann englisch, Layout „ganze Szene“,
30 s) mit Screenshots alle 10 s und einer `bench play`-Zeile
(Bildzeiten, RAM).

## C. Spieltest mit Len (der wichtigste Teil)

1. Len startet **„Coffee Talk“ aus dem Ports-Menü**. Das startet jetzt das
   Spiel (Tag 1, deutsch, Layout pixelgenau, Barista-Name „Barista“).
   Steuerung: **A** Text weiter / Zutat wählen, **Steuerkreuz** im Brühmenü,
   **B** letzte Zutat zurück, **Y** Latte Art an/aus, **X** servieren,
   **Select+Start** beenden.
2. Len spielt ca. 10 Minuten (gerne bis zum Ende von Tag 1). Danach `scripts/device.sh <ip> log` sichern.
3. Lege auf dem Gerät ein zweites Startskript an: Kopie von `Coffee Talk.sh`
   als `Coffee Talk (ganze Szene).sh` im selben Ordner, darin die Zeile
   `PTS_LAYOUT=${PTS_LAYOUT:-pixel}` ändern zu `PTS_LAYOUT=${PTS_LAYOUT:-full}`.
   Len startet das auch kurz (2–3 Minuten). Danach dieses zweite Skript wieder löschen.
4. Frag Len und notiere **wörtlich**:
   - Ist der Text auf dem echten Bildschirm gut lesbar (Größe, Schärfe)? Zu groß, zu klein?
   - Erkennt man immer, wer spricht (Spitze an der Leiste, Pfeil über dem Kopf, Barista-Leiste)?
   - Welches Layout gefällt besser: pixelgenau oder ganze Szene?
   - Wirken Kamerafahrten und Zooms richtig? Ruckelt etwas?
   - Sehen die Figuren richtig aus (Mund beim Trinken, Tasse, Handy)?
   - Ließ sich das Brühmenü bedienen? Was war verwirrend?
   - Alles, was falsch oder seltsam wirkte (mit ungefährer Stelle im Dialog).
5. Falls Len an einer Stelle etwas Auffälliges sieht: Bitte ihn um ein Foto
   des Bildschirms (Handy reicht) und lege es mit Beschreibung ins Ergebnis.

## D. Odroid Go Advance (nur falls verfügbar)

Wie B, mit `OUT=$PWD/device-out/oga`. Bei Ordner-Problemen `PORTS_DIR`/`SH_DIR` setzen und notieren.

## Ergebnis

`auftrag02-ergebnis.zip` mit `REPORT.md`, `brewkit.log`, `validate.log`,
Story-Test-Ausgabe, `device-out/` (inkl. aller Screenshots) und Lens
Antworten/Fotos. **Nicht** ins ZIP: `baked/`.

`REPORT.md`: Teil A (erwartet/gemessen), Gerätedaten nach dem Neuaufsetzen,
alle `bench`-Zeilen als Tabelle, Kurzbeschreibung der Screenshots, Lens
Antworten wörtlich, alle Fehler mit genauer Meldung.
