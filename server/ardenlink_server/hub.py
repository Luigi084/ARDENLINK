"""Présence en temps réel et relais de signalisation (WebSocket).

Chaque connexion WebSocket a un identifiant de session (conn_id).
- Un agent hôte (jeton 'host') représente un PC : un seul conn actif par PC.
- Un client (jeton 'client') reçoit la liste et les changements d'état des PC de son compte.

Le serveur ne relaie que des messages de signalisation entre connexions du MÊME compte.
Aucun flux vidéo ne passe ici.
"""

import asyncio
import json
import time
import uuid
from dataclasses import dataclass, field

from fastapi import WebSocket

from . import db


@dataclass(eq=False)
class Conn:
    ws: WebSocket
    user_id: int
    kind: str                       # 'host' | 'client'
    device_id: str | None = None
    conn_id: str = field(default_factory=lambda: uuid.uuid4().hex)
    connected_at: float = field(default_factory=time.time)
    info: dict = field(default_factory=dict)   # infos envoyées par l'hôte (résolution, encodeurs…)
    send_lock: asyncio.Lock = field(default_factory=asyncio.Lock)

    async def send(self, msg: dict) -> bool:
        try:
            async with self.send_lock:
                await self.ws.send_text(json.dumps(msg, separators=(",", ":")))
            return True
        except Exception:
            return False


class Hub:
    def __init__(self) -> None:
        self.by_id: dict[str, Conn] = {}
        self.hosts: dict[str, Conn] = {}            # device_id -> Conn
        self.clients: dict[int, set[Conn]] = {}     # user_id -> conns client

    # ---------- état ----------

    def is_online(self, device_id: str) -> bool:
        return device_id in self.hosts

    def host_info(self, device_id: str) -> dict:
        c = self.hosts.get(device_id)
        return dict(c.info) if c else {}

    def device_view(self, row) -> dict:
        return {
            "id": row["id"],
            "name": row["name"],
            "os": row["os"],
            "gpu": row["gpu"],
            "online": self.is_online(row["id"]),
            "last_seen": row["last_seen"],
            "info": self.host_info(row["id"]),
        }

    # ---------- enregistrement ----------

    async def add(self, c: Conn) -> None:
        self.by_id[c.conn_id] = c
        if c.kind == "host":
            old = self.hosts.get(c.device_id)
            if old is not None:
                # nouvelle connexion du même PC : on remplace l'ancienne
                await old.send({"type": "error", "code": "replaced", "message": "Session remplacée"})
                try:
                    await old.ws.close(code=4001)
                except Exception:
                    pass
                self.by_id.pop(old.conn_id, None)
            self.hosts[c.device_id] = c
            db.update_device(c.device_id, last_seen=int(time.time()))
            await self.broadcast_presence(c.user_id, c.device_id)
        else:
            self.clients.setdefault(c.user_id, set()).add(c)

    async def remove(self, c: Conn) -> None:
        self.by_id.pop(c.conn_id, None)
        if c.kind == "host":
            if self.hosts.get(c.device_id) is c:
                del self.hosts[c.device_id]
                db.update_device(c.device_id, last_seen=int(time.time()))
                await self.broadcast_presence(c.user_id, c.device_id)
        else:
            s = self.clients.get(c.user_id)
            if s:
                s.discard(c)
                if not s:
                    del self.clients[c.user_id]

    async def broadcast_presence(self, user_id: int, device_id: str) -> None:
        row = db.get_device(device_id)
        if row is None:
            return
        msg = {"type": "device", "device": self.device_view(row)}
        for cl in list(self.clients.get(user_id, ())):
            await cl.send(msg)

    async def broadcast_device_removed(self, user_id: int, device_id: str) -> None:
        for cl in list(self.clients.get(user_id, ())):
            await cl.send({"type": "device_removed", "id": device_id})
        h = self.hosts.get(device_id)
        if h:
            await h.send({"type": "error", "code": "revoked", "message": "Ce PC a été retiré du compte"})
            try:
                await h.ws.close(code=4003)
            except Exception:
                pass

    # ---------- messages ----------

    async def handle(self, c: Conn, msg: dict) -> None:
        t = msg.get("type")

        if t == "ping":
            await c.send({"type": "pong", "t": msg.get("t")})
            return

        if t == "host_info" and c.kind == "host":
            # l'agent publie ses capacités (encodeurs, résolution, version…)
            info = msg.get("info")
            if isinstance(info, dict) and len(json.dumps(info)) < 8192:
                c.info = info
                await self.broadcast_presence(c.user_id, c.device_id)
            return

        if t == "list" and c.kind == "client":
            devs = [self.device_view(r) for r in db.list_devices(c.user_id)]
            await c.send({"type": "devices", "devices": devs})
            return

        if t == "connect" and c.kind == "client":
            # demande de connexion d'un client vers un PC
            dev_id = msg.get("device_id")
            row = db.get_device(dev_id) if isinstance(dev_id, str) else None
            if row is None or row["user_id"] != c.user_id:
                await c.send({"type": "error", "code": "not_found", "message": "PC inconnu", "ref": msg.get("ref")})
                return
            host = self.hosts.get(dev_id)
            if host is None:
                await c.send({"type": "error", "code": "offline", "message": "PC hors ligne", "ref": msg.get("ref")})
                return
            session_id = uuid.uuid4().hex
            await host.send({"type": "connect_request", "session": session_id, "from": c.conn_id,
                             "params": msg.get("params", {})})
            await c.send({"type": "connect_pending", "session": session_id, "to": host.conn_id,
                          "ref": msg.get("ref")})
            return

        if t == "signal":
            # relais générique (offre/réponse/candidats ICE, accept/refus…) entre deux conns du même compte
            to = self.by_id.get(msg.get("to", ""))
            if to is None or to.user_id != c.user_id or to is c:
                await c.send({"type": "error", "code": "peer_gone", "message": "Correspondant introuvable",
                              "session": msg.get("session")})
                return
            payload = msg.get("payload")
            if len(json.dumps(payload)) > 65536:
                await c.send({"type": "error", "code": "too_large", "message": "Message trop gros"})
                return
            await to.send({"type": "signal", "from": c.conn_id, "session": msg.get("session"),
                           "payload": payload})
            return

        await c.send({"type": "error", "code": "bad_type", "message": f"Type inconnu : {t}"})


hub = Hub()
