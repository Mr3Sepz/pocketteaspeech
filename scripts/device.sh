#!/bin/sh
# Remote testing on a Linux handheld over SSH (adapted from pocketmz).
# Written for muOS; other firmwares work by setting PORTS_DIR and SH_DIR.
#
# Usage: scripts/device.sh HOST COMMAND [ARGS...]
#
# Commands:
#   probe          firmware, folders, SDL library, GPU, memory
#   deploy         copy dist/coffeetalk and "Coffee Talk.sh"
#   info           pocketteaspeech --info on the device
#   run ARGS...    pocketteaspeech with ARGS; log and screenshots go to $OUT
#   filtertest     screenshots + frame times for all scaling filters and zooms
#   deploy-baked DIR   copy baked/ without audio, video and raw textures (~110 MB)
#   viewertest     character viewer: screenshots, frame times, memory
#   playtest       day 1 played automatically: screenshots, frame times, memory
#   log            fetch log.txt written when started from the Ports menu
#   all            deploy, probe, info, filtertest (and viewertest if deployed)
#
# Environment:
#   SSH_USER   default root
#   PORTS_DIR  folder for port folders   (muOS: /mnt/sdcard/ports or /mnt/mmc/ports)
#   SH_DIR     folder for launch scripts (muOS: /mnt/sdcard/ROMS/Ports or /mnt/mmc/ROMS/Ports)
#   OUT        local result folder, default ./device-out
#
# Needs SSH key login (ssh-copy-id), so no password prompts get in the way.
set -e

