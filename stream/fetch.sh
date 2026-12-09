#!/usr/bin/env bash
# ARDENLINK - recupere Moonlight-qt (version validee) et applique les modifications ARDENLINK.
#   stream/fetch.sh <dossier_de_travail>   ->  <dossier_de_travail>/moonlight-qt
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${1:-$HERE/../build-stream}"
MOONLIGHT_REPO=https://github.com/moonlight-stream/moonlight-qt.git
# version de Moonlight-qt validee avec nos modifications (mettre a jour ici, puis verifier les patches)
MOONLIGHT_COMMIT=cd84021db2e90466214fe25859ccdaca91dafc58

mkdir -p "$WORK"
cd "$WORK"
if [ ! -d moonlight-qt/.git ]; then
    git init -q moonlight-qt
    git -C moonlight-qt remote add origin "$MOONLIGHT_REPO"
fi
# fins de ligne telles quelles (LF), sinon nos patches ne s'appliquent pas sous Windows
git -C moonlight-qt config core.autocrlf false
git -C moonlight-qt fetch -q --depth 1 origin "$MOONLIGHT_COMMIT"
git -C moonlight-qt checkout -q --force "$MOONLIGHT_COMMIT"
git -C moonlight-qt submodule update -q --init --recursive --depth 1
for p in "$HERE"/patches/*.patch; do
    git -C moonlight-qt apply --whitespace=nowarn "$p"
done
# Windows : les scripts .bat de Moonlight doivent etre en CRLF (etiquettes « goto » de cmd)
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        find moonlight-qt -name '*.bat' -o -name '*.cmd' | while read -r f; do
            grep -q $'\r$' "$f" || sed -i 's/$/\r/' "$f"
        done ;;
esac
echo "Sources de l'affichage pretes : $WORK/moonlight-qt"
