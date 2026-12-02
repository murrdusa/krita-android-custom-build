#!/usr/bin/env python3
"""WSL-local Krita Android build watcher. Python standard library only.

Poll a GitHub-tracked checkout, use fast-forward-only updates, build with the
repository's existing incremental Docker build, and produce concise diagnostic
reports. Never edits tracked source or creates an automatic code fix.
"""
from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import pathlib
import re
import shutil
import signal
import subprocess
import sys
import time
import traceback
from typing import Any

DEFAULT_REPO = pathlib.Path.home() / "krita-tablet-customizations"


def stamp() -> str:
    return dt.datetime.now(dt.timezone.utc).isoformat(timespec="seconds")


def get_paths(repo: pathlib.Path) -> dict[str, pathlib.Path]:
    data = repo / ".build-watcher"
    return {
        "data": data,
        "pid": data / "watcher.pid",
        "status": data / "status.json",
        "control": data / "build-now.request",
        "lock": data / "watcher.lock",
        "daemonlog": data / "watcher.log",
        "logdir": data / "logs",
        "reportdir": data / "reports",
    }


def atomic_json(path: pathlib.Path, data: dict[str, Any]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_suffix(".tmp")
    temp.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    temp.replace(path)


def load_status(path: pathlib.Path) -> dict[str, Any]:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}


def cmd(args: list[str], cwd: pathlib.Path, *, timeout: int = 120) -> subprocess.CompletedProcess[str]:
    return subprocess.run(args, cwd=cwd, text=True, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT, timeout=timeout, check=False)


def git(repo: pathlib.Path, *args: str) -> subprocess.CompletedProcess[str]:
    return cmd(["git", *args], repo)


def check_repo(repo: pathlib.Path) -> None:
    if not (repo / ".git").exists() or not (repo / "local-build.sh").is_file():
        raise RuntimeError(f"Not a valid customization checkout: {repo}")
    if shutil.which("git") is None or shutil.which("docker") is None:
        raise RuntimeError("git and docker must be available inside Ubuntu/WSL")


def get_current(repo: pathlib.Path) -> str:
    result = git(repo, "rev-parse", "HEAD")
    if result.returncode:
        raise RuntimeError(result.stdout.strip())
    return result.stdout.strip()


def refresh_head(repo: pathlib.Path) -> str:
    fetch = git(repo, "fetch", "--quiet", "origin", "main")
    if fetch.returncode:
        raise RuntimeError("Git fetch failed: " + fetch.stdout.strip())
    result = git(repo, "rev-parse", "refs/remotes/origin/main")
    if result.returncode:
        raise RuntimeError("Cannot resolve origin/main: " + result.stdout.strip())
    return result.stdout.strip()


def safe_fast_forward(repo: pathlib.Path, remote: str) -> str:
    dirty = git(repo, "status", "--porcelain", "--untracked-files=no")
    if dirty.returncode or dirty.stdout.strip():
        raise RuntimeError("Customization checkout has local tracked edits. Refusing to overwrite them.")
    branch = git(repo, "symbolic-ref", "--short", "HEAD")
    if branch.returncode or branch.stdout.strip() != "main":
        raise RuntimeError("Checkout must be on main; refusing to switch branches automatically.")
    current = get_current(repo)
    if current != remote:
        ff = git(repo, "merge", "--ff-only", "origin/main")
        if ff.returncode:
            raise RuntimeError("Git fast-forward failed: " + ff.stdout.strip())
    return get_current(repo)


ERROR_PATTERN = re.compile(
    r"(?:\bfatal error:|\berror:|\bFAILED:|^\s*ERROR:|\bundefined reference to\b|"
    r"\bCould not find\b|\bExecution failed for task\b|\bFAILURE: Build failed\b|"
    r"\bCMake Error\b|\bNo rule to make target\b|\bBUILD FAILED\b)", re.I)
