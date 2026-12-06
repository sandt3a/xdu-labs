#!/usr/bin/env python3
"""End-to-end test for the tier-1 minimal UDP chat (default reliable)."""

import argparse
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DATA_DIR = ROOT / "data"
SERVER_BIN = ROOT / "server" / "server"
CLIENT_BIN = ROOT / "client" / "client"
CHECK_SRC = ROOT / "tests" / "checkdata.c"
CHECK_BIN = ROOT / "tests" / "checkdata"
PAIRS = ("AB", "AC", "BA", "BC", "CA", "CB")
SETTLE_SECONDS = 0.2  # mimic human typing so the server drains queued UDP packets


def free_udp_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def build_checkdata():
    subprocess.run(
        [
            "gcc",
            "-std=c11",
            "-O2",
            "-include",
            "stdbool.h",
            "-o",
            str(CHECK_BIN),
            str(CHECK_SRC),
        ],
        check=True,
    )


def run_checkdata(expected_dir):
    result = subprocess.run(
        [str(CHECK_BIN)],
        cwd=expected_dir,
        capture_output=True,
        text=True,
        timeout=10,
        check=True,
    )
    order = []
    for line in result.stdout.splitlines():
        line = line.strip()
        if " login " in line or line.endswith(" logout"):
            order.append(line)
    if len(order) != 6:
        raise RuntimeError(f"unexpected checkdata output:\n{result.stdout}")
    return order


class ClientReader:
    def __init__(self, name, proc):
        self.name = name
        self.proc = proc
        self.lines = []
        self.login_done = threading.Event()
        self.bye = threading.Event()
        self.thread = threading.Thread(target=self._read, daemon=True)
        self.thread.start()

    def _read(self):
        try:
            for line in self.proc.stdout:
                line = line.rstrip("\n")
                self.lines.append(line)
                if "login phase complete" in line:
                    self.login_done.set()
                if line.rstrip().endswith("bye"):
                    self.bye.set()
        except Exception:
            pass

    def write(self, text):
        self.proc.stdin.write(text + "\n")
        self.proc.stdin.flush()

    def text(self):
        return "\n".join(self.lines)


def read_text(path):
    try:
        return path.read_text()
    except FileNotFoundError:
        return None


def run_round(round_index):
    expected_dir = Path(tempfile.mkdtemp(prefix="udp-expected-"))
    run_dir = Path(tempfile.mkdtemp(prefix="udp-run-"))
    shutil.copytree(DATA_DIR, expected_dir / "data")
    shutil.copytree(DATA_DIR, run_dir / "data")

    order = run_checkdata(expected_dir)
    port = free_udp_port()
    print(f"[round {round_index}] port={port}")
    print(f"[round {round_index}] order: {', '.join(order)}")

    server_log_path = run_dir / "server.log"
    server_log_file = open(server_log_path, "w")
    server = subprocess.Popen(
        [str(SERVER_BIN), str(port)],
        cwd=run_dir,
        stdout=server_log_file,
        stderr=subprocess.STDOUT,
    )
    time.sleep(0.3)

    clients = {}
    for name in ("A", "B", "C"):
        proc = subprocess.Popen(
            [str(CLIENT_BIN), "127.0.0.1", str(port)],
            cwd=run_dir,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            bufsize=1,
        )
        clients[name] = ClientReader(name, proc)

    failure = None
    try:
        for command in order:
            name = command.split()[0]
            client = clients[name]
            print(f"[round {round_index}] feed {name}: {command}", flush=True)
            if client.proc.poll() is not None:
                raise RuntimeError(f"client {name} exited before '{command}'")

            if " login " in command:
                client.write(command)
                if not client.login_done.wait(30):
                    raise RuntimeError(
                        f"client {name} login phase did not finish\n{client.text()}"
                    )
            else:
                client.write("logout")
                if not client.bye.wait(30):
                    raise RuntimeError(
                        f"client {name} did not finish logout\n{client.text()}"
                    )
                client.proc.wait(timeout=10)
            time.sleep(SETTLE_SECONDS)

        for name, client in clients.items():
            if client.proc.poll() is None:
                raise RuntimeError(f"client {name} still running")
            if client.proc.returncode != 0:
                raise RuntimeError(
                    f"client {name} exit code {client.proc.returncode}\n{client.text()}"
                )
    except Exception as exc:
        failure = str(exc)
    finally:
        for client in clients.values():
            if client.proc.poll() is None:
                client.proc.kill()
            try:
                client.proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                pass
        server.terminate()
        try:
            server.wait(timeout=3)
        except subprocess.TimeoutExpired:
            server.kill()
            server.wait()
        server_log_file.close()

    server_log = server_log_path.read_text(errors="replace")

    if failure is None:
        for pair in PAIRS:
            expected = read_text(expected_dir / pair)
            actual = read_text(run_dir / pair)
            if actual is None:
                failure = f"missing output file {pair}"
                break
            if expected != actual:
                failure = (
                    f"file {pair} differs\n"
                    f"--- expected ---\n{expected}\n"
                    f"--- actual ---\n{actual}"
                )
                break

    if failure is not None:
        print(f"[round {round_index}] FAIL: {failure}")
        print(f"[round {round_index}] server log:\n{server_log}")
        for name, client in clients.items():
            print(f"[round {round_index}] client {name} log:\n{client.text()}")
        print(f"expected dir: {expected_dir}")
        print(f"run dir: {run_dir}")
        return False

    print(f"[round {round_index}] PASS")
    shutil.rmtree(expected_dir, ignore_errors=True)
    shutil.rmtree(run_dir, ignore_errors=True)
    return True


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--rounds", type=int, default=1)
    args = parser.parse_args()

    if not SERVER_BIN.exists() or not CLIENT_BIN.exists():
        raise SystemExit("build first: make")
    build_checkdata()

    for i in range(1, args.rounds + 1):
        if not run_round(i):
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
