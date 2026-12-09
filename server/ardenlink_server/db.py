"""Base SQLite : utilisateurs, jetons et PC."""

import hashlib
import hmac
import os
import secrets
import sqlite3
import threading
import time
import uuid

from .config import settings

SCHEMA = """
PRAGMA journal_mode=WAL;
PRAGMA foreign_keys=ON;

CREATE TABLE IF NOT EXISTS users (
    id          INTEGER PRIMARY KEY AUTOINCREMENT,
    email       TEXT NOT NULL UNIQUE COLLATE NOCASE,
    pw_hash     TEXT NOT NULL,
    created_at  INTEGER NOT NULL
);

CREATE TABLE IF NOT EXISTS devices (
    id          TEXT PRIMARY KEY,
    user_id     INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    name        TEXT NOT NULL,
    os          TEXT NOT NULL DEFAULT '',
    gpu         TEXT NOT NULL DEFAULT '',
    created_at  INTEGER NOT NULL,
    last_seen   INTEGER
);

-- kind = 'client' (appli de connexion) ou 'host' (agent d'un PC)
CREATE TABLE IF NOT EXISTS tokens (
    token_hash  TEXT PRIMARY KEY,
    user_id     INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    kind        TEXT NOT NULL CHECK (kind IN ('client', 'host')),
    device_id   TEXT REFERENCES devices(id) ON DELETE CASCADE,
    label       TEXT NOT NULL DEFAULT '',
    created_at  INTEGER NOT NULL,
    last_used   INTEGER
);

CREATE INDEX IF NOT EXISTS idx_devices_user ON devices(user_id);
CREATE INDEX IF NOT EXISTS idx_tokens_user ON tokens(user_id);
"""

_lock = threading.Lock()
_conn: sqlite3.Connection | None = None


def conn() -> sqlite3.Connection:
    global _conn
    if _conn is None:
        os.makedirs(os.path.dirname(settings.db_path) or ".", exist_ok=True)
        _conn = sqlite3.connect(settings.db_path, check_same_thread=False, isolation_level=None)
        _conn.row_factory = sqlite3.Row
        _conn.executescript(SCHEMA)
    return _conn


def q(sql: str, args: tuple = ()) -> list[sqlite3.Row]:
    with _lock:
        return conn().execute(sql, args).fetchall()


def x(sql: str, args: tuple = ()) -> int:
    with _lock:
        cur = conn().execute(sql, args)
        return cur.lastrowid


# ---------- mots de passe (scrypt, bibliothèque standard) ----------

def hash_password(password: str) -> str:
    salt = os.urandom(16)
    dk = hashlib.scrypt(password.encode(), salt=salt, n=2**15, r=8, p=1, maxmem=64 * 1024 * 1024)
    return f"scrypt$32768$8$1${salt.hex()}${dk.hex()}"


def check_password(password: str, stored: str) -> bool:
    try:
        _, n, r, p, salt, dk = stored.split("$")
        test = hashlib.scrypt(password.encode(), salt=bytes.fromhex(salt), n=int(n), r=int(r), p=int(p),
                              maxmem=64 * 1024 * 1024)
        return hmac.compare_digest(test.hex(), dk)
    except Exception:
        return False


# ---------- jetons ----------

def _th(token: str) -> str:
    return hashlib.sha256(token.encode()).hexdigest()


def new_token(user_id: int, kind: str, device_id: str | None = None, label: str = "") -> str:
    token = ("alh_" if kind == "host" else "alc_") + secrets.token_urlsafe(32)
    x("INSERT INTO tokens(token_hash,user_id,kind,device_id,label,created_at) VALUES (?,?,?,?,?,?)",
      (_th(token), user_id, kind, device_id, label, int(time.time())))
    return token


def resolve_token(token: str) -> sqlite3.Row | None:
    rows = q("SELECT * FROM tokens WHERE token_hash=?", (_th(token),))
    if not rows:
        return None
    x("UPDATE tokens SET last_used=? WHERE token_hash=?", (int(time.time()), _th(token)))
    return rows[0]


def revoke_token(token: str) -> None:
    x("DELETE FROM tokens WHERE token_hash=?", (_th(token),))


# ---------- utilisateurs ----------

def create_user(email: str, password: str) -> int:
    return x("INSERT INTO users(email,pw_hash,created_at) VALUES (?,?,?)",
             (email.strip(), hash_password(password), int(time.time())))


def get_user_by_email(email: str) -> sqlite3.Row | None:
    rows = q("SELECT * FROM users WHERE email=?", (email.strip(),))
    return rows[0] if rows else None


def set_password(user_id: int, password: str) -> None:
    x("UPDATE users SET pw_hash=? WHERE id=?", (hash_password(password), user_id))
    # on coupe toutes les sessions client existantes
    x("DELETE FROM tokens WHERE user_id=? AND kind='client'", (user_id,))


# ---------- PC ----------

def create_device(user_id: int, name: str, os_name: str, gpu: str) -> str:
    dev_id = str(uuid.uuid4())
    x("INSERT INTO devices(id,user_id,name,os,gpu,created_at) VALUES (?,?,?,?,?,?)",
      (dev_id, user_id, name, os_name, gpu, int(time.time())))
    return dev_id


def list_devices(user_id: int) -> list[sqlite3.Row]:
    return q("SELECT * FROM devices WHERE user_id=? ORDER BY name COLLATE NOCASE", (user_id,))


def get_device(device_id: str) -> sqlite3.Row | None:
    rows = q("SELECT * FROM devices WHERE id=?", (device_id,))
    return rows[0] if rows else None


def update_device(device_id: str, **fields) -> None:
    allowed = {k: v for k, v in fields.items() if k in ("name", "os", "gpu", "last_seen")}
    if not allowed:
        return
    sets = ",".join(f"{k}=?" for k in allowed)
    x(f"UPDATE devices SET {sets} WHERE id=?", (*allowed.values(), device_id))


def delete_device(device_id: str) -> None:
    x("DELETE FROM devices WHERE id=?", (device_id,))
