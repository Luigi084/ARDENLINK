#!/usr/bin/env bash
# ARDENLINK - moteur de streaming : Sunshine (version du depot COPR lizardbyte/beta)
# recompile avec les modifications ARDENLINK (patches/*.patch), sans CUDA.
# A lancer en root dans un conteneur fedora:45 ; paquet produit dans <dossier_de_sortie>.
#   sunshine/build-rpm.sh <dossier_de_sortie>
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="$(mkdir -p "${1:-$HERE/../dist}" && cd "${1:-$HERE/../dist}" && pwd)"
REV="$(cat "$HERE/REVISION")"

dnf -y install dnf-plugins-core rpm-build rpmdevtools patch wget git
dnf -y copr enable lizardbyte/beta

WORK=$(mktemp -d)
cd "$WORK"
dnf download --source Sunshine
SRPM=$(ls Sunshine-*.src.rpm | head -1)
echo "Source : $SRPM"
rpm -i "$SRPM"
SPEC="$HOME/rpmbuild/SPECS/Sunshine.spec"

# Pas de CUDA (aucun GPU NVIDIA vise ; evite le telechargement du compilateur CUDA)
sed -i 's/^%global cuda_version .*/%global cuda_version %{nil}/' "$SPEC"
# Notre revision : superieure a celle du depot pour la meme version
sed -i "s/^Release: .*/Release: 1.ardenlink${REV}%{?dist}/" "$SPEC"
# Modifications ARDENLINK appliquees juste apres l'extraction des sources
PATCHES=""
for p in "$HERE"/patches/*.patch; do
    PATCHES="$PATCHES patch -p1 --fuzz=3 --no-backup-if-mismatch -d %{_builddir}/Sunshine < $p;"
done
sed -i "0,/^%build/s|^%build|%build\n$PATCHES|" "$SPEC"
grep -n -A2 '^%build' "$SPEC"

dnf -y builddep "$SPEC"
rpmbuild -bb --nocheck "$SPEC"

find "$HOME/rpmbuild/RPMS" -name 'Sunshine-*.rpm' ! -name '*debug*' -exec cp -v {} "$OUT/" \;
ls -l "$OUT"
