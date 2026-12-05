# Baked format v1

`baked/` is what the installer (`tools/brewkit-py`, later the C++ `brewkit`)
produces from the user's `CoffeeTalk_Data`. The runtime reads only this
folder. **It is game data: never commit or redistribute it.**

    python3 tools/brewkit-py/brewkit.py <CoffeeTalk_Data> baked
    python3 tools/brewkit-py/validate.py baked

Python needs `UnityPy TypeTreeGeneratorAPI fsb5 Pillow`.

## Object ids

Every Unity object gets a stable id `"<file>:<pathId>"`, e.g.
`sharedassets0.assets:976` or `level5:3129` (file name in lower case, as in
`CoffeeTalk_Data`). References between objects (Unity PPtrs) are written as
these id strings, `null` for an empty reference. `?<fileId>:<pathId>` marks a
reference that could not be resolved (only seen in leniently read objects).

## Layout

| Path | Content |
|---|---|
| `manifest.json` | format version, generator, Unity version, SHA-256 of the source files, languages, file count |
| `index.json` | every object: `rows` of `[id, type, scriptClass, name]` |
| `raw/objects/<Class>.json` | every MonoBehaviour of that script class: `{id, go, name, fields, lenient?}` |
| `raw/hierarchy/<file>.json` | GameObjects (`name, active, layer, components:[[id, type]]`) and Transforms/RectTransforms (`parent, children, pos, rot, scale`, for UI also `anchorMin/Max, anchoredPosition, sizeDelta, pivot`) |
| `story/index.json` | list of flowcharts and command counts |
| `story/<name>__<file>.json` | one Fungus flowchart (see below) |
| `tex/sprites.json`, `tex/sprites/<file>/<pathId>_<name>.png` | every Sprite, cropped, with `rect, pivot, ppu, border` (9-slice) and source `texture` |
| `tex/textures.json`, `tex/textures/<file>/<pathId>_<name>.png` | every Texture2D as PNG (DXT decoded), with original `format` |
| `spine/index.json`, `spine/<skeleton>/` | `skeleton.json` (Spine 3.6.53), `skeleton.atlas`, page PNGs; index has Unity's `scale` (0.01) and `defaultMix` (crossfade between animations: **0** for 13 characters, 0.2 s only for Agent and Silver) |
| `audio/index.json`, `audio/<file>/<pathId>_<name>.ogg/.wav` | Vorbis clips remuxed to Ogg **without re-encoding**; PCM16 and the one IMA ADPCM clip as WAV |
| `fonts/index.json`, `fonts/*.ttf` | embedded fonts |
| `loc/<lang>/say.json`, `loc/<lang>/ui.json` | `{key: {text}}`, ui entries also have `type` (`Font` rows map fonts per language) |
| `video/TogeProductionsIntro.mp4` | intro video |

## Story files

```json
{
  "id": "level5:6172", "name": "Day1", "localizationId": "Day1", "scene": "level5",
  "variables": [{"id": "...", "type": "IntegerVariable", "key": "affection", "scope": 0, "value": 0}],
  "blocks": [{
    "id": "...", "name": "Chapter1", "itemId": 1, "description": "", "eventHandler": null,
    "commands": [
      {"cmd": "Say", "oid": "level5:6225", "itemId": 1896, "indent": 0,
       "args": {"storyText": "...", "character": "level5:3129", "waitForClick": 1, "...": "..."}}
    ]
  }]
}
```

- `cmd` is the script class, `args` holds **all** serialized fields of the
  command (references as ids). Commands are in execution order; `indent` is
  Fungus' `indentLevel` (used by If/ElseIf/Else/End).
- Say text: key `SAY.<localizationId>.<itemId>.<character.dialogueNameId or "None">`
  in `loc/<lang>/say.json`; fallback is `args.storyText` (English).
- Characters of Say/PortraitSpine are `CharacterSpine` objects in
  `raw/objects/CharacterSpine.json` (`dialogueNameId`, `nameText`, `nameColor`,
  `characterDataAsset` → `TG_ScriptableCharacterData`).

## Known quirks of the original data (validator output)

- 3 Say lines have no localization entry (`SAY.Day2.1327.Freya`,
  `SAY.Day6.1343.None`, `SAY.Day6.1371.None`), German misses one more
  (`SAY.Day4.1069.Hyde`): use the fallback.
- 2 Say lines sit in an unreachable duplicate `AfterCredits` block (flowchart
  `EndGame`, no localization id).
- 30 animation names (90 uses) in PortraitSpine commands don't exist in the
  skeleton. In the original, Spine throws and the previous animation keeps
  playing; the runtime must do the same (log, keep current).
- `Newspaper` exists once per day flowchart; block names are resolved inside
  the current flowchart first, then globally (`EndDay`, `EndingCutscene`).
- 30 objects can only be read leniently (`"lenient": true`), e.g.
  `TG_ScriptableCharacterData`: fields after the first unknown layout may be
  wrong. Verify before relying on later fields.
- Not readable at all: `TG_SpineDataLibrarySO` (mod support only),
  `LanguageSourceAsset` (I2 Localization, unused: text comes from the CSVs).

## Size (build 1.61)

~335 MB: textures/sprites 142 MB (PNG), audio 129 MB (mostly PCM WAV; can
become FLAC/Ogg later), raw dumps 31 MB, fonts 21 MB, story 9 MB.
