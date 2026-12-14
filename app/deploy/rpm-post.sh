# Ancien service ecrit dans /etc par une version precedente et pointant sur un binaire disparu : on le retire
if [ -f /etc/systemd/system/ardenlinkd.service ]; then
    bin=$(sed -n 's/^ExecStart=\([^ ]*\).*/\1/p' /etc/systemd/system/ardenlinkd.service)
    if [ -n "$bin" ] && [ ! -x "$bin" ]; then
        rm -f /etc/systemd/system/ardenlinkd.service
    fi
fi
# Mise a jour : le service, s'il tourne, redemarre sur la nouvelle version.
systemctl daemon-reload >/dev/null 2>&1 || :
systemctl try-restart ardenlinkd.service >/dev/null 2>&1 || :
touch --no-create /usr/share/icons/hicolor >/dev/null 2>&1 || :
gtk-update-icon-cache -q /usr/share/icons/hicolor >/dev/null 2>&1 || :
# Ecran virtuel en place (« PC dedie » ou installe a la main) : nouvelle description fournie par
# cette version (ex. definitions a 120 Hz) -> copiee et incluse dans l'image de demarrage.
# Prise en compte au prochain redemarrage.
src=/usr/share/ardenlink/ardenlink-virtuel.bin
dst=/usr/lib/firmware/edid/ardenlink-virtuel.bin
if [ -f "$dst" ] && [ -f "$src" ] && ! cmp -s "$src" "$dst"; then
    cp -f "$src" "$dst"
    dracut -f --regenerate-all >/dev/null 2>&1 || :
fi
