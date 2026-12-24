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
