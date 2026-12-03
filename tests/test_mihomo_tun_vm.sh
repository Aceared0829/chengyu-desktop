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
    for _ in {1..60}; do
        if "$@"; then return 0; fi
        sleep .15
    done
    printf 'Condition did not become true: %s\n' "$*" >&2
    return 1
}

session_tun() {
    [[ $(call State | jq -r .tun) == "$1" ]]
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
ipv6: true
proxies:
  - {name: Fixture Direct, type: direct}
rules:
  - MATCH,DIRECT
YAML
test -z "$(call ImportFile s "$test_dir/fixture.yaml")"
rules_file=$(call State | jq -r .rulesPath)
test -n "$rules_file"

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
ip netns exec "$peer" python3 -m http.server --bind :: 18238 --directory "$test_dir" >"$test_dir/server.log" 2>&1 &
server=$!
ipv4_url=http://198.51.100.2:18238/fixture.yaml
ipv6_url='http://[2001:db8:51::2]:18238/fixture.yaml'
ready_http() { [[ $(probe "$ipv4_url") == 200 && $(probe "$ipv6_url") == 200 ]]; }
wait_for ready_http

write_rules() {
    runuser -u "$test_user" -- bash -c 'printf "rules:\n  - IP-CIDR,198.51.100.2/32,%s\n  - IP-CIDR6,2001:db8:51::2/128,%s\n" "$2" "$2" > "$1.new"; mv "$1.new" "$1"' -- "$rules_file" "$1"
    wait_for rule_active "$1"
}

test -z "$(call SetTun b true)"
session_tun true
[[ -e /sys/class/net/chengyu-tun0 ]]
core_pid=$(pgrep -u "$test_user" -x mihomo | head -1)
grep -Eq '^CapEff:[[:space:]]+0+$' "/proc/$core_pid/status"
ready_http
write_rules REJECT
[[ $(probe "$ipv4_url") == 000 && $(probe "$ipv6_url") == 000 ]]
write_rules DIRECT
ready_http
printf '%s\n' 'PASS: unprivileged Mihomo captured IPv4 and IPv6, and external rule edits switched the live traffic'

test -z "$(call SetSystemProxy b true)"
call State | jq -e '.systemProxy and .tun' >/dev/null
test -z "$(call SetTun b false)"
session_tun false
call State | jq -e '.systemProxy and .running' >/dev/null
clean_routes
ready_http
printf '%s\n' 'PASS: disabling TUN restored the original routes and preserved the independent desktop proxy'

test -z "$(call SetTun b true)"
systemctl kill --signal=KILL --kill-whom=main chengyu-tun.service
wait_for session_tun false
wait_for clean_routes
ready_http
printf '%s\n' 'PASS: a killed privileged helper left no routes or marks behind'

test -z "$(call SetTun b true)"
runuser -u "$test_user" -- env XDG_RUNTIME_DIR="/run/user/$test_uid" DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$test_uid/bus" \
    systemctl --user kill --signal=KILL --kill-whom=all chengyu-proxy.service
wait_for clean_routes
ready_http
printf '%s\n' 'PASS: terminating the desktop proxy service released its privileged lease'
