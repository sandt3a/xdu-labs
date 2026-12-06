#!/usr/bin/env python3
"""End-to-end tests for the TCP custom-protocol lab.

The harness builds the server/client, compiles the provided checkdata.c with a
build-only stdbool wrapper, starts the server in a temporary directory, and
checks the client against checkdata output byte for byte.  It also checks two
simultaneous clients, raw-socket concurrency, duplicate requests, and the
client-side file format.
"""

import argparse
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DATA_DIR = ROOT / "data"
SERVER_BIN = ROOT / "server" / "server"
CLIENT_BIN = ROOT / "client" / "client"
CHECK_WRAPPER = ROOT / "tests" / "checkdata_wrapper.c"

PROTO_MAGIC = 0x4E505354
PROTO_VERSION = 1
MSG_REQUEST = 1
MSG_RESPONSE = 2
MSG_ERROR = 3
HEADER = struct.Struct(">IBBHII")
STUDENT_FIXED = struct.Struct(">iqiQII")


class TestFailure(Exception):
    pass


def require(condition, message):
    if not condition:
        raise TestFailure(message)


def run_checked(cmd, **kwargs):
    result = subprocess.run(cmd, **kwargs)
    if result.returncode != 0:
        raise TestFailure("command failed: %s" % " ".join(map(str, cmd)))
    return result


def build():
    print("[build] make")
    run_checked(["make", "-C", str(ROOT)])
    require(SERVER_BIN.is_file(), "server binary was not built")
    require(CLIENT_BIN.is_file(), "client binary was not built")


def compile_checkdata(workdir):
    binary = workdir / "checkdata"
    print("[build] compiling unmodified checkdata.c via stdbool wrapper")
    run_checked(
        ["gcc", "-O2", "-o", str(binary), str(CHECK_WRAPPER)],
        cwd=str(ROOT),
    )
    data_link = workdir / "data"
    if not data_link.exists():
        os.symlink(DATA_DIR, data_link, target_is_directory=True)
    return binary


@dataclass
class CheckCase:
    first_line: list
    second_line: list
    order: int
    byte: int
    expected: list

    @property
    def requests(self):
        return self.first_line + self.second_line

    @property
    def unique_count(self):
        return len(set(self.requests))

    def input_text(self):
        lines = [str(n) for n in self.requests]
        lines.append(":close")
        lines.append("%d %d" % (self.order, self.byte))
        return "\n".join(lines) + "\n"


def parse_checkdata_output(text):
    lines = text.splitlines()
    if len(lines) < 10:
        return None, "short output (%d lines)" % len(lines)
    try:
        first = [int(tok) for tok in lines[0].split()]
        second = [int(tok) for tok in lines[1].split()]
        order_text = lines[2].split()
        if len(order_text) != 2:
            return None, "bad order line: %r" % lines[2]
        order = int(order_text[0])
        byte = int(order_text[1])
        expected = lines[4:10]
    except ValueError as exc:
        return None, "parse error: %s" % exc

    if len(expected) != 6:
        return None, "expected 6 result lines, got %d" % len(expected)
    requests = first + second
    if not requests:
        return None, "empty request list"
    try:
        expected_index = int(expected[0])
    except ValueError:
        return None, "non-numeric expected index"
    if not (0 <= order < len(set(requests))):
        return None, "order=%d is invalid for %d unique requests" % (
            order,
            len(set(requests)),
        )
    if expected_index not in set(requests):
        return None, "expected index %d was not requested" % expected_index
    return CheckCase(first, second, order, byte, expected), None


