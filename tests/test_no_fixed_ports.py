#!/usr/bin/env python3
"""No test of the mock suite uses a fixed TCP or UDP port.

Two tests that run at the same time (two checkouts, or the four suite groups on one machine) and
use the same fixed port collide: one of them fails to bind, or talks to the daemon of the other.
Every test gets its ports from the kernel instead: HubHarness starts hub_daemon with --port 0 and
reads the ports from --port-file (hub.port, hub.legacy_port, hub.mdns_port, hub.ssdp_port), and
the fake servers bind port 0 and expose the port they got.

This check finds a port number of 1024 or more written into a test: a PORT constant, a port
variable or argument, a --port option, a (host, port) address, a loopback URL, htons() of a
number, a port macro, python3 -m http.server N and a shell default ${PORT:-N}. It cannot know a
port in a variable whose name does not say "port" (LEGACY = 18088): a review must find those. A port below 1024 is
allowed: a test does not run as root, so nothing of another test can listen there (port 1 and 9
stand for "nothing listens"). The ports of the product (PRODUCT_PORTS) are allowed except as a
PORT constant or a port= argument: tests write them in URLs that fake programs answer, in mDNS
records, and as options that the test build refuses.
"""

import os
import re
import sys

TESTS = os.path.dirname(os.path.abspath(__file__))

# file name -> reason. Keep this list short: a new entry needs a reason that is true.
ALLOWED = {
    "test_no_fixed_ports.py": "this file: the patterns and their self-test",
    "test_openapi.py": "DEFAULT_PORT is the port of a real Hub, used without --harness",
    # tests of the PC tools, run by tests/run_host_tools.sh and the *host-tools* groups: they
    # try each port of their range and take the first one that is free
    "test_ssh_host_keys.py": "sshd port range of a host-tools test, it skips busy ports",
    "test_deploy_hub_ssh_guard.py": "sshd port range of a host-tools test, it skips busy ports",
}

PRODUCT_PORTS = {1900, 5353, 8088, 8089, 8092}  # SSDP, mDNS, legacy shim, HTTP API, hub_rf API

N = r"(?:[1-9][0-9]{3,4})"  # 1000-99999; the value check below drops 1000-1023
HOST = r"[\"'](?:[0-9.]*|localhost|::1?)[\"']"
# (kind, pattern, product ports allowed)
PLUS = r"(?:\s*\+\s*\w+)?"  # 9000 + i
PATTERNS = [
    ("a PORT constant", re.compile(r"\b[A-Z_]*PORTS?[A-Z_0-9]*\s*=\s*(?:range\(\s*)?(" + N + r")\b"), False),
    ("a port= argument", re.compile(r"(?<![.\w])port\s*=\s*(" + N + r")\b"), False),
    ("a port variable", re.compile(r"\b(?:[a-z_.]*[_.])?port(?:_[a-z_]*)?\s*(?::\s*\w+\s*)?=\s*(" + N + r")\b"), True),
    ("a HubHarness port", re.compile(r"HubHarness\(\s*(" + N + r")\b"), False),
    ("an http.server port", re.compile(r"http\.server\s+(" + N + r")\b"), False),
    ("a shell default port", re.compile(r"\$\{\w*PORT\w*:-(" + N + r")\}", re.I), False),
    ("a --port option", re.compile(r"--[a-z-]*port[\"']?\s*[, =]\s*[\"']?(" + N + r")\b"), True),
    ("a (host, port) address", re.compile(r"\(\s*" + HOST + r"\s*,\s*(" + N + r")" + PLUS + r"\s*\)"), True),
    ("a host:port URL", re.compile(r"(?:127\.0\.0\.[0-9]+|0\.0\.0\.0):(" + N + r")\b"), True),
    ("htons() of a number", re.compile(r"htons\(\s*(?:\([a-z0-9_ ]+\)\s*)?\(?(" + N + r")" + PLUS + r"\)?\s*\)"), True),
    ("a port macro", re.compile(r"(?:#define\s+|-D)[A-Z_]*PORT[A-Z_]*[ =](" + N + r")\b"), True),
]


def findings(text):
    """(line number, kind, line) for each fixed port of 1024 or more in text"""
    out = []
    for kind, pattern, product_ok in PATTERNS:
        for m in pattern.finditer(text):
            port = int(m.group(1))
            if port < 1024 or (product_ok and port in PRODUCT_PORTS):
                continue
            line_no = text.count("\n", 0, m.start()) + 1
            out.append((line_no, kind, text.splitlines()[line_no - 1].strip()))
    return sorted(set(out))


def self_test():
    """Each pattern finds its example, and the forms the tests use now pass"""
    bad = ["PORT = 8975", "PORT = 8089", "HubHarness(port=8089)", "SSHD_PORTS = range(9660, 9680)", "with HubHarness(port=9100) as hub:",
           'args=["--legacy-port", "9101"]', "--port 9262", 'srv = TCPServer(("127.0.0.1", 9994), h)',
           'base = "http://127.0.0.1:9993/manifest.json"', "a.sin_port = htons(9241);",
           "sa.sin_port = htons((uint16_t)9261);", "#define DAEMON_PORT 9241", "-DRF_API_PORT=9181",
           "python3 -m http.server 9988 --directory /tmp/x", 'TEST_PORT="${TEST_PORT:-8999}"', "mdns_port = 5354",
           "self.port = 9100", "port: int = 9100", "HubHarness(9100)", '("127.0.0.1", 9000 + i)',
           "htons((uint16_t)(9261 + i))", "static const int PORT = 9100;", "http://0.0.0.0:9123/"]
    good = ["PORT = None", "with HubHarness() as hub:", 'args=["--legacy-port", "0"]', "--port 0",
            'TCPServer(("127.0.0.1", 0), h)', 'conn = ("127.0.0.1", 1)', "htons(0)", "htons((uint16_t)port)",
            '"http://127.0.0.1:%d/" % port', "PORT_STUBS = (", "report_ms = 5000", "support = 2048", "port=hub.port", "#define DAEMON_PORT s_daemon_port",
            '("sdb", 2048)', '"Origin": "http://localhost:5173"', '*127.0.0.1:8089/api/activity*)',
            'args=["--mdns-port", "5353"]', "info.port = 8089;"]
    missed = [s for s in bad if not findings(s)]
    wrong = [s for s in good if findings(s)]
    return missed, wrong


def main():
    missed, wrong = self_test()
    for s in missed:
        print("  FAIL the check does not find a fixed port in: %s" % s)
    for s in wrong:
        print("  FAIL the check finds a fixed port in: %s" % s)
    bad = 0
    names = [os.path.join(d, n) if d else n for d in ("", "suite.d", "mock_hardware")
             for n in sorted(os.listdir(os.path.join(TESTS, d)))]
    for name in names:
        if not name.endswith((".py", ".c", ".h", ".sh", ".js", ".mjs")) or os.path.basename(name) in ALLOWED:
            continue
        with open(os.path.join(TESTS, name), encoding="utf-8", errors="replace") as f:
            text = f.read()
        for line_no, kind, line in findings(text):
            print("  FAIL tests/%s:%d: %s: %s" % (name, line_no, kind, line))
            bad += 1
    if missed or wrong or bad:
        print("[!] Fixed ports in tests: use port 0 and read the port the kernel chose (see the docstring of %s)"
              % os.path.basename(__file__))
        return 1
    print("[+] No test uses a fixed port")
    return 0


if __name__ == "__main__":
    sys.exit(main())
