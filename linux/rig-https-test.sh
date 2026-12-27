#!/usr/bin/env bash
# Gig Rig: the test of linux/rig-https.sh that CI runs (it is never run on the rig).
#
# It runs the script with pretend programs (ip, nginx, systemctl, apt-get, hostname) under one temporary folder, with the
# real openssl, and proves the rules at the top of rig-https.sh: the certificate is good for the rig's addresses and names,
# the authority can vouch for nothing else, its key is never handed out, every request to the app is marked, the
# certificate follows a new address, nginx is never left with a set-up it refused, and "remove" is the way back.
#
#   linux/rig-https-test.sh
#
# Needs no root.

# shellcheck disable=SC2034     # the checks below are run by "eval", which shellcheck can not see into
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SCRIPT="$HERE/rig-https.sh"
WORK="$(mktemp -d /tmp/gigrig-https-test.XXXXXX)"
trap 'rm -rf "$WORK"' EXIT
fails=0

ok()   { printf 'PASS  %s\n' "$1"; }
bad()  { printf 'FAIL  %s\n' "$1"; fails=$((fails + 1)); }
check() { if eval "$2"; then ok "$1"; else bad "$1"; fi; }

FAKE="$WORK/fake"
BIN="$WORK/bin"
R="$WORK/root"
mkdir -p "$FAKE" "$BIN" "$R/etc/nginx/sites-available" "$R/etc/nginx/sites-enabled"
echo "# nginx's own page" > "$R/etc/nginx/sites-available/default"
ln -s "$R/etc/nginx/sites-available/default" "$R/etc/nginx/sites-enabled/default"

