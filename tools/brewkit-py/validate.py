#!/usr/bin/env python3
"""Checks a baked/ folder for completeness and broken references.

Usage: python3 validate.py <baked dir>   (exit code 1 if an error was found)
"""
import json
import sys
from collections import Counter, defaultdict
from pathlib import Path


def load(p):
    with open(p, encoding="utf-8") as f:
        return json.load(f)


def refs(value):
    """All object id strings ("file:pathid") inside a JSON value."""
    if isinstance(value, str):
        if ":" in value and value.rsplit(":", 1)[1].lstrip("-").isdigit() and " " not in value:
            yield value
    elif isinstance(value, dict):
        for v in value.values():
            yield from refs(v)
    elif isinstance(value, list):
        for v in value:
            yield from refs(v)


def main():
    root = Path(sys.argv[1])
    errors, warnings = [], []
    man = load(root / "manifest.json")
    idx = load(root / "index.json")
    objects = {r[0]: (r[1], r[2], r[3]) for r in idx["rows"]}
    sprites = load(root / "tex/sprites.json")
    textures = load(root / "tex/textures.json")
    audio = load(root / "audio/index.json")
    spine = load(root / "spine/index.json")
    langs = man["languages"]
    loc = {l: load(root / f"loc/{l}/say.json") for l in langs}

    # 1. exported files exist
    for name, table in (("sprite", sprites), ("texture", textures), ("audio", audio)):
        for oid, e in table.items():
            if not (root / e["file"]).exists():
                errors.append(f"{name} file missing: {e['file']}")

    # 2. story
    story_idx = load(root / "story/index.json")
    blocks_by_id, blocks_by_name = {}, defaultdict(list)
    flows = []
    for f in story_idx["flowcharts"]:
        fc = load(root / "story" / f["file"])
        flows.append(fc)
        for b in fc["blocks"]:
            blocks_by_id[b["id"]] = b
            blocks_by_name[b["name"]].append(fc["name"])
    chars = {c["id"]: c["fields"] for c in load(root / "raw/objects/CharacterSpine.json")}
    chars.update({c["id"]: c["fields"] for c in load(root / "raw/objects/Character.json")})
    skel_by_asset = {v["dataAsset"]: k for k, v in spine.items()}
    anims = {}
    for k in spine:
        sk = load(root / "spine" / k / "skeleton.json")
        anims[k] = set(sk.get("animations", {}))
    stats = Counter()
    missing_say = defaultdict(list)
    missing_anims = Counter()
    for fc in flows:
        for b in fc["blocks"]:
            for c in b["commands"]:
                a = c.get("args", {})
                for r in refs(a):
                    stats["refs"] += 1
                    if r.startswith("?"):
                        warnings.append(f"{fc['name']}/{b['name']}#{c['itemId']}: broken ref {r}")
                    elif r not in objects:
                        errors.append(f"{fc['name']}/{b['name']}#{c['itemId']}: unknown ref {r}")
                cmd = c["cmd"]
                if cmd == "Call":
                    tb = a.get("targetBlock")
                    if tb and tb not in blocks_by_id:
                        errors.append(f"{fc['name']}/{b['name']}: Call to unknown block {tb}")
                    stats["calls"] += 1
                elif cmd == "Say":
                    stats["say"] += 1
                    ch = chars.get(a.get("character"), {})
                    key = f"SAY.{fc['localizationId']}.{c['itemId']}.{ch.get('dialogueNameId') or 'None'}"
                    for l in langs:
                        if not loc[l].get(key, {}).get("text"):
                            missing_say[l].append(key)
                elif cmd == "PortraitSpine":
                    for an in a.get("animationList", []):
                        sk = skel_by_asset.get(an.get("skeletonDataAsset"))
                        name = an.get("animationName")
                        stats["portrait_anims"] += 1
                        if not sk:
                            errors.append(f"{fc['name']}#{c['itemId']}: unknown skeleton {an.get('skeletonDataAsset')}")
                        elif name and name not in anims[sk]:
                            # Bug in the original data: Spine throws, the old animation keeps playing.
                            missing_anims[f"{sk}/{name}"] += 1
                elif cmd in ("TG_PlaySFXCommand", "TG_PlayAudioCommand"):
                    clip = a.get("clip")
                    if clip and clip not in audio:
                        errors.append(f"{fc['name']}#{c['itemId']}: audio {clip} not exported")
    dup = {n: v for n, v in blocks_by_name.items() if len(v) > 1}

    # 3. sprite references from game data objects
    sprite_refs = missing_sprites = 0
    for p in (root / "raw/objects").glob("TG_*.json"):
        for o in load(p):
            for r in refs(o["fields"]):
                if objects.get(r, ("",))[0] == "Sprite":
                    sprite_refs += 1
                    if r not in sprites:
                        missing_sprites += 1
                        errors.append(f"{p.stem} {o['id']}: sprite {r} not exported")

    print(f"manifest: format {man['format']}, {man['fileCount']} files, languages {langs}")
    print(f"objects {len(objects)}, sprites {len(sprites)}, textures {len(textures)}, audio {len(audio)}, "
          f"skeletons {len(spine)}")
    print(f"story: {len(flows)} flowcharts, {len(blocks_by_id)} blocks, {dict(stats)}")
    print(f"duplicate block names: {dup}")
    for l in langs:
        print(f"say keys without text [{l}]: {len(missing_say[l])} {missing_say[l][:6]}")
    print(f"animations missing in the original data (runtime keeps the previous one): "
          f"{len(missing_anims)} names, {sum(missing_anims.values())} uses")
    for k, v in missing_anims.most_common():
        print(f"  {v:3d}x {k}")
    print(f"sprite refs from TG_* data: {sprite_refs}, missing {missing_sprites}")
    print(f"warnings: {len(warnings)}")
    for w in warnings[:10]:
        print("  W", w)
    print(f"errors: {len(errors)}")
    for e in errors[:30]:
        print("  E", e)
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
