"""Administration en ligne de commande.

  ardenlink-admin adduser EMAIL      crée un compte (mot de passe demandé)
  ardenlink-admin passwd EMAIL       change le mot de passe (déconnecte les clients)
  ardenlink-admin users              liste les comptes
  ardenlink-admin devices EMAIL      liste les PC d'un compte
"""

import getpass
import sys
import time

from . import db


def _ask_password() -> str:
    while True:
        p1 = getpass.getpass("Mot de passe (10 caractères min.) : ")
        if len(p1) < 10:
            print("Trop court.")
            continue
        if p1 != getpass.getpass("Confirmation : "):
            print("Les deux saisies diffèrent.")
            continue
        return p1


def _fmt(ts) -> str:
    return time.strftime("%Y-%m-%d %H:%M", time.localtime(ts)) if ts else "-"


def main(argv=None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    if not argv or argv[0] in ("-h", "--help", "help"):
        print(__doc__)
        return 0
    cmd, args = argv[0], argv[1:]

    if cmd == "adduser" and len(args) == 1:
        if db.get_user_by_email(args[0]):
            print("Ce compte existe déjà.")
            return 1
        db.create_user(args[0], _ask_password())
        print(f"Compte créé : {args[0]}")
        return 0

    if cmd == "passwd" and len(args) == 1:
        u = db.get_user_by_email(args[0])
        if u is None:
            print("Compte inconnu.")
            return 1
        db.set_password(u["id"], _ask_password())
        print("Mot de passe changé, sessions client fermées.")
        return 0

    if cmd == "users":
        for r in db.q("SELECT id,email,created_at FROM users ORDER BY id"):
            n = db.q("SELECT COUNT(*) AS n FROM devices WHERE user_id=?", (r["id"],))[0]["n"]
            print(f"{r['id']:>4}  {r['email']:<40} {n} PC   créé {_fmt(r['created_at'])}")
        return 0

    if cmd == "devices" and len(args) == 1:
        u = db.get_user_by_email(args[0])
        if u is None:
            print("Compte inconnu.")
            return 1
        for r in db.list_devices(u["id"]):
            print(f"{r['id']}  {r['name']:<24} {r['os']:<20} {r['gpu']:<28} vu {_fmt(r['last_seen'])}")
        return 0

    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
