"""Use real child shells to check CI failure propagation and retained evidence."""
import importlib.util
import contextlib
import io
import json
import os
import shutil
import tempfile
import unittest
from unittest.mock import patch
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location("ci_runner", ROOT / "tools/bridge/run_ci_checks.py")
runner = importlib.util.module_from_spec(spec)
spec.loader.exec_module(runner)


class RunnerTests(unittest.TestCase):
    def setUp(self):
        self.enterContext(contextlib.redirect_stdout(io.StringIO()))
        self.enterContext(patch.dict(os.environ))
        os.environ.pop("GITHUB_STEP_SUMMARY", None)
        self.temp = tempfile.TemporaryDirectory(prefix="bridge-ci-")
        self.addCleanup(self.temp.cleanup)
        # Include a quote and space to exercise real shell argument handling.
        self.root = Path(self.temp.name) / "source ' fixture"
        (self.root / "tools/bridge").mkdir(parents=True)
        self.shell = shutil.which("pwsh") or shutil.which("powershell")
        if not self.shell:
            self.skipTest("PowerShell required")

    def script(self, name, content):
        (self.root / "tools/bridge" / name).write_text(content, encoding="utf-8-sig")

    def summary(self, suite):
        return json.loads((self.root / "_bin/bridge/ci" / suite / "summary.json").read_text())

    def test_failure_retains_logs_and_runs_other_native_check(self):
        self.script("test-native-subtitles.ps1", "Write-Output 'first failure'; exit 7")
        self.script("test-subtitle-reader.ps1", "Write-Output 'second ran'; exit 0")
        self.script("test-cache.ps1", "exit 0")
        self.assertEqual(runner.run_suite(self.root, "native", self.shell), 1)
        summary = self.summary("native")
        self.assertEqual(summary["status"], "failed")
        self.assertEqual([c["exitCode"] for c in summary["checks"][:2]], [7, 0])
        self.assertEqual(summary["checks"][-1]["status"], "skipped")
        for check in summary["checks"][:2]:
            self.assertTrue((self.root / "_bin/bridge/ci/native" / check["log"]).is_file())

    def test_cache_failure_fails_native_suite_after_both_subtitle_checks(self):
        self.script("test-native-subtitles.ps1", "exit 0")
        self.script("test-subtitle-reader.ps1", "exit 0")
        self.script("test-cache.ps1", "Write-Output 'cache failed'; exit 9")
        self.assertEqual(runner.run_suite(self.root, "native", self.shell), 1)
        summary = self.summary("native")
        self.assertEqual([c["exitCode"] for c in summary["checks"][:-1]], [0, 0, 9])
        log = self.root / "_bin/bridge/ci/native/test-cache.ps1.log"
        self.assertIn("cache failed", log.read_text(encoding="utf-8"))

    def test_success_and_compiler_argument(self):
        self.script("test.ps1", "param([string]$Compiler)\nif ($Compiler -ne \"compiler ' path\") { throw 'argument lost' }; Write-Output '核心通过'; exit 0")
        self.assertEqual(runner.run_suite(self.root, "core", self.shell, "compiler ' path"), 0)
        summary = self.summary("core")
        self.assertEqual(summary["status"], "passed")
        log = self.root / "_bin/bridge/ci/core/test.ps1.log"
        self.assertIn("核心通过", log.read_text(encoding="utf-8"))

    def test_missing_shell_is_reported_as_failure(self):
        self.assertEqual(runner.run_suite(self.root, "native", str(self.root / "missing-shell")), 1)
        self.assertEqual(self.summary("native")["status"], "failed")


if __name__ == "__main__":
    unittest.main()
