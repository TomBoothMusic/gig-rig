#!/usr/bin/env bash
# Gig Rig: the rig's secure (https) address, so the tablet can install the control page as an app (20 Dec 2026, Tom's ask;
# docs/tablet-app.md is the guide).
#
# Chrome on Android only installs a page as an app (its own icon, no browser bar, full screen) when the page comes from a
# secure address. The app's own page is plain http on port 8080 and stays exactly so (the board's own screen and every
# bookmark keep working). This script puts a small, well-known web server (nginx) in front of it as a second door:
#
#   https://<the rig's address>/   the same page, passed straight through to the app on port 8080
#   http://<the rig's address>/    a one-page "door" that hands out the rig's certificate for the tablet to trust, once
#
# The certificate is the rig's own: made here, kept here, and it works with no internet (at a gig on the rig's own Wi-Fi).
#
#   sudo linux/rig-https.sh setup    install nginx if it is missing, make the rig's certificates, open the two doors,
#                                    and renew by itself when the computer's address changes (safe to run again)
#   linux/rig-https.sh status        how things stand
#   sudo linux/rig-https.sh renew    a new certificate only if an address of this computer is not in the one in use
#                                    (NetworkManager runs this each time a network comes up)
#   sudo linux/rig-https.sh remove   the way back: both doors and the renewing hook gone, nginx's own page back as it
#                                    was. The rig's own authority is kept, so setting up again needs nothing new on the
#                                    tablet (remove --all forgets it too; the tablet must then trust the new one)
#
# THE RULES (do not weaken them, a later Claude):
#   1. The app is never changed, stopped or restarted, and port 8080 stays as it is. The doors only pass requests on.
#   2. The authority's private key never leaves /etc/gigrig-https (root only) and is never served. Only its public
#      certificate is handed out.
#   3. The authority can only vouch for private addresses (192.168.x, 10.x, 172.16-31.x) and the names "rig" and
#      "<anything>.local" (its name constraints): even a copy of it could never vouch for a real website.
#   4. Every request passed to the app is marked X-GigRig-Via (written over whatever the tablet sent), so a tablet coming
#      through the door never counts as the rig's own screen (RemoteServer::isThisComputer; the Wi-Fi password).
#   5. nginx is never left broken: a set-up that "nginx -t" refuses is taken back out before anything is reloaded, and
#      one it reads but will not start with (a port already taken) is taken back out too, with the reason said.
#
# CI tests it with pretend programs: linux/rig-https-test.sh. Run as root except "status".

set -euo pipefail

ROOT="${GIGRIG_HTTPS_ROOT:-}"                   # only the test sets this: every file goes under it
DIR="$ROOT/etc/gigrig-https"
CA_KEY="$DIR/ca.key"
CA_CRT="$DIR/ca.crt"
KEY="$DIR/rig.key"
CRT="$DIR/rig.crt"
CHAIN="$DIR/rig-chain.crt"
ADDRS="$DIR/addresses"
WWW="$ROOT/var/www/gigrig-https"
SITE="$ROOT/etc/nginx/sites-available/gigrig-https"
SITE_ON="$ROOT/etc/nginx/sites-enabled/gigrig-https"
DEFAULT_ON="$ROOT/etc/nginx/sites-enabled/default"
DEFAULT_WAS="$DIR/nginx-default-was-on"
HOOK="$ROOT/etc/NetworkManager/dispatcher.d/90-gigrig-https"
HELPER="$ROOT/usr/local/sbin/gigrig-https"
APP_PORT=8080
CA_NAME="Gig Rig (this rig only)"
CERT_DAYS=825                                   # a certificate the tablet trusts by its own authority may be this long

say() { printf '%s\n' "$*"; }
die() { printf 'rig-https: %s\n' "$*" >&2; exit 1; }
need_root() { [ -n "$ROOT" ] || [ "$(id -u)" -eq 0 ] || die "run this with sudo"; }

# Every private IPv4 address this computer has now, one a line (the hotspot takes the home address: docs/rig-wifi.md).
addresses_now()
{
    ip -4 -o addr show scope global 2>/dev/null | awk '{ sub (/\/.*/, "", $4); print $4 }' \
        | grep -E '^(192\.168\.|10\.|172\.(1[6-9]|2[0-9]|3[01])\.)' | sort -u || true
}

