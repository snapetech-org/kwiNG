#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
# This fixture creates throwaway accounts and keys ONLY in a disposable CI container.
set -euo pipefail
[[ -f /.dockerenv && $(id -u) == 0 ]] || { echo "Remote fixture requires a disposable root-owned Docker container." >&2; exit 2; }
build=$(realpath "${1:?build directory required}")
client=kwi-fixture-client
server=kwi-fixture-server
! getent passwd "$client" >/dev/null
! getent passwd "$server" >/dev/null
base=$(mktemp -d /tmp/kwi-live.XXXXXX)
sshd_pid=
http_pid=
cleanup() {
    [[ -z "$http_pid" ]] || kill "$http_pid" 2>/dev/null || true
    [[ -z "$sshd_pid" ]] || kill "$sshd_pid" 2>/dev/null || true
    [[ -z "$http_pid" ]] || wait "$http_pid" 2>/dev/null || true
    [[ -z "$sshd_pid" ]] || wait "$sshd_pid" 2>/dev/null || true
    userdel -r "$client" 2>/dev/null || true
    userdel -r "$server" 2>/dev/null || true
    rm -rf "$base"
}
trap cleanup EXIT
# Nonlocked disposable accounts, but the listener categorically disables password login.
useradd -U -m -s /bin/sh -p "$(openssl passwd -6 "$(openssl rand -hex 32)")" "$client"
useradd -U -m -s /bin/sh -p "$(openssl passwd -6 "$(openssl rand -hex 32)")" "$server"
client_home=$(getent passwd "$client" | cut -d: -f6)
server_home=$(getent passwd "$server" | cut -d: -f6)
# ECM places runtime and shared library targets in build/bin. Stage only
# the fixture and its in-tree shared libraries into the disposable user's
# directory, so runner-workspace traversal permissions are not required.
test_bin="$client_home/fixture-bin"
install -d -m700 -o "$client" -g "$client" "$test_bin" "$client_home/runtime"
install -m755 -o "$client" -g "$client" "$build/bin/sessionmodeltest" "$test_bin/sessionmodeltest"
for library in "$build"/bin/libkwi-terminal.so*; do
    install -m755 -o "$client" -g "$client" "$library" "$test_bin/$(basename "$library")"
done
install -d -m700 -o "$client" -g "$client" "$client_home/.ssh"
install -d -m700 -o "$server" -g "$server" "$server_home/.ssh" "$server_home/fixture"
project_name="ide project & 'quoted'"
install -d -m700 -o "$server" -g "$server" "$server_home/$project_name"
runuser -u "$client" -- ssh-keygen -q -t ed25519 -N "" -f "$client_home/.ssh/id_ed25519"
install -m600 -o "$server" -g "$server" "$client_home/.ssh/id_ed25519.pub" "$server_home/.ssh/authorized_keys"
ssh-keygen -q -t ed25519 -N "" -f "$base/host_key"
printf 'kwiNG remote fixture\n' > "$server_home/fixture/sample.txt"
chown "$server:$server" "$server_home/fixture/sample.txt"
chmod 600 "$server_home/fixture/sample.txt"
install -d -m700 -o "$server" -g "$server" "$server_home/fixture/large-listing"
runuser -u "$server" -- bash -c 'cd "$1" && touch item-{0000..5000}' bash "$server_home/fixture/large-listing"
read -r ssh_port local_port reverse_port service_port < <(python3 - <<'PY'
import socket
ports = [socket.socket() for _ in range(4)]
for sock in ports:
    sock.bind(("127.0.0.1", 0))
print(*(sock.getsockname()[1] for sock in ports))
PY
)
printf '[127.0.0.1]:%s %s\n' "$ssh_port" "$(awk '{print $1" "$2}' "$base/host_key.pub")" > "$client_home/.ssh/known_hosts"
cat > "$client_home/.ssh/config" <<CONFIG
Host kwi-live-fixture
  HostName 127.0.0.1
  User $server
  Port $ssh_port
  IdentityFile $client_home/.ssh/id_ed25519
  StrictHostKeyChecking yes
  UserKnownHostsFile $client_home/.ssh/known_hosts
  BatchMode yes
  IdentitiesOnly yes
CONFIG
chown "$client:$client" "$client_home/.ssh/config" "$client_home/.ssh/known_hosts"
chmod 600 "$client_home/.ssh/config" "$client_home/.ssh/known_hosts"
install -d -m755 /run/sshd
cat > "$base/sshd_config" <<CONFIG
Port $ssh_port
ListenAddress 127.0.0.1
HostKey $base/host_key
PidFile $base/sshd.pid
AuthorizedKeysFile .ssh/authorized_keys
AuthenticationMethods publickey
PasswordAuthentication no
KbdInteractiveAuthentication no
PermitRootLogin no
UsePAM no
AllowUsers $server
AllowTcpForwarding yes
GatewayPorts no
Subsystem sftp internal-sftp
CONFIG
/usr/bin/sshd -t -f "$base/sshd_config"
/usr/bin/sshd -D -e -f "$base/sshd_config" >"$base/sshd.log" 2>&1 &
sshd_pid=$!
mkdir "$base/http"
printf 'kwiNG forwarding fixture\n' > "$base/http/index.html"
python3 -m http.server "$service_port" --bind 127.0.0.1 --directory "$base/http" >"$base/http.log" 2>&1 &
http_pid=$!
# Run through the real ssh client, KIO SFTP worker, and an isolated D-Bus session. No production hosts or existing credentials.
runuser -u "$client" -- env HOME="$client_home"   KWI_LIVE_ALIAS=kwi-live-fixture KWI_LIVE_SFTP="$server@127.0.0.1" KWI_LIVE_SSH_PORT="$ssh_port"   KWI_LIVE_PATH="$server_home/fixture" KWI_LIVE_PROJECT="$server_home/$project_name" KWI_LIVE_FORWARD_PORT="$local_port" KWI_LIVE_REVERSE_PORT="$reverse_port"   KWI_LIVE_SERVICE_PORT="$service_port" KWI_LIVE_BIN="$test_bin" QT_QPA_PLATFORM=offscreen XDG_RUNTIME_DIR="$client_home/runtime" XDG_DATA_DIRS=/usr/local/share:/usr/share LD_LIBRARY_PATH="$test_bin" ssh-agent /bin/bash -eu -c '
    cd "$HOME"
    unset http_proxy https_proxy all_proxy HTTP_PROXY HTTPS_PROXY ALL_PROXY no_proxy NO_PROXY
    ssh-add "$HOME/.ssh/id_ed25519"
    for attempt in {1..10}; do
      if ssh -o ConnectTimeout=2 "$KWI_LIVE_ALIAS" true; then break; fi
      sleep 1
    done
    ssh "$KWI_LIVE_ALIAS" true
    dbus-run-session -- timeout 150s "$KWI_LIVE_BIN/sessionmodeltest" liveRemoteWorkflows
  ' || { cat "$base/sshd.log" >&2; exit 1; }
