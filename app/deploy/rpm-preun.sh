# Desinstallation complete ($1 = 0) : arret du service. Une mise a jour ($1 >= 1) ne touche a rien.
if [ "$1" -eq 0 ]; then
    systemctl disable --now ardenlinkd.service >/dev/null 2>&1 || :
fi