# Avoid a long, unhelpful collection of trailing cascading make errors.
CASCADE_PATTERN = re.compile(r"^\s*(?:gmake|make|ninja)(?:\[\d+\])?:\s*\*\*\*", re.I)


def extract_report(log: pathlib.Path, revision: str, exit_code: int,
                   report: pathlib.Path, duration_sec: float, repo: pathlib.Path) -> None:
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines()
    matches = [i for i, line in enumerate(lines) if ERROR_PATTERN.search(line) and
               not CASCADE_PATTERN.search(line)]
    # Retain the first distinct error contexts, usually the actionable ones.
    selected: list[int] = []
    for i in matches:
        if len(selected) >= 10:
            break
        if any(abs(i - j) < 4 for j in selected):
            continue
        selected.append(i)
    spans = [(max(0, i - 8), min(len(lines), i + 15)) for i in selected]
    merged: list[list[int]] = []
    for a, b in spans:
        if merged and a <= merged[-1][1]:
            merged[-1][1] = max(b, merged[-1][1])
        else:
            merged.append([a, b])
    chunks = []
    for a, b in merged:
        chunks.append(f"--- log lines {a + 1}-{b} ---\n" + "\n".join(
            f"{j + 1}: {lines[j]}" for j in range(a, b)))
    if not chunks:
        chunks = ["No recognized compiler diagnostic. Last 100 output lines:\n" +
                  "\n".join(lines[-100:])]
    status = "SUCCESS" if exit_code == 0 else "FAILED"
    content = (f"# Krita Android local build: {status}\n\n"
               f"Revision: `{revision}`\nExit status: `{exit_code}`\n"
               f"Build duration: {duration_sec:.1f} seconds\n"
               f"Generated (UTC): {stamp()}\n\n"
               f"Full local log: `{log}`\n\n"
               "## First useful diagnostics\n\n````text\n" +
               "\n\n".join(chunks)[:22000] + "\n````\n\n"
               "The full log is retained locally; this report contains only selected excerpts.\n")
    report.write_text(content, encoding="utf-8")


def report_github(repo: pathlib.Path, report: pathlib.Path, revision: str,
                  success: bool, status: dict[str, Any]) -> None:
    """Optional upload; never fail the build because GitHub CLI is unavailable."""
    if shutil.which("gh") is None:
        print("[watcher] gh CLI not installed; report is local only", flush=True)
        return
    auth = cmd(["gh", "auth", "status"], repo, timeout=30)
    if auth.returncode:
        print("[watcher] gh not authenticated; report is local only", flush=True)
        return
    target = "murrdusa/krita-android-custom-build"
    short = revision[:10]
    if not success:
        title = f"[Local build] Android compile failed at {short}"
        result = cmd(["gh", "issue", "create", "--repo", target,
                      "--title", title, "--body-file", str(report)], repo, timeout=60)
        if result.returncode == 0:
            url = result.stdout.strip().splitlines()[-1]
            status["github_issue"] = url
            print(f"[watcher] GitHub issue: {url}", flush=True)
        else:
            print("[watcher] GitHub issue upload failed: " + result.stdout[-500:], flush=True)
    else:
        # Do not silently modify old issues; successful builds are recorded locally.
        print("[watcher] build successful; no failure issue created", flush=True)


