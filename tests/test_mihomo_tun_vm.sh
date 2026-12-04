#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Requires a disposable systemd VM with the staged Chengyu units and a Mihomo binary.

set -euo pipefail

if [[ ${CHENGYU_DISPOSABLE_VM:-} != 1 || $EUID != 0 ]] || ! systemd-detect-virt --vm --quiet; then
    printf '%s\n' 'This integration test needs root in a disposable VM (CHENGYU_DISPOSABLE_VM=1).' >&2
    exit 2
fi

test_user=proxyqa
test_uid=$(id -u "$test_user")
test_dir=$(mktemp -d /tmp/chengyu-tun-test.XXXXXX)
chmod 755 "$test_dir"
peer=cyt-qa-peer
policy=/etc/polkit-1/rules.d/09-chengyu-tun-fixture.rules

call() {
    runuser -u "$test_user" -- env XDG_RUNTIME_DIR="/run/user/$test_uid" DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$test_uid/bus" \
        busctl --user --json=short --timeout=30 call org.chengyu.Proxy /org/chengyu/Proxy org.chengyu.Proxy "$@" | jq -r '.data[0]'
}

expect_ok() {
    local result
    local status
    set +e
    result=$(call "$@" 2>&1)
    status=$?
    set -e
    if ((status != 0)); then
        printf 'D-Bus call failed with status %d: %s\n%s\n' "$status" "$*" "$result" >&2
        return "$status"
    fi
    if [[ -n $result ]]; then
        printf 'D-Bus call returned an error: %s: %s\n' "$*" "$result" >&2
        return 1
    fi
}

stop_fixture() {
    call Stop >/dev/null 2>&1 || true
    rm -f -- "$policy"
    if [[ -n ${server:-} ]]; then
        kill "$server" 2>/dev/null || true
    fi
    ip netns delete "$peer" 2>/dev/null || true
    ip link delete cyt-qa-main 2>/dev/null || true
    ip tuntap del dev cyt-qa-other mode tun 2>/dev/null || true
    rm -rf -- "$test_dir"
}

wait_for() {
    for _ in {1..120}; do
        if "$@"; then return 0; fi
        sleep .25
    done
    printf 'Condition did not become true: %s\n' "$*" >&2
    return 1
}

session_tun() {
    [[ $(call State | jq -r .tun) == "$1" ]]
}

session_system_proxy() {
    [[ $(call State | jq -r .systemProxy) == "$1" ]]
}

session_available() {
    local state
    state=$(call State 2>/dev/null) || return 1
    [[ $(jq -r '.busy == false' <<<"$state") == true ]]
}

assert_state() {
    local field=$1
    local expected=$2
    local state
    state=$(call State)
    if [[ $(jq -r --arg field "$field" '.[$field]' <<<"$state") != "$expected" ]]; then
        printf 'Unexpected D-Bus state, expected %s=%s:\n%s\n' "$field" "$expected" "$state" >&2
        return 1
    fi
}

clean_routes() {
    [[ ! -e /sys/class/net/chengyu-tun0 ]] && ! nft list table ip chengyu_proxy_tun >/dev/null 2>&1 \
        && ! nft list table ip6 chengyu_proxy_tun >/dev/null 2>&1 \
        && ! ip -4 rule show | grep -q '11518:' && ! ip -6 rule show | grep -q '11518:'
}

probe() {
    runuser -u "$test_user" -- curl --noproxy '*' --connect-timeout 2 --max-time 4 --silent \
        --output /dev/null --write-out '%{http_code}' "$1" || true
}

rule_active() {
    call State | jq -e --arg target "$1" '.rules[0].proxy == $target' >/dev/null
}

if [[ -e $policy ]] || ip netns list | grep -Fq "$peer" || ! clean_routes; then
    printf '%s\n' 'A previous fixture or tunnel is already active in the VM.' >&2
    exit 2
fi
trap stop_fixture EXIT

cat >"$test_dir/fixture.yaml" <<'YAML'
proxies:
  - {name: Fixture Direct, type: direct}
rules:
  - MATCH,DIRECT
YAML
test -z "$(call ImportFile s "$test_dir/fixture.yaml")"
rules_file=$(call State | jq -r .rulesPath)
test -n "$rules_file"
ipv6_settings=$(call State | jq -c '.network | .ipv6 = true')
expect_ok SetNetworkOptions s "$ipv6_settings"