# The addresses the certificate covers: those of now and up to eight seen before, so a bookmark of an older address
# still opens without a warning.
wanted_addresses()
{
    { addresses_now; if [ -f "$ADDRS" ]; then cat "$ADDRS"; fi; } | awk 'NF && ! seen[$0]++' | head -n 8
}

host_name() { hostname 2>/dev/null | tr 'A-Z' 'a-z' | tr -cd 'a-z0-9-' || true; }

make_authority()
{
    [ -f "$CA_KEY" ] && [ -f "$CA_CRT" ] && return 0
    say "Making the rig's own certificate authority (kept in $DIR, root only)."
    ( umask 077
      openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -sha256 -days 3650 \
          -keyout "$CA_KEY" -out "$CA_CRT" -subj "/CN=$CA_NAME" \
          -addext "basicConstraints=critical,CA:TRUE,pathlen:0" \
          -addext "keyUsage=critical,keyCertSign,cRLSign" \
          -addext "nameConstraints=critical,permitted;IP:192.168.0.0/255.255.0.0,permitted;IP:10.0.0.0/255.0.0.0,permitted;IP:172.16.0.0/255.240.0.0,permitted;DNS:rig,permitted;DNS:local" \
          2>/dev/null )
    chmod 600 "$CA_KEY"
    chmod 644 "$CA_CRT"
}

# The names and addresses in the certificate in use, one a line ("IP:1.2.3.4", "DNS:rig").
in_certificate()
{
    [ -f "$CRT" ] || return 0
    openssl x509 -in "$CRT" -noout -ext subjectAltName 2>/dev/null | tail -n +2 | tr ',' '\n' | sed 's/^ *//; s/IP Address:/IP:/' | grep -v '^$' || true
}

make_certificate()
{
    local list san tmp host
    list="$(wanted_addresses)"
    host="$(host_name)"
    san="DNS:rig"
    [ -n "$host" ] && san="$san,DNS:$host.local"
    while read -r a; do [ -n "$a" ] && san="$san,IP:$a"; done <<< "$list"

    tmp="$(mktemp -d)"
    ( umask 077
      openssl req -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -keyout "$tmp/rig.key" -out "$tmp/rig.csr" -subj "/CN=rig" 2>/dev/null
      printf 'basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\nextendedKeyUsage=serverAuth\nsubjectAltName=%s\n' "$san" > "$tmp/ext"
      openssl x509 -req -in "$tmp/rig.csr" -CA "$CA_CRT" -CAkey "$CA_KEY" -CAcreateserial -CAserial "$DIR/ca.srl" -sha256 \
          -days "$CERT_DAYS" -extfile "$tmp/ext" -out "$tmp/rig.crt" 2>/dev/null )
    chmod 600 "$tmp/rig.key"
    mv -f "$tmp/rig.key" "$KEY"
    mv -f "$tmp/rig.crt" "$CRT"
    cat "$CRT" "$CA_CRT" > "$CHAIN"
    chmod 644 "$CRT" "$CHAIN"
    printf '%s\n' "$list" | grep -v '^$' > "$ADDRS" || true
    rm -rf "$tmp"
    say "Certificate made for: rig${host:+, $host.local}$(printf ', %s' $list)"
}

# 0 when the certificate in use covers every address of now and has more than 30 days left.
certificate_fits()
{
    [ -f "$CRT" ] && [ -f "$KEY" ] || return 1
    openssl x509 -in "$CRT" -noout -checkend $((30 * 86400)) > /dev/null 2>&1 || return 1
    local have a
    have="$(in_certificate)"
    while read -r a; do
        [ -z "$a" ] && continue
        grep -qx "IP:$a" <<< "$have" || return 1
    done <<< "$(addresses_now)"
    return 0
}

