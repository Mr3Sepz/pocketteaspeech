# Arbeitsauftrag 01 für OpenCode – pocketteaspeech

Du arbeitest auf Lens Linux-PC. pocketteaspeech ist eine native Engine für
**Coffee Talk** auf ARM-Handhelds (Repo: github.com/Mr3Sepz/pocketteaspeech,
Plan: `docs/ARCHITECTURE.md`). Der Code wird woanders (von Claude)
geschrieben. Deine Aufgabe ist alles, was **nur hier** geht: echte Geräte,
Lens Spielkopie, Internet für Referenzbilder.

Dieser Auftrag hat vier Teile (A–D). Arbeite sie der Reihe nach ab. Wenn ein
Teil scheitert, dokumentiere den Fehler genau und mach mit dem nächsten weiter.

## Grundregeln

1. **Keine Quelltexte ändern.** Ausnahme: Pfade/IPs in Kommandozeilen.
2. **Spieldaten nie veröffentlichen.** `baked/`, Screenshots mit Spielgrafik
   und Referenzbilder gehen nur ins Ergebnis-ZIP für Len, nie in ein Git-Repo.
3. **Auf den Geräten nur schreiben in** `…/ports/coffeetalk/` und das
   Startskript `Coffee Talk.sh`. Keine Systemdateien, keine anderen Ports,
   keine Spielstände anfassen, nichts außerhalb löschen.
4. Jeder Start auf dem Gerät muss von selbst enden (`--frames`,
   `scripts/device.sh` setzt zusätzlich 120 s Timeout). Reagiert ein Gerät
   nicht mehr: Len Bescheid geben, nicht in Schleife neu versuchen.
5. Während `scripts/device.sh` läuft, darf niemand Tasten am Gerät drücken.
   Läuft pocketteaspeech noch aus dem Ports-Menü, erst mit Select+Start beenden.

## Inhalt des ZIPs

- `pocketteaspeech/` – Repo-Stand (Commit siehe `pocketteaspeech/VERSION.txt`)
- `pocketteaspeech/dist/` – fertig gebautes aarch64-Binary + Startskript
  (du musst nicht bauen; falls doch: `scripts/build-arm64.sh`, braucht `pip install ziglang`)

## A. Installer am PC: `baked/` erzeugen

1. Python-Umgebung: das venv aus der Recon (`~/coffeetalk-recon/.venv`) oder
   ein neues. `pip install -r pocketteaspeech/tools/brewkit-py/requirements.txt`
2. `python3 pocketteaspeech/tools/brewkit-py/brewkit.py "<Pfad>/Coffee Talk/CoffeeTalk_Data" ~/pocketteaspeech-baked 2>&1 | tee brewkit.log`
3. `python3 pocketteaspeech/tools/brewkit-py/validate.py ~/pocketteaspeech-baked 2>&1 | tee validate.log`
4. Vergleiche mit den erwarteten Werten (Build 1.61). Jede Abweichung ins Protokoll:

   | Wert | erwartet |
   |---|---|
   | raw objects | 20181 in 296 classes, lenient 30, failed TG_SpineDataLibrarySO + LanguageSourceAsset |
   | story | 18 flowcharts, 13877 commands, 28 command types |
   | sprites / textures | 812 / 558, 0 failed |
   | spine / audio / fonts | 15 / 82 (44 VORBIS, 37 PCM16, 1 IMAADPCM) / 17 |
   | loc | en/say 7067, de/say 7065, en/ui 602, de/ui 569 |
   | validate.py | `errors: 0`, 90 fehlende Animationen (bekannter Datenfehler des Originals) |
   | Größe | ca. 335 MB |

## B. Tests auf dem RG35XX SP (muOS)

IP vermutlich `192.168.178.68` (sonst Len fragen). SSH-Login per Key wie bei pocketmz.

```
cd pocketteaspeech
scripts/device.sh <ip> deploy
scripts/device.sh <ip> deploy-baked ~/pocketteaspeech-baked
OUT=$PWD/device-out/rg35xxsp scripts/device.sh <ip> all 2>&1 | tee device-out/rg35xxsp.txt
```

`all` macht: deploy, probe, info, filtertest (Smoke-Test ohne Spieldaten)
und viewertest (echte Figuren). Danach:

1. **Startet es aus dem Ports-Menü?** Len startet „Coffee Talk“ einmal aus dem
   Ports-Menü (das ist noch der Smoke-Test: Ziegelwand mit zwei Gesichtern),
   beendet mit Select+Start. Dann `scripts/device.sh <ip> log` → Ausgabe sichern.
