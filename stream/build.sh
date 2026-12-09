#!/usr/bin/env bash
# ARDENLINK - compile ardenlink-stream (Moonlight-qt + modifications ARDENLINK). Luigi Laplace - GPLv3.
#   stream/build.sh <dossier_de_travail>   ->  <dossier_de_travail>/ardenlink-stream
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${1:-$HERE/../build-stream}"
# version de Moonlight-qt validee avec nos modifications (mettre a jour ici, puis verifier les patches)
MOONLIGHT_REPO=https://github.com/moonlight-stream/moonlight-qt.git
MOONLIGHT_COMMIT=cd84021db2e90466214fe25859ccdaca91dafc58

mkdir -p "$WORK"
cd "$WORK"
if [ ! -d moonlight-qt/.git ]; then
    git init -q moonlight-qt
    git -C moonlight-qt remote add origin "$MOONLIGHT_REPO"
fi
git -C moonlight-qt fetch -q --depth 1 origin "$MOONLIGHT_COMMIT"
git -C moonlight-qt checkout -q --force "$MOONLIGHT_COMMIT"
git -C moonlight-qt submodule update -q --init --recursive --depth 1
for p in "$HERE"/patches/*.patch; do
    git -C moonlight-qt apply --whitespace=nowarn "$p"
done

mkdir -p build
cd build
QMAKE=$(command -v qmake6 || command -v qmake-qt6 || command -v qmake)
"$QMAKE" ../moonlight-qt/moonlight-qt.pro CONFIG+=release
make -j"$(nproc)"
cp app/moonlight "$WORK/ardenlink-stream"
strip "$WORK/ardenlink-stream" || true
echo "ardenlink-stream : $WORK/ardenlink-stream"
