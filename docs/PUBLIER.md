# Publier une version d'ARDENLINK

1. Monter le numéro dans `app/CMakeLists.txt` : `project(ARDENLINK VERSION X.Y.Z ...)`.
2. Ajouter une section `## X.Y.Z — date` en tête de `CHANGELOG.md` (elle devient la note de version).
3. Pousser sur `main`.

GitHub Actions compile le paquet RPM, vérifie le serveur, puis crée l'étiquette `vX.Y.Z` et la version
avec le paquet. Les appli ARDENLINK installées la proposent alors en mise à jour (au démarrage, puis
toutes les 6 heures) : téléchargement, `dnf install` avec mot de passe administrateur, redémarrage
automatique de l'appli et du service.

Un push sans changement de numéro ne fait que compiler. Si une étape échoue, rien n'est publié.

À venir : installeur Windows (même principe, installeur silencieux).