def generate_check_case(check_bin, check_dir):
    last_reason = "unknown"
    for _ in range(20):
        try:
            result = subprocess.run(
                [str(check_bin)],
                cwd=str(check_dir),
                text=True,
                capture_output=True,
                timeout=10,
            )
        except subprocess.TimeoutExpired:
            last_reason = "checkdata timeout"
        else:
            if result.returncode != 0:
                last_reason = "checkdata exit code %d" % result.returncode
            else:
                case, reason = parse_checkdata_output(result.stdout)
                if case is not None:
                    return case
                last_reason = reason
        # checkdata seeds with time(0); wait for a new seed before retrying.
        time.sleep(1.05)
    raise TestFailure("could not generate a valid checkdata case: %s" % last_reason)


def load_record(index):
    path = DATA_DIR / str(index)
    text = path.read_text()
    lines = text.splitlines()
    require(len(lines) == 10, "unexpected data file %s" % path)
    return {
        "index": index,
        "name": lines[1],
        "ID": int(lines[3]),
        "class": int(lines[5]),
        "grade": float(lines[7]),
        "image": lines[9],
    }


def grade_text(grade):
    rounded = int(grade * 10.0 + 0.5)
    whole = rounded // 10
    frac = rounded % 10
    if frac == 0:
        return str(whole)
    return "%d.%d" % (whole, frac)


def item_lines(record, byte):
    image_index = 3 * byte
    require(
        image_index + 1 < len(record["image"]),
        "byte %d outside image of index %d" % (byte, record["index"]),
    )
    return [
        str(record["index"]),
        record["name"],
        str(record["ID"]),
        str(record["class"]),
        grade_text(record["grade"]),
        record["image"][image_index : image_index + 2],
    ]


def free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as sock:
        sock.bind(("127.0.0.1", 0))
        return sock.getsockname()[1]


def wait_for_log(path, needle, timeout, proc=None):
    deadline = time.time() + timeout
    while time.time() < deadline:
        if path.exists():
            try:
                if needle in path.read_text(errors="replace"):
                    return True
            except OSError:
                pass
        if proc is not None and proc.poll() is not None:
            return False
        time.sleep(0.02)
    return False


def start_server(workdir, log_path):
    for attempt in range(5):
        port = free_port()
        log_fp = open(log_path, "w")
        proc = subprocess.Popen(
            [str(SERVER_BIN), str(port), "./data"],
            cwd=str(workdir),
            stdout=log_fp,
            stderr=subprocess.STDOUT,
            text=True,
        )
        if wait_for_log(log_path, "server listening", 3.0, proc):
            print("[server] listening on port %d (attempt %d)" % (port, attempt + 1))
            return proc, port, log_fp
        proc.kill()
        proc.wait(timeout=5)
        log_fp.close()
    raise TestFailure("server did not start")


def start_client(client_dir, port, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                 stderr=subprocess.PIPE):
    return subprocess.Popen(
        [str(CLIENT_BIN), "127.0.0.1", str(port)],
        cwd=str(client_dir),
        stdin=stdin,
        stdout=stdout,
        stderr=stderr,
        text=True,
    )


def compare_stdout(label, actual, expected):
    expected_text = "\n".join(expected) + "\n"
    if actual != expected_text:
        raise TestFailure(
            "%s stdout mismatch (byte-exact compare)\n"
            "--- expected repr ---\n%r\n--- actual repr ---\n%r"
            % (label, expected_text, actual)
        )


def check_client_debug(label, stderr_text):
    lowered = stderr_text.lower()
    for token in ["connecting", "connected", "request", "response", "wrote",
                  "fin", "order"]:
        require(token in lowered, "%s debug log is missing %r" % (label, token))


