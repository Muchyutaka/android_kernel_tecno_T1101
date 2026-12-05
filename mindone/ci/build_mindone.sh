#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 The LineageOS Project
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
if [ ! -x "$ROOT/tools/bazel" ]; then
  ROOT="$(cd "$(dirname "$(realpath "${BASH_SOURCE[0]}")")/../.." && pwd)"
fi
cd "$ROOT"

if [ -f "$ROOT/common/mindone/gki-base.json" ]; then
  PKG="common/mindone"
else
  PKG="mindone"
fi

GKI_BASE_JSON="$ROOT/$PKG/gki-base.json"
GKI_BUILD_ID="${GKI_BUILD_ID:-$(python3 -B -c "import json,sys; print(json.load(open(sys.argv[1]))['gki_build_id'])" "$GKI_BASE_JSON")}"
GKI_TARGET="${GKI_TARGET:-$(python3 -B -c "import json,sys; print(json.load(open(sys.argv[1]))['gki_target'])" "$GKI_BASE_JSON")}"
GKI_DIR="${GKI_DIR:-$ROOT/prebuilts/gki/$GKI_TARGET}"
GKI_LOCAL_DIR="${GKI_LOCAL_DIR:-}"
GKI_OFFLINE="${GKI_OFFLINE:-0}"
DIST_DIR="${DIST_DIR:-$ROOT/out/mindone/dist}"
FETCH_SCRIPT="$ROOT/$PKG/modules/tools/scripts/fetch-gki-prebuilt.py"

mkdir -p "$GKI_DIR"
STAMP="$GKI_DIR/.gki-${GKI_BUILD_ID}-ready"
if [ ! -f "$STAMP" ]; then
  if [ -n "$GKI_LOCAL_DIR" ]; then
    for artifact in Image.gz gki-info.txt system_dlkm_staging_archive.tar.gz; do
      if [ ! -f "$GKI_LOCAL_DIR/$artifact" ]; then
        echo "FATAL: missing offline GKI artifact $GKI_LOCAL_DIR/$artifact" >&2
        exit 1
      fi
      cp -Lf "$GKI_LOCAL_DIR/$artifact" "$GKI_DIR/$artifact"
    done
  elif [ -f "$GKI_DIR/Image.gz" ] && [ -f "$GKI_DIR/gki-info.txt" ] && [ -f "$GKI_DIR/system_dlkm_staging_archive.tar.gz" ]; then
    :
  elif [ "$GKI_OFFLINE" = "1" ]; then
    echo "FATAL: GKI_OFFLINE=1 set but prebuilt GKI files are missing from $GKI_DIR (provide GKI_LOCAL_DIR or repo manifest project prebuilts/gki/$GKI_TARGET)" >&2
    exit 1
  else
    python3 -B "$FETCH_SCRIPT" \
      --gki-base "$GKI_BASE_JSON" \
      --build-id "$GKI_BUILD_ID" \
      --target "$GKI_TARGET" \
      --dest "$GKI_DIR"
  fi
  python3 -B - "$GKI_BASE_JSON" "$GKI_DIR" <<'PY'
import hashlib, json, pathlib, sys
meta = json.loads(pathlib.Path(sys.argv[1]).read_text())
gki_dir = pathlib.Path(sys.argv[2])
for key, fname in (
    ("image_gz_sha256", "Image.gz"),
    ("system_dlkm_archive_sha256", "system_dlkm_staging_archive.tar.gz"),
):
    expected = meta.get(key)
    if not expected:
        raise SystemExit(f"FATAL: missing required {key} in {sys.argv[1]}")
    actual = hashlib.sha256((gki_dir / fname).read_bytes()).hexdigest()
    if actual != expected:
        raise SystemExit(f"FATAL: {fname} sha256 mismatch: got {actual}, expected {expected}")
PY
  rm -rf "$GKI_DIR/system_dlkm"
  mkdir -p "$GKI_DIR/system_dlkm"
  tar -xzf "$GKI_DIR/system_dlkm_staging_archive.tar.gz" -C "$GKI_DIR/system_dlkm"
  touch "$STAMP"
fi

tools/bazel build \
  --override_module="zlib=$ROOT/$PKG/ci/zlib_module" \
  //common:gki_aarch64_protected_module_names \
  "//$PKG:mindone" \
  "//$PKG:mindone_modules_install" \
  "//$PKG:mindone_dtbo" \
  "$@"

rm -rf "$DIST_DIR"
mkdir -p "$DIST_DIR"

cp -Lf "$GKI_DIR/Image.gz" "$DIST_DIR/Image.gz"
cp -Lf "bazel-bin/$PKG/mindone/mindone.dtb" "$DIST_DIR/mindone.dtb"
cp -Lf "bazel-bin/$PKG/mindone_dtbo/dtbo.img" "$DIST_DIR/dtbo.img"

STAGING="$(find -L "bazel-bin/$PKG/mindone_modules_install/staging/lib/modules" -mindepth 1 -maxdepth 1 -type d | head -n 1)"
while IFS= read -r ko; do
  [ -n "$ko" ] || continue
  base="$(basename "$ko")"
  if [ -e "$DIST_DIR/$base" ]; then
    echo "FATAL: duplicate device kernel module basename: $base" >&2
    exit 1
  fi
  cp -Lf "$ko" "$DIST_DIR/$base"
done < <(find -L "$STAGING" -name '*.ko' -type f | sort)

while IFS= read -r gki_ko; do
  [ -n "$gki_ko" ] || continue
  base="$(basename "$gki_ko")"
  alt_dash="${base//_/-}"
  alt_under="${base//-/_}"
  if [ "$alt_dash" != "$base" ] && [ -e "$DIST_DIR/$alt_dash" ]; then
    rm -f "$DIST_DIR/$alt_dash"
  fi
  if [ "$alt_under" != "$base" ] && [ -e "$DIST_DIR/$alt_under" ]; then
    rm -f "$DIST_DIR/$alt_under"
  fi
  cp -Lf "$gki_ko" "$DIST_DIR/$base"
done < <(find -L "$GKI_DIR/system_dlkm/flatten/lib/modules" -name '*.ko' -type f | sort)

EXPECTED_REL="$(awk -F= '/^kernel_release=/ {print $2; exit}' "$GKI_DIR/gki-info.txt" || true)"
if command -v modinfo >/dev/null 2>&1; then
  while IFS= read -r pm; do
    [ -n "$pm" ] || continue
    base="$(basename "$pm" .ko).ko"
    if [ -f "$DIST_DIR/$base" ]; then
      sig="$(modinfo -F sig_id "$DIST_DIR/$base" 2>/dev/null || true)"
      if [ -z "$sig" ]; then
        echo "FATAL: protected GKI module missing signature: $base" >&2
        exit 1
      fi
    fi
  done < bazel-bin/common/gki/aarch64/protected_module_names
  if [ -n "$EXPECTED_REL" ]; then
    SAMPLE_KO="$(find "$DIST_DIR" -maxdepth 1 -name '*.ko' | head -n 1)"
    if [ -n "$SAMPLE_KO" ]; then
      VM="$(modinfo -F vermagic "$SAMPLE_KO" 2>/dev/null | awk '{print $1}' || true)"
      if [ -n "$VM" ] && [ "$VM" != "$EXPECTED_REL" ]; then
        echo "FATAL: module vermagic $VM != expected GKI release $EXPECTED_REL" >&2
        exit 1
      fi
    fi
  fi
fi

echo "OK: flat kernel dist ready at $DIST_DIR ($(find "$DIST_DIR" -maxdepth 1 -name '*.ko' | wc -l | tr -d ' ') modules)"