ROOT=$(cd "$(dirname "$0")/.." && pwd)
HOST=$1
CMD=$2
[ -n "$HOST" ] && [ -n "$CMD" ] || { sed -n '2,23p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }
shift 2

SSH_USER=${SSH_USER:-root}
OUT=${OUT:-$PWD/device-out}
DIST=${DIST:-$ROOT/dist}
SSH=${SSH_CMD:-ssh -o BatchMode=yes -o ConnectTimeout=8 -o StrictHostKeyChecking=accept-new $SSH_USER@$HOST}
BIN=pocketteaspeech
PORT=coffeetalk
LAUNCH="Coffee Talk.sh"

remote() { $SSH "$*"; }

detect_dirs() {
  if [ -z "$PORTS_DIR" ] || [ -z "$SH_DIR" ]; then
    base=$(remote 'for d in /mnt/sdcard /mnt/mmc /roms /storage/roms; do
                     if [ -d "$d/ROMS/Ports" ] || [ -d "$d/ROMS/PORTS" ] || [ -d "$d/ports" ]; then echo "$d"; break; fi
                   done')
    [ -n "$base" ] || { echo "Could not find a ports folder; set PORTS_DIR and SH_DIR." >&2; exit 1; }
    sh=$(remote "if [ -d '$base/ROMS/Ports' ]; then echo '$base/ROMS/Ports';
                 elif [ -d '$base/ROMS/PORTS' ]; then echo '$base/ROMS/PORTS'; else echo '$base/ports'; fi")
    PORTS_DIR=${PORTS_DIR:-$base/ports}
    SH_DIR=${SH_DIR:-$sh}
  fi
  GAMEDIR=$PORTS_DIR/$PORT
}

# Runs the binary on the device with a 120 s timeout (if available).
run_remote() { # name, args...
  name=$1
  shift
  detect_dirs
  mkdir -p "$OUT"
  echo "Running $name - please don't press buttons on the device." >&2
  remote "cd '$GAMEDIR' && rm -rf shots && mkdir -p shots &&
          T=''; command -v timeout >/dev/null && T='timeout 120';
          \$T ./$BIN --fullscreen $* > run.log 2>&1; echo \"exit code \$?\" >> run.log" || true
  remote "cd '$GAMEDIR' && tar -cf - run.log shots" | (mkdir -p "$OUT/$name" && tar -C "$OUT/$name" -xf -)
  echo "== $name"
  grep -E "Renderer:|Display:|Video driver|bench|Screenshot|exit code|rror|ailed" \
       "$OUT/$name/run.log" || cat "$OUT/$name/run.log"
}

case "$CMD" in
  probe)
    detect_dirs
    remote "echo '--- firmware'; cat /opt/muos/config/version.txt 2>/dev/null || cat /etc/os-release 2>/dev/null | head -3
            echo '--- kernel'; uname -a
            echo '--- glibc'; ldd --version 2>&1 | head -1
            echo '--- folders'; echo 'ports: $PORTS_DIR'; echo 'launch scripts: $SH_DIR'
            echo '--- SDL'; ls -l /usr/lib/libSDL2* /usr/lib/aarch64-linux-gnu/libSDL2* 2>/dev/null
            echo '--- GPU'; ls /dev/dri /dev/mali* /dev/fb* 2>/dev/null
            echo '--- memory'; free -m
            echo '--- storage'; df -h '$PORTS_DIR' 2>/dev/null"
    ;;
  deploy)
    [ -x "$DIST/$PORT/$BIN" ] || { echo "No $DIST/$PORT/$BIN - run scripts/build-arm64.sh" >&2; exit 1; }
    detect_dirs
    tar -C "$DIST" -cf - $PORT | remote "mkdir -p '$PORTS_DIR' && tar -C '$PORTS_DIR' -xf - && chmod +x '$GAMEDIR/$BIN'"
    remote "cat > '$SH_DIR/$LAUNCH' && chmod +x '$SH_DIR/$LAUNCH'" < "$DIST/$LAUNCH"
    echo "Deployed to $GAMEDIR and $SH_DIR/$LAUNCH"
    ;;
  info)
    detect_dirs
    remote "cd '$GAMEDIR' && ./$BIN --info 2>&1"
    ;;
  run)
    run_remote run "$@"
    ;;
  filtertest)
    for f in nearest linear sharp; do
      run_remote "filter_${f}_z100" --filter $f --zoom 1.0 --frames 300 --bench --shot 120:shots/${f}_z100.png
      run_remote "filter_${f}_z143" --filter $f --zoom 1.43 --frames 300 --bench --shot 120:shots/${f}_z143.png
    done
    run_remote zoom_anim --filter linear --frames 600 --bench --shot 200:shots/anim_200.png --shot 400:shots/anim_400.png
    ;;
  deploy-baked)
    SRC=$1
    [ -f "$SRC/spine/index.json" ] || { echo "usage: deploy-baked <baked dir> (run tools/brewkit-py first)" >&2; exit 1; }
    detect_dirs
    tar -C "$SRC" -cf - --exclude=audio --exclude=video --exclude=tex/textures . | \
      remote "mkdir -p '$GAMEDIR/baked' && tar -C '$GAMEDIR/baked' -xf -"
    echo "Copied baked/ (without audio, video, tex/textures) to $GAMEDIR/baked"
    ;;
  viewertest)
    B="--baked baked --fixed-step"
    run_remote viewer_freya $B --skeleton CharFreya-Spine3 --anim freya-look_front_giggle --frames 240 --bench \
      --shot 60:shots/freya_linear.png
    run_remote viewer_freya_nearest $B --filter nearest --skeleton CharFreya-Spine3 --anim freya-look_front_giggle \
      --frames 120 --shot 60:shots/freya_nearest.png
    run_remote viewer_cycle $B --cycle 0.5 --frames 3600 --bench --shot 600:shots/cycle_600.png \
      --shot 1800:shots/cycle_1800.png --shot 3000:shots/cycle_3000.png
    run_remote viewer_transition $B --skeleton CharFreya-Spine3 --label \
      --sequence freya-look_front_idle:1,freya-look_front_drink:1.5 --frames 170 --bench \
      --shot 58:shots/trans_058.png --shot 61:shots/trans_061.png --shot 64:shots/trans_064.png \
      --shot 148:shots/trans_148.png --shot 151:shots/trans_151.png --shot 154:shots/trans_154.png
    run_remote viewer_sheet $B --contact-sheet shots/contact_sheet.png
    ;;
  playtest)
    run_remote play_pixel_de --play --baked baked --lang de --name Len --autoplay --fixed-step --frames 5400 \
      --shot-every 600:shots/pixel_
    run_remote play_full_en --play --baked baked --lang en --layout full --autoplay --fixed-step --frames 1800 \
      --shot-every 600:shots/full_
    ;;
  log)
    detect_dirs
    remote "cat '$GAMEDIR/log.txt'"
    ;;
  all)
    "$0" "$HOST" deploy
    "$0" "$HOST" probe
    "$0" "$HOST" info
    "$0" "$HOST" filtertest
    detect_dirs
    if remote "[ -f '$GAMEDIR/baked/spine/index.json' ]"; then "$0" "$HOST" viewertest; "$0" "$HOST" playtest; fi
    echo "Results in $OUT"
    ;;
  *)
    echo "Unknown command: $CMD" >&2
    exit 2
    ;;
esac