def check_client_files(label, client_dir, case):
    files = sorted(client_dir.glob("student_*.txt"))
    require(
        len(files) == case.unique_count,
        "%s expected %d student files, found %d"
        % (label, case.unique_count, len(files)),
    )
    expected_index = int(case.expected[0])
    selected = None
    for path in files:
        text = path.read_text()
        require(
            text.startswith("student_id="),
            "%s file %s does not start with the client-only student_id field"
            % (label, path.name),
        )
        require(
            not text.startswith("name:"),
            "%s file %s still uses the server-side format" % (label, path.name),
        )
        if path.name.endswith("_%d.txt" % expected_index):
            selected = path

    require(selected is not None, "%s has no file for index %d" % (label, expected_index))
    text = selected.read_text()
    record = load_record(expected_index)
    required_lines = [
        "student_id=%d" % record["ID"],
        "student_index=%d" % record["index"],
        "name=%s" % record["name"],
        "class=%d" % record["class"],
        "grade=%.1f" % record["grade"],
        "image=%s" % record["image"],
    ]
    for line in required_lines:
        require(
            line in text.splitlines(),
            "%s file %s is missing %r" % (label, selected.name, line),
        )
    print("[pass] %s wrote %d differently formatted files" % (label, len(files)))


def test_two_clients(port, test_root, case1, case2):
    print("[test] two simultaneous clients, output diff against checkdata")
    dir1 = test_root / "client1"
    dir2 = test_root / "client2"
    dir1.mkdir()
    dir2.mkdir()

    proc1 = start_client(dir1, port)
    proc2 = start_client(dir2, port)
    time.sleep(0.4)  # let both clients connect before feeding input

    # client1 uses :close and order/byte on separate lines; client2 places
    # order/byte on the same line as :close to cover both accepted forms.
    input1 = case1.input_text()
    lines2 = [str(n) for n in case2.requests]
    lines2.append(":close %d %d" % (case2.order, case2.byte))
    input2 = "\n".join(lines2) + "\n"

    with ThreadPoolExecutor(max_workers=2) as pool:
        future1 = pool.submit(proc1.communicate, input1, 90)
        future2 = pool.submit(proc2.communicate, input2, 90)
        out1, err1 = future1.result(timeout=90)
        out2, err2 = future2.result(timeout=90)

    require(proc1.returncode == 0, "client1 exited with %s" % proc1.returncode)
    require(proc2.returncode == 0, "client2 exited with %s" % proc2.returncode)
    compare_stdout("client1", out1, case1.expected)
    compare_stdout("client2", out2, case2.expected)
    check_client_debug("client1", err1)
    check_client_debug("client2", err2)
    check_client_files("client1", dir1, case1)
    check_client_files("client2", dir2, case2)
    print("[pass] client1 matched checkdata output")
    print("[pass] client2 matched checkdata output")


def recv_exact(sock, count):
    chunks = []
    remaining = count
    while remaining > 0:
        chunk = sock.recv(remaining)
        if not chunk:
            raise TestFailure("connection closed while receiving")
        chunks.append(chunk)
        remaining -= len(chunk)
    return b"".join(chunks)


def send_request(sock, seq, index):
    payload = struct.pack(">i", index)
    header = HEADER.pack(
        PROTO_MAGIC, PROTO_VERSION, MSG_REQUEST, 0, seq, len(payload)
    )
    sock.sendall(header + payload)


def recv_message(sock):
    header = recv_exact(sock, HEADER.size)
    magic, version, msg_type, flags, seq, length = HEADER.unpack(header)
    require(magic == PROTO_MAGIC, "bad response magic 0x%08x" % magic)
    require(version == PROTO_VERSION, "bad response version %d" % version)
    payload = recv_exact(sock, length)
    return msg_type, seq, payload


def decode_student_payload(payload):
    require(len(payload) >= STUDENT_FIXED.size, "short student payload")
    index, student_id, student_class, grade_bits, name_len, image_len = (
        STUDENT_FIXED.unpack_from(payload, 0)
    )
    grade = struct.unpack(">d", struct.pack(">Q", grade_bits))[0]
    name = payload[STUDENT_FIXED.size : STUDENT_FIXED.size + name_len].decode()
    image_start = STUDENT_FIXED.size + name_len
    image = payload[image_start : image_start + image_len].decode()
    require(
        len(payload) == STUDENT_FIXED.size + name_len + image_len,
        "student payload length mismatch",
    )
    return {
        "index": index,
        "ID": student_id,
        "class": student_class,
        "grade": grade,
        "name": name,
        "image": image,
    }


