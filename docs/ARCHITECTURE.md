# pocketteaspeech – Architektur und Projektplan (v0.3)

*Name „pocketteaspeech“ (passend zu pocketmz/pocketfedi). Native Neuimplementierung der Engine von **Coffee Talk** (Build 1.61, Unity 2018.4.9f1) für ARM-Linux-Handhelds, verteilt über PortMaster. Nutzer bringen ihre eigene Spielkopie mit.*

Grundlage: `REPORT.md` der Recon-Phase plus eigene Nachprüfung der Daten in `data/` und `private/` (Stand 2026-12-04).

---

## 0. Kurzfassung: die Entscheidungen

| Thema | Entscheidung | Kurzbegründung |
|---|---|---|
| Weg | **B: eigene Engine** | Spiel ist datengetrieben, Story liegt komplett in Daten |
| Sprache / Stack | **C++17 + SDL2 (SDL_Renderer mit GLES2-Backend), Build und Testablauf von pocketmz übernommen** | Gleicher Stack wie pocketmz: zig-Cross-Build gegen glibc 2.28, `scripts/device.sh`, Agent-Testanleitung. Spine-Meshes über `SDL_RenderGeometry` (SDL ≥ 2.0.18, Gerät hat 2.28.5). Kein Mono-Overhead, und C++ hält uns sauber vom dekompilierten C#-Code fern |
| Spine | **eigene Mini-Runtime („spine-lite“)**, kein spine-cpp | Das Spiel nutzt nur einen winzigen Spine-Teil (siehe §1.3). Die offizielle Runtime verlangt eine Spine-Editor-Lizenz und passt nicht zu GPL |
| Story | **Fungus-Teilmenge als Bytecode-/JSON-VM** | 29 Kommandotypen, 2 Variablen, kein Lua. Fungus ist MIT-lizenziert, die Semantik dürfen wir aus dem offiziellen Quellcode übernehmen |
| Texturen | **verlustfrei (PNG auf SD, RGBA8888 im RAM)**, **kein** ETC/ASTC | Pixelart verträgt keine Blockkompression. ETC2 braucht GLES3. RAM reicht problemlos (§1.1) |
| Auflösung | **natives 4:3-Layout**, primär 640×480 | Das Original zeigt auf 4:3 Balken (fest 16:9). Unser Layout ist ein echter Mehrwert |
| Assets | **Installer extrahiert aus der Nutzerkopie** (erst Python am PC, später C++ auf dem Gerät) | schnell iterieren, später PortMaster-tauglich |
| Lizenz | **GPLv3** (wie pocketmz) | Code teilbar, keinerlei Spieldaten im Repo |
| Name | Engine-Repo **`pocketteaspeech`**, PortMaster-Paket **`coffeetalk`** mit Startskript `Coffee Talk.sh` | Reimplementierungen tragen einen eigenen Namen (EasyRPG, GemRB, OpenFodder); der Spielname steht nur im PortMaster-Eintrag |
| Sprachen | **Englisch + Deutsch** | weitere Sprachen später, die Engine bleibt sprachneutral |

**Vorgehen:** Erst die zwei größten technischen Unbekannten auf dem Gerät klären (Spine-Rendering und Pixelart-Skalierung), dann eine Story-VM, die headless alle 14 Tage durchspielen kann, dann der Vertical Slice „Tag 1“ auf dem RG35XX SP.

---

## 1. Korrekturen und Ergänzungen zum Recon-Report

Der Report ist sehr gut. Bei der Nachprüfung haben sich aber ein paar Punkte deutlich verschoben:

### 1.1 RAM ist kein Hauptrisiko
Die „0,81 GiB dekodierte Texturen“ enthalten Konzeptkunst und Galeriebilder (bis 2048²), sieben 2048²-SDF-Fontatlanten (CJK), Unity-Standardressourcen und Platzhalter. Im eigentlichen Spiel ist pro Szene nur ein Bruchteil davon sichtbar:

