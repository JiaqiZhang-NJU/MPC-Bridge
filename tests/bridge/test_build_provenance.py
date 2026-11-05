"""Exercise release rejection conditions in disposable Git repositories."""
import importlib.util
import json
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("provenance", REPO / "tools/bridge/build_provenance.py")
p = importlib.util.module_from_spec(spec)
spec.loader.exec_module(p)


class ProvenanceTests(unittest.TestCase):
    def git(self, *args):
        return subprocess.check_output(["git", "-C", str(self.root), *args], stderr=subprocess.STDOUT, text=True)

    def commit(self):
        self.git("add", ".")
        self.git("commit", "-qm", "fixture")

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name) / "repo"
        self.root.mkdir()
        self.git("init", "-q")
        self.git("config", "user.name", "Fixture")
        self.git("config", "user.email", "fixture@example.invalid")
        (self.root / "source.cpp").write_text("original")
        self.commit()
        self.output = Path(self.temp.name) / "build"
        (self.output / "Lang").mkdir(parents=True)
        for name in ["mpc-be64.exe", "mpciconlib.dll", "Lang/mpcresources.sc.dll"]:
            (self.output / name).write_bytes(b"fixture payload: " + name.encode())
        self.receipt = dict(schemaVersion=1, source=p.identity(self.root),
                            configuration="Release", platform="x64", subtitleProbe=False,
                            files=p.payload(self.output))
        self.save()

    def save(self):
        (self.output / "build-receipt.json").write_text(json.dumps(self.receipt), encoding="utf-8")

    def test_valid_build_and_package(self):
        p.verify(self.root, self.output)
        package = Path(self.temp.name) / "package"
        shutil.copytree(self.output, package)
        (package / "mpc-be64.exe").rename(package / "MPC-Bridge.exe")
        manifest = dict(sourceRevision=self.receipt["source"]["revision"],
                        buildReceiptSha256=p.digest(package / "build-receipt.json"))
        (package / "build-manifest.json").write_text(json.dumps(manifest))
        p.verify_package(package)
        (package / "MPC-Bridge.exe").write_bytes(b"replaced")
        with self.assertRaises(ValueError):
            p.verify_package(package)

    def test_new_commit_requires_rebuild(self):
        (self.root / "source.cpp").write_text("new revision")
        self.commit()
        with self.assertRaises(ValueError):
            p.verify(self.root, self.output)

    def test_dirty_and_untracked_source(self):
        for filename in ["source.cpp", "injected.cpp"]:
            with self.subTest(filename=filename):
                path = self.root / filename
                path.write_text("modified")
                with self.assertRaises(ValueError):
                    p.verify(self.root, self.output)
                if filename == "source.cpp":
                    self.git("checkout", "--", filename)
                else:
                    path.unlink()
        (self.root / "MPC-Bridge-Reliability-Plan-2026-11-06.md").write_text("local plan")
        p.verify(self.root, self.output)

    def test_replaced_or_missing_outputs(self):
        for filename in ["mpc-be64.exe", "mpciconlib.dll", "Lang/mpcresources.sc.dll"]:
            with self.subTest(filename=filename):
                path = self.output / filename
                data = path.read_bytes()
                path.write_bytes(b"replaced")
                with self.assertRaises(ValueError):
                    p.verify(self.root, self.output)
                path.unlink()
                with self.assertRaises((ValueError, FileNotFoundError)):
                    p.verify(self.root, self.output)
                path.write_bytes(data)

    def test_missing_receipt_and_probe(self):
        for field, value in [("subtitleProbe", True), ("subtitleProbe", "false"),
                             ("configuration", "Debug"), ("platform", "Win32")]:
            original = self.receipt[field]
            self.receipt[field] = value
            self.save()
            with self.assertRaises(ValueError):
                p.verify(self.root, self.output)
            self.receipt[field] = original
        (self.output / "build-receipt.json").unlink()
        with self.assertRaises(FileNotFoundError):
            p.verify(self.root, self.output)

    def test_submodule_drift_and_dirty(self):
        dependency = self.root / "dependency"
        dependency.mkdir()
        subprocess.run(["git", "init", "-q", str(dependency)], check=True)
        for key, value in [("user.name", "Fixture"), ("user.email", "fixture@example.invalid")]:
            subprocess.run(["git", "-C", str(dependency), "config", key, value], check=True)
        source = dependency / "dep.cpp"
        source.write_text("original")
        subprocess.run(["git", "-C", str(dependency), "add", "."], check=True)
        subprocess.run(["git", "-C", str(dependency), "commit", "-qm", "initial"], check=True)
        self.git("submodule", "add", "./dependency", "dependency")
        self.commit()
        self.receipt["source"] = p.identity(self.root)
        self.save()
        p.verify(self.root, self.output)
        source.write_text("modified")
        with self.assertRaises(ValueError):
            p.verify(self.root, self.output)
        subprocess.run(["git", "-C", str(dependency), "commit", "-qam", "drift"], check=True)
        with self.assertRaises(ValueError):
            p.verify(self.root, self.output)


if __name__ == "__main__":
    unittest.main()
