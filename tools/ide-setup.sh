#!/usr/bin/env bash
# ide-setup.sh: lets a C++ IDE (VS Code with clangd, CLion, ...) understand
# src/ on the host. vdb.so only compiles inside MySQL's source tree, so on its
# own an IDE finds neither MySQL's headers nor "storage/vdb/..." and marks
# nearly every line as an error. This copies the headers out of the build
# volume of build/dev.sh into ~/.cache/vdb/ide and writes compile_commands.json
# at the repository root, which clangd and CLion read. See docs/ide.md.
#
#   tools/ide-setup.sh        after build/dev.sh server (once) and again after
#                             a change to build/ or a new mysqld release
#
# Environment: VOL (the build volume, default vdb-mysql-work, as build/dev.sh),
# VDB_IDE_DIR (default ~/.cache/vdb/ide).
set -euo pipefail
cd "$(dirname "$0")/.."
IMAGE=vdb-mysql-plugins:toolchain
VOL="${VOL:-vdb-mysql-work}"
IDE="${VDB_IDE_DIR:-$HOME/.cache/vdb/ide}"

docker volume inspect "$VOL" >/dev/null 2>&1 || {
  echo "ide-setup.sh: no build volume $VOL; run build/dev.sh server first" >&2
  exit 1
}
docker build -q --target toolchain -t "$IMAGE" . >/dev/null
mkdir -p "$IDE"
docker run --rm -v "$VOL":/work -v "$PWD/build":/vdb/build:ro -v "$PWD/src":/vdb/src:ro \
  -v "$PWD/tools":/vdb/tools:ro -v "$IDE":/ide -e HOST_SRC="$PWD/src" -e HOST_IDE="$IDE" \
  -e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" -e JOBS="${JOBS:-2}" "$IMAGE" /vdb/tools/ide-export.sh

# "storage/vdb/..." includes resolve to this repository's src/, so the IDE
# opens the files you edit, not copies.
mkdir -p "$IDE/vdb-root/storage"
ln -sfn "$PWD/src" "$IDE/vdb-root/storage/vdb"
cp "$IDE/compile_commands.json" compile_commands.json
echo "compile_commands.json written; reload the IDE window (docs/ide.md)"
