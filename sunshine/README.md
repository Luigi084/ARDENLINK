# Moteur de streaming (Sunshine modifié)

ARDENLINK utilise [Sunshine](https://github.com/LizardByte/Sunshine) (GPLv3) comme moteur de capture et d'encodage sur l'hôte.
Ce dossier le recompile avec nos modifications :

- `patches/0001-ardenlink-zone-de-capture.patch` : capture limitée à une zone de l'écran (`ARDENLINK_CROP_FILE`, contenu `x y largeur hauteur`). Sert au **mode tuiles** : deux moteurs filment chacun une moitié d'un écran 5120 x 1440, et chaque moitié reste sous la limite de 4096 pixels des encodeurs (Vega 64).

`build-rpm.sh` part du paquet source du dépôt COPR `lizardbyte/beta` (même version que le paquet officiel), applique les patches, compile sans CUDA et produit `Sunshine-<version>-1.ardenlink<REVISION>.fc45.x86_64.rpm`.
Incrémenter `REVISION` pour publier une nouvelle compilation (workflow `moteur.yml`).