| Posten (Bar-Szene) | Schätzung RAM |
|---|---:|
| Bar-Hintergrund + Deko-Atlas (u. a. 2048² `background_Decoretion`) | ~20 MB |
| 2–4 Charakter-Atlanten (je 512², vereinzelt größer) | ~2–8 MB |
| UI-Atlas (`ui` 2048²), Brewing, Handy | ~25 MB |
| Glyph-Cache für Pixelfonts (1–2 Seiten à 1024² A8) | ~2 MB |
| Audio: 2 Streams + kurze SFX dekodiert | ~10 MB |
| Engine, Story-Daten, Lokalisierung (eine Sprache) | ~20 MB |
| **Summe (grob)** | **~80–130 MB** |

Verfügbar sind ca. 830 MB. **Konsequenz:** Kein aggressives Streaming nötig. Es reicht, pro Kontext (Menü / Bar / Cutscene / Galerie) zu laden und zu entladen. Galeriebilder werden beim Installieren auf Bildschirmgröße herunterskaliert.

### 1.2 Keine ETC/ASTC-Transkodierung
252 Texturen sind DXT1/DXT5. Der Installer dekodiert sie **einmalig** zu RGBA und speichert sie als PNG. Blockkompression (ETC1/2, ASTC) würde Pixelart sichtbar verschmieren, ETC2 und ASTC setzen zudem GLES3 voraus, das Gerät meldet GLES2. Für große, opake Flächen kann später optional RGB565 im RAM genutzt werden, falls nötig.

### 1.3 Spine: nur ein kleiner Teil wird genutzt
Nachgeprüft an allen 15 Skeletten (Spine 3.6.53, JSON):

| Feature | Genutzt? |
|---|---|
| Bones | 2–8 pro Figur, Setup-Pose ohne Rotation/Skalierung; **1** Translate-Keyframe im ganzen Spiel |
| Attachments | **Meshes ohne Gewichte** (alle 15 Figuren), 1 Region-Attachment |
| Timelines | **Slot-Attachment-Wechsel** (Augen, Mund, Arme …), **Deform** (Vertex-Offsets, linear/stepped/Bezier), **Events** (`audioDrink`, `hideCup`, `hideSmartphone` …) |
| IK, Transform-/Path-Constraints, Farb-Timelines, DrawOrder, Skins | **nicht genutzt** |

Eine eigene Runtime für genau diese Teilmenge ist überschaubar (geschätzt 600–1000 Zeilen) und vermeidet das Lizenzproblem der offiziellen Spine-Runtimes. Das JSON-Format von Spine 3.6 ist dokumentiert.

### 1.4 Fungus ist Open Source (MIT)
Fungus (snozbot/fungus) ist MIT-lizenziert. Die Semantik von `Call` (Modi Stop/Continue/WaitUntilFinished), `If/ElseIf/Else/End` (über `indentLevel`), `Wait`, `Say` usw. lesen wir **aus dem offiziellen Fungus-Repo**, nicht aus dem Dekompilat. Nur die 20 eigenen `TG_*`-Kommandos von Toge müssen wir aus dem Verhalten ableiten und **in eigenen Worten spezifizieren** (siehe §9).

### 1.5 Audio: verlustfreier Weg gesucht
Die Recon hat die Clips über FMOD → WAV → libvorbis **neu enkodiert** (doppelt verlustbehaftet, und FMOD ist proprietär). Für den Installer gilt:
- 37 PCM-Clips: direkt übernehmen (WAV oder FLAC).
- 44 Vorbis-Clips: Ziel ist **verlustfreies Remuxen von FSB5-Vorbis nach OGG** (Ansatz wie das Projekt `python-fsb5` bzw. vgmstream). Fallback: dekodieren und mit hoher Qualität neu enkodieren.
- 1 ADPCM-Clip: dekodieren.

### 1.6 Interne Auflösung (für 4:3 entscheidend)
- Bar-Hintergrund: 1440×399 px bei 100 Pixel pro Unit. Kamera `orthographicSize` 2,0 ⇒ **400 Kunstpixel Sichthöhe**, beim Zoom (1,4) **280 px**.
- Das Original zeigt also ~711×400 (16:9) und **erzwingt 16:9** per `CameraResolution` (Letterbox auf 4:3-Bildschirmen).
- Bei 4:3 sehen wir **~533×400 Kunstpixel** → auf 640×480 ist das Faktor **1,2** (Zoom: 1,71). Bei nicht-ganzzahligen Faktoren braucht Pixelart eine passende Skalierung (§4.2).