def build(repo: pathlib.Path, revision: str, paths: dict[str, pathlib.Path],
          report_issues: bool, status: dict[str, Any], jobs: int) -> int:
    when = dt.datetime.now().strftime("%Y%m%d-%H%M%S")
    stem = f"{when}-{revision[:10]}"
    log = paths["logdir"] / f"{stem}.log"
    report = paths["reportdir"] / f"{stem}.md"
    status.pop("watcher_error", None)
    status.update(phase="building", revision=revision, started_at=stamp(),
                  log=str(log), report=str(report), result=None)
    atomic_json(paths["status"], status)
    began = time.monotonic()
    print(f"[watcher] build {revision[:12]} -> {log}", flush=True)
    # Process group permits stopping the whole build including bash and docker exec.
    with log.open("w", encoding="utf-8", errors="replace") as output:
        output.write(f"Build watcher revision: {revision}\nStart UTC: {stamp()}\n\n")
        output.flush()
        environment = os.environ.copy()
        environment["KRITA_BUILD_JOBS"] = str(jobs)
        # Run cheap patch/syntax checks before the heavy Android compiler.
        patch_scripts = sorted(str(p) for p in repo.glob("apply_*.py"))
        if patch_scripts:
            source_check = subprocess.run([sys.executable, "-m", "py_compile", *patch_scripts],
                                          cwd=repo, env=environment, stdout=output,
                                          stderr=subprocess.STDOUT, check=False)
        else:
            source_check = subprocess.CompletedProcess([], 0)
        if source_check.returncode == 0:
            patch_check = subprocess.run(["bash", "local-build.sh", "patch"], cwd=repo,
                                         env=environment, stdout=output,
                                         stderr=subprocess.STDOUT, check=False)
        else:
            patch_check = source_check
        if patch_check.returncode:
            exit_code = patch_check.returncode
            process = None
        else:
            process = subprocess.Popen(["bash", "local-build.sh", "build"], cwd=repo,
                                       stdout=output, stderr=subprocess.STDOUT,
                                       env=environment, start_new_session=True)
        if process is not None:
            status["build_pid"] = process.pid
            atomic_json(paths["status"], status)
            try:
                exit_code = process.wait()
            except KeyboardInterrupt:
                os.killpg(process.pid, signal.SIGTERM)
                process.wait()
                raise
    duration = time.monotonic() - began
    extract_report(log, revision, exit_code, report, duration, repo)
    status.update(phase="idle", revision=revision, completed_at=stamp(),
                  result="success" if exit_code == 0 else "failure",
                  exit_code=exit_code, duration_sec=round(duration, 1))
    status.pop("build_pid", None)
    if report_issues and exit_code != 0:
        report_github(repo, report, revision, False, status)
    atomic_json(paths["status"], status)
    print(f"[watcher] {status['result']} ({duration:.0f}s); report: {report}", flush=True)
    return exit_code


def alive(pid: int) -> bool:
    if pid <= 0:
        return False
    try:
        os.kill(pid, 0)
        # A zombie is not a running watchdog.
        proc = pathlib.Path(f"/proc/{pid}/stat")
        if proc.exists() and proc.read_text().split()[2] == "Z":
            return False
        return True
    except (ProcessLookupError, PermissionError, OSError):
        return False


