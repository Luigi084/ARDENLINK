#!/usr/bin/env bash
# Installation / mise à jour du serveur ARDENLINK sur Ubuntu Server.
# À lancer depuis le dossier décompressé :  sudo ./deploy/install.sh
set -euo pipefail

SRC="$(cd "$(dirname "$0")/.." && pwd)"
APP=/opt/ardenlink-server
ENVF=/etc/ardenlink/server.env

[ "$(id -u)" -eq 0 ] || { echo "Lance ce script avec sudo."; exit 1; }

apt-get install -y -q python3-venv python3-pip >/dev/null

id ardenlink >/dev/null 2>&1 || useradd --system --home /var/lib/ardenlink --shell /usr/sbin/nologin ardenlink
install -d -o ardenlink -g ardenlink -m 750 /var/lib/ardenlink
install -d -m 750 -g ardenlink /etc/ardenlink

# Code + environnement Python
install -d "$APP"
rm -rf "$APP/src"
cp -r "$SRC" "$APP/src"
[ -d "$APP/venv" ] || python3 -m venv "$APP/venv"
"$APP/venv/bin/pip" install -q --upgrade pip
"$APP/venv/bin/pip" install -q "$APP/src"

# Fichier de configuration (créé une seule fois, jamais écrasé)
if [ ! -f "$ENVF" ]; then
    SECRET="$(openssl rand -hex 32)"
    cat > "$ENVF" <<EOF
ARDENLINK_DB=/var/lib/ardenlink/ardenlink.db
ARDENLINK_ALLOW_REGISTRATION=false
ARDENLINK_TRUST_CF=true
# Secret partagé avec coturn (static-auth-secret) — ne pas diffuser
ARDENLINK_TURN_SECRET=$SECRET
# Renseignés à l'étape coturn :
ARDENLINK_STUN_URLS=
ARDENLINK_TURN_URLS=
ARDENLINK_TURN_TTL=43200
EOF
    chown root:ardenlink "$ENVF"
    chmod 640 "$ENVF"
    echo "Configuration créée : $ENVF"
fi

# Commande d'administration accessible partout, avec la bonne config et le bon utilisateur
cat > /usr/local/bin/ardenlink-admin <<'EOF'
#!/usr/bin/env bash
# sudo-rs (Ubuntu 26.04) ne gère pas -E : on passe la variable explicitement
exec sudo -u ardenlink /usr/bin/env $(grep -E '^ARDENLINK_DB=' /etc/ardenlink/server.env) /opt/ardenlink-server/venv/bin/ardenlink-admin "$@"
EOF
chmod 755 /usr/local/bin/ardenlink-admin

install -m 644 "$SRC/deploy/ardenlink-server.service" /etc/systemd/system/ardenlink-server.service
systemctl daemon-reload
systemctl enable --now ardenlink-server
systemctl restart ardenlink-server
sleep 2
systemctl --no-pager --lines=5 status ardenlink-server || true
echo
curl -fsS http://127.0.0.1:8080/api/v1/health && echo && echo "OK : serveur ARDENLINK en marche."
