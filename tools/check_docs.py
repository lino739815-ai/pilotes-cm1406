#!/usr/bin/env python3
"""Vérifie la documentation des 14 blocs matériels (drivers/).

Ce script ne dit pas si la documentation est *vraie* : il vérifie qu'elle a la
forme convenue, pour qu'un bloc ne puisse pas être ajouté sans ses sources ni
ses cinq sections.

Contrôles :
 1. STATUS.md existe à la racine et contient une ligne par bloc, numérotée 1..14
    dans l'ordre.
 2. Chaque lien `drivers/<bloc>/docs.md` cité par STATUS.md existe.
 3. Chaque `drivers/*/docs.md` contient les cinq titres « ## 1. » à « ## 5. »,
    dans cet ordre.
 4. Chaque `drivers/*/docs.md` cite au moins une source (P1, P2, U1, LM ou
    DOSSIER) : une valeur sans source n'a pas sa place ici.
 5. Le nombre de blocs annoncé dans STATUS.md (« N / 14 blocs documentés ») est
    cohérent avec le nombre de dossiers trouvés.
 6. Dans le code présent sous drivers/ (*.c, *.h), aucun accès en écriture au
    matériel n'est toléré dans un squelette (WRITE_REGISTER_*, WRITE_PORT_*).
    Les commentaires sont retirés avant l'analyse : un fichier a le droit de
    nommer ces primitives pour dire qu'il ne les utilise pas (c'est le cas du
    squelette sdport). Chercher la chaîne brute dans le fichier entier
    signalerait la documentation au lieu du code.
 7. Aucun fichier de clé privée (*.pfx, *.pvk, *.snk) sous drivers/.

Sortie : un rapport lisible, code de sortie 1 si un contrôle échoue.
Usage : python tools/check_docs.py [--root CHEMIN]
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

SOURCES = ("P1", "P2", "U1", "LM", "DOSSIER")
SECTIONS = ("## 1.", "## 2.", "## 3.", "## 4.", "## 5.")
WRITE_ACCESS = ("WRITE_REGISTER_", "WRITE_PORT_")


def strip_comments(text: str) -> str:
    """Retire les commentaires C (// et /* */) en gardant les sauts de ligne."""
    out = []
    i = 0
    n = len(text)
    while i < n:
        if text.startswith("/*", i):
            end = text.find("*/", i + 2)
            if end < 0:
                out.append("\n" * text.count("\n", i))
                break
            out.append("\n" * text.count("\n", i, end))
            i = end + 2
        elif text.startswith("//", i):
            end = text.find("\n", i)
            if end < 0:
                break
            i = end
        else:
            out.append(text[i])
            i += 1
    return "".join(out)
KEY_FILES = ("*.pfx", "*.pvk", "*.snk")

errors: list[str] = []
notes: list[str] = []


def fail(message: str) -> None:
    errors.append(message)


def check_status(status_path: Path, drivers_dir: Path) -> list[str]:
    """Contrôle 1, 2 et 5. Retourne les dossiers cités par STATUS.md."""
    if not status_path.is_file():
        fail(f"{status_path.name} est absent de la racine du dépôt")
        return []

    text = status_path.read_text(encoding="utf-8")

    # 1. Une ligne de tableau par bloc, numérotée 1..14 dans l'ordre.
    numbers = [int(n) for n in re.findall(r"^\|\s*(\d+)\s*\|", text, re.MULTILINE)]
    expected = list(range(1, 15))
    if numbers != expected:
        fail(
            "STATUS.md : les lignes de bloc doivent être numérotées 1..14 dans "
            f"l'ordre, trouvé {numbers}"
        )

    # 2. Les liens vers docs.md doivent exister.
    linked = re.findall(r"\(\.?/?((?:drivers/)?[\w-]+/docs\.md)\)", text)
    for link in linked:
        candidate = drivers_dir.parent / link
        if not candidate.is_file():
            fail(f"STATUS.md renvoie vers {link}, qui n'existe pas")

    # 5. Le bilan chiffré doit dire la vérité sur le nombre de dossiers.
    dirs = sorted(p.name for p in drivers_dir.iterdir() if p.is_dir())
    match = re.search(r"\*\*(\d+)\s*/\s*(\d+)\*\*\s*blocs documentés", text)
    if not match:
        fail("STATUS.md : le bilan « N / 14 blocs documentés » est introuvable")
    elif (int(match.group(1)), int(match.group(2))) != (len(dirs), 14):
        fail(
            "STATUS.md annonce "
            f"{match.group(1)}/{match.group(2)} blocs documentés, "
            f"mais drivers/ contient {len(dirs)} dossiers"
        )

    return dirs


def check_doc(doc: Path) -> None:
    """Contrôles 3 et 4."""
    text = doc.read_text(encoding="utf-8")
    name = doc.relative_to(doc.parents[2])

    positions = []
    for section in SECTIONS:
        index = text.find(section)
        if index < 0:
            fail(f"{name} : la section « {section} » est absente")
            continue
        positions.append(index)
    if positions and positions != sorted(positions):
        fail(f"{name} : les sections 1 à 5 ne sont pas dans l'ordre")

    cited = [source for source in SOURCES if re.search(rf"\b{source}\b", text)]
    if not cited:
        fail(f"{name} : aucune source citée (attendu : l'une de {', '.join(SOURCES)})")
    else:
        notes.append(f"{name} : sources citées {', '.join(cited)}")


def check_code(drivers_dir: Path) -> None:
    """Contrôles 6 et 7."""
    for path in drivers_dir.rglob("*"):
        if not path.is_file():
            continue
        if path.suffix in (".c", ".h"):
            text = strip_comments(path.read_text(encoding="utf-8", errors="replace"))
            for token in WRITE_ACCESS:
                if token in text:
                    fail(
                        f"{path.relative_to(drivers_dir.parent)} contient "
                        f"{token} : un squelette n'écrit pas dans le matériel"
                    )
    for pattern in KEY_FILES:
        for path in drivers_dir.rglob(pattern):
            fail(f"clé privée dans le dépôt : {path.relative_to(drivers_dir.parent)}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--root",
        type=Path,
        default=Path(__file__).resolve().parent.parent,
        help="racine du dépôt (par défaut : le parent de tools/)",
    )
    args = parser.parse_args()
    root: Path = args.root.resolve()

    drivers_dir = root / "drivers"
    if not drivers_dir.is_dir():
        fail("drivers/ est absent")
        report(0, 0)
        return 1

    dirs = check_status(root / "STATUS.md", drivers_dir)

    docs = sorted(drivers_dir.glob("*/docs.md"))
    for doc in docs:
        check_doc(doc)
    check_code(drivers_dir)

    for name in dirs:
        if not (drivers_dir / name / "docs.md").is_file():
            fail(f"drivers/{name}/ n'a pas de docs.md")

    report(len(dirs), len(docs))
    return 1 if errors else 0


def report(dirs: int, docs: int) -> None:
    for line in notes:
        print(f"  ok  {line}")
    print(f"\n{dirs} dossiers de pilote, {docs} documents docs.md")
    if errors:
        print(f"\n{len(errors)} problème(s) :")
        for message in errors:
            print(f"  KO  {message}")
    else:
        print("\nAucun problème de forme détecté.")


if __name__ == "__main__":
    sys.exit(main())