def watch(repo: pathlib.Path, interval: int, report_issues: bool, once: bool,
          force: bool, jobs: int) -> int:
    check_repo(repo)
    p = get_paths(repo)
    for directory in (p["data"], p["logdir"], p["reportdir"]):
        directory.mkdir(parents=True, exist_ok=True)
    # Advisory lock prevents competing background and foreground builds.
    import fcntl
    with p["lock"].open("a+") as lock_file:
        try:
            fcntl.flock(lock_file.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            print("Watcher/build already active. Use status or stop.", file=sys.stderr)
            return 2
        p["pid"].write_text(str(os.getpid()) + "\n")
        status = load_status(p["status"])
        # Once-per-revision: failures are not retried until a new commit or build-now.
        last_attempted = status.get("last_attempted", "")
        print(f"[watcher] running in {repo} every {interval}s; issues={report_issues}", flush=True)
        try:
            while True:
                requested = p["control"].exists()
                if requested:
                    p["control"].unlink(missing_ok=True)
                try:
                    remote = refresh_head(repo)
                    current = safe_fast_forward(repo, remote)
                    if force or requested or current != last_attempted:
                        docker_ready = cmd(["docker", "info", "--format", "{{.ServerVersion}}"],
                                           repo, timeout=30)
                        if docker_ready.returncode:
                            status.update(phase="waiting_for_docker", checked_at=stamp(),
                                          revision=current,
                                          watcher_error="Docker Desktop / WSL integration is not yet ready")
                            atomic_json(p["status"], status)
                            print("[watcher] waiting for Docker Desktop", flush=True)
                            if once:
                                return 1
                            time.sleep(interval)
                            continue
                        status["last_attempted"] = current
                        last_attempted = current
                        atomic_json(p["status"], status)
                        build(repo, current, p, report_issues, status, jobs)
                        force = False
                    else:
                        status.update(phase="idle", revision=current, checked_at=stamp())
                        atomic_json(p["status"], status)
                except Exception as exc:
                    status.update(phase="error", checked_at=stamp(), watcher_error=str(exc))
                    atomic_json(p["status"], status)
                    print("[watcher] " + str(exc), flush=True)
                    if once:
                        return 1
                if once:
                    return 0 if status.get("result") == "success" else 1
                time.sleep(interval)
        finally:
            p["pid"].unlink(missing_ok=True)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("action", choices=["start", "run", "once", "build-now", "status", "stop"])
    ap.add_argument("--repo", type=pathlib.Path, default=DEFAULT_REPO)
    ap.add_argument("--interval", type=int, default=60, help="GitHub polling interval, seconds (default 60)")
    ap.add_argument("--github-issues", action="store_true", help="On failures, create a GitHub issue using authenticated gh CLI")
    ap.add_argument("--jobs", type=int, default=2, help="Compiler parallelism (default 2; quieter while gaming)")
    args = ap.parse_args()
    repo = args.repo.expanduser().resolve()
    p = get_paths(repo)
    if args.action in ("status", "stop", "build-now"):
        info = load_status(p["status"])
        try:
            pid = int(p["pid"].read_text().strip())
        except (FileNotFoundError, ValueError):
            pid = 0
        running = alive(pid)
        if args.action == "status":
            print(json.dumps({"watcher_running": running, "pid": pid if running else None,
                              "state": info, "watcher_log": str(p["daemonlog"])}, indent=2))
            return 0
        if args.action == "stop":
            if not running:
                print("Watcher not running")
                return 0
            os.kill(pid, signal.SIGTERM)
            print("Stop requested. An active build may need to finish or be stopped separately.")
            return 0
        p["data"].mkdir(parents=True, exist_ok=True)
        p["control"].touch()
        print("Build requested" + ("; watcher will pick it up" if running else "; run start to process it"))
        return 0
    if args.interval < 15:
        ap.error("--interval must be at least 15 seconds")
    if not 1 <= args.jobs <= 64:
        ap.error("--jobs must be between 1 and 64")
    if args.action == "start":
        try:
            pid = int(p["pid"].read_text().strip())
        except (FileNotFoundError, ValueError):
            pid = 0
        if alive(pid):
            print(f"Already running (PID {pid}).")
            return 0
        p["data"].mkdir(parents=True, exist_ok=True)
        script = pathlib.Path(__file__).resolve()
        daemon_args = [sys.executable, str(script), "run", "--repo", str(repo),
                       "--interval", str(args.interval)]
        daemon_args += ["--jobs", str(args.jobs)]
        if args.github_issues:
            daemon_args.append("--github-issues")
        with p["daemonlog"].open("a", encoding="utf-8") as log:
            process = subprocess.Popen(daemon_args, cwd=repo, stdin=subprocess.DEVNULL,
                                       stdout=log, stderr=subprocess.STDOUT,
                                       start_new_session=True)
        print(f"Started watcher PID {process.pid}. Logs: {p['daemonlog']}")
        return 0
    try:
        return watch(repo, args.interval, args.github_issues,
                     once=args.action == "once", force=args.action == "once", jobs=args.jobs)
    except Exception as exc:
        print(f"Fatal watcher error: {exc}", file=sys.stderr)
        traceback.print_exc()
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