expect_denied=$(call SetTun b true)
[[ $expect_denied == *"denied or cancelled"* ]]
clean_routes
if runuser -u "$test_user" -- busctl --system call org.chengyu.ProxyTun /org/chengyu/ProxyTun org.chengyu.ProxyTun Open >/dev/null 2>&1; then
    printf '%s\n' 'An unrelated process was able to open a TUN lease.' >&2
    exit 1
fi
printf '%s\n' 'PASS: policy denial and caller validation left routing untouched'

ip tuntap add dev cyt-qa-other mode tun
ip link set cyt-qa-other up
ip route add default dev cyt-qa-other table 14519
conflict=$(call SetTun b true)
[[ $conflict == *'cyt-qa-other'* ]]
ip route show table 14519 | grep -q 'default dev cyt-qa-other'
clean_routes
ip tuntap del dev cyt-qa-other mode tun
printf '%s\n' 'PASS: a conflicting default tunnel is preserved and activation is rejected'

cat >"$policy" <<'RULE'
polkit.addRule(function(action, subject) {
    if (action.id === "org.chengyu.proxy.tun.enable" && subject.user === "proxyqa") {
        return polkit.Result.YES;
    }
});
RULE
sleep .2

ip netns add "$peer"
ip link add cyt-qa-main type veth peer name cyt-qa-ns netns "$peer"
ip address add 198.51.100.1/30 dev cyt-qa-main
ip -6 address add 2001:db8:51::1/64 dev cyt-qa-main nodad
ip link set cyt-qa-main up
ip -n "$peer" address add 198.51.100.2/30 dev cyt-qa-ns
ip -n "$peer" -6 address add 2001:db8:51::2/64 dev cyt-qa-ns nodad
ip -n "$peer" link set lo up
ip -n "$peer" link set cyt-qa-ns up
# The fixture namespace has no resolver. HTTPServer.server_bind performs a
# hostname lookup, so bind directly via TCPServer to keep startup deterministic.
ip netns exec "$peer" python3 - "$test_dir" >"$test_dir/server.log" 2>&1 <<'PY' &
from functools import partial
from http.server import SimpleHTTPRequestHandler
import socket
from socketserver import TCPServer
import sys


class DualStackServer(TCPServer):
    address_family = socket.AF_INET6

    def server_bind(self):
        self.socket.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_V6ONLY, 0)
        super().server_bind()


handler = partial(SimpleHTTPRequestHandler, directory=sys.argv[1])
with DualStackServer(("::", 18238), handler) as server:
    server.serve_forever()
PY
server=$!
ipv4_url=http://198.51.100.2:18238/fixture.yaml
ipv6_url='http://[2001:db8:51::2]:18238/fixture.yaml'
ready_http() { [[ $(probe "$ipv4_url") == 200 && $(probe "$ipv6_url") == 200 ]]; }
wait_for ready_http

write_rules() {
    runuser -u "$test_user" -- bash -c 'printf "rules:\n  - IP-CIDR,198.51.100.2/32,%s\n  - IP-CIDR6,2001:db8:51::2/128,%s\n" "$2" "$2" > "$1.new"; mv "$1.new" "$1"' -- "$rules_file" "$1"
    wait_for rule_active "$1"
}

stopped_port=$(python3 -c 'import socket; sock = socket.socket(); sock.bind(("127.0.0.1", 0)); print(sock.getsockname()[1])')
runuser -u "$test_user" -- kwriteconfig6 --file kioslaverc --group 'Proxy Settings' --key httpProxy "http://127.0.0.1 $stopped_port"
runuser -u "$test_user" -- kwriteconfig6 --file kioslaverc --group 'Proxy Settings' --key ProxyType 1
expect_ok SetTun b true
[[ $(runuser -u "$test_user" -- kreadconfig6 --file kioslaverc --group 'Proxy Settings' --key ProxyType) == 0 ]]
[[ $(runuser -u "$test_user" -- kreadconfig6 --file kioslaverc --group 'Proxy Settings' --key httpProxy) == "http://127.0.0.1 $stopped_port" ]]
printf '%s\n' 'PASS: enabling TUN clears an abandoned desktop proxy without discarding its address'
session_tun true
[[ -e /sys/class/net/chengyu-tun0 ]]
core_pid=$(pgrep -u "$test_user" -x 'chengyu-mihomo|mihomo')
grep -Eq '^CapEff:[[:space:]]+0+$' "/proc/$core_pid/status"
ready_http
write_rules REJECT
[[ $(probe "$ipv4_url") == 000 && $(probe "$ipv6_url") == 000 ]]
write_rules DIRECT
ready_http
printf '%s\n' 'PASS: unprivileged Mihomo captured IPv4 and IPv6, and external rule edits switched the live traffic'

