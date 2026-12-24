#!/usr/bin/env python3
"""kwiNG opaque encrypted-package relay. TLS required, no decrypted profiles."""
# SPDX-License-Identifier: GPL-3.0-only
import argparse
import contextlib
import hashlib
import hmac
import json
import os
import re
import secrets
import sqlite3
import ssl
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

MAX_PACKAGE = 2 * 1024 * 1024 + 52
MAX_ITEMS = 256
MAX_TEAM_BYTES = 64 * 1024 * 1024
MAX_REVISION = 128 * 1024 + 64
MAX_REVISIONS = 1024
MAX_AUDIT_ROWS = 10000
MAX_ADMIN_PAGE = 200
REVISION = re.compile(r"kwi-live-a-[0-9a-f]{32}-[0-9a-f]{32}\.kwisync\Z")
PROFILE_PATH = re.compile(r"/v1/teams/([a-z0-9][a-z0-9-]{0,63})/profile-revisions(?:/(kwi-live-a-[0-9a-f]{32}-[0-9a-f]{32}\.kwisync))?\Z")
TEAM = re.compile(r"[a-z0-9][a-z0-9-]{0,63}\Z")
ID = re.compile(r"[0-9a-f]{64}\Z")
MEMBER_ID = re.compile(r"[0-9a-f]{32}\Z")
TOKEN = re.compile(r"([0-9a-f]{32})\.([0-9a-f]{64})\Z")
PATH = re.compile(r"/v1/teams/([a-z0-9][a-z0-9-]{0,63})/packages(?:/([0-9a-f]{64}))?\Z")


def connection(path):
    db = sqlite3.connect(path, timeout=5)
    db.execute("PRAGMA foreign_keys=ON")
    return contextlib.closing(db)


def initialize(path):
    os.umask(0o077)
    with connection(path) as db, db:
        db.executescript("""
            CREATE TABLE IF NOT EXISTS teams(id TEXT PRIMARY KEY);
            CREATE TABLE IF NOT EXISTS members(
                id TEXT PRIMARY KEY, team TEXT NOT NULL REFERENCES teams(id),
                label TEXT NOT NULL, digest BLOB NOT NULL,
                role TEXT CHECK(role IN ('reader','writer')) NOT NULL,
                expires INTEGER NOT NULL, revoked INTEGER NOT NULL DEFAULT 0);
            CREATE TABLE IF NOT EXISTS packages(
                team TEXT NOT NULL REFERENCES teams(id), id TEXT NOT NULL,
                created INTEGER NOT NULL, uploader TEXT NOT NULL,
                bytes BLOB NOT NULL, PRIMARY KEY(team,id));
            CREATE TABLE IF NOT EXISTS profile_revisions(
                team TEXT NOT NULL REFERENCES teams(id), name TEXT NOT NULL,
                digest TEXT NOT NULL, bytes BLOB NOT NULL,
                PRIMARY KEY(team,name));
            CREATE TABLE IF NOT EXISTS audit_events(
                seq INTEGER PRIMARY KEY AUTOINCREMENT, created INTEGER NOT NULL,
                team TEXT NOT NULL REFERENCES teams(id), kind TEXT NOT NULL,
                member TEXT, object TEXT, bytes INTEGER);
            CREATE INDEX IF NOT EXISTS audit_team_seq ON audit_events(team,seq DESC);
        """)


