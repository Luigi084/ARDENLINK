"""Configuration lue dans les variables d'environnement (fichier /etc/ardenlink/server.env)."""

import os
from dataclasses import dataclass, field


def _bool(name: str, default: bool) -> bool:
    v = os.environ.get(name)
    if v is None:
        return default
    return v.strip().lower() in ("1", "true", "yes", "on", "oui")


@dataclass(frozen=True)
class Settings:
    db_path: str = field(default_factory=lambda: os.environ.get("ARDENLINK_DB", "/var/lib/ardenlink/ardenlink.db"))
    # Secret partagé avec coturn (option static-auth-secret)
    turn_secret: str = field(default_factory=lambda: os.environ.get("ARDENLINK_TURN_SECRET", ""))
    # Liste séparée par des virgules, ex : turn:turn.exemple.fr:3478?transport=udp,turn:turn.exemple.fr:3478?transport=tcp
    turn_urls: tuple = field(default_factory=lambda: tuple(
        u.strip() for u in os.environ.get("ARDENLINK_TURN_URLS", "").split(",") if u.strip()))
    stun_urls: tuple = field(default_factory=lambda: tuple(
        u.strip() for u in os.environ.get("ARDENLINK_STUN_URLS", "").split(",") if u.strip()))
    turn_ttl: int = field(default_factory=lambda: int(os.environ.get("ARDENLINK_TURN_TTL", "43200")))
    allow_registration: bool = field(default_factory=lambda: _bool("ARDENLINK_ALLOW_REGISTRATION", False))
    # Derrière Cloudflare : l'IP réelle est dans CF-Connecting-IP
    trust_cf_header: bool = field(default_factory=lambda: _bool("ARDENLINK_TRUST_CF", True))


settings = Settings()
