import importlib.util
import json
import shutil
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("release_versions", ROOT / "tools/bridge/release_versions.py")
versions = importlib.util.module_from_spec(spec)
spec.loader.exec_module(versions)


class ReleaseVersionTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        names = (*versions.PUBLIC, "bridge/release.json", "bridge/PREVIEW-README.txt",
                 *("tools/bridge/" + name for name in versions.SCRIPTS))
        for name in names:
            target = self.root / name
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / name, target)
        self.published = versions.load(self.root)["published"]["version"]

    def test_public_drift_fails_then_generation_repairs(self):
        for name in versions.PUBLIC:
            with self.subTest(name=name):
                path = self.root / name
                text = path.read_text(encoding="utf-8-sig")
                path.write_text(text.replace(self.published, "0.0.0-preview.0"), encoding="utf-8")
                with self.assertRaises(ValueError):
                    versions.check(self.root)
                versions.check(self.root, write=True)
                versions.check(self.root)

    def test_public_generation_preserves_other_versions_across_major_bumps(self):
        page = self.root / "bridge/README.md"
        extra = b"\r\nWindows SDK 10.0.22621 and tool 0.3.4\r\n"
        original = b"\xef\xbb\xbf" + page.read_bytes().removeprefix(b"\xef\xbb\xbf") + extra
        page.write_bytes(original)
        config = self.root / "bridge/release.json"
        data = versions.load(self.root)
        data["published"]["version"] = "1.0.0-preview.1"
        config.write_text(json.dumps(data), encoding="utf-8")
        versions.check(self.root, write=True)
        self.assertEqual(page.read_bytes(), original.replace(self.published.encode(), b"1.0.0-preview.1"))
        versions.check(self.root)

    def test_invalid_template_prevents_partial_public_update(self):
        page = self.root / "README.md"
        stale = page.read_bytes().replace(self.published.encode(), b"0.1.0-preview.1")
        page.write_bytes(stale)
        (self.root / "bridge/PREVIEW-README.txt").write_text("invalid")
        with self.assertRaisesRegex(ValueError, "placeholder"):
            versions.check(self.root, write=True)
        self.assertEqual(page.read_bytes(), stale)

    def test_candidate_changes_leave_public_links_unchanged(self):
        path = self.root / "bridge/release.json"
        data = json.loads(path.read_text())
        data["candidate"] = dict(version="0.2.2-preview.1", fileVersion="0.2.2.1")
        path.write_text(json.dumps(data))
        before = {name: (self.root / name).read_bytes() for name in versions.PUBLIC}
        versions.check(self.root, write=True)
        self.assertEqual(before, {name: (self.root / name).read_bytes() for name in versions.PUBLIC})

    def test_scripts_reject_literal_prereleases_for_any_major(self):
        for literal in (r"0\.8\.1-preview\.4", "1.2.3-preview.1"):
            with self.subTest(literal=literal):
                script = self.root / "tools/bridge/deploy-site.sh"
                content = (ROOT / "tools/bridge/deploy-site.sh").read_bytes()
                script.write_bytes(content + f"\nname=MPC-Bridge-{literal}-x64.zip\n".encode())
                with self.assertRaisesRegex(ValueError, "deploy-site.sh: hardcoded"):
                    versions.check(self.root)

    def test_package_template_and_script_drift_fail(self):
        template = self.root / "bridge/PREVIEW-README.txt"
        original = template.read_text(encoding="utf-8")
        template.write_text(original.replace("{{VERSION}}", "0.2.1-preview.2"), encoding="utf-8")
        with self.assertRaises(ValueError):
            versions.check(self.root)
        template.write_text(original, encoding="utf-8")
        script = self.root / "tools/bridge/package-installer.ps1"
        script.write_text(script.read_text(encoding="utf-8-sig") + "\n$Version='0.2.1-preview.2'\n", encoding="utf-8")
        with self.assertRaises(ValueError):
            versions.check(self.root)


if __name__ == "__main__":
    unittest.main()