cat > "$BIN/ip" << 'EOF'
#!/usr/bin/env bash
# A pretend "ip -4 -o addr show scope global": one line per address in $FAKE/addrs.
n=2; while read -r a; do [ -n "$a" ] && echo "$n: wlp1s0    inet $a/24 brd x scope global dynamic wlp1s0"; n=$((n+1)); done < "$FAKE/addrs"
EOF
cat > "$BIN/nginx" << 'EOF'
#!/usr/bin/env bash
echo "nginx $*" >> "$FAKE/calls"
[ "$1" = -t ] && [ -f "$FAKE/nginx-refuses" ] && [ -e "$GIGRIG_HTTPS_ROOT/etc/nginx/sites-enabled/gigrig-https" ] && exit 1
exit 0
EOF
cat > "$BIN/systemctl" << 'EOF'
#!/usr/bin/env bash
echo "systemctl $*" >> "$FAKE/calls"
if [ "$1" = is-active ]; then [ -f "$FAKE/nginx-stopped" ] && exit 3; exit 0; fi
# A port already taken: nginx reads the set-up well and then will not start (or reload) with the rig's doors in it.
case "$1" in start|reload) [ -f "$FAKE/port-taken" ] && [ -e "$GIGRIG_HTTPS_ROOT/etc/nginx/sites-enabled/gigrig-https" ] && exit 1 ;; esac
exit 0
EOF
cat > "$BIN/apt-get" << 'EOF'
#!/usr/bin/env bash
echo "apt-get $*" >> "$FAKE/calls"
EOF
cat > "$BIN/hostname" << 'EOF'
#!/usr/bin/env bash
echo GigRig-W1
EOF
chmod +x "$BIN"/*
export PATH="$BIN:$PATH" FAKE GIGRIG_HTTPS_ROOT="$R"
run() { "$SCRIPT" "$@" > "$WORK/out.txt" 2>&1 || { sed "s/^/      /" "$WORK/out.txt"; return 1; }; }

D="$R/etc/gigrig-https"
verify() { openssl verify -CAfile "$D/ca.crt" -purpose sslserver "$@" "$D/rig.crt" > /dev/null 2>&1; }
fingerprint() { openssl x509 -in "$1" -noout -fingerprint -sha256; }

# ---- set up, on the home Wi-Fi's address (a public address on another socket must never go in) ----
printf '192.168.1.118\n203.0.113.5\n' > "$FAKE/addrs"
check "setup runs"                                       'run setup'
check "the authority's key and the rig's key are root's alone" \
      '[ "$(stat -c %a "$D")" = 700 ] && [ "$(stat -c %a "$D/ca.key")" = 600 ] && [ "$(stat -c %a "$D/rig.key")" = 600 ]'
check "the certificate is good for the rig's address"   'verify -verify_ip 192.168.1.118'
check "... and for the names rig and gigrig-w1.local"    'verify -verify_hostname rig && verify -verify_hostname gigrig-w1.local'
check "... and not for a public address it was not given" '! verify -verify_ip 203.0.113.5'
check "it is an end certificate that serves pages only" \
      'openssl x509 -in "$D/rig.crt" -noout -ext basicConstraints,extendedKeyUsage | grep -q "CA:FALSE" && openssl x509 -in "$D/rig.crt" -noout -ext extendedKeyUsage | grep -q "TLS Web Server"'

# Rule 3: even with its key, the authority can not vouch for a real website.
openssl req -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -keyout "$WORK/web.key" -out "$WORK/web.csr" -subj "/CN=example.com" 2>/dev/null
printf 'subjectAltName=DNS:www.example.com\nextendedKeyUsage=serverAuth\n' > "$WORK/web.ext"
openssl x509 -req -in "$WORK/web.csr" -CA "$D/ca.crt" -CAkey "$D/ca.key" -CAcreateserial -CAserial "$WORK/web.srl" -days 30 -extfile "$WORK/web.ext" -out "$WORK/web.crt" 2>/dev/null
printf 'subjectAltName=IP:8.8.8.8\nextendedKeyUsage=serverAuth\n' > "$WORK/ip.ext"
openssl x509 -req -in "$WORK/web.csr" -CA "$D/ca.crt" -CAkey "$D/ca.key" -CAserial "$WORK/web.srl" -days 30 -extfile "$WORK/ip.ext" -out "$WORK/ip.crt" 2>/dev/null
check "rule 3: a certificate it signed for a website or a public address is refused" \
      '! openssl verify -CAfile "$D/ca.crt" "$WORK/web.crt" > /dev/null 2>&1 && ! openssl verify -CAfile "$D/ca.crt" "$WORK/ip.crt" > /dev/null 2>&1'

# Rule 2: only the public certificate is handed out.
check "rule 2: the door hands out the authority's certificate and no key" \
      'cmp -s "$D/ca.crt" "$R/var/www/gigrig-https/gigrig-ca.crt" && ! grep -rq "PRIVATE KEY" "$R/var/www/gigrig-https" && ! grep -q "ca.key\|$D/ca" "$R/etc/nginx/sites-available/gigrig-https"'

S="$R/etc/nginx/sites-available/gigrig-https"
check "rule 1 and 4: the door passes every request to the app's own port, marked" \
      'grep -q "proxy_pass http://127.0.0.1:8080;" "$S" && grep -q "proxy_set_header X-GigRig-Via https;" "$S" && grep -q "listen 443 ssl" "$S"'
check "the door is open, nginx's own page stepped aside and is remembered" \
      '[ -L "$R/etc/nginx/sites-enabled/gigrig-https" ] && [ ! -e "$R/etc/nginx/sites-enabled/default" ] && [ -f "$D/nginx-default-was-on" ]'
check "a network coming up renews the certificate" \
      '[ -x "$R/etc/NetworkManager/dispatcher.d/90-gigrig-https" ] && grep -q "gigrig-https renew" "$R/etc/NetworkManager/dispatcher.d/90-gigrig-https" && [ -x "$R/usr/local/sbin/gigrig-https" ]'

# ---- run again: nothing new made ----
ca_before="$(fingerprint "$D/ca.crt")"; rig_before="$(fingerprint "$D/rig.crt")"
check "setup again is safe"                               'run setup'
check "... and keeps the same authority and certificate (the tablet needs nothing new)" \
      '[ "$(fingerprint "$D/ca.crt")" = "$ca_before" ] && [ "$(fingerprint "$D/rig.crt")" = "$rig_before" ]'
check "renew with the same address changes nothing"       'run renew && [ "$(fingerprint "$D/rig.crt")" = "$rig_before" ]'

# ---- a new address (another router): the certificate follows, and the old address still works ----
printf '192.168.4.20\n' > "$FAKE/addrs"
check "renew with a new address"                          'run renew'
check "... makes a certificate good for the new address and the old one, from the same authority" \
      'verify -verify_ip 192.168.4.20 && verify -verify_ip 192.168.1.118 && [ "$(fingerprint "$D/ca.crt")" = "$ca_before" ]'

# ---- rule 5: a set-up nginx refuses is taken back out ----
"$SCRIPT" remove > /dev/null 2>&1
touch "$FAKE/nginx-refuses"
check "rule 5: setup says so when nginx refuses"          '! run setup'
check "... and leaves no door open and nginx's own page back" \
      '[ ! -e "$R/etc/nginx/sites-enabled/gigrig-https" ] && [ -L "$R/etc/nginx/sites-enabled/default" ]'
rm -f "$FAKE/nginx-refuses"

# ---- rule 5: a set-up nginx reads but will not start with (a port already taken) is taken back out too ----
touch "$FAKE/port-taken" "$FAKE/nginx-stopped"
check "rule 5: setup says so when nginx will not start (a port already taken)" \
      '! run setup && grep -q "would not start" "$WORK/out.txt" && grep -q "nothing is left half done" "$WORK/out.txt"'
check "... and leaves no door open and nginx's own page back" \
      '[ ! -e "$R/etc/nginx/sites-enabled/gigrig-https" ] && [ -L "$R/etc/nginx/sites-enabled/default" ]'
rm -f "$FAKE/nginx-stopped"
run setup || true
check "... and with nginx already running it is the same (a reload that fails)" \
      '[ ! -e "$R/etc/nginx/sites-enabled/gigrig-https" ] && [ -L "$R/etc/nginx/sites-enabled/default" ]'
rm -f "$FAKE/port-taken"
run setup
touch "$FAKE/port-taken"
printf '192.168.7.7\n' > "$FAKE/addrs"
check "a renewed certificate nginx will not take leaves the doors open, and says so" \
      '! run renew && grep -q "doors stay open" "$WORK/out.txt" && [ -L "$R/etc/nginx/sites-enabled/gigrig-https" ]'
rm -f "$FAKE/port-taken"
"$SCRIPT" remove > /dev/null 2>&1

# ---- the way back ----
run setup
check "remove"                                            'run remove'
check "... takes the doors and the hook away and puts nginx's own page back" \
      '[ ! -e "$S" ] && [ ! -e "$R/etc/nginx/sites-enabled/gigrig-https" ] && [ ! -e "$R/etc/NetworkManager/dispatcher.d/90-gigrig-https" ] && [ -L "$R/etc/nginx/sites-enabled/default" ] && [ ! -d "$R/var/www/gigrig-https" ]'
check "... and keeps the authority, so a later set-up needs nothing new on the tablet" \
      '[ "$(fingerprint "$D/ca.crt")" = "$ca_before" ] && run setup && [ "$(fingerprint "$D/ca.crt")" = "$ca_before" ]'
check "remove --all forgets the authority too"            'run remove --all && [ ! -d "$D" ]'
check "status works with nothing set up"                  'run status && grep -q "not set up" "$WORK/out.txt"'
check "the app was never stopped or restarted"            '! grep -qi "gigrig\b\|8080" "$FAKE/calls"'

echo
if [ "$fails" -eq 0 ]; then echo "All rig-https checks passed."; else echo "$fails rig-https check(s) FAILED."; exit 1; fi
