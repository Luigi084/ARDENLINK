"""API HTTP + WebSocket d'ARDENLINK."""

import asyncio
import base64
import hashlib
import hmac
import json
import time

from fastapi import Depends, FastAPI, Header, HTTPException, Request, WebSocket, WebSocketDisconnect
from pydantic import BaseModel, Field

from . import __version__, db
from .config import settings
from .hub import Conn, hub

app = FastAPI(title="ARDENLINK", version=__version__, docs_url=None, redoc_url=None, openapi_url=None)

PING_INTERVAL = 25      # Cloudflare coupe un WebSocket inactif au bout de 100 s
AUTH_TIMEOUT = 10


# ---------- anti force brute (mémoire, par IP) ----------

_fails: dict[str, list[float]] = {}
MAX_FAILS, WINDOW = 8, 900


def client_ip(request: Request) -> str:
    if settings.trust_cf_header:
        ip = request.headers.get("cf-connecting-ip")
        if ip:
            return ip
    return request.client.host if request.client else "?"


def _check_rate(ip: str) -> None:
    now = time.time()
    lst = [t for t in _fails.get(ip, []) if now - t < WINDOW]
    _fails[ip] = lst
    if len(lst) >= MAX_FAILS:
        raise HTTPException(429, "Trop de tentatives, réessayez plus tard")


def _fail(ip: str) -> None:
    _fails.setdefault(ip, []).append(time.time())


# ---------- authentification ----------

def _bearer(authorization: str | None) -> str:
    if not authorization or not authorization.lower().startswith("bearer "):
        raise HTTPException(401, "Jeton manquant")
    return authorization[7:].strip()


def auth_client(authorization: str | None = Header(None)):
    tok = db.resolve_token(_bearer(authorization))
    if tok is None or tok["kind"] != "client":
        raise HTTPException(401, "Jeton invalide")
    return tok


def auth_any(authorization: str | None = Header(None)):
    tok = db.resolve_token(_bearer(authorization))
    if tok is None:
        raise HTTPException(401, "Jeton invalide")
    return tok


# ---------- modèles ----------

class Credentials(BaseModel):
    email: str = Field(min_length=3, max_length=200)
    password: str = Field(min_length=1, max_length=200)
    label: str = Field(default="", max_length=100)   # nom de l'appareil client, pour s'y retrouver


class Enroll(BaseModel):
    name: str = Field(min_length=1, max_length=80)
    os: str = Field(default="", max_length=80)
    gpu: str = Field(default="", max_length=120)


class DevicePatch(BaseModel):
    name: str | None = Field(default=None, min_length=1, max_length=80)


# ---------- routes ----------

@app.get("/api/v1/health")
def health():
    return {"ok": True, "version": __version__, "hosts_online": len(hub.hosts)}


@app.post("/api/v1/register")
def register(body: Credentials, request: Request):
    if not settings.allow_registration:
        raise HTTPException(403, "Inscriptions fermées")
    _check_rate(client_ip(request))
    if len(body.password) < 10:
        raise HTTPException(400, "Mot de passe trop court (10 caractères minimum)")
    if db.get_user_by_email(body.email):
        raise HTTPException(409, "Compte déjà existant")
    uid = db.create_user(body.email, body.password)
    return {"token": db.new_token(uid, "client", label=body.label)}


@app.post("/api/v1/login")
def login(body: Credentials, request: Request):
    ip = client_ip(request)
    _check_rate(ip)
    user = db.get_user_by_email(body.email)
    if user is None or not db.check_password(body.password, user["pw_hash"]):
        _fail(ip)
        raise HTTPException(401, "Identifiants incorrects")
    return {"token": db.new_token(user["id"], "client", label=body.label)}


@app.post("/api/v1/logout")
def logout(authorization: str | None = Header(None)):
    db.revoke_token(_bearer(authorization))
    return {"ok": True}


@app.get("/api/v1/devices")
def devices(tok=Depends(auth_client)):
    return {"devices": [hub.device_view(r) for r in db.list_devices(tok["user_id"])]}


