#!/usr/bin/env bash
# Gig Rig: the test of linux/phone-internet.sh that CI runs (it is never run on the rig). Pretend nmcli, snap and ip, and a
# pretend /sys/class/net, all under one temporary folder; proves the rules at the top of the script. Needs no root.

# shellcheck disable=SC2034     # the checks below are run by "eval", which shellcheck can not see into
set -uo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
S="$HERE/phone-internet.sh"
T="$(mktemp -d /tmp/gigrig-phone-test.XXXXXX)"
trap 'rm -rf "$T"' EXIT
fails=0
check() { if eval "$2"; then printf 'PASS  %s\n' "$1"; else printf 'FAIL  %s\n' "$1"; fails=$((fails + 1)); fi; }

mkdir -p "$T/bin" "$T/root" "$T/net"
export GIGRIG_PHONE_ROOT="$T/root" GIGRIG_SYS_NET="$T/net" PRETEND="$T" PATH="$T/bin:$PATH"
printf '#!/usr/bin/env bash\necho "nmcli $*" >> "$PRETEND/nmcli.calls"\n' > "$T/bin/nmcli"
cat > "$T/bin/snap" << 'EOF'
#!/usr/bin/env bash
echo "snap $*" >> "$PRETEND/snap.calls"
case "$1" in
  get) [ -f "$PRETEND/metered" ] && cat "$PRETEND/metered" || { echo 'error: snap "system" has no "refresh.metered" configuration option' >&2; exit 1; } ;;
  set) echo "${3#refresh.metered=}" > "$PRETEND/metered" ;;
  unset) rm -f "$PRETEND/metered" ;;
esac
EOF
cat > "$T/bin/ip" << 'EOF'
#!/usr/bin/env bash
case "$*" in
  "route get 1.1.1.1") [ -s "$PRETEND/way" ] || { echo "RTNETLINK answers: Network is unreachable" >&2; exit 2; }
                      echo "1.1.1.1 via 10.1.1.1 dev $(cat "$PRETEND/way") src 10.1.1.5 uid 1000" ;;
  *"addr show dev"*) echo "7: $5    inet 192.168.202.47/24 brd 192.168.202.255 scope global dynamic $5" ;;
esac
EOF
chmod +x "$T/bin/"*

# A pretend computer: the Wi-Fi, the W1's own socket, the Scarlett's... and later a phone.
netdev() { mkdir -p "$T/drivers/$2" "$T/net/$1/device"; ln -sfn "$T/drivers/$2" "$T/net/$1/device/driver"; }
netdev wlp1s0 mt7921e; netdev enp2s0 r8169

"$S" setup > "$T/out" 2>&1
C="$T/root/etc/NetworkManager/conf.d/90-gigrig-phone.conf"
check "setup writes its one file" "[ -f '$C' ]"
check "it covers Android (RNDIS and NCM) and an iPhone" "grep -q 'driver:rndis_host' '$C' && grep -q 'driver:cdc_ncm' '$C' && grep -q 'driver:ipheth' '$C'"
check "the phone is dearer than any Wi-Fi (700 against 600), both IPv4 and IPv6" \
      "grep -qx 'ipv4.route-metric=700' '$C' && grep -qx 'ipv6.route-metric=700' '$C'"
check "it never matches a Wi-Fi or the computer's own socket" "! grep -Eq 'type:|mt7921e|r8169|interface-name' '$C'"
check "rule 1: NetworkManager only reads its files again (no restart, no Wi-Fi set-up touched)" \
      "[ \"\$(sort -u '$T/nmcli.calls')\" = 'nmcli general reload conf' ]"
check "rule 3: snaps wait while on the phone's data" "[ \"\$(cat '$T/metered')\" = hold ]"
"$S" setup > /dev/null 2>&1
check "setup again keeps what snap had BEFORE the first setup" "[ ! -s '$T/root/etc/gigrig-phone/snap-metered-before' ]"

check "status with no phone says so" "'$S' status | grep -q 'No phone plugged in'"
netdev usb0 rndis_host
echo wlp1s0 > "$T/way"
check "status names the phone and says the home Wi-Fi carries the internet" \
      "'$S' status | grep -q 'Phone: usb0 (rndis_host)' && '$S' status | grep -q 'goes through wlp1s0 now (the phone waits)'"
echo usb0 > "$T/way"
check "status says when the phone carries it" "'$S' status | grep -q 'goes through the phone now'"
: > "$T/way"
check "status with no way to the internet at all says so (bug check, 30 Dec 2026)" "'$S' status | grep -q 'No way to the internet at all'"

"$S" remove > /dev/null 2>&1
check "rule 4: remove takes its file away" "[ ! -f '$C' ] && [ ! -d '$T/root/etc/gigrig-phone' ]"
check "rule 4: snap's setting back as it was (never set)" "[ ! -f '$T/metered' ]"
echo "" > "$T/nmcli.calls"
echo hold > "$T/metered"; "$S" setup > /dev/null 2>&1; "$S" remove > /dev/null 2>&1
check "rule 4: a setting Tom had himself is kept" "[ \"\$(cat '$T/metered')\" = hold ]"
check "remove too only asks NetworkManager to read its files again" "! grep -v -e '^$' -e 'general reload conf' '$T/nmcli.calls'"

echo
if [ "$fails" -eq 0 ]; then echo "All phone internet checks passed."; else echo "$fails phone internet check(s) FAILED."; exit 1; fi
