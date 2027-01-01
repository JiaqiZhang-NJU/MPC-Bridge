"""Run Bridge checks with retained logs and a machine-readable result."""
import argparse
import datetime
import hashlib
import json
import os
import platform
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path


def run_suite(root, suite, shell, compiler=None):
    root = Path(root).resolve()
    output = root / "_bin/bridge/ci" / suite
    output.mkdir(parents=True, exist_ok=True)
    revision = subprocess.run(["git", "-C", str(root), "rev-parse", "HEAD"],
                              capture_output=True, text=True)
    changes = subprocess.run(["git", "-C", str(root), "status", "--porcelain", "--untracked-files=no"],
                             capture_output=True, text=True)
    scripts = {"core": ["test.ps1"],
               "native": ["test-native-subtitles.ps1", "test-subtitle-reader.ps1", "test-cache.ps1"]}[suite]
    summary = dict(schemaVersion=1, suite=suite, revision=revision.stdout.strip(),
                   sourceDirty=bool(changes.stdout.strip()) if changes.returncode == 0 else None,
                   configuration="Release", platform="x64" if suite == "native" else platform.machine(),
                   operatingSystem=platform.platform(), python=platform.python_version(),
                   shell=shutil.which(shell) or shell,
                   runnerSha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                   startedAt=datetime.datetime.now(datetime.timezone.utc).isoformat(), checks=[])
    if suite == "core":
        summary["compiler"] = compiler or "g++"
    failed = False
    for script in scripts:
        log = output / (script + ".log")
        quote = lambda value: "'" + str(value).replace("'", "''") + "'"
        invocation = "& " + quote(root / "tools/bridge" / script)
        if suite == "core" and compiler:
            invocation += " -Compiler " + quote(compiler)
        command = [shell, "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-Command",
                   "$ErrorActionPreference='Stop'; [Console]::OutputEncoding = "
                   "New-Object System.Text.UTF8Encoding; $OutputEncoding=[Console]::OutputEncoding; "
                   + invocation + "; if ($null -ne $LASTEXITCODE) { exit $LASTEXITCODE }"]
        start = time.monotonic()
        try:
            with log.open("w", encoding="utf-8") as stream:
                result = subprocess.run(command, cwd=root, stdout=stream, stderr=subprocess.STDOUT)
            code = result.returncode
        except OSError as error:
            log.write_text(str(error), encoding="utf-8")
            code = -1
        status = "passed" if code == 0 else "failed"
        summary["checks"].append(dict(name=script, status=status, exitCode=code,
                                      seconds=round(time.monotonic() - start, 3), log=log.name))
        failed |= code != 0
        # Stream the completed log so Actions also shows compiler/test failures.
        log_text = log.read_text(encoding="utf-8", errors="replace")
        summary["checks"][-1]["toolchain"] = dict(re.findall(
            r"^(VCToolsVersion|WindowsSDKVersion)=(.+)\r?$", log_text, re.MULTILINE))
        print(log_text, end="", flush=True)
        print(f"{status.upper()}: {script}", flush=True)
    summary["checks"].append(dict(name="gpu-playback", status="skipped",
                                  reason="Requires a separate renderer and interactive GPU release regression."))
    summary["status"] = "failed" if failed else "passed"
    (output / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    if os.environ.get("GITHUB_STEP_SUMMARY"):
        with open(os.environ["GITHUB_STEP_SUMMARY"], "a", encoding="utf-8") as stream:
            stream.write(f"\nBridge {suite}: **{summary['status']}**, commit `{summary['revision']}`\n\n")
            for check in summary["checks"]:
                stream.write(f"- {check['name']}: {check['status']} {check.get('reason', '')}\n")
    return int(failed)


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")
    parser = argparse.ArgumentParser(__doc__)
    parser.add_argument("suite", choices=["core", "native"])
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--shell", default="pwsh")
    parser.add_argument("--compiler")
    args = parser.parse_args()
    raise SystemExit(run_suite(args.root, args.suite, args.shell, args.compiler))
