# Local-agent production deployment
No paid service is provisioned. On an existing Linux systemd host, allocate a
DNS name and public TLS certificate (or a trusted private CA for tailnet-only
access). Reserve disk for the database and its backups; per-team quotas do not
limit aggregate disk usage. Restrict ingress to approved clients. Never expose
the loopback backend directly.

1. Create a dedicated system account/group `kwing-relay` with no login.
   Install `server.py` and `deploy/backup_daily.py` root-owned, mode 0644 in
   `/opt/kwing-relay`; install the three unit files into `/etc/systemd/system`.
2. Place the backend chain and key into root-only `/etc/kwing-relay/tls/` as
   `cert.pem` and `key.pem`. The server uses systemd's private credential
   directory. Restart on certificate renewal. The certificate SAN must match
   the reverse proxy configuration.
3. Run `systemctl daemon-reload`, then
   `systemctl enable --now kwing-relay.service kwing-relay-backup.timer`.
   Confirm `systemctl status` and TLS with
   `curl --cacert /path/to/backend-ca.pem --resolve relay.internal:9443:127.0.0.1 https://relay.internal:9443/healthz`.
4. Configure an existing HTTPS reverse proxy. The Caddy example keeps TLS on
   both hops, verifies the backend, and constrains request bodies. Apply
   deployment-specific connection/rate limits at the edge; omit access logs
   or redact Authorization and team/package identifiers. Validate with
   `caddy validate --config /etc/caddy/Caddyfile` before reloading.
5. Issue each member's short-lived reader/writer grant using
   `sudo -u kwing-relay python3 -I /opt/kwing-relay/server.py --db /var/lib/kwing-relay/relay.db issue --team engineering --label workstation1 --role writer --days 30`.
   Deliver bearer and encryption passphrase via separate secure channels.
6. Verify the public HTTPS health endpoint, actual client send/download,
   reader denial, revoked bearer, and TLS failure for an untrusted issuer.
   Monitor health, certificate expiry, disk, backup timer and backup age.
7. Trigger `systemctl start kwing-relay-backup.service`. Copy verified
   snapshots to an independently encrypted off-host backup; the database
   includes member digests and ciphertext. Restore rehearsal: stop a staging
   relay, restore a snapshot as its DB with mode 0600 and correct owner,
   start it, test TLS and authorized reads. Never overwrite live DB files
   during a running service. Revoke any grants restored from an old snapshot.

Acceptance: signed-off backup restore, connection/rate limits, external
monitoring, certificate renewal, access controls and real client smoke test.
Only after those pass is the deployment qualified. This service carries
encrypted team packages; interactive terminal sharing remains separate over
the reviewed SSH transport.


### Account-wide profile synchronization
Upgrade the same service and database; initialize() adds the separate immutable
profile_revisions table in place. Always take a verified online backup before
upgrading. Use one dedicated relay team per account/trust domain. Issue separate
writer grants for each device; reader tokens cannot modify the revision graph.
In kwiNG, choose Encrypted Team Workflows → Synchronize all profiles & recover
devices. Use the identical HTTPS origin and team name on each device (the origin
is included in routing-key derivation). Keep the long independent recovery
passphrase in a private password manager/secure offline backup. The passphrase and bearer remain in memory by default; enabling remembered
account synchronization stores them in the native operating-system keychain,
not plaintext settings. Losing the passphrase makes prior
ciphertext unrecoverable; issue a fresh token if a device is lost, revoke the old
token, and rotate to a new reviewed account if the passphrase was compromised.

Initial connection lists and authenticates the complete bounded revision graph.
Recovery of new profiles is individually reviewed; independent edits to existing
profiles are merged, competing edits stay unresolved until selected by the user.
Local environment, credentials and deletions do not propagate. Back up the
whole database: it contains both package and account revision tables. Each team
has an independent 1024-revision / 64 MiB account-history quota (in addition to
the old package quota); no silent pruning or destructive history compaction.
When approaching quota, export/review current profiles, create a fresh dedicated
team and recovery secret, and retain the old database as an encrypted archive.


### Executable installation/upgrade on the approved host
After setting up the existing backend TLS chain and key in the paths above,
run from a verified checkout:
```sh
sudo bash services/team-sync/deploy/install.sh --backend-name relay.internal --ca /absolute/path/to/backend-ca.pem
sudo bash services/team-sync/deploy/install.sh --backend-name relay.internal --ca /absolute/path/to/backend-ca.pem --apply
```
The first invocation is preflight only. The second creates or upgrades the
dedicated service account, verifies and snapshots any existing database,
installs the root-owned service files, validates units, tests loopback TLS
health and runs the backup service. A failed installation attempts to restore
prior binaries and unit files. It preserves the database and a separate online
backup rather than automatically undoing database changes. Existing certificates,
DNS, ingress, edge proxy and membership grants remain under the operator's
control. Run the public-proxy and multi-device smoke tests before accepting
production deployment.

### Routine grant administration

Run the documented `status`, `members`, `audit` and `rotate-member` commands
from the service host as the database owner. This does not expose an additional
network administration endpoint. Keep replacement bearer output out of logs and
shell transcripts, and hand it to the intended device through an approved
secret channel. See [operator commands](../README.md#local-operator-inventory-and-rotation).
The bounded local audit is operational metadata, not an immutable compliance log.
