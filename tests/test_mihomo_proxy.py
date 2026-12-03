#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later

"""Exercise the service with a real Mihomo binary in an isolated D-Bus session."""

import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading
import time


PROFILE = b"""proxies:
  - {name: Test Direct, type: direct}
proxy-groups:
  - {name: Test group, type: select, proxies: [DIRECT, Test Direct]}
rules:
  - DOMAIN-SUFFIX,example.org,DIRECT
  - MATCH,Test group
"""
RULE = "rules:\n  - DOMAIN,www.example.org,REJECT\n"


class Subscription(BaseHTTPRequestHandler):
    payload = PROFILE
    title = "Fixture from subscription"

    def log_message(self, *_args):
        pass

    def do_GET(self):
        if self.path == "/profile" and self.headers.get("User-Agent") != "ClashMeta":
            self.send_error(406)
            return
        self.send_response(200)
        self.send_header("Profile-Title", self.title)
        self.send_header("Subscription-Userinfo", "upload=1; download=2; total=1024; expire=0")
        self.send_header("Content-Length", str(len(self.payload)))
        self.end_headers()
        self.wfile.write(self.payload)


def wait(condition, message):
    for _ in range(70):
        try:
            value = condition()
        except subprocess.CalledProcessError:
            value = None
        if value:
            return value
        time.sleep(0.15)
    raise AssertionError(message)


def call(method, signature="", *args):
    command = ["busctl", "--user", "--json=short", "--timeout=25", "call", "org.chengyu.Proxy", "/org/chengyu/Proxy", "org.chengyu.Proxy", method]
    if signature:
        command.extend((signature, *args))
    return json.loads(subprocess.check_output(command, stderr=subprocess.DEVNULL, text=True))["data"][0]


def state():
    return json.loads(call("State"))


def service_registered():
    command = ["busctl", "--user", "--json=short", "call", "org.freedesktop.DBus", "/org/freedesktop/DBus",
               "org.freedesktop.DBus", "NameHasOwner", "s", "org.chengyu.Proxy"]
    return json.loads(subprocess.check_output(command, text=True))["data"][0]


def done():
    result = state()
    return result if not result["busy"] else None


def rules_include(payload):
    return any(rule.get("payload") == payload for rule in state()["rules"])


def proxy_request(port, target):
    result = subprocess.run(["curl", "--noproxy", "", "--proxy", f"http://127.0.0.1:{port}", "--max-time", "5",
                             "--silent", "--output", os.devnull, "--write-out", "%{http_code}", target],
                            capture_output=True, check=True, text=True)
    return result.stdout


def write_proxy(key, value):
    subprocess.run(["kwriteconfig6", "--file", "kioslaverc", "--group", "Proxy Settings", "--key", key, value], check=True)


def proxy_type():
    return read_proxy("ProxyType", "0")


def read_proxy(key, default=""):
    return subprocess.check_output(["kreadconfig6", "--file", "kioslaverc", "--group", "Proxy Settings", "--key", key, "--default", default],
                                   text=True).strip()