def check_wire_student(label, decoded, record):
    require(decoded["index"] == record["index"], "%s index mismatch" % label)
    require(decoded["ID"] == record["ID"], "%s ID mismatch" % label)
    require(decoded["class"] == record["class"], "%s class mismatch" % label)
    require(decoded["grade"] == record["grade"], "%s grade mismatch" % label)
    require(decoded["name"] == record["name"], "%s name mismatch" % label)
    require(decoded["image"] == record["image"], "%s image mismatch" % label)


def test_raw_concurrency(port):
    print("[test] two open raw connections both answered before either closes")
    record5 = load_record(5)
    record6 = load_record(6)
    sock1 = socket.create_connection(("127.0.0.1", port), timeout=3)
    sock2 = socket.create_connection(("127.0.0.1", port), timeout=3)
    sock1.settimeout(3)
    sock2.settimeout(3)
    try:
        # Send both requests before reading either response.
        send_request(sock1, 1, 5)
        send_request(sock2, 2, 6)
        type1, seq1, payload1 = recv_message(sock1)
        type2, seq2, payload2 = recv_message(sock2)
        require(type1 == MSG_RESPONSE and seq1 == 1, "bad response on socket 1")
        require(type2 == MSG_RESPONSE and seq2 == 2, "bad response on socket 2")
        check_wire_student("socket 1", decode_student_payload(payload1), record5)
        check_wire_student("socket 2", decode_student_payload(payload2), record6)
    finally:
        sock1.close()
        sock2.close()
    print("[pass] both concurrent sockets received their records")


def test_all_records(port):
    print("[test] all 100 records over one sequential connection")
    sock = socket.create_connection(("127.0.0.1", port), timeout=3)
    sock.settimeout(3)
    try:
        for index in range(100):
            send_request(sock, index + 1, index)
            msg_type, seq, payload = recv_message(sock)
            require(
                msg_type == MSG_RESPONSE and seq == index + 1,
                "bad response for sequential index %d" % index,
            )
            check_wire_student(
                "record %d" % index,
                decode_student_payload(payload),
                load_record(index),
            )
    finally:
        sock.close()
    print("[pass] all 100 record payloads decoded exactly")


def test_dedup_and_stay_alive(port, test_root):
    print("[test] :close stays alive, duplicate requests are deduplicated")
    client_dir = test_root / "client_dedup"
    client_dir.mkdir()
    requests = [0, 0, 1, 1, 2, 2, 3]
    order = 1
    byte = 7

    unique_records = [load_record(i) for i in sorted(set(requests))]
    unique_records.sort(key=lambda rec: rec["grade"])
    expected = item_lines(unique_records[order], byte)

    proc = start_client(client_dir, port)
    # Feed several integers per line, matching how checkdata prints its lists.
    request_text = "0 0 1 1\n2 2 3\n:close\n"
    proc.stdin.write(request_text)
    proc.stdin.flush()

    time.sleep(0.6)
    require(
        proc.poll() is None,
        "client exited immediately after :close instead of waiting for order/byte",
    )
    print("[pass] client is still alive after :close")

    proc.stdin.write("%d %d\n" % (order, byte))
    proc.stdin.close()
    proc.wait(timeout=60)
    stdout = proc.stdout.read()
    stderr = proc.stderr.read()
    proc.stdout.close()
    proc.stderr.close()

    require(proc.returncode == 0, "dedup client exited with %s" % proc.returncode)
    compare_stdout("dedup client", stdout, expected)
    check_client_debug("dedup client", stderr)
    files = list(client_dir.glob("student_*.txt"))
    require(len(files) == 4, "duplicate requests produced %d files, expected 4"
            % len(files))
    check_client_files(
        "dedup client",
        client_dir,
        CheckCase(list(requests), [], order, byte, expected),
    )
    print("[pass] 7 requests with duplicates produced 4 deduplicated files")


