#!/usr/bin/env python3
"""Check that the citation metadata of geoml is consistent.

CITATION.cff is the source of truth. This script checks that

* the authors in CITATION.cff and the creators in .zenodo.json are the same
  people (name, affiliation, ORCID) in the same order, and
* the version in CITATION.cff equals project(geoml VERSION ...) in
  CMakeLists.txt.

Usage: check_citation_sync.py [repo_root]
Exits with code 1 and lists all problems if anything is out of sync.
"""

import json
import re
import sys
from pathlib import Path

import yaml

ORCID_PREFIX = "https://orcid.org/"


def cff_authors(cff):
    authors = []
    for a in cff.get("authors", []):
        name = f"{a.get('family-names', '').strip()}, {a.get('given-names', '').strip()}"
        orcid = str(a.get("orcid", "")).strip()
        if orcid.startswith(ORCID_PREFIX):
            orcid = orcid[len(ORCID_PREFIX):]
        authors.append({
            "name": name,
            "affiliation": str(a.get("affiliation", "")).strip(),
            "orcid": orcid,
        })
    return authors


def zenodo_creators(zenodo):
    return [{
        "name": str(c.get("name", "")).strip(),
        "affiliation": str(c.get("affiliation", "")).strip(),
        "orcid": str(c.get("orcid", "")).strip(),
    } for c in zenodo.get("creators", [])]


def check_authors(cff_list, zen_list):
    errors = []
    for label, lst in (("CITATION.cff", cff_list), (".zenodo.json", zen_list)):
        names = [a["name"] for a in lst]
        for dup in sorted({n for n in names if names.count(n) > 1}):
            errors.append(f"{label}: author '{dup}' is listed more than once")

    cff_by_name = {a["name"]: a for a in cff_list}
    zen_by_name = {a["name"]: a for a in zen_list}

    for name in cff_by_name.keys() - zen_by_name.keys():
        errors.append(f"'{name}' is in CITATION.cff but not in .zenodo.json creators")
    for name in zen_by_name.keys() - cff_by_name.keys():
        errors.append(f"'{name}' is in .zenodo.json creators but not in CITATION.cff")

    for name in cff_by_name.keys() & zen_by_name.keys():
        for field in ("affiliation", "orcid"):
            c, z = cff_by_name[name][field], zen_by_name[name][field]
            if c != z:
                errors.append(f"'{name}': {field} differs (CITATION.cff: '{c}', .zenodo.json: '{z}')")

    if not errors:
        cff_order = [a["name"] for a in cff_list]
        zen_order = [a["name"] for a in zen_list]
        if cff_order != zen_order:
            errors.append("author order differs:\n"
                          f"  CITATION.cff: {cff_order}\n"
                          f"  .zenodo.json: {zen_order}")
    return errors


def check_version(cff, cmake_text):
    match = re.search(r"project\s*\(\s*geoml\s+VERSION\s+([^\s)]+)", cmake_text, re.IGNORECASE)
    if not match:
        return ["could not find project(geoml VERSION ...) in CMakeLists.txt"], None
    cmake_version = match.group(1)
    cff_version = str(cff.get("version", "")).strip()
    if cff_version != cmake_version:
        return [f"version differs (CITATION.cff: '{cff_version}', CMakeLists.txt: '{cmake_version}')"], cmake_version
    return [], cmake_version


def main():
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2]

    cff = yaml.safe_load((root / "CITATION.cff").read_text(encoding="utf-8"))
    zenodo = json.loads((root / ".zenodo.json").read_text(encoding="utf-8"))
    cmake_text = (root / "CMakeLists.txt").read_text(encoding="utf-8")

    authors = cff_authors(cff)
    errors = check_authors(authors, zenodo_creators(zenodo))
    version_errors, version = check_version(cff, cmake_text)
    errors += version_errors

    if errors:
        print("Citation metadata is out of sync:")
        for e in errors:
            print(f"  - {e}")
        return 1

    print(f"OK: {len(authors)} authors in sync, version {version}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
