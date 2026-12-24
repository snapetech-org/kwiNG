#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Install on the explicitly approved existing host; no cloud resources, DNS,
# proxy changes, certificate enrollment, or grants are created by this script.
set -euo pipefail
umask 077
usage() {
    echo "Usage: sudo bash deploy/install.sh --backend-name relay.internal --ca /path/to/ca.pem [--apply]"
    echo "Without --apply only preflight runs. Existing root-owned TLS material is required."
}
apply=false; name=""; ca=""
while (($#)); do
    case "$1" in
        --backend-name) [[ $# -ge 2 ]] || { usage; exit 2; }; name="$2"; shift 2 ;;
        --ca) [[ $# -ge 2 ]] || { usage; exit 2; }; ca="$2"; shift 2 ;;
        --apply) apply=true; shift ;;
        --help) usage; exit 0 ;;
        *) usage; exit 2 ;;
    esac
done
[[ "$name" =~ ^[A-Za-z0-9][A-Za-z0-9.-]{0,252}$ && "$ca" = /* ]] || { usage; exit 2; }
[[ $(id -u) -eq 0 ]] || { echo "Run on the approved systemd host using sudo."; exit 2; }
[[ -d /run/systemd/system ]] || { echo "This host does not run systemd."; exit 2; }
for cmd in python3 openssl curl systemctl systemd-analyze install getent useradd runuser flock; do
    command -v "$cmd" >/dev/null || { echo "Missing prerequisite: $cmd"; exit 2; }
done
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
cert=/etc/kwing-relay/tls/cert.pem; key=/etc/kwing-relay/tls/key.pem
for f in "$cert" "$key" "$ca"; do
    [[ -f "$f" && ! -L "$f" ]] || { echo "Missing/nonregular TLS file: $f"; exit 2; }
done
[[ $(stat -c '%u' "$key") = 0 && $(stat -c '%a' "$key") =~ ^(400|600)$ ]] || { echo "Backend private key must be root-owned and 0400/0600."; exit 2; }
openssl x509 -in "$cert" -checkend 86400 -noout
openssl x509 -in "$cert" -checkhost "$name" -noout
# checkhost output varies; verify hostname with the trust chain as well.
openssl verify -CAfile "$ca" -untrusted "$cert" -verify_hostname "$name" "$cert"
certpub="$(openssl x509 -in "$cert" -pubkey -noout | openssl sha256)"
keypub="$(openssl pkey -in "$key" -pubout | openssl sha256)"
[[ "$certpub" = "$keypub" ]] || { echo "Backend TLS key does not match certificate."; exit 2; }
for f in server.py; do [[ -f "$here/../$f" && ! -L "$here/../$f" ]] || exit 2; done
for f in backup_daily.py kwing-relay.service kwing-relay-backup.service kwing-relay-backup.timer; do
    [[ -f "$here/$f" && ! -L "$here/$f" ]] || exit 2
done
python3 -I -B -c 'import ast,sys; [ast.parse(open(p,encoding="utf8").read(),filename=p) for p in sys.argv[1:]]' "$here/../server.py" "$here/backup_daily.py"
echo "Preflight passed for $(hostname). Backend certificate verified. No secrets printed."
if ! $apply; then echo "No changes made. Re-run with --apply on the explicitly approved host."; exit 0; fi

# Prevent concurrent local installations. Do not repurpose an existing login.
exec 9>/run/lock/kwing-relay-install.lock
flock -n 9 || { echo "Another relay installation is in progress."; exit 2; }
if getent passwd kwing-relay >/dev/null; then
    getent passwd kwing-relay | grep -Eq ':((/usr)?/s?bin/nologin|(/usr)?/bin/false)$' || {
        echo "Existing kwing-relay account has a login shell; refusing."; exit 2; }
else
    nologin="$(command -v nologin)"
    useradd --system --user-group --home-dir /var/lib/kwing-relay --no-create-home --shell "$nologin" kwing-relay
fi
for d in /opt/kwing-relay /var/lib/kwing-relay /var/backups/kwing-relay; do
    [[ ! -L "$d" ]] || { echo "Refusing symlink directory: $d"; exit 2; }
done
install -d -o root -g root -m 0755 /opt/kwing-relay
install -d -o kwing-relay -g kwing-relay -m 0700 /var/lib/kwing-relay
install -d -o root -g root -m 0700 /var/backups/kwing-relay
snapshot="$(mktemp -d /var/backups/kwing-relay/upgrade-XXXXXXXX)"
db=/var/lib/kwing-relay/relay.db
[[ ! -L "$db" ]] || { echo "Refusing symbolic link database."; exit 2; }
if [[ -e "$db" ]]; then
    # Consistent SQLite online backup, integrity checked by relay implementation.
    python3 -I -B "$here/../server.py" --db "$db" backup --destination "$snapshot/relay-before.db"
fi
paths=(/opt/kwing-relay/server.py /opt/kwing-relay/backup_daily.py /etc/systemd/system/kwing-relay.service /etc/systemd/system/kwing-relay-backup.service /etc/systemd/system/kwing-relay-backup.timer)
for f in "${paths[@]}"; do
    [[ ! -L "$f" ]] || { echo "Refusing existing symbolic link: $f"; exit 2; }
    if [[ -f "$f" ]]; then cp --preserve=mode,ownership,timestamps "$f" "$snapshot/${f##*/}"; fi
done
was_active=false; was_timer=false; was_enabled=false; was_timer_enabled=false
if systemctl is-active --quiet kwing-relay.service; then was_active=true; fi
if systemctl is-active --quiet kwing-relay-backup.timer; then was_timer=true; fi
if systemctl is-enabled --quiet kwing-relay.service; then was_enabled=true; fi
if systemctl is-enabled --quiet kwing-relay-backup.timer; then was_timer_enabled=true; fi
rollback() {
    trap - ERR
    set +e
    echo "Installation failed. Restoring prior binaries/units from $snapshot. Database snapshot retained; database is NOT destructively rolled back."
    systemctl stop kwing-relay.service kwing-relay-backup.timer
    if ! $was_enabled; then systemctl disable kwing-relay.service; fi
    if ! $was_timer_enabled; then systemctl disable kwing-relay-backup.timer; fi
    for f in "${paths[@]}"; do
        if [[ -f "$snapshot/${f##*/}" ]]; then cp --preserve=mode,ownership,timestamps "$snapshot/${f##*/}" "$f"; else rm -f "$f"; fi
    done
    systemctl daemon-reload
    if $was_active; then systemctl start kwing-relay.service; fi
    if $was_timer; then systemctl start kwing-relay-backup.timer; fi
    exit 1
}
trap rollback ERR
install -o root -g root -m 0644 "$here/../server.py" /opt/kwing-relay/server.py
install -o root -g root -m 0644 "$here/backup_daily.py" /opt/kwing-relay/backup_daily.py
for f in kwing-relay.service kwing-relay-backup.service kwing-relay-backup.timer; do
    install -o root -g root -m 0644 "$here/$f" /etc/systemd/system/"$f"
done
systemd-analyze verify /etc/systemd/system/kwing-relay.service /etc/systemd/system/kwing-relay-backup.service /etc/systemd/system/kwing-relay-backup.timer
systemctl daemon-reload
systemctl restart kwing-relay.service
# Ensure TLS is up before making a failing service persistent across reboots.
healthy=false
for _ in {1..15}; do
    if curl --silent --show-error --fail --max-time 3 --noproxy '*' --cacert "$ca" --resolve "$name:9443:127.0.0.1" "https://$name:9443/healthz" | python3 -c 'import json,sys; assert json.load(sys.stdin)["status"]=="ok"'; then healthy=true; break; fi
    sleep 1
done
$healthy
systemctl start kwing-relay-backup.service
systemctl enable kwing-relay.service
systemctl enable --now kwing-relay-backup.timer
trap - ERR
echo "Relay installed and local TLS health/online backup passed. Upgrade snapshot: $snapshot"
echo "Configure or verify the EXISTING HTTPS edge separately, then test actual device grants and recovery."