def assert_server_log(log_path, expected_requests):
    print("[test] server debug log covers accept/request/FIN/child exit")
    deadline = time.time() + 8.0
    text = ""
    while time.time() < deadline:
        text = log_path.read_text(errors="replace")
        accepted = text.count("accepted connection")
        requests = text.count("received request")
        fins = text.count("sent FIN")
        children = text.count("exited with status")
        if accepted >= 6 and requests >= expected_requests and fins >= 6 and children >= 6:
            break
        time.sleep(0.1)

    accepted = text.count("accepted connection")
    requests = text.count("received request")
    responses = text.count("sent response")
    fins = text.count("sent FIN")
    children = text.count("exited with status")
    require(accepted >= 6, "server log accepted %d connections, expected >= 6" % accepted)
    require(
        requests >= expected_requests,
        "server log shows %d requests, expected >= %d"
        % (requests, expected_requests),
    )
    require(responses >= expected_requests,
            "server log shows %d responses, expected >= %d"
            % (responses, expected_requests))
    require(fins >= 6, "server log shows %d FIN events, expected >= 6" % fins)
    require(children >= 6, "server log shows %d child exits, expected >= 6"
            % children)
    print("[pass] server log: %d accepts, %d requests, %d responses, %d FINs, "
          "%d child exits" % (accepted, requests, responses, fins, children))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--skip-build", action="store_true")
    parser.add_argument("--keep", action="store_true",
                        help="keep the temporary directory")
    args = parser.parse_args()

    if not args.skip_build:
        build()
    else:
        require(SERVER_BIN.is_file() and CLIENT_BIN.is_file(),
                "binaries are missing; run make first")

    temp_root = Path(tempfile.mkdtemp(prefix="netprog-tcp-test-"))
    server_proc = None
    server_log_fp = None
    try:
        check_dir = temp_root / "checkdata"
        check_dir.mkdir()
        check_bin = compile_checkdata(check_dir)
        case1 = generate_check_case(check_bin, check_dir)
        case2 = generate_check_case(check_bin, check_dir)
        if (case1.requests == case2.requests and case1.order == case2.order
                and case1.byte == case2.byte):
            # checkdata seeds with time(0); force a different second run.
            time.sleep(1.05)
            case2 = generate_check_case(check_bin, check_dir)
        print("[checkdata] case1: order=%d byte=%d unique=%d requests=%d"
              % (case1.order, case1.byte, case1.unique_count,
                 len(case1.requests)))
        print("[checkdata] case2: order=%d byte=%d unique=%d requests=%d"
              % (case2.order, case2.byte, case2.unique_count,
                 len(case2.requests)))

        server_dir = temp_root / "server"
        server_dir.mkdir()
        shutil.copytree(DATA_DIR, server_dir / "data")
        log_path = temp_root / "server.log"
        server_proc, port, server_log_fp = start_server(server_dir, log_path)

        test_two_clients(port, temp_root, case1, case2)
        test_raw_concurrency(port)
        test_all_records(port)
        test_dedup_and_stay_alive(port, temp_root)

        expected_requests = (
            len(case1.requests)
            + len(case2.requests)
            + 2
            + 100
            + 7
        )
        assert_server_log(log_path, expected_requests)
    finally:
        if server_proc is not None:
            server_proc.terminate()
            try:
                server_proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                server_proc.kill()
                server_proc.wait()
        if server_log_fp is not None:
            server_log_fp.close()
        if args.keep:
            print("[info] temporary directory kept: %s" % temp_root)
        else:
            shutil.rmtree(temp_root, ignore_errors=True)

    print("\nALL TESTS PASSED")


if __name__ == "__main__":
    try:
        main()
    except TestFailure as exc:
        print("\nTEST FAILED: %s" % exc, file=sys.stderr)
        sys.exit(1)