### 1.7 `flowcharts.json` ist nur eine Zusammenfassung
Für den Story-Baker müssen **alle** Felder aller 29 Kommandotypen exportiert werden (Call-Modus, If-Bedingungen, `indentLevel`, Say-Optionen, PortraitSpine-Details, Kamera-/Fade-Parameter …). Das ist Aufgabe von M0.

### 1.8 Hygiene
`REPORT.md` enthält Originaldialogzeilen und den Save-Schlüssel. **Nicht ins öffentliche Repo.** Ins Repo kommt nur eine bereinigte Fassung (`docs/recon-summary.md`).

---

## 2. Grundprinzipien

1. **Keine Spieldaten im Repo oder im Release.** Weder Bilder, Texte, Audio, Fonts noch Story-Daten. Alles entsteht beim Installieren aus der Nutzerkopie.
2. **Kein kopierter Code.** Das Dekompilat dient nur dem Verständnis. Für jedes System schreiben wir eine **Verhaltensspezifikation in eigenen Worten** (`docs/spec/*.md`) und implementieren dann gegen diese Spezifikation.
3. **Daten statt Code.** Die Engine kennt keine Charaktere, Tage oder Drinks. Alles kommt aus den gebackenen Daten.
4. **Messbar.** Jeder Meilenstein hat Akzeptanzkriterien, die OpenCode auf dem Gerät prüfen kann (Logs, Screenshots, RAM/FPS-Overlay).
5. **Desktop zuerst, Gerät immer.** Entwicklung und Tests auf Linux-x86_64, aber jeder Meilenstein wird auf dem RG35XX SP abgenommen.

---

## 3. Gesamtarchitektur

```
 Nutzerkopie (CoffeeTalk_Data/)
          │
          ▼
 ┌────────────────────┐      gebackene Daten (nur lokal, nie verteilt)
 │ brewkit (Installer)│ ───► baked/
 │  Unity-Parser      │        manifest.json   (Quell-Hashes, Version)
 │  DXT→RGBA→PNG      │        tex/<kontext>/*.png + atlas.json
 │  FSB5→OGG          │        spine/<figur>.json/.atlas/.png
 │  Story-Baker       │        audio/music/*.ogg, audio/sfx/*.ogg|wav
 └────────────────────┘        story/<flowchart>.json
                               data/{recipes,days,characters,arcs,music,brew,branch}.json
                               loc/<sprache>/{say,ui}.tsv, fonts/*.ttf
          │
          ▼
 ┌────────────────────────────────────────────────────────────┐
 │ pocketteaspeech (Runtime)                                        │
 │  platform  gfx  text  audio  spine-lite  ui  story-vm  game │
 └────────────────────────────────────────────────────────────┘
```

**Zwei Phasen für brewkit:**
1. **brewkit-py** (M0): Python + UnityPy, läuft am PC. Schnell, erweiterbar, baut auf den Recon-Skripten auf. Definiert das **Baked-Format v1**.
2. **brewkit** (M6): C++-Neuimplementierung, läuft auf dem Gerät (PortMaster-Erststart mit Fortschrittsanzeige). Akzeptanz: Ausgabe **identisch** zu brewkit-py (Hash-Vergleich pro Datei bzw. semantischer Vergleich bei JSON).

Hinweis: Standalone-Builds enthalten keine Typetrees für Skripte. brewkit braucht daher ein **Schema der benötigten MonoBehaviour-Layouts** (Feldnamen/-typen der Fungus- und TG-Klassen), das wir einmalig aus den Managed-DLLs erzeugen und mitliefern. Das sind reine Strukturmetadaten, keine Inhalte.

---

## 4. Runtime im Detail

### 4.1 Module

