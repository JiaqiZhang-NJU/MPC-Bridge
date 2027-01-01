"""Generate/check current public download references; preserve historical records."""
import argparse
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VERSION = re.compile(r"(?<![\d.])(?:0\.\d+\.\d+|\d+\.\d+\.\d+-[A-Za-z0-9.]+)")
# Restrict rewrites to download links, the site heading and Bridge release bullets.
PUBLIC_VERSION = re.compile(
    r"(?:(?<=/v)|(?<=MPC-Bridge-)|(?<=<small>)|(?<=^- ))"
    r"\d+\.\d+\.\d+(?:-[A-Za-z0-9.]+)?", re.MULTILINE)
PUBLIC = ("README.md", "bridge/README.md", "bridge/site/index.html")
SCRIPTS = ("package-preview.ps1", "package-installer.ps1", "verify-preview.ps1",
           "verify-installer.ps1", "verify-installer-isolated.ps1", "deploy-site.ps1", "deploy-site.sh")


def load(root):
    data = json.loads((root / "bridge/release.json").read_text(encoding="utf-8-sig"))
    if data.get("schemaVersion") != 1:
        raise ValueError("Unknown release schema")
    for kind in ("published", "candidate"):
        item = data[kind]
        if not re.fullmatch(r"\d+\.\d+\.\d+-[A-Za-z0-9.]+", item["version"]):
            raise ValueError("Invalid version")
        if not re.fullmatch(r"\d+\.\d+\.\d+\.\d+", item["fileVersion"]):
            raise ValueError("Invalid fileVersion")
    return data


def check(root=ROOT, write=False):
    data = load(root)
    errors = []
    updates = {}
    for name in PUBLIC:
        path = root / name
        source = path.read_bytes().decode("utf-8")
        expected = PUBLIC_VERSION.sub(data["published"]["version"], source)
        if source != expected:
            if write:
                updates[path] = expected
            else:
                errors.append(name + ": public version drift")
        if not PUBLIC_VERSION.search(source):
            errors.append(name + ": missing public version references")
    template = (root / "bridge/PREVIEW-README.txt").read_text(encoding="utf-8-sig")
    if template.count("{{VERSION}}") != 1 or VERSION.search(template):
        errors.append("PREVIEW-README.txt must use the package version placeholder")
    for name in SCRIPTS:
        source = (root / "tools/bridge" / name).read_text(encoding="utf-8-sig")
        if VERSION.search(source.replace(r"\.", ".")):
            errors.append(name + ": hardcoded release version")
        marker = "release-version.txt" if name.endswith(".sh") else "release-config.ps1"
        if marker not in source:
            errors.append(name + ": missing release configuration")
    if errors:
        raise ValueError("\n".join(errors))
    for path, expected in updates.items():
        path.write_bytes(expected.encode("utf-8"))
    return data


if __name__ == "__main__":
    parser = argparse.ArgumentParser(__doc__)
    parser.add_argument("--write", action="store_true")
    args = parser.parse_args()
    check(write=args.write)
    print("PASS: public references, package template and release script defaults")