write_door_page()
{
    mkdir -p "$WWW"
    cp -f "$CA_CRT" "$WWW/gigrig-ca.crt"
    chmod 755 "$WWW"
    chmod 644 "$WWW/gigrig-ca.crt"
    cat > "$WWW/index.html" << 'EOF'
<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Gig Rig: trust this rig</title>
<style>body{font:18px/1.5 system-ui,sans-serif;background:#11151a;color:#e8eaed;margin:0;padding:24px;max-width:40em}
a.b{display:inline-block;background:#34d27b;color:#111;padding:14px 22px;border-radius:10px;font-weight:700;text-decoration:none;margin:8px 0}
li{margin:6px 0}</style></head><body>
<h1>Gig Rig</h1>
<p>To install the rig's screen as an app, this tablet trusts the rig's own certificate once.</p>
<p><a class="b" href="/gigrig-ca.crt" download>1. Download the rig's certificate</a></p>
<ol start="2">
<li>Open <b>Settings</b>, search for <b>CA certificate</b> (or Security, More security settings, Encryption and credentials, Install a certificate, CA certificate).</li>
<li>Tap <b>Install anyway</b>, pick <b>gigrig-ca.crt</b> from Downloads.</li>
<li>Back in Chrome, open the rig with <b>https://</b> in front of its address (the same address as this page).</li>
</ol>
<p>The full steps are in the guide, docs/tablet-app.md.</p>
</body></html>
EOF
    chmod 644 "$WWW/index.html"
}

write_site()
{
    mkdir -p "$(dirname "$SITE")" "$(dirname "$SITE_ON")"
    cat > "$SITE" << EOF
# Gig Rig: the rig's https door (linux/rig-https.sh, docs/tablet-app.md). Made by that script: remove it with "remove".
server {
    listen 443 ssl default_server;
    listen [::]:443 ssl default_server;
    server_name _;
    ssl_certificate     $CHAIN;
    ssl_certificate_key $KEY;
    client_max_body_size 1m;

    location / {
        proxy_pass http://127.0.0.1:$APP_PORT;
        # Rule 4: the app must know this came through the door, never from the rig's own screen.
        proxy_set_header X-GigRig-Via https;
        proxy_set_header Host \$host;
        proxy_buffering off;
        proxy_connect_timeout 3s;
        proxy_read_timeout 30s;
    }
}

# The plain door: only the page that hands out the rig's certificate (never its key).
server {
    listen 80 default_server;
    listen [::]:80 default_server;
    server_name _;
    root $WWW;
    location = /gigrig-ca.crt { types { } default_type application/x-x509-ca-cert; }
    location / { try_files /index.html =404; }
}
EOF
    ln -sfn "$SITE" "$SITE_ON"
}

write_hook()
{
    mkdir -p "$(dirname "$HOOK")" "$(dirname "$HELPER")"
    [ "$(readlink -f "$0")" = "$(readlink -f "$HELPER" 2>/dev/null || true)" ] || cp -f "$0" "$HELPER"
    chmod 755 "$HELPER"
    cat > "$HOOK" << EOF
#!/bin/sh
# Gig Rig (linux/rig-https.sh): a network came up, so make sure the rig's certificate covers this computer's address.
case "\$2" in up|dhcp4-change) $HELPER renew > /dev/null 2>&1 || true ;; esac
EOF
    chmod 755 "$HOOK"
}

# The rig's doors out of nginx's set-up again, and nginx's own page back where it was.
take_doors_out()
{
    rm -f "$SITE_ON"
    if [ -f "$DEFAULT_WAS" ] && [ -e "$ROOT/etc/nginx/sites-available/default" ]; then
        ln -sfn "$ROOT/etc/nginx/sites-available/default" "$DEFAULT_ON"
    fi
}

# Why nginx would not start: its own last words, and whoever is listening on its two ports (another web server on port
# 80 or 443 is the usual reason). Looks only; changes nothing.
say_why()
{
    say "What nginx said:"
    { nginx -t 2>&1 || true; } | sed 's/^/    /'
    if command -v journalctl > /dev/null 2>&1; then
        { journalctl -u nginx -n 12 --no-pager -o cat 2>/dev/null || true; } | sed 's/^/    /'
    fi
    if command -v ss > /dev/null 2>&1; then
        say "Listening on ports 80 and 443 now (nothing listed = nothing):"
        { ss -H -ltnp '( sport = :80 or sport = :443 )' 2>/dev/null || true; } | sed 's/^/    /'
    fi
}

# Rule 5. "setup" as its word: a set-up nginx refuses, or will not start with, is taken back out. Without the word (a
# renewed certificate): the doors stay, because nginx goes on serving with the certificate it already had.
reload_nginx()
{
    local fresh="${1:-}" failed=0

    if ! nginx -t > /dev/null 2>&1; then
        say "nginx refused the set-up, so the rig's doors are taken back out (nothing else was changed)."
        say_why
        take_doors_out
        nginx -t > /dev/null 2>&1 && systemctl reload nginx || true
        return 1
    fi

    systemctl enable nginx > /dev/null 2>&1 || true
    if systemctl is-active --quiet nginx; then systemctl reload nginx || failed=1; else systemctl start nginx || failed=1; fi
    [ "$failed" -eq 0 ] && return 0

    # The set-up read well but nginx would not run with it (20 and 27 Dec 2026, on a test machine: something else already
    # held a port). Say why, and leave nothing half done.
    if [ "$fresh" = setup ]; then
        say "nginx would not start with the rig's doors, so they are taken back out (nothing else was changed)."
        say_why
        take_doors_out
        if systemctl is-active --quiet nginx; then systemctl reload nginx > /dev/null 2>&1 || true; fi
    else
        say "nginx would not take the new certificate; the doors stay open with the one before."
        say_why
    fi
    return 1
}

cmd_setup()
{
    need_root
    if ! command -v nginx > /dev/null 2>&1; then
        say "Installing nginx (a small web server; needs the internet once)."
        DEBIAN_FRONTEND=noninteractive apt-get install -y nginx > /dev/null 2>&1 \
            || die "could not install nginx: is the rig on the home Wi-Fi?"
    fi
    mkdir -p "$DIR"
    chmod 700 "$DIR"
    make_authority
    if certificate_fits; then say "The certificate in use already covers this computer's addresses."; else make_certificate; fi
    write_door_page
    # nginx's own welcome page holds port 80; it steps aside while the rig's doors are open, and "remove" puts it back.
    if [ -L "$DEFAULT_ON" ] || [ -e "$DEFAULT_ON" ]; then touch "$DEFAULT_WAS"; rm -f "$DEFAULT_ON"; fi
    write_site
    write_hook
    reload_nginx setup || die "nginx would not take the set-up; nothing is left half done."
    say ""
    say "Done. On the tablet, once: open http://<the rig's address>/ and follow the page (docs/tablet-app.md)."
    say "Then the rig is at https://<the rig's address>/  for example https://$(addresses_now | head -n 1)/"
}

cmd_renew()
{
    need_root
    [ -f "$CA_KEY" ] || die "not set up (sudo linux/rig-https.sh setup)"
    if certificate_fits; then return 0; fi
    make_certificate
    reload_nginx
}

cmd_remove()
{
    need_root
    rm -f "$SITE_ON" "$SITE" "$HOOK" "$HELPER"
    rm -rf "$WWW"
    if [ -f "$DEFAULT_WAS" ]; then
        [ -e "$ROOT/etc/nginx/sites-available/default" ] && ln -sfn "$ROOT/etc/nginx/sites-available/default" "$DEFAULT_ON"
        rm -f "$DEFAULT_WAS"
    fi
    if command -v nginx > /dev/null 2>&1 && nginx -t > /dev/null 2>&1; then systemctl reload nginx > /dev/null 2>&1 || true; fi
    if [ "${1:-}" = "--all" ]; then
        rm -rf "$DIR"
        say "Removed, the rig's authority too: the tablet's trusted certificate for it can be deleted (Settings, Trusted credentials, User)."
    else
        rm -f "$KEY" "$CRT" "$CHAIN" "$ADDRS"
        say "Removed. The app's own page on port 8080 is as it always was. (The rig's authority is kept in $DIR for a later set-up.)"
    fi
}

cmd_status()
{
    if [ ! -f "$CA_CRT" ]; then say "https door: not set up (sudo linux/rig-https.sh setup)"; return 0; fi
    say "https door: $([ -e "$SITE_ON" ] && echo open || echo closed)"
    say "authority:  $(openssl x509 -in "$CA_CRT" -noout -subject 2>/dev/null | sed 's/^subject= *//'), fingerprint $(openssl x509 -in "$CA_CRT" -noout -fingerprint -sha256 2>/dev/null | sed 's/.*=//' | cut -c1-23)..."
    if [ -f "$CRT" ]; then
        say "certificate: $(in_certificate | tr '\n' ' ')"
        say "             until $(openssl x509 -in "$CRT" -noout -enddate | sed 's/notAfter=//')"
        if certificate_fits; then say "             covers every address of now"; else say "             does NOT cover an address of now (sudo linux/rig-https.sh renew)"; fi
    fi
    say "addresses now: $(addresses_now | tr '\n' ' ')"
    if command -v nginx > /dev/null 2>&1; then say "nginx: $(systemctl is-active nginx 2>/dev/null || true)"; else say "nginx: not installed"; fi
}

case "${1:-}" in
    setup)  cmd_setup ;;
    renew)  cmd_renew ;;
    remove) cmd_remove "${2:-}" ;;
    status) cmd_status ;;
    *) sed -n '2,25p' "$0"; exit 1 ;;
esac
