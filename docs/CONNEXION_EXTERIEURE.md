# Connexion depuis l'extérieur

## Étage 1 (0.6.4) : redirections de ports sur la box de l'hôte

L'agent hôte annonce son adresse IPv4 publique (vue par Cloudflare devant le serveur ARDENLINK,
`/cdn-cgi/trace`, relue toutes les 10 minutes). Un client qui n'est pas sur le même réseau local
(pas d'adresse de l'hôte dans son sous-réseau /24) se connecte à cette adresse.

Il faut rediriger, sur la box de l'hôte, les ports des moteurs de streaming vers l'hôte :

| Protocole | Ports         | Moteur                     |
|-----------|---------------|----------------------------|
| TCP       | 47984 - 48010 | moteur 1                   |
| UDP       | 47998 - 48010 | moteur 1                   |
| TCP       | 49984 - 50010 | moteur 2 (mode tuiles)     |
| UDP       | 49998 - 50010 | moteur 2 (mode tuiles)     |

Une seule machine par box peut être joignable ainsi (les ports sont fixes).

## Étage 2 (0.7.0) : sans rien ouvrir

Hors du réseau local, le client ouvre un tunnel WebRTC (libdatachannel) vers l'hôte. La négociation
(SDP, candidats ICE) passe par le serveur ARDENLINK (signaux « tunnel »), les identifiants TURN viennent de
`/api/v1/ice`. Connexion directe quand les deux réseaux le permettent, sinon relais coturn.

- Client : écoute sur 127.0.0.1 aux ports des deux moteurs ; l'affichage s'y connecte.
  Chaque connexion TCP = un canal fiable `t<port>/<n>`, chaque port UDP = un canal non fiable et non ordonné `u<port>`.
- Hôte : l'agent remet le trafic aux moteurs sur 127.0.0.1, uniquement sur leurs ports.
- Ordre d'essai : réseau local, puis tunnel, puis adresse publique (étage 1).
- Limite : un client qui héberge lui-même un moteur ne peut pas ouvrir d'écoute locale sur ces ports ;
  il passe alors par l'adresse publique.