2. **Augentest mit Len (wichtig):** Starte den Figuren-Viewer interaktiv:
   `ssh root@<ip> 'cd <ports>/coffeetalk && ./pocketteaspeech --fullscreen --baked baked --cycle 3'`
   (Viewer läuft, bis Len Select+Start drückt.) Len soll mit **A** zwischen
   *linear* und *nearest* umschalten und mit dem Steuerkreuz Figuren und
   Animationen wechseln. Frag ihn und notiere wörtlich:
   - Welcher Filter sieht auf dem echten Bildschirm besser aus – bei der Figur, beim Ziegelmuster?
   - Wirken die Animationen flüssig? Ruckelt etwas, flackert etwas, fehlen Teile (Augen, Mund, Arme, Tasse, Handy)?
   - Reagieren die Tasten zuverlässig?

## C. Tests auf dem Odroid Go Advance

Firmware und Ordner zuerst herausfinden (nur lesend): `scripts/device.sh <ip> probe`.
Findet das Skript die Ordner nicht, setze `PORTS_DIR` und `SH_DIR` passend
(ArkOS z. B. `/roms/ports` für beides) und notiere, was du gesetzt hast.
Dann wie bei B, mit `OUT=$PWD/device-out/oga`. Der Augentest bei Len ist hier
kürzer: Ist Text-/Figurengröße auf 480×320 erkennbar, welcher Filter ist besser?

Falls das OGA kein SSH hat oder nicht erreichbar ist: Len fragen, ob er die
SD-Karte am PC einlegen kann. Dann `dist/coffeetalk` + `baked`-Teile per Hand
nach `ports/coffeetalk/` kopieren und Len den Port aus dem Menü starten lassen
(`log.txt` danach einsammeln).

## D. Referenzbilder aus YouTube (für das 4:3-Layout)

Ziel: Standbilder vom **Original am PC**, damit Claude Layout, Kamera und
Übergänge nachbauen kann.

1. Werkzeuge: `yt-dlp` und `ffmpeg` (per pip/Paketmanager, falls nötig).
2. Suche 2–3 Let's-Play-Videos von *Coffee Talk* (Episode 1, PC, englisch,
   möglichst ohne Facecam-Overlay, mindestens 720p). Notiere URL, Titel, Kanal.
3. Lade sie in 720p und ziehe Bilder heraus, z. B. ein Bild alle 15 s:
   `ffmpeg -i video.mp4 -vf fps=1/15 frames/%04d.png`
4. Wähle daraus **ca. 40–60 Bilder**, die diese Situationen zeigen (je 1–3 Bilder):
   Hauptmenü · Optionen · Spielstand laden/Profilwahl · Tagesübergang (Zeitung/Datum) ·
   Bar ohne Gast · Bar mit 1, 2 und 3 Gästen · Dialogbox mit Namensschild (kurze und
   lange Zeile) · Kamera herangezoomt · Brühen: leer, mit 1–3 Zutaten, Ergebnis/Servieren ·
   Latte Art · Handy: Startbildschirm, jede App (Rezepte, Social Media, Musik, Zeitung) ·
   Chatlog · Comic-Panel · Pausemenü · Abspann/Ending.
5. Speichere die Auswahl als JPEG (Qualität 85, 1280×720 oder kleiner) unter
   `refs/<nummer>_<situation>.jpg` und schreibe `refs/INDEX.md`: Dateiname,
   Situation, Video-URL, Zeitstempel. Alles andere (Videos, übrige Frames) löschen.

## Ergebnis

Erstelle **ein ZIP** `auftrag01-ergebnis.zip` mit:

- `REPORT.md` (siehe unten)
- `brewkit.log`, `validate.log`
- `device-out/` (alle Logs und Screenshots von beiden Geräten, inkl. `contact_sheet.png`)
- `refs/` mit `INDEX.md`

**Nicht** ins ZIP: `baked/`, Videos.

`REPORT.md` enthält:
1. Teil A: Tabelle erwartet/gemessen, Abweichungen
2. Pro Gerät: Firmware, Kernel, glibc, SDL-Version, Videotreiber, Renderer-Zeile,
   RAM frei, gesetzte Ordner, Exit-Codes aller Läufe
3. Alle `bench`-Zeilen als Tabelle (Filter × Zoom, Viewer) inkl. RSS
4. Kurzbeschreibung jedes Screenshots (sieht man Wand, Figur, Gesicht, Tasse?
   Grafikfehler? Unterschied linear/nearest?)
5. Lens Antworten aus den Augentests, wörtlich
6. Alles, was fehlgeschlagen ist, mit exakter Fehlermeldung und was du versucht hast
7. Teil D: Anzahl Bilder, welche Situationen fehlen
