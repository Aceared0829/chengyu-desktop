#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later

"""Exercise the service with a real Mihomo binary in an isolated D-Bus session."""

import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time


PROFILE = """dns:
  enable: false
  nameserver: [9.9.9.9]
  use-hosts: true
proxies:
  - {name: Test Direct, type: direct}
  - {name: "剩余流量：512 GiB", type: socks5, server: 127.0.0.1, port: 1}
  - {name: "套餐到期：2027-01-01", type: socks5, server: 127.0.0.1, port: 1}
  - {name: "距离下次重置剩余：12 天", type: socks5, server: 127.0.0.1, port: 1}
  - {name: "官网：https://example.org", type: socks5, server: 127.0.0.1, port: 1}
  - {name: "Dead node", type: socks5, server: 127.0.0.1, port: 1}
proxy-groups:
  - {name: Test group, type: select, proxies: [DIRECT, "剩余流量：512 GiB", "套餐到期：2027-01-01", "距离下次重置剩余：12 天", "官网：https://example.org", Test Direct]}
rules:
  - DOMAIN-SUFFIX,example.org,DIRECT
  - MATCH,Test group
""".encode()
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


def wait(condition, message, attempts=70):
    for _ in range(attempts):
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


def proxy_request(port, target, host="127.0.0.1"):
    result = subprocess.run(["curl", "--noproxy", "", "--proxy", f"http://{host}:{port}", "--max-time", "5",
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


def network_settings(**updates):
    settings = dict(state()["network"])
    settings.update(updates)
    return settings


def set_network_settings(settings):
    return call("SetNetworkOptions", "s", json.dumps(settings, separators=(",", ":")))


def free_port():
    with socket.socket() as unused:
        unused.bind(("127.0.0.1", 0))
        return unused.getsockname()[1]


def test(service):
    managed_config = Path(os.environ["XDG_CONFIG_HOME"]) / "chengyuproxyrc"
    managed_config.write_text("[Proxy]\nManaged=true\n")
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
            assert names == {"Test Direct", "Dead node"}, names
            assert all("groups" in node for node in imported["nodes"])
            assert "Test group" in next(node for node in imported["nodes"] if node["name"] == "Test Direct")["groups"]
            group = next(group for group in imported["groups"] if group["name"] == "Test group")
            assert group["all"] == ["DIRECT", "Test Direct"], group
            assert imported["profiles"][0]["usage"]["total"] == 1024
            assert imported["profiles"][0]["nodeCount"] == 2
            assert imported["profiles"][0]["ruleCount"] > 0
            assert "url" not in imported["profiles"][0]
            profile_id = imported["current"]
            assert call("Start") == ""
            assert state()["running"]
            port = state()["port"]
            assert proxy_request(port, f"http://127.0.0.1:{server.server_port}/probe") == "200"
            assert call("TestNodes", "s", f"http://127.0.0.1:{server.server_port}/probe") == ""
            tested = wait(done, "Node latency test did not finish")
            tested_nodes = {node["name"]: node for node in tested["nodes"]}
            assert tested_nodes["Test Direct"]["alive"] and tested_nodes["Test Direct"]["latency"] > 0
            assert not tested_nodes["Dead node"]["alive"]
            assert tested["nodeTestTotal"] == 2 and tested["nodeTestCompleted"] == 2
            assert tested["nodes"][0]["name"] == "Test Direct"
            print("PASS: all nodes are tested in parallel with latency, timeout and availability reported")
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
            write_proxy("httpProxy", f"http://127.0.0.1 {server.server_port}")
            local_state = state()
            assert local_state["desktopProxyLocal"] and "already configured" in call("SetSystemProxy", "b", "true"), local_state
            with socket.socket() as unused:
                unused.bind(("127.0.0.1", 0))
                stopped_port = unused.getsockname()[1]
            stopped_endpoint = f"http://127.0.0.1 {stopped_port}"
            write_proxy("httpProxy", stopped_endpoint)
            system_proxy_error = call("SetSystemProxy", "b", "true")
            assert system_proxy_error == "", system_proxy_error
            assert state()["systemProxy"] and proxy_type() == "1"
            assert state()["port"] == 7897
            assert read_proxy("httpProxy") == "http://127.0.0.1 7897"

            default_network = dict(state()["network"])
            invalid_settings = (
                ({"bindAddress": "not-an-address"}, "bind-address"),
                ({"tunStack": "mips"}, "tun-stack"),
                ({"nodeTestUrl": "ftp://example.test/file"}, "node-test-url"),
                ({"nodeTestTimeout": 100}, "node-test-timeout"),
                ({"httpPort": state()["network"]["proxyPort"]}, "listener ports must be unique"),
                ({"systemProxyBypass": "localhost\nattacker.test"}, "system-proxy-bypass"),
            )
            for updates, expected_error in invalid_settings:
                rejected_settings = network_settings(**updates)
                rejected_error = set_network_settings(rejected_settings)
                assert expected_error in rejected_error, (updates, rejected_error)
                assert state()["running"] and state()["systemProxy"] and state()["port"] == 7897

            migrated_port = free_port()
            migrated_network = network_settings(
                proxyPort=migrated_port,
                bindAddress="127.0.0.1",
                allowLan=False,
                ipv6=False,
                tunStack="gvisor",
                nodeTestUrl=f"http://127.0.0.1:{server.server_port}/probe",
                systemProxyBypass="localhost,127.0.0.1,::1,fixture.test",
            )
            assert set_network_settings(migrated_network) == ""
            migrated = wait(done, "Network settings migration did not finish")
            assert migrated["running"] and migrated["systemProxy"]
            assert migrated["port"] == migrated_port and migrated["proxyPort"] == migrated_port
            assert read_proxy("httpProxy") == f"http://127.0.0.1 {migrated_port}"
            assert read_proxy("NoProxyFor") == migrated_network["systemProxyBypass"]
            assert proxy_request(migrated_port, f"http://127.0.0.1:{server.server_port}/probe") == "200"

            http_port = free_port()
            socks_port = free_port()
            while socks_port == http_port:
                socks_port = free_port()
            expanded_network = network_settings(httpPort=http_port, socksPort=socks_port)
            assert set_network_settings(expanded_network) == ""
            expanded = wait(done, "Separate HTTP and SOCKS listeners did not start")
            assert expanded["network"]["httpPort"] == http_port
            assert expanded["network"]["socksPort"] == socks_port
            for listener in (http_port, socks_port):
                with socket.create_connection(("127.0.0.1", listener), timeout=2):
                    pass

            target = f"http://127.0.0.1:{server.server_port}/probe"
            assert set_network_settings(network_settings(allowLan=True, bindAddress="127.0.0.2")) == ""
            assert state()["proxyHost"] == "127.0.0.2" and state()["systemProxy"]
            assert read_proxy("httpProxy") == f"http://127.0.0.2 {migrated_port}"
            assert proxy_request(migrated_port, target, "127.0.0.2") == "200"
            assert set_network_settings(network_settings(bindAddress="::1")) == ""
            assert state()["proxyHost"] == "::1" and state()["systemProxy"]
            assert read_proxy("httpProxy") == f"http://[::1] {migrated_port}"
            assert proxy_request(migrated_port, target, "[::1]") == "200"
            assert set_network_settings(network_settings(allowLan=False)) == ""
            assert read_proxy("httpProxy") == f"http://127.0.0.1 {migrated_port}"

            with socket.socket() as occupied:
                occupied.bind(("127.0.0.1", 0))
                occupied.listen()
                conflict = network_settings(proxyPort=occupied.getsockname()[1])
                assert "cannot be bound" in set_network_settings(conflict)
                after_conflict = state()
                assert after_conflict["port"] == migrated_port and after_conflict["systemProxy"]
                assert read_proxy("httpProxy") == f"http://127.0.0.1 {migrated_port}"

            edited_port = free_port()
            settings_path = Path(state()["settingsPath"])
            settings_path.write_text(
                "\n".join(
                    (
                        f"mixed-port: {edited_port}",
                        'bind-address: "127.0.0.1"',
                        "allow-lan: false",
                        "ipv6: false",
                        'tun-stack: "gvisor"',
                        f'node-test-url: "http://127.0.0.1:{server.server_port}/probe"',
                        'system-proxy-bypass: "localhost,127.0.0.1,::1,text-edit.test"',
                        "",
                    )
                )
            )
            text_edited = wait(
                lambda: (value := state())["port"] == edited_port and value["systemProxy"] and value,
                "External proxy-settings.yaml edit did not hot reload",
            )
            assert text_edited["network"]["systemProxyBypass"] == "localhost,127.0.0.1,::1,text-edit.test"
            assert read_proxy("httpProxy") == f"http://127.0.0.1 {edited_port}"
            assert proxy_request(edited_port, f"http://127.0.0.1:{server.server_port}/probe") == "200"
            dedicated_http = free_port()
            newest_bypass = "localhost,127.0.0.1,::1,latest-edit.test"
            settings_path.write_text(settings_path.read_text().replace("localhost,127.0.0.1,::1,text-edit.test", newest_bypass))
            assert call("SetPorts", "iii", str(edited_port), str(dedicated_http), "0") == ""
            assert state()["network"]["httpPort"] == dedicated_http
            assert state()["network"]["systemProxyBypass"] == newest_bypass
            assert read_proxy("NoProxyFor") == newest_bypass
            assert call("SetPorts", "iii", str(edited_port), str(dedicated_http), str(dedicated_http))
            assert state()["network"]["socksPort"] == 0
            assert call("SetPorts", "iii", str(dedicated_http), str(edited_port), "0") == ""
            assert state()["port"] == dedicated_http
            assert read_proxy("httpProxy") == f"http://127.0.0.1 {dedicated_http}"
            assert proxy_request(dedicated_http, target) == "200"
            assert call("SetPorts", "iii", str(edited_port), "0", "0") == ""

            settings_path.write_text("mixed-port: [\n")
            invalid_edit = wait(lambda: "invalid YAML" in state()["error"] and state(), "Invalid external settings were not reported")
            assert invalid_edit["running"] and invalid_edit["systemProxy"] and invalid_edit["port"] == edited_port
            assert "invalid YAML" in call("SetPorts", "iii", str(edited_port), "0", "0")
            assert settings_path.read_text() == "mixed-port: [\n"
            settings_path.write_text(
                "\n".join(
                    (
                        f"mixed-port: {edited_port}",
                        'bind-address: "127.0.0.1"',
                        "allow-lan: false",
                        "ipv6: false",
                        'tun-stack: "gvisor"',
                        f'node-test-url: "http://127.0.0.1:{server.server_port}/probe"',
                        'system-proxy-bypass: "localhost,127.0.0.1,::1,text-edit.test"',
                        "",
                    )
                )
            )
            wait(lambda: not state()["error"], "A corrected external settings file did not clear its previous error")

            overrides_path = Path(state()["overridesPath"])
            advanced_overrides = (
                "unified-delay: true\n"
                "tcp-concurrent: true\n"
                "dns:\n"
                "  use-hosts: false\n"
                "sniffer:\n"
                "  enable: true\n"
                "  parse-pure-ip: true\n"
            )
            overrides_path.write_text(advanced_overrides)
            candidate_path = Path(os.environ["XDG_DATA_HOME"]) / "chengyu/proxy/profiles" / profile_id / "candidate.yaml"
            wait(
                lambda: not state()["error"]
                and "unified-delay: true" in candidate_path.read_text()
                and "tcp-concurrent: true" in candidate_path.read_text()
                and "nameserver: [9.9.9.9]" in candidate_path.read_text()
                and "use-hosts: false" in candidate_path.read_text()
                and "parse-pure-ip: true" in candidate_path.read_text(),
                "A valid advanced override was not hot loaded",
            )
            assert state()["running"] and state()["systemProxy"]
            assert proxy_request(edited_port, f"http://127.0.0.1:{server.server_port}/probe") == "200"
            overrides_path.write_text("mode: global\n")
            protected_override = wait(
                lambda: "managed by Chengyu" in state()["error"] and state(),
                "A managed advanced-override key was not rejected",
            )
            assert protected_override["running"] and protected_override["systemProxy"]
            assert "unified-delay: true" in candidate_path.read_text()
            overrides_path.write_text("sniffer: [\n")
            wait(lambda: "invalid YAML" in state()["error"], "Invalid advanced overrides were not reported")
            assert state()["running"] and state()["systemProxy"]
            overrides_path.write_text(advanced_overrides)
            wait(lambda: not state()["error"], "Corrected advanced overrides did not clear the error")
            print("PASS: external advanced YAML overrides hot reload and rejected edits preserve the running network")

            assert set_network_settings(default_network) == ""
            restored_network = wait(done, "Restoring network settings did not finish")
            assert restored_network["port"] == 7897 and restored_network["systemProxy"]
            assert read_proxy("httpProxy") == "http://127.0.0.1 7897"
            assert read_proxy("NoProxyFor") == default_network["systemProxyBypass"]
            print("PASS: runtime ports, LAN/bind, IPv6, TUN stack, test URL and bypass persist, hot reload and recover from invalid edits")

            write_proxy("NoProxyFor", "new.exception")
            assert call("Stop") == ""
            assert not state()["running"] and proxy_type() == "0" and read_proxy("NoProxyFor") == "new.exception"
            assert read_proxy("httpProxy") == stopped_endpoint
            write_proxy("ProxyType", "1")
            assert call("SetSystemProxy", "b", "true") == ""
            process.terminate()
            process.wait(timeout=5)
            process = subprocess.Popen([service])
            recovered = wait(done, "Proxy service did not recover its desktop proxy lease")
            assert not recovered["systemProxy"] and not recovered["running"]
            assert proxy_type() == "0" and read_proxy("httpProxy") == stopped_endpoint
            assert call("Start") == ""
            assert state()["systemProxy"]
            assert call("SetSystemProxy", "b", "false") == ""
            write_proxy("ProxyType", "1")
            assert call("SetSystemProxy", "b", "true") == ""
            with socket.socket() as restarted:
                restarted.bind(("127.0.0.1", stopped_port))
                restarted.listen()
                assert call("Stop") == ""
                assert proxy_type() == "1" and read_proxy("httpProxy") == stopped_endpoint
            write_proxy("ProxyType", "0")
            print("PASS: stable-port takeover, live proxy protection and safe restoration")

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
            wait(lambda: {"Renamed Direct", "Dead node"}.issubset({node["name"] for node in state()["nodes"]}),
                 "Expired profile did not update its node list", attempts=350)
            assert state()["profiles"][0]["name"] == "Renamed subscription"
            print("PASS: starting an expired subscription refreshes its title and node names automatically")

            assert not state()["startOnLogin"]
            assert call("SetSystemProxy", "b", "false") == ""
            assert call("SetStartOnLogin", "b", "true") == ""
            assert state()["startOnLogin"] and not state()["systemProxyEnabled"]
            process.terminate()
            process.wait(timeout=5)
            process = subprocess.Popen([service])
            wait(service_registered, "Proxy service did not restart with login startup enabled")
            core_only = wait(lambda: (value := state())["running"] and value, "Login startup did not start Mihomo")
            assert not core_only["systemProxy"] and not core_only["tun"] and proxy_type() == "0"
            assert call("SetSystemProxy", "b", "true") == ""
            overrides_path.write_text("external-controller: 0.0.0.0:9090\n")
            process.terminate()
            process.wait(timeout=5)
            process = subprocess.Popen([service])
            wait(service_registered, "Proxy service did not restart with login startup enabled")
            started = wait(lambda: (value := state())["running"] and value["systemProxy"] and value, "Login startup did not enable the system proxy")
            assert started["port"] == 7897 and proxy_type() == "1"
            assert "managed by Chengyu" in started["error"]
            assert proxy_request(started["port"], f"http://127.0.0.1:{server.server_port}/probe") == "200"
            overrides_path.write_text(advanced_overrides)
            wait(lambda: not state()["error"], "A corrected startup override did not clear its error")
            managed_config.write_text("[Proxy]\nManaged=false\n")
            process.terminate()
            process.wait(timeout=5)
            process = subprocess.Popen([service])
            wait(service_registered, "Proxy service did not restart with manual desktop mode")
            manual_mode = wait(done, "Manual desktop mode did not settle")
            assert manual_mode["startOnLogin"] and not manual_mode["running"] and not manual_mode["systemProxy"]
            managed_config.write_text("[Proxy]\nManaged=true\n")

            assert call("Start") == ""
            assert call("SetStartOnLogin", "b", "false") == ""
            assert state()["running"] and state()["systemProxy"] and state()["systemProxyEnabled"]
            assert call("Stop") == ""
            process.terminate()
            process.wait(timeout=5)
            process = subprocess.Popen([service])
            wait(service_registered, "Proxy service did not restart with login startup disabled")
            disabled = wait(done, "Disabled login startup did not settle")
            assert not disabled["running"] and not disabled["systemProxy"] and not disabled["startOnLogin"]
            assert disabled["systemProxyEnabled"]
            assert proxy_type() == "0"
            print("PASS: login-time system proxy preference persists and starts or stays off across service restarts")

            assert call("SetStartOnLogin", "b", "true") == ""
            process.terminate()
            process.wait(timeout=5)
            mihomo = Path(shutil.which("mihomo"))
            hidden_mihomo = mihomo.with_name("mihomo.disabled")
            mihomo.rename(hidden_mihomo)
            original_path = os.environ["PATH"]
            os.environ["PATH"] = f"{mihomo.parent}:/usr/bin:/bin"
            try:
                process = subprocess.Popen([service])
                wait(service_registered, "Proxy service did not restart after Mihomo was removed")
                if Path("/usr/lib/chengyu-mihomo").is_file():
                    started_with_bundled_core = wait(
                        lambda: (value := state())["program"] and value["running"] and value, "Bundled Mihomo did not start"
                    )
                    assert started_with_bundled_core["systemProxy"] and proxy_type() == "1"
                else:
                    failed = wait(done, "Missing Mihomo startup did not settle")
                    assert not failed["program"] and not failed["running"] and not failed["systemProxy"]
                    assert proxy_type() == "0"
                    assert not (Path(os.environ["XDG_DATA_HOME"]) / "chengyu/proxy/desktop-proxy-lease.json").exists()
                assert call("SetStartOnLogin", "b", "false") == ""
            finally:
                os.environ["PATH"] = original_path
                hidden_mihomo.rename(mihomo)
            process.terminate()
            process.wait(timeout=5)
            process = subprocess.Popen([service])
            wait(service_registered, "Proxy service did not restart after Mihomo was restored")
            wait(done, "Restored proxy service did not settle")
            print("PASS: login startup stays safe when no Mihomo executable is available on PATH")

            second = Path(os.environ["XDG_CONFIG_HOME"]) / "second-profile.yaml"
            second.write_text(PROFILE.decode())
            assert call("ImportFile", "s", str(second)) == ""
            two_profiles = wait(done, "Local subscription import did not finish")
            assert len(two_profiles["profiles"]) == 2
            inactive_id = next(profile["id"] for profile in two_profiles["profiles"] if profile["id"] != two_profiles["current"])
            assert call("Delete", "s", inactive_id) == ""
            remaining = wait(lambda: (value := state())["profiles"].__len__() == 1 and value, "Inactive subscription deletion did not finish")
            assert remaining["current"] == profile_id
            private_data = Path(os.environ["XDG_DATA_HOME"]) / "chengyu/proxy/profiles" / inactive_id
            private_config = Path(os.environ["XDG_CONFIG_HOME"]) / "chengyu/proxy/profiles" / inactive_id
            assert not private_data.exists() and not private_config.exists()
            print("PASS: an inactive subscription and all of its private files can be deleted")

            assert call("Start") == ""
            assert call("SetSystemProxy", "b", "true") == ""
            assert state()["systemProxy"]
            active_id = state()["current"]
            assert call("Delete", "s", active_id) == ""
            empty = wait(lambda: (value := state())["profiles"].__len__() == 0 and value, "Active subscription deletion did not finish")
            assert not empty["running"] and not empty["systemProxy"] and not empty["tun"] and not empty["current"]
            assert proxy_type() == "0"
            with socket.socket() as released:
                released.bind(("127.0.0.1", 7897))
            assert not (Path(os.environ["XDG_DATA_HOME"]) / "chengyu/proxy/profiles" / active_id).exists()
            assert not (Path(os.environ["XDG_CONFIG_HOME"]) / "chengyu/proxy/profiles" / active_id).exists()
            print("PASS: deleting the active final subscription safely releases the system proxy and port")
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