@app.post("/api/v1/devices")
async def enroll(body: Enroll, tok=Depends(auth_client)):
    """Inscrit un PC sur le compte. Appelé une fois par l'agent hôte, avec la session de l'utilisateur.
    Retourne le jeton propre au PC, que l'agent garde et réutilise."""
    dev_id = db.create_device(tok["user_id"], body.name.strip(), body.os.strip(), body.gpu.strip())
    host_token = db.new_token(tok["user_id"], "host", device_id=dev_id, label=body.name.strip())
    await hub.broadcast_presence(tok["user_id"], dev_id)
    return {"device_id": dev_id, "host_token": host_token}


@app.patch("/api/v1/devices/{device_id}")
async def rename(device_id: str, body: DevicePatch, tok=Depends(auth_client)):
    row = db.get_device(device_id)
    if row is None or row["user_id"] != tok["user_id"]:
        raise HTTPException(404, "PC inconnu")
    if body.name:
        db.update_device(device_id, name=body.name.strip())
        await hub.broadcast_presence(tok["user_id"], device_id)
    return {"ok": True}


@app.delete("/api/v1/devices/{device_id}")
async def remove(device_id: str, tok=Depends(auth_client)):
    row = db.get_device(device_id)
    if row is None or row["user_id"] != tok["user_id"]:
        raise HTTPException(404, "PC inconnu")
    await hub.broadcast_device_removed(tok["user_id"], device_id)
    db.delete_device(device_id)     # supprime aussi le jeton du PC (cascade)
    return {"ok": True}


@app.get("/api/v1/ice")
def ice(tok=Depends(auth_any)):
    """Serveurs STUN/TURN avec identifiants temporaires (mécanisme 'use-auth-secret' de coturn)."""
    servers = []
    if settings.stun_urls:
        servers.append({"urls": list(settings.stun_urls)})
    if settings.turn_urls and settings.turn_secret:
        expiry = int(time.time()) + settings.turn_ttl
        username = f"{expiry}:u{tok['user_id']}"
        digest = hmac.new(settings.turn_secret.encode(), username.encode(), hashlib.sha1).digest()
        servers.append({"urls": list(settings.turn_urls), "username": username,
                        "credential": base64.b64encode(digest).decode(), "ttl": settings.turn_ttl})
    return {"ice_servers": servers}


# ---------- WebSocket ----------

@app.websocket("/api/v1/ws")
async def ws_endpoint(ws: WebSocket):
    await ws.accept()
    # 1er message obligatoire : {"type":"auth","token":"..."}  (jamais de jeton dans l'URL)
    try:
        raw = await asyncio.wait_for(ws.receive_text(), timeout=AUTH_TIMEOUT)
        msg = json.loads(raw)
    except Exception:
        await ws.close(code=4000)
        return
    tok = db.resolve_token(msg.get("token", "")) if msg.get("type") == "auth" else None
    if tok is None:
        await ws.send_text(json.dumps({"type": "error", "code": "auth", "message": "Jeton invalide"}))
        await ws.close(code=4002)
        return

    c = Conn(ws=ws, user_id=tok["user_id"], kind=tok["kind"], device_id=tok["device_id"])
    await hub.add(c)
    hello = {"type": "hello", "conn_id": c.conn_id, "kind": c.kind, "server_version": __version__}
    if c.kind == "host":
        hello["device_id"] = c.device_id
    else:
        hello["devices"] = [hub.device_view(r) for r in db.list_devices(c.user_id)]
    await c.send(hello)

    async def pinger():
        while True:
            await asyncio.sleep(PING_INTERVAL)
            if not await c.send({"type": "ping", "t": int(time.time())}):
                break

    ping_task = asyncio.create_task(pinger())
    try:
        while True:
            raw = await ws.receive_text()
            if len(raw) > 70000:
                await c.send({"type": "error", "code": "too_large", "message": "Message trop gros"})
                continue
            try:
                msg = json.loads(raw)
            except ValueError:
                await c.send({"type": "error", "code": "bad_json", "message": "JSON invalide"})
                continue
            if isinstance(msg, dict):
                if msg.get("type") == "pong":
                    continue
                await hub.handle(c, msg)
    except WebSocketDisconnect:
        pass
    except Exception:
        pass
    finally:
        ping_task.cancel()
        await hub.remove(c)
