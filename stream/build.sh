#!/usr/bin/env bash
# ARDENLINK - compile ardenlink-stream sous Linux (Moonlight-qt + modifications ARDENLINK). Luigi Laplace - GPLv3.
#   stream/build.sh <dossier_de_travail>   ->  <dossier_de_travail>/ardenlink-stream
# (Windows : voir .github/workflows/publier.yml, qui reprend scripts/build-arch.bat de Moonlight)
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${1:-$HERE/../build-stream}"
"$HERE/fetch.sh" "$WORK"

mkdir -p "$WORK/build"
cd "$WORK/build"
QMAKE=$(command -v qmake6 || command -v qmake-qt6 || command -v qmake)
"$QMAKE" ../moonlight-qt/moonlight-qt.pro CONFIG+=release
make -j"$(nproc)"
cp app/moonlight "$WORK/ardenlink-stream"
strip "$WORK/ardenlink-stream" || true
echo "ardenlink-stream : $WORK/ardenlink-stream"