| Modul | Aufgabe | Abhängigkeiten |
|---|---|---|
| `platform` | SDL2-Fenster und -Renderer, Timing, Pfade, Input-Events, Geräteprofil | SDL2 |
| `gfx` | Texturverwaltung (Ref-Counting pro Kontext), Render-Targets, 9-Slice, Fades, Mesh-Zeichnen per `SDL_RenderGeometry` | SDL_Renderer, stb_image |
| `text` | Glyph-Cache, Pixelfont-Rendering (ohne AA bei Pixelfonts), Umbruch nach Pixelbreite, CJK-Zeilenumbruchregeln (Dateien `LineBreaking_*` liegen bei) | stb_truetype (oder FreeType) |
| `audio` | Musik-Stream mit Crossfade, Ambience-Stream (Regen), SFX-Pool, drei Lautstärkekanäle | SDL2-Audio, stb_vorbis |
| `spine-lite` | Spine-3.6-JSON laden, Tracks, Attachment-/Deform-/Event-Timelines, Mesh-Rendering | gfx |
| `ui` | Layout aus Daten (Anker, Margins, 9-Slice), Fokus-Navigation per D-Pad, Widgets | gfx, text |
| `story` | Fungus-VM, Kommando-Registry, Variablen, Say-Steuerung | – |
| `game` | DayLoop, Brewing, Affection, Branching, StoryArcs, Phone, Newspaper, Comics, Endings, Save | story, ui, audio |
| `scenes` | Zustandsmaschine: Boot → Splash → MainMenu → DailyCutScene → InGame → EndingCutScene | alle |

Threads: Hauptthread (Logik + Rendering), SDL-Audio-Callback, ein Loader-Thread für PNG-Dekodierung beim Kontextwechsel.

### 4.2 Rendering und Skalierung
- **Weltebene** (Bar, Charaktere, Regen): wird in ein Render-Target in **Kunstpixeln** gezeichnet (z. B. 533×400 bei 4:3), dann auf den Bildschirm skaliert.
- **UI-Ebene**: wird direkt in Bildschirmauflösung gezeichnet, damit Text scharf bleibt.
- Skalierungsfilter für die Weltebene wird **auf dem Gerät A/B-getestet** (Stufe-0-Smoke-Test: `scripts/device.sh <ip> filtertest`): nearest, linear, „sharp bilinear“ (ganzzahlig vorskalieren, dann linear). Erkenntnis aus dem Desktop-Test: Bei 640×480 liegen die Faktoren zwischen 1,2 und 1,71, also unter 2. Sharp bilinear ist dort identisch mit linear und lohnt sich erst auf größeren Bildschirmen. Nearest erzeugt sichtbar ungleich dicke 1-px-Linien. Die eigentliche Wahl auf 640×480 heißt also linear oder nearest.
- Kamera-Zoom (Original: Tween zwischen 2,0 und 1,4) wird über die Größe des Render-Targets bzw. die Projektionsmatrix umgesetzt.

### 4.3 spine-lite (Spezifikation)
- Laden: Bones (Setup-Transform), Slots (Reihenfolge = DrawOrder), Skin `default`, Attachments `mesh` (ungewichtet) und `region`, Atlas-Format 3.6 (inkl. `rotate`).
- Animation: Tracks (das Spiel nutzt `trackID`), Loop-Flag, Timelines für Attachment, Deform (linear/stepped/Bezier), Events, Bone-Translate.
- Übergänge: zunächst harte Wechsel; Mix-Zeiten prüfen wir gegen Videoaufnahmen des Originals.
- Events werden an `game` gemeldet (Sound abspielen, Tasse ausblenden …).
- Akzeptanz: alle 15 Figuren × alle Animationen visuell korrekt (Vergleichsvideos/Screenshots vom PC-Original).

### 4.4 Story-VM
- Ein **Flowchart** = Menge von Blöcken. Ein **Block** = Liste von Kommandos mit `indentLevel`.
- Ausführung: ein aktiver Block-Stack. `Call` mit Modus Stop/Continue/WaitUntilFinished. Blocknamen werden global aufgelöst (Cross-Flowchart-Calls, siehe Report §7.4).
- Kommandos geben zurück: `continue` | `wait(Bedingung)` | `stop`. Wartebedingungen: Input (Say), Zeit (Wait, Fades, Zoom), Subsystem (Brewing fertig, Zeitung geschlossen).
- Variablen: `affection`, `barista_name` plus der Spielzustand aus `game` (Affection-Tabelle, Arcs, Brew-Historie).
- Fehlerrobustheit: fehlender SAY-Key → Fallback-Text aus dem Kommando oder leer, mit Log-Eintrag.
- **Headless-Modus**: Die VM läuft ohne Grafik, Say/Brew werden über ein Skript beantwortet. So kann OpenCode alle 14 Tage automatisch durchspielen.