expect_ok SetSystemProxy b true
assert_state tun true
assert_state systemProxy true
call State | jq -e '.running and (.port == 7897)' >/dev/null
[[ $(runuser -u "$test_user" -- kreadconfig6 --file kioslaverc --group 'Proxy Settings' --key httpProxy) == 'http://127.0.0.1 7897' ]]
session_system_proxy true
session_tun true
ready_http

expect_ok SetTun b false
assert_state tun false
assert_state systemProxy true
session_system_proxy true
session_tun false
ready_http

expect_ok SetTun b true
assert_state tun true
assert_state systemProxy true
session_system_proxy true
session_tun true
ready_http
printf '%s\n' 'PASS: TUN and system proxy remain enabled together in either activation order'

migrated_port=$(python3 -c 'import socket; sock = socket.socket(); sock.bind(("127.0.0.1", 0)); print(sock.getsockname()[1])')
expect_ok SetPorts iii "$migrated_port" 0 0
wait_for bash -c '[[ $(runuser -u "$1" -- env XDG_RUNTIME_DIR="/run/user/$2" DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$2/bus" busctl --user --json=short call org.chengyu.Proxy /org/chengyu/Proxy org.chengyu.Proxy State | jq -r ".data[0]" | jq -r "(.running and .tun and .systemProxy and (.port == $3)) | tostring") == true ]]' _ "$test_user" "$test_uid" "$migrated_port"
[[ $(runuser -u "$test_user" -- kreadconfig6 --file kioslaverc --group 'Proxy Settings' --key httpProxy) == "http://127.0.0.1 $migrated_port" ]]
assert_state tun true
assert_state systemProxy true
ready_http
expect_ok SetPorts iii 7897 0 0
wait_for bash -c '[[ $(runuser -u "$1" -- env XDG_RUNTIME_DIR="/run/user/$2" DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$2/bus" busctl --user --json=short call org.chengyu.Proxy /org/chengyu/Proxy org.chengyu.Proxy State | jq -r ".data[0]" | jq -r "(.running and .tun and .systemProxy and (.port == 7897)) | tostring") == true ]]' _ "$test_user" "$test_uid"
ready_http
printf '%s\n' 'PASS: TUN and system proxy survive a rollback-safe runtime port migration'

expect_ok Stop
clean_routes
assert_state tunEnabled true
assert_state systemProxyEnabled true
expect_ok Start
assert_state tun true
assert_state systemProxy true
ready_http
printf '%s\n' 'PASS: restarting Mihomo restores both saved routing preferences'

user_session() {
    runuser -u "$test_user" -- env XDG_RUNTIME_DIR="/run/user/$test_uid" DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$test_uid/bus" "$@"
}
user_session kwriteconfig6 --file chengyuproxyrc --group Proxy --key Managed true
user_session systemctl --user stop chengyu-proxy.service
clean_routes
user_session /usr/lib/chengyu-proxy-service --login
if user_session systemctl --user is-active --quiet chengyu-proxy.service; then
    printf '%s\n' 'Login launcher started the service while auto-start was disabled.' >&2
    exit 1
fi
expect_ok SetStartOnLogin b true
user_session systemctl --user stop chengyu-proxy.service
user_session /usr/lib/chengyu-proxy-service --login
wait_for session_tun true
assert_state systemProxy true
ready_http
expect_ok SetStartOnLogin b false
printf '%s\n' 'PASS: the login launcher starts the background only when enabled and restores both routing preferences'

expect_ok SetTun b false
clean_routes
expect_ok SetTun b true
systemctl kill --signal=KILL --kill-whom=main chengyu-tun.service
wait_for session_tun false
wait_for clean_routes
ready_http
printf '%s\n' 'PASS: a killed privileged helper left no routes or marks behind'

wait_for session_available
expect_ok SetTun b true
runuser -u "$test_user" -- env XDG_RUNTIME_DIR="/run/user/$test_uid" DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$test_uid/bus" \
    systemctl --user kill --signal=KILL --kill-whom=all chengyu-proxy.service
wait_for clean_routes
ready_http
printf '%s\n' 'PASS: terminating the desktop proxy service released its privileged lease'