def backup(path, destination):
    """Online consistent SQLite backup; never overwrite an existing snapshot."""
    if not os.path.isfile(path):
        raise ValueError("Backup source does not exist")
    if os.path.realpath(path) == os.path.realpath(destination):
        raise ValueError("Backup destination must differ from the source")
    fd = os.open(destination, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
    os.close(fd)
    try:
        with connection(path) as source, connection(destination) as target:
            source.backup(target, pages=128, sleep=0.05)
            if target.execute("PRAGMA integrity_check").fetchall() != [("ok",)]:
                raise ValueError("Backup integrity check failed")
        with open(destination, "rb") as snapshot:
            os.fsync(snapshot.fileno())
    except BaseException:
        os.unlink(destination)
        raise


def audit_event(db, team, kind, member=None, object_id=None, size=None):
    """Bounded local operational metadata, never bearer secrets or plaintext."""
    cursor = db.execute(
        "INSERT INTO audit_events(created,team,kind,member,object,bytes) VALUES(?,?,?,?,?,?)",
        (int(time.time()), team, kind, member, object_id, size))
    db.execute("DELETE FROM audit_events WHERE seq<=?", (cursor.lastrowid - MAX_AUDIT_ROWS,))


def _insert_member(db, team, label, role, days):
    ident = secrets.token_hex(16)
    token = ident + "." + secrets.token_hex(32)
    db.execute("INSERT INTO members(id,team,label,digest,role,expires) VALUES(?,?,?,?,?,?)",
               (ident, team, label, hashlib.sha256(token.encode()).digest(),
                role, int(time.time()) + 86400 * days))
    return token


def issue(path, team, label, role, days):
    if not TEAM.fullmatch(team) or role not in ("reader", "writer") or not (1 <= days <= 365):
        raise ValueError("Invalid team, role or lifetime")
    if not label or len(label) > 80 or any(ord(ch) < 32 or 127 <= ord(ch) <= 159 or ord(ch) in (0x061C, 0x200E, 0x200F) or 0x202A <= ord(ch) <= 0x202E or 0x2066 <= ord(ch) <= 0x2069 for ch in label):
        raise ValueError("A printable member label is required")
    with connection(path) as db, db:
        db.execute("BEGIN IMMEDIATE")
        db.execute("INSERT OR IGNORE INTO teams VALUES(?)", (team,))
        token = _insert_member(db, team, label, role, days)
        audit_event(db, team, "member-issued", token.split(".")[0])
    return token


def revoke_member(path, ident):
    if not MEMBER_ID.fullmatch(ident):
        raise ValueError("Invalid member ID")
    with connection(path) as db, db:
        db.execute("BEGIN IMMEDIATE")
        row = db.execute("SELECT team,revoked FROM members WHERE id=?", (ident,)).fetchone()
        if not row:
            raise ValueError("Unknown member")
        if row[1]:
            return False
        db.execute("UPDATE members SET revoked=1 WHERE id=?", (ident,))
        audit_event(db, row[0], "member-revoked", ident)
    return True


def rotate_member(path, ident, days):
    """Replace one device bearer atomically; never elevate its role or team."""
    if not MEMBER_ID.fullmatch(ident) or not 1 <= days <= 365:
        raise ValueError("Invalid member ID or lifetime")
    with connection(path) as db, db:
        db.execute("BEGIN IMMEDIATE")
        row = db.execute("SELECT team,label,role,revoked FROM members WHERE id=?", (ident,)).fetchone()
        if not row or row[3]:
            raise ValueError("Unknown or already revoked member; issue a separately reviewed grant instead")
        token = _insert_member(db, row[0], row[1], row[2], days)
        db.execute("UPDATE members SET revoked=1 WHERE id=?", (ident,))
        audit_event(db, row[0], "member-rotated", ident, token.split(".")[0])
    return token


def _team_exists(db, team):
    if not TEAM.fullmatch(team) or not db.execute("SELECT 1 FROM teams WHERE id=?", (team,)).fetchone():
        raise ValueError("Unknown team")


def _page_size(limit):
    if not 1 <= limit <= MAX_ADMIN_PAGE:
        raise ValueError(f"Page size must be 1–{MAX_ADMIN_PAGE}")


def member_inventory(path, team, limit=50, after=None):
    _page_size(limit)
    if after is not None and not MEMBER_ID.fullmatch(after):
        raise ValueError("Invalid member cursor")
    with connection(path) as db:
        _team_exists(db, team)
        rows = db.execute("SELECT id,label,role,expires,revoked FROM members WHERE team=? AND id>? ORDER BY id LIMIT ?",
                          (team, after or "", limit + 1)).fetchall()
    now = int(time.time())
    return {"team": team, "members": [
        {"id": ident, "label": label, "role": role, "expires": expires,
         "state": "revoked" if revoked else "expired" if expires <= now else "active"}
        for ident, label, role, expires, revoked in rows[:limit]],
        "next": rows[limit - 1][0] if len(rows) > limit else None}


def team_status(path, team):
    with connection(path) as db:
        _team_exists(db, team)
        now = int(time.time())
        members = db.execute("""SELECT
            coalesce(sum(CASE WHEN revoked=0 AND expires>? THEN 1 ELSE 0 END),0),
            coalesce(sum(CASE WHEN revoked=0 AND expires<=? THEN 1 ELSE 0 END),0),
            coalesce(sum(CASE WHEN revoked<>0 THEN 1 ELSE 0 END),0)
            FROM members WHERE team=?""", (now, now, team)).fetchone()
        packages = db.execute("SELECT count(*),coalesce(sum(length(bytes)),0) FROM packages WHERE team=?", (team,)).fetchone()
        revisions = db.execute("SELECT count(*),coalesce(sum(length(bytes)),0) FROM profile_revisions WHERE team=?", (team,)).fetchone()
        audit = db.execute("SELECT count(*),min(created),max(created) FROM audit_events WHERE team=?", (team,)).fetchone()
    return {"team": team, "members": dict(zip(("active", "expired", "revoked"), members)),
            "packages": {"count": packages[0], "bytes": packages[1], "max_count": MAX_ITEMS, "max_bytes": MAX_TEAM_BYTES},
            "profile_revisions": {"count": revisions[0], "bytes": revisions[1], "max_count": MAX_REVISIONS, "max_bytes": MAX_TEAM_BYTES},
            "retained_audit": {"count": audit[0], "oldest": audit[1], "latest": audit[2], "global_max_rows": MAX_AUDIT_ROWS}}


def audit_inventory(path, team, limit=50, before=None):
    _page_size(limit)
    if before is not None and (not isinstance(before, int) or not 1 <= before <= 2**63-1):
        raise ValueError("Invalid audit cursor")
    with connection(path) as db:
        _team_exists(db, team)
        rows = db.execute("""SELECT seq,created,kind,member,object,bytes FROM audit_events
            WHERE team=? AND seq<? ORDER BY seq DESC LIMIT ?""", (team, before or 2**63-1, limit+1)).fetchall()
    fields = ("seq", "created", "kind", "member", "object", "bytes")
    return {"team": team, "events": [dict(zip(fields, row)) for row in rows[:limit]],
            "next": rows[limit-1][0] if len(rows)>limit else None}


def remove_package(path, team, ident):
    if not TEAM.fullmatch(team) or not ID.fullmatch(ident):
        raise ValueError("Invalid package identity")
    with connection(path) as db, db:
        db.execute("BEGIN IMMEDIATE")
        _team_exists(db, team)
        removed = db.execute("DELETE FROM packages WHERE team=? AND id=?", (team, ident)).rowcount
        if removed:
            audit_event(db, team, "package-removed", object_id=ident)
    return bool(removed)


def authorize(db, team, token):
    match = TOKEN.fullmatch(token)
    if not match:
        return None
    row = db.execute("SELECT team,label,digest,role,expires,revoked FROM members WHERE id=?", (match[1],)).fetchone()
    if not row or not hmac.compare_digest(row[2], hashlib.sha256(token.encode()).digest()):
        return None
    if row[0] != team or row[4] <= int(time.time()) or row[5]:
        return None
    return row[1], row[3]


def publish(db, team, token, payload):
    """Only a bounded versioned ciphertext envelope is admitted."""
    if not (52 < len(payload) <= MAX_PACKAGE) or not payload.startswith(b"KWISYNC1"):
        return 400, None
    ident = hashlib.sha256(payload).hexdigest()
    db.execute("BEGIN IMMEDIATE")
    member = authorize(db, team, token)
    if member is None or member[1] != "writer":
        db.rollback()
        return 403, None
    label = member[0]
    if db.execute("SELECT 1 FROM packages WHERE team=? AND id=?", (team, ident)).fetchone():
        db.commit()
        return 200, ident
    count, size = db.execute("SELECT count(*),coalesce(sum(length(bytes)),0) FROM packages WHERE team=?", (team,)).fetchone()
    if count >= MAX_ITEMS or size + len(payload) > MAX_TEAM_BYTES:
        db.rollback()
        return 507, None
    db.execute("INSERT INTO packages VALUES(?,?,?,?,?)", (team, ident, int(time.time()), label, payload))
    audit_event(db, team, "package-published", token.split(".")[0], ident, len(payload))
    db.commit()
    return 201, ident


def publish_revision(db, team, token, name, payload):
    """Immutable, separately bounded opaque profile DAG objects."""
    if not REVISION.fullmatch(name) or not (52 < len(payload) <= MAX_REVISION) or not payload.startswith(b"KWISYNC1"):
        return 400, None
    digest = hashlib.sha256(payload).hexdigest()
    db.execute("BEGIN IMMEDIATE")
    member = authorize(db, team, token)
    if member is None or member[1] != "writer":
        db.rollback()
        return 403, None
    current = db.execute("SELECT digest FROM profile_revisions WHERE team=? AND name=?", (team, name)).fetchone()
    if current:
        db.commit()
        return (200, digest) if hmac.compare_digest(current[0], digest) else (409, None)
    count, size = db.execute("SELECT count(*),coalesce(sum(length(bytes)),0) FROM profile_revisions WHERE team=?", (team,)).fetchone()
    if count >= MAX_REVISIONS or size + len(payload) > MAX_TEAM_BYTES:
        db.rollback()
        return 507, None
    db.execute("INSERT INTO profile_revisions VALUES(?,?,?,?)", (team, name, digest, payload))
    audit_event(db, team, "revision-published", token.split(".")[0], digest, len(payload))
    db.commit()
    return 201, digest


class Relay(ThreadingHTTPServer):
    daemon_threads = True
    request_queue_size = 16

    def __init__(self, address, database):
        self.database = database
        self.slots = threading.BoundedSemaphore(16)
        super().__init__(address, Handler)

    def handle_error(self, request, client_address):
        # Avoid logging member/client information from connection failures.
        return

    def get_request(self):
        sock, addr = super().get_request()
        sock.settimeout(10)
        return sock, addr

    def process_request(self, request, client_address):
        if not self.slots.acquire(blocking=False):
            self.shutdown_request(request)
            return
        try:
            super().process_request(request, client_address)
        except BaseException:
            self.slots.release()
            raise

    def process_request_thread(self, request, client_address):
        try:
            super().process_request_thread(request, client_address)
        finally:
            self.slots.release()


class Handler(BaseHTTPRequestHandler):
    server_version = "kwiNG-relay/1"
    sys_version = ""

    def log_message(self, _format, *args):
        # Never log Authorization headers, URLs, tokens, bodies or client identities.
        return

    def response(self, status, payload, content_type="application/json"):
        if not isinstance(payload, bytes):
            payload = json.dumps(payload, separators=(",", ":")).encode()
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(payload)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("Connection", "close")
        self.end_headers()
        self.close_connection = True
        self.wfile.write(payload)

    def relay_request(self, write=False):
        match = PATH.fullmatch(self.path)
        if not match:
            self.response(404, {"error": "not found"})
            return
        token = self.headers.get("Authorization", "")
        token = token[7:] if token.startswith("Bearer ") else ""
        try:
            with connection(self.server.database) as db:
                member = authorize(db, match[1], token)
                if member is None:
                    self.response(401, {"error": "unauthorized"})
                    return
                if write:
                    if member[1] != "writer" or match[2]:
                        self.response(403, {"error": "not permitted"})
                        return
                    if self.headers.get("Transfer-Encoding") or len(self.headers.get_all("Content-Length", [])) != 1 or self.headers.get_content_type() != "application/octet-stream":
                        self.response(400, {"error": "unsupported body"})
                        return
                    raw_length = self.headers.get("Content-Length", "")
                    if not re.fullmatch(r"[0-9]{1,8}", raw_length) or not (52 < int(raw_length) <= MAX_PACKAGE):
                        self.response(413, {"error": "invalid package size"})
                        return
                    data = self.rfile.read(int(raw_length))
                    if len(data) != int(raw_length):
                        self.response(400, {"error": "incomplete package"})
                        return
                    # Recheck revocation after accepting the bounded body.
                    member = authorize(db, match[1], token)
                    if member is None or member[1] != "writer":
                        self.response(401, {"error": "unauthorized"})
                        return
                    status, ident = publish(db, match[1], token, data)
                    self.response(status, {"id": ident} if ident else {"error": "package rejected"})
                elif match[2]:
                    row = db.execute("SELECT bytes FROM packages WHERE team=? AND id=?", (match[1], match[2])).fetchone()
                    if row:
                        self.response(200, row[0], "application/octet-stream")
                    else:
                        self.response(404, {"error": "not found"})
                else:
                    rows = db.execute("SELECT id,length(bytes),created,uploader FROM packages WHERE team=? ORDER BY created DESC,id LIMIT ?",
                                      (match[1], MAX_ITEMS)).fetchall()
                    self.response(200, {"version": 1, "role": member[1], "packages": [
                        {"id": row[0], "size": row[1], "created": row[2], "uploader": row[3]} for row in rows]})
        except (sqlite3.Error, OSError, TimeoutError):
            try:
                self.response(503, {"error": "relay unavailable"})
            except OSError:
                pass

    def profile_request(self, match, write=False):
        team, name = match.groups()
        token = self.headers.get("Authorization", "")
        token = token[7:] if token.startswith("Bearer ") else ""
        try:
            with connection(self.server.database) as db:
                member = authorize(db, team, token)
                if member is None:
                    self.response(401, {"error": "unauthorized"})
                    return
                if write:
                    if member[1] != "writer" or not name:
                        self.response(403, {"error": "not permitted"})
                        return
                    length = self.headers.get("Content-Length", "")
                    if self.headers.get("Transfer-Encoding") or len(self.headers.get_all("Content-Length", [])) != 1 or self.headers.get_content_type() != "application/octet-stream":
                        self.response(400, {"error": "unsupported body"})
                        return
                    if not re.fullmatch(r"[0-9]{1,8}", length) or not (52 < int(length) <= MAX_REVISION):
                        self.response(413, {"error": "invalid revision size"})
                        return
                    payload = self.rfile.read(int(length))
                    if len(payload) != int(length):
                        self.response(400, {"error": "incomplete revision"})
                        return
                    status, digest = publish_revision(db, team, token, name, payload)
                    self.response(status, {"digest": digest} if digest else {"error": "revision rejected"})
                elif name:
                    row = db.execute("SELECT bytes FROM profile_revisions WHERE team=? AND name=?", (team, name)).fetchone()
                    self.response(200, row[0], "application/octet-stream") if row else self.response(404, {"error": "not found"})
                else:
                    rows = db.execute("SELECT name,digest,length(bytes) FROM profile_revisions WHERE team=? ORDER BY name LIMIT ?", (team, MAX_REVISIONS)).fetchall()
                    self.response(200, {"version": 1, "role": member[1], "revisions": [
                        {"name": row[0], "digest": row[1], "size": row[2]} for row in rows]})
        except (sqlite3.Error, OSError, TimeoutError):
            try:
                self.response(503, {"error": "relay unavailable"})
            except OSError:
                pass

    def do_GET(self):
        if self.path == "/healthz":
            try:
                with connection(self.server.database) as db:
                    db.execute("SELECT count(*) FROM teams").fetchone()
                self.response(200, {"status": "ok"})
            except sqlite3.Error:
                self.response(503, {"status": "unavailable"})
            return
        profile = PROFILE_PATH.fullmatch(self.path)
        if profile:
            self.profile_request(profile)
        else:
            self.relay_request()

    def do_POST(self):
        profile = PROFILE_PATH.fullmatch(self.path)
        if profile:
            self.profile_request(profile, write=True)
        else:
            self.relay_request(write=True)


def tls_server(database, host, port, cert, key):
    relay = Relay((host, port), database)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.minimum_version = ssl.TLSVersion.TLSv1_2
    context.load_cert_chain(cert, key)
    # Wrap accepted sockets rather than doing a blocking TLS handshake in accept.
    original = relay.get_request

    def accept_tls():
        sock, address = original()
        return context.wrap_socket(sock, server_side=True, do_handshake_on_connect=False), address

    relay.get_request = accept_tls
    return relay


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--db", required=True, help="Private SQLite database path")
    sub = parser.add_subparsers(dest="command", required=True)
    grant = sub.add_parser("issue", help="Create a team/member; print bearer once")
    grant.add_argument("--team", required=True)
    grant.add_argument("--label", required=True)
    grant.add_argument("--role", choices=["reader", "writer"], required=True)
    grant.add_argument("--days", type=int, default=30)
    revoke = sub.add_parser("revoke")
    revoke.add_argument("--member", required=True, help="First 32 hex characters of bearer")
    rotate = sub.add_parser("rotate-member", help="Atomically revoke a device bearer and issue a replacement with the same team and role")
    rotate.add_argument("--member", required=True)
    rotate.add_argument("--days", type=int, default=30)
    rotate.add_argument("--confirm-revoke", action="store_true", required=True)
    status = sub.add_parser("status", help="Inspect one team's membership and storage quotas")
    status.add_argument("--team", required=True)
    inventory = sub.add_parser("members", help="List non-secret device grant metadata")
    inventory.add_argument("--team", required=True)
    inventory.add_argument("--limit", type=int, default=50)
    inventory.add_argument("--after")
    audit = sub.add_parser("audit", help="List bounded retained local operational metadata (newest first)")
    audit.add_argument("--team", required=True)
    audit.add_argument("--limit", type=int, default=50)
    audit.add_argument("--before", type=int)
    prune = sub.add_parser("remove-package")
    prune.add_argument("--team", required=True)
    prune.add_argument("--id", required=True)
    serve = sub.add_parser("serve")
    serve.add_argument("--host", default="127.0.0.1")
    serve.add_argument("--port", type=int, default=9443)
    serve.add_argument("--cert", required=True)
    serve.add_argument("--key", required=True)
    sub.add_parser("init")
    snapshot = sub.add_parser("backup", help="Create and integrity-check a new online snapshot")
    snapshot.add_argument("--destination", required=True)
    args = parser.parse_args()
    os.umask(0o077)
    try:
        if args.command not in ("init", "issue", "serve") and not os.path.isfile(args.db):
            raise ValueError("Existing relay database is required")
        if args.command != "backup":
            initialize(args.db)
        if args.command == "issue":
            print(issue(args.db, args.team, args.label, args.role, args.days))
        elif args.command == "revoke":
            revoke_member(args.db, args.member)
        elif args.command == "rotate-member":
            print(rotate_member(args.db, args.member, args.days))
        elif args.command == "status":
            print(json.dumps(team_status(args.db, args.team), indent=2))
        elif args.command == "members":
            print(json.dumps(member_inventory(args.db, args.team, args.limit, args.after), indent=2))
        elif args.command == "audit":
            print(json.dumps(audit_inventory(args.db, args.team, args.limit, args.before), indent=2))
        elif args.command == "remove-package":
            remove_package(args.db, args.team, args.id)
        elif args.command == "backup":
            backup(args.db, args.destination)
        elif args.command == "serve":
            with tls_server(args.db, args.host, args.port, args.cert, args.key) as relay:
                relay.serve_forever()
    except ValueError as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