### 4.5 Spielsysteme
Die Semantik steht vollständig im Report (§8). Umsetzung als eigene Module mit **tabellengetriebenen Tests**:
- **Brewing:** 3 Slots, 10 Zutaten, Stats addiert direkt aus `stat[slot]` (die Multiplikator-Methode ist toter Code), Tier-Regel, 30 Drinks.
- **Brew-Regeln:** Reihenfolge, „erste passende gewinnt“, Fallback letzte Regel; Verbrauch bei `must_contain_x`/`must_contain_base`; `specific_stat` prüft nur das erste gesetzte Feld.
- **Affection/Custom Branching:** Vergleichsoperatoren, Guard ≤ −100, `gameCompletedRequirement`.
- **Latte Art:** zunächst vereinfachtes Minispiel (Muster wählen oder einfache Steuerung per Stick), da nur 4 Regeln daran hängen. Das volle Zeichnen folgt in M7.

### 4.6 Speichern
- Eigenes, versioniertes JSON-Format in `$PORTDIR/saves/` (SD-Karte, überlebt Port-Updates).
- 3 Profile, je 1 QuickSave + Profildaten; Autosave an denselben Punkten wie das Original (`TG_AutoSaveCommand`, Tagesende).
- Import der Original-Spielstände: optional, frühestens M7. Der Schlüssel bleibt außerhalb des öffentlichen Repos, bis wir das entschieden haben.

### 4.7 Eingabe (Vorschlag)

| Taste | Bar/Dialog | Brewing | Handy/Menüs |
|---|---|---|---|
| A | weiter / Text sofort zeigen | Zutat setzen | bestätigen |
| B | – | letzte Zutat entfernen | zurück |
| X | Handy öffnen | Rezeptbuch | – |
| Y | Chatlog | Brühen/Servieren | – |
| L1/R1 | Auto / Skip | Zutatenseite | App wechseln |
| Start | Pausemenü | Pausemenü | – |
| Select | UI ausblenden | – | – |
| D-Pad/Stick | – | Zutatenwahl | Navigation |

Belegung ist über eine Konfigurationsdatei änderbar. Gamepad-Support läuft über SDL2-GameController (muOS-Mapping vorhanden).

---

## 5. 4:3-UI-Konzept

**Prinzip:** Layouts liegen als Daten vor (`layouts/<profil>/<screen>.json`, Anker + Offsets in UI-Pixeln). Am Desktop werden sie bei Änderung neu geladen. So können wir das Layout ohne Neukompilieren am Gerät feinjustieren.

**Profile:**
- `640x480` (RG35XX SP, viele H700-Geräte): **Hauptziel**, 1 UI-Pixel = 1 Bildschirmpixel.
- `480x320` (OGA, RK3326-Geräte): eigenes, dichteres Layout mit kleinerer Pixelschrift. Ehrlich gesagt ist das für ein textlastiges Spiel knapp. Entscheidung nach M4 anhand von Lesbarkeitstests.
- Später: `720x720` (quadratisch), 16:9-Geräte über dieselben Anker.

**Screens und Ideen für 4:3:**

| Screen | Original (16:9) | Idee für 4:3 |
|---|---|---|
| Bar + Dialog | breite Bar, Textbox unten | Bar-Ausschnitt 533×400, Kamera rahmt die besetzten Plätze automatisch (meist 2 Gäste: passt). Bei 3+ Gästen oder einem bewusst freien Stuhl dazwischen zoomt die Kamera so weit heraus, bis alle Plätze im Bild sind (bis 711 Kunstpixel Breite = Original-16:9-Sicht, dann Faktor 0,9 statt 1,2). Textbox volle Breite, 3 Zeilen, Namensschild oben links |
| Brewing | Panel ~1074×982, fast quadratisch | passt fast nativ zu 4:3: Zutatenraster links, 3 Slots + Stats rechts |
| Handy | Hochformat-Telefon mittig | 4:3 lässt mehr Platz: Telefon größer, Text besser lesbar |
| Zeitung | Vollbild-Grafik | herunterskaliert + Zoom/Scroll mit Stick |
| Chatlog, Menüs, Optionen | – | Listen mit D-Pad-Fokus |

