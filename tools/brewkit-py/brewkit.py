#!/usr/bin/env python3
"""brewkit-py - builds pocketteaspeech's data ("baked/") from your own copy of Coffee Talk.

Usage:
    python3 brewkit.py <path to CoffeeTalk_Data> <output dir> [--only STEP,...] [--langs en,de]

Steps (default: all): index, raw, components, story, sprites, textures, spine, audio, fonts, loc, video, manifest

Needs: pip install UnityPy TypeTreeGeneratorAPI fsb5 Pillow

Nothing produced here may be committed or redistributed: it is game data.
The format is described in docs/spec/baked-format.md.
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
import os
import re
import shutil
import sys
import time
from collections import Counter, defaultdict
from pathlib import Path

import UnityPy
from UnityPy.helpers import TypeTreeHelper
from UnityPy.helpers.TypeTreeGenerator import TypeTreeGenerator
from UnityPy.helpers.TypeTreeHelper import TypeTreeConfig

FORMAT_VERSION = 1
GENERATOR = "brewkit-py 0.1"
UNITY_VERSION = "2018.4.9f1"
KNOWN_BUILD = "1.61"

# Language columns of inGameLocalization.csv / uiLocalization.csv
LANG_COLUMNS = {
    "en": ("Standard", "English"),
    "de": ("German", "German"),
    "ja": ("Japanese", "Japanese"),
    "zh": ("Chinese", "Chinese"),
    "ko": ("Korean", "Korean"),
    "zh-TW": ("TraditionalChinese", "TraditionalChinese [zh-TW]"),
    "ru": ("Russian", "Russian"),
    "fr": ("French", "French"),
    "id": ("Indonesian", "Indonesian"),
    "es": ("Spanish", "Spanish"),
    "pt-BR": ("Brazil", "Brazil"),
    "tr": ("Turkish", "Turkish"),
}

SKIP_FILES = {"unity default resources", "unity_builtin_extra"}
# Unity bookkeeping fields we drop from MonoBehaviour dumps
NOISE = {"m_GameObject", "m_Enabled", "m_Script", "m_EditorHideFlags", "m_EditorClassIdentifier",
         "m_ObjectHideFlags", "m_CorrespondingSourceObject", "m_PrefabInstance", "m_PrefabAsset"}


def log(msg: str) -> None:
    print(f"[brewkit] {msg}", flush=True)


def safe(name: str, maxlen: int = 60) -> str:
    s = re.sub(r"[^A-Za-z0-9._-]+", "_", name or "").strip("_")
    return (s or "unnamed")[:maxlen]


def fix_str(s: str) -> str:
    """Unity strings sometimes carry undecodable bytes; keep them readable."""
    try:
        s.encode("utf-8")
        return s
    except UnicodeEncodeError:
        try:
            return s.encode("utf-8", "surrogateescape").decode("utf-8", "replace")
        except UnicodeEncodeError:
            return s.encode("utf-8", "surrogatepass").decode("utf-8", "replace")


def write_json(path: Path, data, compact: bool = False) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        if compact:
            json.dump(data, f, ensure_ascii=False, separators=(",", ":"))
        else:
            json.dump(data, f, ensure_ascii=False, indent=1)


class Game:
    """Loaded game files plus helpers for stable object ids."""

    def __init__(self, data_dir: Path):
        self.data_dir = data_dir
        t = time.time()
        self.env = UnityPy.load(str(data_dir))
        gen = TypeTreeGenerator(UNITY_VERSION)
        gen.load_local_dll_folder(str(data_dir / "Managed"))
        self.env.typetree_generator = gen
        self.objects = {}  # id -> ObjectReader
        for obj in self.env.objects:
            fname = self.file_name(obj.assets_file)
            if fname in SKIP_FILES:
                continue
            self.objects[f"{fname}:{obj.path_id}"] = obj
        self._class_cache: dict[str, str | None] = {}
        self._tree_cache: dict[str, dict | None] = {}
        self.lenient: set[str] = set()  # objects only readable with the lenient reader
        log(f"loaded {len(self.objects)} objects in {time.time() - t:.1f}s")

    @staticmethod
    def file_name(assets_file) -> str:
        return os.path.basename(assets_file.name).lower()

    def oid(self, obj) -> str:
        return f"{self.file_name(obj.assets_file)}:{obj.path_id}"

    def ref(self, obj, pptr) -> str | None:
        """Canonical id for a PPtr dict/object found inside `obj`, or None for null."""
        if pptr is None:
            return None
        if isinstance(pptr, dict):
            fid, pid = pptr.get("m_FileID", 0), pptr.get("m_PathID", 0)
        else:
            fid, pid = getattr(pptr, "m_FileID", 0), getattr(pptr, "m_PathID", 0)
        if not pid:
            return None
        if fid == 0:
            return f"{self.file_name(obj.assets_file)}:{pid}"
        exts = obj.assets_file.externals
        if not 0 < fid <= len(exts):
            return f"?{fid}:{pid}"  # broken reference (seen only in leniently read objects)
        return f"{os.path.basename(exts[fid - 1].path).lower()}:{pid}"

    def script_class(self, oid: str) -> str | None:
        if oid in self._class_cache:
            return self._class_cache[oid]
        obj = self.objects[oid]
        cls = None
        try:
            cls = obj.parse_monobehaviour_head().m_Script.deref_parse_as_object().m_ClassName
        except Exception:
            pass
        self._class_cache[oid] = cls
        return cls

    def tree(self, oid: str) -> dict | None:
        if oid in self._tree_cache:
            return self._tree_cache[oid]
        obj = self.objects.get(oid)
        d = None
        if obj is not None:
            try:
                d = obj.read_typetree()
            except Exception:
                # Some classes only read with the lenient reader (as in the recon scripts)
                try:
                    node = obj.generate_monobehaviour_node()
                    obj.reset()
                    d = TypeTreeHelper.read_value(node, obj.reader, TypeTreeConfig(True, obj.assets_file, False))
                    self.lenient.add(oid)
                except Exception:
                    d = None
        self._tree_cache[oid] = d
        return d

    def clean(self, obj, value):
        """Typetree value -> JSON: PPtrs become id strings, bytes are dropped."""
        if isinstance(value, dict):
            if set(value.keys()) == {"m_FileID", "m_PathID"}:
                return self.ref(obj, value)
            return {k: self.clean(obj, v) for k, v in value.items() if k not in NOISE}
        if isinstance(value, list):
            return [self.clean(obj, v) for v in value]
        if isinstance(value, (bytes, bytearray, memoryview)):
            return {"$bytes": len(value)}
        if isinstance(value, float) and value != value:  # NaN
            return None
        if isinstance(value, str):
            return fix_str(value)
        return value


# --------------------------------------------------------------------- index

def step_index(g: Game, out: Path) -> None:
    rows = []
    for oid, obj in g.objects.items():
        try:
            name = obj.peek_name() or ""
        except Exception:
            name = ""
        cls = g.script_class(oid) if obj.type.name == "MonoBehaviour" else None
        rows.append((oid, obj.type.name, cls or "", name))
    write_json(out / "index.json", {"columns": ["id", "type", "class", "name"], "rows": rows}, compact=True)
    log(f"index: {len(rows)} objects")


# ----------------------------------------------------------------------- raw

def step_raw(g: Game, out: Path) -> None:
    """Every MonoBehaviour by script class, plus the GameObject/Transform hierarchy per file."""
    by_class = defaultdict(list)
    failed = Counter()
    for oid, obj in g.objects.items():
        if obj.type.name != "MonoBehaviour":
            continue
        cls = g.script_class(oid) or "_unknown"
        d = g.tree(oid)
        if d is None:
            failed[cls] += 1
            continue
        go = g.ref(obj, d.get("m_GameObject"))
        item = {"id": oid, "go": go, "name": d.get("m_Name", ""), "fields": g.clean(obj, d)}
        if oid in g.lenient:
            item["lenient"] = True  # read without exact layout: later fields may be wrong
        by_class[cls].append(item)
    for cls, items in by_class.items():
        write_json(out / "raw" / "objects" / f"{safe(cls, 100)}.json", items, compact=True)
    log(f"raw objects: {sum(len(v) for v in by_class.values())} in {len(by_class)} classes, "
        f"lenient {len(g.lenient)}, failed {dict(failed)}")

    # hierarchy
    per_file = defaultdict(dict)
    for oid, obj in g.objects.items():
        t = obj.type.name
        if t not in ("GameObject", "Transform", "RectTransform"):
            continue
        try:
            d = obj.read_typetree()
        except Exception:
            continue
        fname = oid.split(":")[0]
        if t == "GameObject":
            comps = []
            for c in d.get("m_Component", []):
                cid = g.ref(obj, c.get("component") if isinstance(c, dict) else c)
                if cid:
                    cobj = g.objects.get(cid)
                    ctype = cobj.type.name if cobj else "?"
                    if ctype == "MonoBehaviour":
                        ctype = g.script_class(cid) or "MonoBehaviour"
                    comps.append([cid, ctype])
            per_file[fname].setdefault(oid, {}).update(
                {"kind": "go", "name": d.get("m_Name"), "active": d.get("m_IsActive"),
                 "layer": d.get("m_Layer"), "components": comps})
        else:
            entry = {"kind": "transform", "go": g.ref(obj, d.get("m_GameObject")),
                     "parent": g.ref(obj, d.get("m_Father")),
                     "children": [g.ref(obj, c) for c in d.get("m_Children", [])],
                     "pos": d.get("m_LocalPosition"), "rot": d.get("m_LocalRotation"),
                     "scale": d.get("m_LocalScale")}
            if t == "RectTransform":
                entry.update({"rect": True, "anchorMin": d.get("m_AnchorMin"), "anchorMax": d.get("m_AnchorMax"),
                              "anchoredPosition": d.get("m_AnchoredPosition"),
                              "sizeDelta": d.get("m_SizeDelta"), "pivot": d.get("m_Pivot")})
            per_file[fname][oid] = entry
    for fname, items in per_file.items():
        write_json(out / "raw" / "hierarchy" / f"{safe(fname)}.json", items, compact=True)
    log(f"hierarchy: {sum(len(v) for v in per_file.values())} entries in {len(per_file)} files")


# ---------------------------------------------------------------- components

COMPONENT_TYPES = {"SpriteRenderer", "Camera", "Canvas", "CanvasGroup", "Animator", "ParticleSystem",
                   "ParticleSystemRenderer", "AudioSource", "Light", "SpriteMask", "MeshRenderer"}


def step_components(g: Game, out: Path) -> None:
    """Native Unity components needed to rebuild scenes: sprites, cameras, canvases ..."""
    per_file = defaultdict(dict)
    counts = Counter()
    for oid, obj in g.objects.items():
        t = obj.type.name
        if t not in COMPONENT_TYPES:
            continue
        try:
            d = obj.read_typetree()
        except Exception:
            continue
        fields = g.clean(obj, d)
        per_file[oid.split(":")[0]][oid] = {"type": t, "go": g.ref(obj, d.get("m_GameObject")), "fields": fields}
        counts[t] += 1
    for fname, items in per_file.items():
        write_json(out / "raw" / "components" / f"{safe(fname)}.json", items, compact=True)
    log(f"components: {dict(counts)}")


# --------------------------------------------------------------------- story

def step_story(g: Game, out: Path) -> None:
    """Fungus flowcharts -> one JSON per flowchart with full command parameters."""
    flowcharts, blocks, variables = [], {}, {}
    for oid, obj in g.objects.items():
        if obj.type.name != "MonoBehaviour":
            continue
        cls = g.script_class(oid)
        if cls == "Flowchart":
            flowcharts.append(oid)
        elif cls == "Block":
            blocks[oid] = obj
        elif cls and cls.endswith("Variable") and cls != "Variable":
            variables[oid] = cls

    go_name = {}

    def gameobject_name(obj, d):
        gid = g.ref(obj, d.get("m_GameObject"))
        if gid and gid not in go_name:
            go_name[gid] = g.objects[gid].peek_name() if gid in g.objects else None
        return go_name.get(gid)

    # blocks belong to the flowchart on the same GameObject
    blocks_by_go = defaultdict(list)
    for bid, bobj in blocks.items():
        d = g.tree(bid)
        if d:
            blocks_by_go[g.ref(bobj, d.get("m_GameObject"))].append(bid)

    index = []
    counts = Counter()
    for fid in flowcharts:
        fobj = g.objects[fid]
        fd = g.tree(fid) or {}
        fgo = g.ref(fobj, fd.get("m_GameObject"))
        fc = {
            "id": fid,
            "name": gameobject_name(fobj, fd),
            "localizationId": fd.get("localizationId", ""),
            "scene": fid.split(":")[0],
            "variables": [],
            "blocks": [],
        }
        for vref in fd.get("variables", []):
            vid = g.ref(fobj, vref)
            vd = g.tree(vid) if vid else None
            if vd:
                fc["variables"].append({"id": vid, "type": variables.get(vid, g.script_class(vid)),
                                        "key": vd.get("key"), "scope": vd.get("scope"), "value": g.clean(g.objects[vid], vd.get("value"))})
        for bid in blocks_by_go.get(fgo, []):
            bobj = g.objects[bid]
            bd = g.tree(bid) or {}
            block = {
                "id": bid,
                "name": bd.get("blockName"),
                "itemId": bd.get("itemId"),
                "description": bd.get("description", ""),
                "eventHandler": g.ref(bobj, bd.get("eventHandler")),
                "commands": [],
            }
            for cref in bd.get("commandList", []):
                cid = g.ref(bobj, cref)
                cd = g.tree(cid) if cid else None
                ctype = g.script_class(cid) if cid else None
                if cd is None:
                    block["commands"].append({"cmd": ctype or "?", "oid": cid, "error": "unreadable"})
                    continue
                cobj = g.objects[cid]
                fields = g.clean(cobj, cd)
                fields.pop("m_Name", None)
                # command fields go into "args": some commands have their own "type" field
                cmd = {"cmd": ctype, "oid": cid, "itemId": fields.pop("itemId", None),
                       "indent": fields.pop("indentLevel", 0), "args": fields}
                counts[ctype] += 1
                block["commands"].append(cmd)
            fc["blocks"].append(block)
        name = fc["localizationId"] or fc["name"] or safe(fid)
        fname = f"{safe(name)}__{safe(fid.split(':')[0])}.json"
        write_json(out / "story" / fname, fc)
        index.append({"file": fname, "id": fid, "name": fc["name"], "localizationId": fc["localizationId"],
                      "scene": fc["scene"], "blocks": len(fc["blocks"]),
                      "commands": sum(len(b["commands"]) for b in fc["blocks"])})
    write_json(out / "story" / "index.json", {"flowcharts": index, "commandCounts": dict(counts.most_common())})
    log(f"story: {len(index)} flowcharts, {sum(counts.values())} commands, {len(counts)} command types")


# ------------------------------------------------------------------ textures

def _png_size(img) -> tuple[int, int]:
    return img.size


def step_sprites(g: Game, out: Path) -> None:
    idx = {}
    errors = 0
    for oid, obj in g.objects.items():
        if obj.type.name != "Sprite":
            continue
        try:
            s = obj.read()
            img = s.image
            rel = f"tex/sprites/{safe(oid.split(':')[0])}/{oid.split(':')[1]}_{safe(s.m_Name)}.png"
            p = out / rel
            p.parent.mkdir(parents=True, exist_ok=True)
            img.save(p, optimize=False, compress_level=6)
            rd = s.m_RD
            idx[oid] = {
                "name": s.m_Name, "file": rel, "w": img.size[0], "h": img.size[1],
                "rect": [s.m_Rect.x, s.m_Rect.y, s.m_Rect.width, s.m_Rect.height],
                "pivot": [s.m_Pivot.x, s.m_Pivot.y], "ppu": s.m_PixelsToUnits,
                "border": [s.m_Border.x, s.m_Border.y, s.m_Border.z, s.m_Border.w],
                "texture": g.ref(obj, rd.texture) if rd else None,
            }
        except Exception as e:  # noqa: BLE001
            errors += 1
            log(f"sprite {oid} failed: {e}")
    write_json(out / "tex" / "sprites.json", idx)
    log(f"sprites: {len(idx)} exported, {errors} failed")


def step_textures(g: Game, out: Path) -> None:
    idx = {}
    errors = 0
    for oid, obj in g.objects.items():
        if obj.type.name != "Texture2D":
            continue
        try:
            t = obj.read()
            if t.m_Width == 0 or t.m_Height == 0:
                continue
            img = t.image
            rel = f"tex/textures/{safe(oid.split(':')[0])}/{oid.split(':')[1]}_{safe(t.m_Name)}.png"
            p = out / rel
            p.parent.mkdir(parents=True, exist_ok=True)
            img.save(p, compress_level=6)
            fmt = t.m_TextureFormat
            idx[oid] = {"name": t.m_Name, "file": rel, "w": t.m_Width, "h": t.m_Height,
                        "format": getattr(fmt, "name", str(fmt)),
                        "filter": getattr(getattr(t, "m_TextureSettings", None), "m_FilterMode", None)}
        except Exception as e:  # noqa: BLE001
            errors += 1
            log(f"texture {oid} failed: {e}")
    write_json(out / "tex" / "textures.json", idx)
    log(f"textures: {len(idx)} exported, {errors} failed")


# --------------------------------------------------------------------- spine

def step_spine(g: Game, out: Path) -> None:
    """SkeletonDataAsset -> skeleton JSON, atlas text, page PNGs and Unity-side settings."""
    textassets = {}
    tex_by_name = defaultdict(list)
    for oid, obj in g.objects.items():
        if obj.type.name == "TextAsset":
            textassets[oid] = obj
        elif obj.type.name == "Texture2D":
            try:
                tex_by_name[obj.peek_name()].append(oid)
            except Exception:
                pass
    idx = {}
    for oid, obj in g.objects.items():
        if obj.type.name != "MonoBehaviour" or g.script_class(oid) != "SkeletonDataAsset":
            continue
        d = g.tree(oid) or {}
        sj = g.ref(obj, d.get("skeletonJSON"))
        if not sj or sj not in textassets:
            continue
        ta = textassets[sj].read()
        name = safe(ta.m_Name)
        sdir = out / "spine" / name
        sdir.mkdir(parents=True, exist_ok=True)
        script = ta.m_Script
        script = script.encode("utf-8", "surrogateescape") if isinstance(script, str) else bytes(script)
        (sdir / "skeleton.json").write_bytes(script)
        atlases = []
        for aref in d.get("atlasAssets", []):
            aid = g.ref(obj, aref)
            ad = g.tree(aid) if aid else None
            if not ad:
                continue
            at = g.ref(g.objects[aid], ad.get("atlasFile"))
            if at in textassets:
                atxt = textassets[at].read().m_Script
                atxt = atxt.encode("utf-8", "surrogateescape") if isinstance(atxt, str) else bytes(atxt)
                (sdir / "skeleton.atlas").write_bytes(atxt)
                pages = [ln.strip() for ln in atxt.decode("utf-8", "replace").splitlines()
                         if ln.strip().lower().endswith(".png")]
                for page in pages:
                    cands = tex_by_name.get(Path(page).stem, [])
                    if cands:
                        g.objects[cands[0]].read().image.save(sdir / page)
                    else:
                        log(f"spine {name}: page {page} not found")
                atlases.append({"atlas": at, "pages": pages})
        idx[name] = {
            "dataAsset": oid, "skeleton": sj, "atlases": atlases,
            "scale": d.get("scale"), "defaultMix": d.get("defaultMix"),
            "fromAnimation": d.get("fromAnimation"), "toAnimation": d.get("toAnimation"),
            "duration": d.get("duration"),
        }
    write_json(out / "spine" / "index.json", idx)
    log(f"spine: {len(idx)} skeletons")


# --------------------------------------------------------------------- audio

def _read_resource(g: Game, res) -> bytes:
    src = os.path.basename(res.m_Source)
    with open(g.data_dir / src, "rb") as f:
        f.seek(res.m_Offset)
        return f.read(res.m_Size)


def step_audio(g: Game, out: Path) -> None:
    import fsb5  # lossless FSB5 -> Ogg/WAV

    idx = {}
    for oid, obj in g.objects.items():
        if obj.type.name != "AudioClip":
            continue
        a = obj.read()
        raw = _read_resource(g, a.m_Resource)
        base = f"audio/{safe(oid.split(':')[0])}/{oid.split(':')[1]}_{safe(a.m_Name)}"
        f = fsb5.FSB5(raw)
        mode = f.header.mode.name
        sample = f.samples[0]
        if mode == "VORBIS":
            rel = base + ".ogg"
            data = f.rebuild_sample(sample)
        elif mode == "PCM16":
            rel = base + ".wav"
            data = f.rebuild_sample(sample)
        else:
            # FMOD IMA ADPCM (1 clip). Dev path: UnityPy decodes it with the FMOD
            # library from fmod_toolkit. The C++ installer needs its own decoder.
            rel = base + ".wav"
            data = next(iter(a.samples.values()))
        p = out / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(bytes(data))
        idx[oid] = {"name": a.m_Name, "file": rel, "codec": mode, "length": a.m_Length,
                    "channels": a.m_Channels, "rate": a.m_Frequency,
                    "loadType": getattr(a, "m_LoadType", None)}
    write_json(out / "audio" / "index.json", idx)
    log(f"audio: {len(idx)} clips ({Counter(v['codec'] for v in idx.values())})")


# --------------------------------------------------------------------- fonts

def step_fonts(g: Game, out: Path) -> None:
    idx = {}
    for oid, obj in g.objects.items():
        if obj.type.name != "Font":
            continue
        fnt = obj.read()
        data = bytes(fnt.m_FontData) if fnt.m_FontData else b""
        if not data:
            continue
        ext = ".otf" if data[:4] == b"OTTO" else ".ttf"
        rel = f"fonts/{safe(fnt.m_Name)}{ext}"
        p = out / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(data)
        idx[oid] = {"name": fnt.m_Name, "file": rel, "size": len(data)}
    write_json(out / "fonts" / "index.json", idx)
    log(f"fonts: {len(idx)}")


# ----------------------------------------------------------------------- loc

def step_loc(g: Game, out: Path, langs: list[str]) -> None:
    sa = g.data_dir / "StreamingAssets" / "Localization"
    stats = {}
    for src, kind, colidx in (("inGameLocalization.csv", "say", 0), ("uiLocalization.csv", "ui", 1)):
        with open(sa / src, encoding="utf-8-sig", newline="") as f:
            rows = list(csv.DictReader(f))
        for lang in langs:
            col = LANG_COLUMNS[lang][colidx]
            table = {}
            for r in rows:
                key = r.get("Key")
                if not key:
                    continue
                entry = {"text": r.get(col, "") or ""}
                if kind == "ui" and r.get("Type"):
                    entry["type"] = r["Type"]
                table[key] = entry
            write_json(out / "loc" / lang / f"{kind}.json", table)
            stats[f"{lang}/{kind}"] = sum(1 for v in table.values() if v["text"])
    shutil.copy(sa / "localizationSetting.json", out / "loc" / "localizationSetting.json")
    log(f"loc: {stats}")


def step_video(g: Game, out: Path) -> None:
    src = g.data_dir / "StreamingAssets" / "Video" / "TogeProductionsIntro.mp4"
    if src.exists():
        (out / "video").mkdir(parents=True, exist_ok=True)
        shutil.copy(src, out / "video" / src.name)
        log("video: intro copied")


# ------------------------------------------------------------------ manifest

def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def step_manifest(g: Game, out: Path, langs: list[str]) -> None:
    src = {}
    for p in sorted(g.data_dir.iterdir()):
        if p.is_file() and (p.name.startswith(("level", "sharedassets", "resources", "globalgamemanagers"))):
            src[p.name] = sha256(p)
    app_info = (g.data_dir / "app.info").read_text(errors="replace").splitlines() if (g.data_dir / "app.info").exists() else []
    files = sorted(str(p.relative_to(out)) for p in out.rglob("*") if p.is_file() and p.name != "manifest.json")
    write_json(out / "manifest.json", {
        "format": FORMAT_VERSION, "generator": GENERATOR, "created": time.strftime("%Y-%m-%dT%H:%M:%S"),
        "unity": UNITY_VERSION, "expectedBuild": KNOWN_BUILD, "appInfo": app_info,
        "languages": langs, "sourceHashes": src, "fileCount": len(files),
    })
    log(f"manifest: {len(files)} files")


STEPS = ["index", "raw", "components", "story", "sprites", "textures", "spine", "audio", "fonts", "loc", "video", "manifest"]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("data_dir", type=Path)
    ap.add_argument("out_dir", type=Path)
    ap.add_argument("--only", default="")
    ap.add_argument("--langs", default="en,de")
    a = ap.parse_args()
    if not (a.data_dir / "globalgamemanagers").exists():
        print("data_dir must be the CoffeeTalk_Data folder", file=sys.stderr)
        return 2
    steps = [s for s in a.only.split(",") if s] or STEPS
    langs = [l for l in a.langs.split(",") if l]
    a.out_dir.mkdir(parents=True, exist_ok=True)
    g = Game(a.data_dir)
    for s in steps:
        t = time.time()
        fn = globals()[f"step_{s}"]
        if s in ("loc", "manifest"):
            fn(g, a.out_dir, langs)
        else:
            fn(g, a.out_dir)
        log(f"step {s} done in {time.time() - t:.1f}s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
