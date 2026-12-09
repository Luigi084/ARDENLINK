# Mise a jour : le service, s'il tourne, redemarre sur la nouvelle version.
systemctl daemon-reload >/dev/null 2>&1 || :
systemctl try-restart ardenlinkd.service >/dev/null 2>&1 || :
touch --no-create /usr/share/icons/hicolor >/dev/null 2>&1 || :
gtk-update-icon-cache -q /usr/share/icons/hicolor >/dev/null 2>&1 || :