**Vorgehen:** Für die fünf Kern-Screens erstellen wir zuerst **Mockups** (640×480), stimmen sie ab und übersetzen sie dann in Layout-Daten.

**Stand der Abstimmung (2026-12-05):**
- Dialog als **Textleiste unten** über die volle Breite (statt Sprechblasen), Pixelschrift in doppelter Größe.
- Szenen-Ausschnitt ist eine **Option für Spieler**: *pixelgenau* (Szene 1:1, an den Rändern leicht beschnitten, Kamera schwenkt zum Sprecher) oder *ganze Szene* (16:9 vollständig, leicht verkleinert). Das Layout wird aus Seitenverhältnis und Auflösung berechnet (4:3, 3:2, 16:9, 1:1); Dual-Screen-Geräte bekommen später eine eigene Aufteilung (Szene oben, Text unten), ohne Testgerät aber nur „best effort“.
- **Sprecher-Hinweise:** Porträt des Gasts in der Textleiste, Sprechblasen-Spitze an der Leiste zeigt auf den Sprecher, kleiner Pfeil über dem Kopf. Unbekannte Gäste („????“) bekommen dieselben Hinweise. Der Barista (eigener Name) spricht ohne Porträt und Spitze, die Leiste ist in seiner Namensfarbe umrandet.

---

## 6. Repo-Struktur

```
pocketteaspeech/
  CMakeLists.txt
  src/{platform,gfx,text,audio,spine,ui,story,game,scenes}/
  tools/brewkit-py/        Python-Installer (M0–M5)
  tools/brewkit/           C++-Installer (ab M6)
  tools/schema/            Generator für MonoBehaviour-Layouts
  layouts/{640x480,480x320}/
  tests/                   Unit- und Headless-Tests (nur synthetische Daten im Repo)
  docs/spec/               Verhaltensspezifikationen in eigenen Worten
  docs/recon-summary.md    bereinigte Recon-Ergebnisse
  port/                    PortMaster-Paket: Startskript, port.json, README, gameinfo.xml
  .gitignore               baked/, gamedata/, private/, saves/, *.log
```

**Build:** wie pocketmz: Desktop nativ, aarch64 per zig (`aarch64-linux-gnu.2.28`) mit SDL2 nur als Link-Ziel; auf dem Gerät wird das SDL2 der Firmware genutzt. `scripts/device.sh` und `docs/AGENT_TESTING.md` werden übernommen und angepasst. Lieferung an OpenCode wie bei pocketmz als ZIP.

---

## 7. Meilensteine

| M | Ziel | Akzeptanz (prüfbar durch OpenCode) |
|---|---|---|
| **M0** | Fundament + brewkit-py | Repo baut auf Desktop und aarch64. brewkit-py erzeugt `baked/` komplett: Texturen, Spine, Audio (verlustfrei wo möglich), **vollständige** Story-JSONs, Spieldaten, Lokalisierung, Manifest. Validierungsskript: 0 fehlende Referenzen |
| **M1** | Spine-Viewer + Skalierungstest | Desktop + Gerät: alle 15 Figuren, alle Animationen abspielbar. Bar-Hintergrund mit 3 Skalierungsfiltern umschaltbar. FPS/RAM-Overlay; Ziel 60 fps, < 150 MB |
| **M2** | Story-VM headless | Alle 14 Tage laufen mit Skript-Antworten durch. Jeder erreichbare Block wird besucht (Abdeckungsbericht). Tests für alle Brew- und Branch-Regeln grün |
| **M3** | Vertical Slice Tag 1 | Auf dem Gerät: Hauptmenü (einfach) → Tag 1 komplett spielbar mit Bar, Portraits, Kamera, Dialog, Brewing, Musik, Regen. Screenshots aller Screens |
| **M4** | 4:3-UI komplett | Alle Kern-Screens nach Mockups, Handy-Apps, Zeitung, Chatlog, Pausemenü, Optionen |
| **M5** | Volles Spiel | 14 Tage, Arcs, Endings, Credits, Speichern/Laden, Autosave, Englisch + Deutsch komplett |
| **M6** | brewkit in C++ + PortMaster | Installation auf dem Gerät aus `gamedata/`, Ausgabe identisch zu brewkit-py, PortMaster-Paket nach Richtlinien |
| **M7** | Polish & Extras | weitere Sprachen inkl. CJK, OGA-Profil, Latte Art komplett, Galerie, Endless Mode, Achievements lokal, optional Save-Import |

