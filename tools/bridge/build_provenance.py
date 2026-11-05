"""Release build identity and payload checks. No third-party Python dependencies."""
import argparse
import hashlib
import json
import re
import subprocess
from pathlib import Path


def git(root, *args):
    return subprocess.check_output(["git", "-C", str(root), *args], text=True, encoding="utf-8").strip()


def digest(path):
    with Path(path).open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def identity(root):
    root = Path(root)
    if git(root, "status", "--porcelain", "--untracked-files=no"):
        raise ValueError("Commit tracked changes before a release build/package.")
    for name in git(root, "ls-files", "--others", "--exclude-standard").splitlines():
        if not re.fullmatch(r"MPC-Bridge-[^/]+-Plan-\d{4}-\d{2}-\d{2}\.md", name):
            raise ValueError(f"Untracked release input: {name}")
    modules = []
    # Preserve the status prefix (strip() would remove the pinned-revision marker).
    lines = subprocess.check_output(["git", "-C", str(root), "submodule", "status", "--recursive"], text=True)
    for line in lines.splitlines():
        match = re.match(r"^ ([0-9a-f]{40}) ([^ ]+)", line)
        if not match:
            raise ValueError("Submodules must be initialized at pinned revisions.")
        revision, name = match.groups()
        if git(root / name, "status", "--porcelain", "--untracked-files=all"):
            raise ValueError(f"Dirty submodule: {name}")
        modules.append({"path": name, "revision": revision})
    return {"revision": git(root, "rev-parse", "HEAD"), "submodules": modules}


def payload(directory):
    directory = Path(directory)
    paths = [directory / "mpc-be64.exe", directory / "mpciconlib.dll"]
    languages = sorted((directory / "Lang").glob("*.dll"))
    if not languages:
        raise ValueError("No language resources in build output.")
    paths += languages
    return [{"path": p.relative_to(directory).as_posix(), "sha256": digest(p)} for p in paths]


def verify(root, directory):
    directory = Path(directory)
    receipt = json.loads((directory / "build-receipt.json").read_text(encoding="utf-8-sig"))
    if (receipt.get("schemaVersion") != 1 or receipt.get("configuration") != "Release"
            or receipt.get("platform") != "x64" or receipt.get("subtitleProbe") is not False):
        raise ValueError("Only ordinary x64 Release builds may be packaged.")
    if receipt.get("source") != identity(root):
        raise ValueError("Build source differs from current committed source; rebuild.")
    if receipt.get("files") != payload(directory):
        raise ValueError("Build payload changed after compilation; rebuild.")
    return receipt


def verify_package(directory):
    directory = Path(directory)
    manifest = json.loads((directory / "build-manifest.json").read_text(encoding="utf-8-sig"))
    receipt = json.loads((directory / "build-receipt.json").read_text(encoding="utf-8-sig"))
    if (receipt.get("schemaVersion") != 1 or receipt.get("configuration") != "Release"
            or receipt.get("platform") != "x64" or receipt.get("subtitleProbe") is not False
            or receipt["source"]["revision"] != manifest["sourceRevision"]
            or digest(directory / "build-receipt.json") != manifest["buildReceiptSha256"]):
        raise ValueError("Package build receipt mismatch.")
    expected = {f["path"]: f["sha256"] for f in receipt["files"]}
    actual = {f["path"]: f["sha256"] for f in payload_package(directory)}
    if expected != actual:
        raise ValueError("Packaged binaries do not match build receipt.")
    return receipt


def payload_package(directory):
    # The portable player is renamed; all other built files retain their names.
    paths = [("mpc-be64.exe", directory / "MPC-Bridge.exe"),
             ("mpciconlib.dll", directory / "mpciconlib.dll")]
    paths += [(p.relative_to(directory).as_posix(), p) for p in sorted((directory / "Lang").glob("*.dll"))]
    return [{"path": name, "sha256": digest(path)} for name, path in paths]


def main():
    parser = argparse.ArgumentParser(__doc__)
    parser.add_argument("command", choices=["identity", "verify", "verify-package"])
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--directory", type=Path)
    args = parser.parse_args()
    if args.command == "identity":
        result = identity(args.root)
    elif args.command == "verify":
        result = verify(args.root, args.directory)
    else:
        result = verify_package(args.directory)
    print(json.dumps(result, ensure_ascii=True))


if __name__ == "__main__":
    main()
