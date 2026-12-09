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

## Étage 2 (à venir) : sans rien ouvrir

Tunnel pair à pair établi par le serveur de signalisation (ICE), avec relais TURN (coturn) quand la
connexion directe est impossible : aucune redirection, plusieurs hôtes derrière la même box.