def test(service):
    process = subprocess.Popen([service])
    with ThreadingHTTPServer(("127.0.0.1", 0), Subscription) as server:
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            wait(service_registered, "Proxy service did not register on the isolated bus")
            Subscription.payload = b"rules: [\n"
            assert call("Import", "ss", "Invalid fixture", f"http://127.0.0.1:{server.server_port}/profile") == ""
            rejected = wait(done, "Invalid subscription import did not finish")
            assert rejected["error"] and not rejected["profiles"]
            for base in ("XDG_CONFIG_HOME", "XDG_DATA_HOME"):
                assert not list((Path(os.environ[base]) / "chengyu/proxy/profiles").glob("*"))
            Subscription.payload = PROFILE
            print("PASS: a rejected import leaves no subscription or private files behind")
            assert call("Import", "ss", "", f"http://127.0.0.1:{server.server_port}/profile") == ""
            imported = wait(done, "Subscription import did not finish")
            assert not imported["error"], imported["error"]
            assert imported["running"] and not imported["tun"] and not imported["systemProxy"]
            assert imported["profiles"][0]["name"] == "Fixture from subscription"
            names = {node["name"] for node in imported["nodes"]}
            assert names == {"Test Direct"}, names
            assert imported["profiles"][0]["usage"]["total"] == 1024
            assert "url" not in imported["profiles"][0]
            profile_id = imported["current"]
            assert call("Start") == ""
            assert state()["running"]
            port = state()["port"]
            assert proxy_request(port, f"http://127.0.0.1:{server.server_port}/probe") == "200"
            assert call("Select", "ss", "Test group", "Test Direct") == ""
            assert call("SetMode", "s", "global") == ""
            assert state()["mode"] == "global"
            assert call("SetMode", "s", "rule") == ""

            print("PASS: real core startup, HTTP subscription, quotas and policy selection")

            path = Path(imported["rulesPath"])
            replacement = path.with_name("editor-save.tmp")
            replacement.write_text(RULE)
            replacement.replace(path)
            wait(lambda: rules_include("www.example.org"), "Mihomo did not see the atomic rule-file replacement")
            assert state()["rules"][0]["proxy"] == "REJECT"
            assert proxy_request(port, f"http://127.0.0.1:{server.server_port}/probe") == "200"
            path.write_text("rules: [\n")
            wait(lambda: "invalid YAML" in state()["rulesStatus"], "The invalid local rule was not reported")
            assert rules_include("www.example.org")
            assert path.read_text() == "rules: [\n"
            result = call("SaveRules", "sss", profile_id, RULE, "stale contents")
            assert "changed on disk" in result
            assert call("Stop") == ""
            assert call("Start") == ""
            assert "last working rules" in state()["rulesStatus"]
            assert rules_include("www.example.org")
            path.write_text(RULE)
            wait(lambda: state()["rulesStatus"] == "Rules loaded.", "Restored rules were not reported as loaded")
            print("PASS: external saves reload, rejected edits keep the active rules, stale UI saves are rejected")

            Subscription.payload = b"rules: [\n"
            assert call("Refresh", "s", profile_id) == ""
            assert wait(done, "Subscription update did not finish")["error"]
            assert rules_include("www.example.org")
            Subscription.payload = PROFILE
            assert call("Refresh", "s", profile_id) == ""
            assert not wait(done, "Subscription recovery did not finish")["error"]
            assert rules_include("www.example.org")
            print("PASS: rejected subscription update keeps the previous running configuration")

            write_proxy("ProxyType", "1")
            write_proxy("httpProxy", "http://external.invalid 8080")
            assert state()["desktopProxyInUse"] and not state()["systemProxy"]
            assert "already configured" in call("SetSystemProxy", "b", "true")
            write_proxy("ProxyType", "0")
            assert call("SetSystemProxy", "b", "true") == ""
            assert state()["systemProxy"] and proxy_type() == "1"
            write_proxy("NoProxyFor", "new.exception")
            assert call("Stop") == ""
            assert not state()["running"] and proxy_type() == "0" and read_proxy("NoProxyFor") == "new.exception"
            print("PASS: desktop proxy ownership, conflict detection and restoration")

            process.terminate()
            process.wait(timeout=5)
            manifest_path = Path(os.environ["XDG_DATA_HOME"]) / "chengyu/proxy/subscriptions.json"
            manifest = json.loads(manifest_path.read_text())
            manifest["profiles"][profile_id]["updated"] = "2020-01-01T00:00:00Z"
            manifest_path.write_text(json.dumps(manifest))
            Subscription.title = "Renamed subscription"
            Subscription.payload = PROFILE.replace(b"Test Direct", b"Renamed Direct")
            process = subprocess.Popen([service])
            wait(service_registered, "Proxy service did not restart")
            assert call("Start") == ""
            wait(lambda: {node["name"] for node in state()["nodes"]} == {"Renamed Direct"}, "Expired profile did not update its node list")
            assert state()["profiles"][0]["name"] == "Renamed subscription"
            print("PASS: starting an expired subscription refreshes its title and node names automatically")
        finally:
            server.shutdown()
            process.terminate()
            process.wait(timeout=5)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("service", type=Path)
    parser.add_argument("--mihomo", type=Path)
    parser.add_argument("--inside", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args()
    if args.inside:
        test(args.service)
        return
    mihomo = args.mihomo or shutil.which("mihomo")
    if not mihomo:
        parser.error("Mihomo executable not found. Use --mihomo to select one.")
    with tempfile.TemporaryDirectory(prefix="chengyu-proxy-test-") as tmp:
        root = Path(tmp)
        for folder in ("bin", "config", "data", "runtime"):
            (root / folder).mkdir(mode=0o700)
        (root / "bin/mihomo").symlink_to(Path(mihomo).resolve(strict=True))
        env = os.environ | {
            "PATH": f"{root / 'bin'}:{os.environ['PATH']}",
            "XDG_CONFIG_HOME": str(root / "config"),
            "XDG_CONFIG_DIRS": str(root / "config"),
            "XDG_DATA_HOME": str(root / "data"),
            "XDG_DATA_DIRS": str(root / "data"),
            "XDG_RUNTIME_DIR": str(root / "runtime"),
        }
        subprocess.run(["dbus-run-session", "--", sys.executable, str(Path(__file__).resolve()), str(args.service.resolve()), "--inside"], env=env, check=True)


if __name__ == "__main__":
    main()