M1 und M2 sind voneinander unabhängig und können parallel laufen.

---

## 8. Teststrategie

- **Unit-Tests** (synthetische Daten, im Repo): Brew-Regeln, Branch-Regeln, Tier-Berechnung, Story-VM-Kontrollfluss, Spine-Timeline-Interpolation, Textumbruch.
- **Datentests** (nur lokal mit `baked/`): alle Referenzen auflösbar, jede Spine-Animation existiert, jeder SAY-Key hat Text in jeder unterstützten Sprache.
- **Headless-Durchläufe** (M2): mehrere Antwortstrategien (immer richtig, immer falsch, zufällig mit Seed) → Transkript + Abdeckung.
- **Gerätetests** über OpenCode/SSH: Startparameter `--screenshot-after <frames>`, `--script <datei>`, `--log-perf`. Ergebnisse als ZIP zurück.
- **Referenz:** Fandom-Wiki für Inhalte, Standbilder aus YouTube-Let's-Plays (OpenCode lädt sie per yt-dlp und extrahiert Frames mit ffmpeg) für Layout, Kamera und Übergänge. Eigene Aufnahmen vom PC-Original nur für Detailfragen (Timing, Spine-Mixes).

---

## 9. Spezifikationen, die geschrieben werden müssen (`docs/spec/`)

In eigenen Worten, mit Tabellen/Beispielen, ohne Code aus dem Dekompilat:

1. `story-vm.md`: Fungus-Teilmenge (Quelle: offizielles Fungus-Repo)
2. `tg-commands.md`: alle 20 `TG_*`-Kommandos: Parameter, Verhalten, Wartebedingung
3. `brewing.md` und `branching.md` (Report §8 ist dafür schon eine sehr gute Vorlage)
4. `dayloop.md`: Tagesablauf, Zeitung, Wetter, Übergänge, Ending-Bedingungen
5. `phone.md`: Apps, Freischaltungen, Chatlog
6. `camera.md`: Auto-Kamera, Zoom, Stage-Positionen (Daten aus der InGameScene noch exportieren)
7. `baked-format.md`: das Datenformat zwischen brewkit und Runtime (versioniert)

---

## 10. Risiken (aktualisiert)

| Risiko | Schwere | Gegenmaßnahme |
|---|---|---|
| Spine-Verhalten weicht sichtbar ab (Mixes, Deform-Kurven) | mittel | M1 früh, Vergleich mit Videos vom Original |
| Pixelart bei Faktor 1,2 unschön | mittel | Filter-A/B-Test in M1; ggf. Sichtfenster so wählen, dass ganzzahlige Faktoren entstehen |
| FSB5-Vorbis verlustfrei remuxen klappt nicht | niedrig–mittel | Fallback: dekodieren + hochwertig neu enkodieren |
| `TG_*`-Semantik nur statisch verstanden | mittel | Headless-Tests + gezielte Videoaufnahmen am PC |
| Textlänge DE/FR in 4:3-Textbox | mittel | Umbruch nach Pixelbreite, 3-Zeilen-Box, notfalls Seitenumbruch innerhalb einer Zeile |
| OGA 480×320 zu klein für Text | mittel | eigenes Profil, Entscheidung nach M4 |
| brewkit auf dem Gerät zu langsam/zu speicherhungrig | niedrig | Streaming-Verarbeitung pro Asset, Fortschrittsanzeige; einmaliger Vorgang |
| Rechtliches | niedrig bei Disziplin | §2 strikt einhalten; Repo-Check-Skript, das Spieldateien im Commit erkennt |

---

## 11. Offene Fragen an Len

*(geklärt am 2026-12-04: pocketmz-Stack wird übernommen, Englisch + Deutsch, Referenzen zuerst aus Fandom-Wiki und YouTube-Standbildern, eigene Aufnahmen nur für Detailfragen)*

Keine offenen Fragen. Name festgelegt: **pocketteaspeech**.
