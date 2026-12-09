# ARDENLINK — serveur de comptes (v0.1.0)

Auteur : Luigi Laplace

Rôle : comptes, liste des PC du compte, présence en temps réel (WebSocket),
mise en relation client <-> PC, identifiants TURN temporaires pour coturn.
Aucun flux vidéo ne passe par ce serveur.

## API (préfixe /api/v1)
- GET  /health
- POST /login        {email, password, label}  -> {token}   (jeton client)
- POST /logout
- GET  /devices      (jeton client)
- POST /devices      {name, os, gpu} (jeton client) -> {device_id, host_token}
- PATCH/DELETE /devices/{id}
- GET  /ice          -> serveurs STUN/TURN + identifiants temporaires
- WS   /ws           1er message : {"type":"auth","token":"..."}

## Messages WebSocket
client : list, connect{device_id,params}, signal{to,session,payload}
hôte   : host_info{info}, signal{to,session,payload}
serveur: hello, devices, device, device_removed, connect_request,
         connect_pending, signal, ping, error

## Administration
sudo ardenlink-admin adduser EMAIL | passwd EMAIL | users | devices EMAIL
