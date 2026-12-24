# Self-hosted encrypted team relay

This service stores opaque kwiNG **KWISYNC1** encrypted packages. It never decrypts
them and does not receive their passphrases. Clients list/download immutable blobs,
review the decrypted contents locally, and choose whether to apply. Upload IDs are
SHA-256 of ciphertext. Each member has a separate revocable, expiring bearer with
reader or writer permission; cross-team and reader uploads are rejected. A relay
operator can see uploader labels, timing, package sizes and ciphertext; it cannot
read authenticated encrypted content without the independent passphrase.

Run Python 3.10+ with a private directory/database and a certificate trusted by
client operating systems. Do not expose an unencrypted HTTP endpoint.

```sh
umask 077
mkdir -p "$HOME/.local/share/kwing-relay"
DB="$HOME/.local/share/kwing-relay/relay.db"
python3 server.py --db "$DB" init
python3 server.py --db "$DB" issue --team engineering --label workstation1 --role writer --days 30
python3 server.py --db "$DB" issue --team engineering --label reviewer --role reader --days 30
python3 server.py --db "$DB" serve --host 127.0.0.1 --port 9443 --cert /path/relay-cert.pem --key /path/relay-key.pem
```

The issued bearer appears once; enter it into **Encrypted Team Workflows → Team
relay**. The origin must be HTTPS and use a certificate verified by the system.
Use a secure reverse proxy or explicitly configured interface/firewall if the
relay is reachable remotely. Do not disable TLS certificate verification. Use a
separate channel for encryption passphrases. Store the bearer in an approved credential vault. The manual package relay
dialog keeps it only in memory and clears it on close. The separate account
synchronization workflow can remember credentials through the native keychain
when explicitly enabled.

Use `revoke --member <first-32-hex-characters>` to remove future server access,
or `remove-package --team engineering --id <ciphertext-sha256>` to remove an old
package. Revocation does not delete previously downloaded ciphertext or change
existing encryption passphrases. Rotate passphrases and issue new packages if a
member leaves. The server enforces per-team 256-item and 64 MiB quotas, immutable
content IDs and bounded requests. Archive/prune deliberately. Back up the
database and certificate using your own protected process.


## Local operator inventory and rotation

Run these commands with access to the private relay database, not over HTTP:

```sh
python3 server.py --db "$DB" status --team engineering
python3 server.py --db "$DB" members --team engineering --limit 50
python3 server.py --db "$DB" audit --team engineering --limit 50
python3 server.py --db "$DB" rotate-member --member DEVICE_ID --days 30 --confirm-revoke
```

The first three return JSON with counts, quota usage, opaque device IDs,
roles, expiration times, states and bounded operational events. Use the
returned `next` cursor as `--after` for member pages or `--before` for
audit pages. Rotation atomically replaces an active or expired non-revoked
grant with the same label, team and permission; the old bearer stops
authorizing requests as soon as the database transaction commits. Transfer the
replacement bearer securely to the intended device. A deliberately revoked
device instead needs a separately reviewed grant. Neither replacement nor
revocation changes the encryption passphrase or erases downloaded ciphertext.

The audit retains up to 10,000 events across all teams, including grant issue,
rotation, revocation, new ciphertext publication and package removal. Existing
databases migrate automatically; historical events are not reconstructed.
Duplicate publications and repeat revocations do not add events. The audit
does not retain bearer tokens, labels, IPs or plaintext, and is neither
tamper-evident nor a complete access log. Operators should protect and back up
the database, monitor quota/retention and use host-level operational monitoring
where longer or independently protected records are needed.

```sh
PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -s . -v
```

Tests spin up actual TLS with a throwaway certificate, issue separate scoped
grants, verify reader/write denial, cross-team isolation, ciphertext download,
content-addressed deduplication, and revocation. This is a deployable source
service, not a provisioned public deployment, user directory, SSO or team
key-management infrastructure. Deployment, TLS termination/reverse-proxy
hardening, availability/backup monitoring, independent security review and
device-level key rotation remain operator responsibilities.

Production local-agent deployment: [systemd, backup and reverse proxy handoff](deploy/README.md).
