# SPDX-License-Identifier: GPL-3.0-only
import hashlib
import http.client
import json
import os
import ssl
import subprocess
import sys
import tempfile
import threading
import unittest
from unittest.mock import patch
import time
from pathlib import Path
import server


class RelayTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.db = os.path.join(self.temp.name, "relay.db")
        server.initialize(self.db)
        self.writer = server.issue(self.db, "alpha", "Writer", "writer", 1)
        self.reader = server.issue(self.db, "alpha", "Reader", "reader", 1)
        self.other = server.issue(self.db, "beta", "Other", "writer", 1)
        self.envelope = b"KWISYNC1" + os.urandom(128)

    def tearDown(self):
        self.temp.cleanup()

    def test_acl_and_revocation(self):
        with server.connection(self.db) as db:
            self.assertIsNone(server.authorize(db, "beta", self.writer))
            self.assertEqual(server.publish(db, "alpha", self.reader, self.envelope), (403, None))
            self.assertEqual(server.publish(db, "alpha", self.writer, b"plaintext"), (400, None))
            code, ident = server.publish(db, "alpha", self.writer, self.envelope)
            self.assertEqual(code, 201)
            self.assertEqual(ident, hashlib.sha256(self.envelope).hexdigest())
            self.assertEqual(server.publish(db, "alpha", self.writer, self.envelope), (200, ident))
            with db:
                db.execute("UPDATE members SET revoked=1 WHERE id=?", (self.writer.split(".")[0],))
            self.assertEqual(server.publish(db, "alpha", self.writer, self.envelope), (403, None))

    def test_operator_inventory_rotation_and_audit(self):
        old_id = self.writer.split(".")[0]
        first = server.member_inventory(self.db, "alpha", 1)
        second = server.member_inventory(self.db, "alpha", 1, first["next"])
        self.assertIsNone(second["next"])
        self.assertEqual({first["members"][0]["id"], second["members"][0]["id"]},
                         {old_id, self.reader.split(".")[0]})
        self.assertEqual(server.team_status(self.db, "alpha")["members"],
                         {"active": 2, "expired": 0, "revoked": 0})
        command = [sys.executable, str(Path(server.__file__)), "--db", self.db]
        cli_members = subprocess.run(command + ["members", "--team", "alpha"],
                                     check=True, capture_output=True, text=True)
        self.assertEqual(json.loads(cli_members.stdout), server.member_inventory(self.db, "alpha"))
        denied = subprocess.run(command + ["rotate-member", "--member", old_id],
                                capture_output=True)
        self.assertNotEqual(denied.returncode, 0)
        with server.connection(self.db) as db:
            self.assertEqual(server.authorize(db, "alpha", self.writer), ("Writer", "writer"))
            db.execute("UPDATE members SET expires=0 WHERE id=?", (old_id,))
            db.commit()
        self.assertEqual(server.team_status(self.db, "alpha")["members"]["expired"], 1)
        replacement = subprocess.run(command + ["rotate-member", "--member", old_id,
                                     "--days", "2", "--confirm-revoke"],
                                     check=True, capture_output=True, text=True).stdout.strip()
        new_id = replacement.split(".")[0]
        self.assertNotEqual(old_id, new_id)
        with server.connection(self.db) as db:
            self.assertIsNone(server.authorize(db, "alpha", self.writer))
            self.assertIsNone(server.authorize(db, "beta", replacement))
            self.assertEqual(server.authorize(db, "alpha", replacement), ("Writer", "writer"))
            self.assertEqual(server.publish(db, "alpha", self.writer, self.envelope), (403, None))
            code, ident = server.publish(db, "alpha", replacement, self.envelope)
            self.assertEqual(code, 201)
            self.assertEqual(server.publish(db, "alpha", replacement, self.envelope), (200, ident))
            name = "kwi-live-a-" + "a" * 32 + "-" + "b" * 32 + ".kwisync"
            self.assertEqual(server.publish_revision(db, "alpha", replacement, name, self.envelope), (201, ident))
            self.assertEqual(server.publish_revision(db, "alpha", replacement, name, self.envelope), (200, ident))
        self.assertTrue(server.remove_package(self.db, "alpha", ident))
        self.assertFalse(server.remove_package(self.db, "alpha", ident))
        self.assertTrue(server.revoke_member(self.db, new_id))
        self.assertFalse(server.revoke_member(self.db, new_id))
        with self.assertRaises(ValueError):
            server.rotate_member(self.db, old_id, 30)
        status = server.team_status(self.db, "alpha")
        self.assertEqual(status["members"], {"active": 1, "expired": 0, "revoked": 2})
        self.assertEqual(status["packages"]["count"], 0)
        self.assertEqual(status["profile_revisions"]["count"], 1)
        self.assertEqual(status["profile_revisions"]["bytes"], len(self.envelope))
        page = server.audit_inventory(self.db, "alpha", 3)
        events = page["events"]
        while page["next"]:
            page = server.audit_inventory(self.db, "alpha", 3, page["next"])
            events.extend(page["events"])
        self.assertEqual([e["kind"] for e in events], [
            "member-revoked", "package-removed", "revision-published", "package-published",
            "member-rotated", "member-issued", "member-issued"])
        self.assertEqual((events[4]["member"], events[4]["object"]), (old_id, new_id))
        self.assertEqual(events[2]["bytes"], len(self.envelope))
        self.assertEqual(status["retained_audit"]["count"], len(events))
        self.assertEqual(len(server.audit_inventory(self.db, "beta")["events"]), 1)
        visible = json.dumps([events, server.member_inventory(self.db, "alpha"), status])
        for secret in (self.writer, self.reader, replacement, self.other, self.envelope.hex()):
            self.assertNotIn(secret, visible)
        for invalid in (0, 201):
            with self.assertRaises(ValueError):
                server.member_inventory(self.db, "alpha", invalid)
        with self.assertRaises(ValueError):
            server.audit_inventory(self.db, "alpha", before=-1)
        with self.assertRaises(ValueError):
            server.team_status(self.db, "missing")

    def test_audit_migration_and_retention(self):
        with server.connection(self.db) as db, db:
            db.execute("DROP TABLE audit_events")
        server.initialize(self.db)
        self.assertEqual(server.audit_inventory(self.db, "alpha")["events"], [])
        with server.connection(self.db) as db:
            self.assertEqual(server.authorize(db, "alpha", self.writer), ("Writer", "writer"))
        with patch.object(server, "MAX_AUDIT_ROWS", 3):
            recent = [server.issue(self.db, "alpha", f"Device {i}", "reader", 1)
                      for i in range(5)]
            events = server.audit_inventory(self.db, "alpha")["events"]
            self.assertEqual([event["member"] for event in events],
                             [token.split(".")[0] for token in recent[-3:][::-1]])
            with server.connection(self.db) as db:
                self.assertEqual(db.execute("SELECT count(*) FROM audit_events").fetchone()[0], 3)
                self.assertEqual(server.authorize(db, "alpha", self.reader), ("Reader", "reader"))

    def test_online_backup(self):
        with server.connection(self.db) as db:
            code, ident = server.publish(db, "alpha", self.writer, self.envelope)
            self.assertEqual(code, 201)
        snapshot = os.path.join(self.temp.name, "snapshot.db")
        server.backup(self.db, snapshot)
        with server.connection(snapshot) as db:
            self.assertEqual(server.authorize(db, "alpha", self.writer), ("Writer", "writer"))
            self.assertEqual(db.execute("SELECT bytes FROM packages WHERE id=?", (ident,)).fetchone()[0], self.envelope)
        self.assertEqual(os.stat(snapshot).st_mode & 0o777, 0o600)
        with self.assertRaises(FileExistsError):
            server.backup(self.db, snapshot)

    @unittest.skipUnless(os.environ.get("KWI_RELAY_CLIENT_BINARY"), "Qt client not provided")
    def test_qt_client_https(self):
        cert, key = (os.path.join(self.temp.name, name) for name in ("client-cert.pem", "client-key.pem"))
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                        "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost",
                        "-days", "1", "-keyout", key, "-out", cert],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        with server.tls_server(self.db, "127.0.0.1", 0, cert, key) as relay:
            thread = threading.Thread(target=relay.serve_forever, daemon=True)
            thread.start()
            try:
                environ = dict(os.environ, KWI_RELAY_TEST_ORIGIN=f"https://localhost:{relay.server_port}",
                               KWI_RELAY_TEST_WRITER=self.writer, KWI_RELAY_TEST_READER=self.reader,
                               KWI_RELAY_TEST_CERT=cert, QT_QPA_PLATFORM="offscreen")
                subprocess.run([os.environ["KWI_RELAY_CLIENT_BINARY"], "liveTeamRelayClient"],
                               env=environ, check=True, timeout=150)
            finally:
                relay.shutdown()
                thread.join(5)

    @unittest.skipUnless(os.environ.get("KWI_RELAY_CLIENT_BINARY"), "Qt client not provided")
    def test_qt_account_sync_https(self):
        cert, key = (os.path.join(self.temp.name, name) for name in ("account-cert.pem", "account-key.pem"))
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                        "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost",
                        "-days", "1", "-keyout", key, "-out", cert],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        with server.tls_server(self.db, "127.0.0.1", 0, cert, key) as relay:
            thread = threading.Thread(target=relay.serve_forever, daemon=True)
            thread.start()
            try:
                control = Path(self.temp.name) / "coordination"
                control.mkdir()
                command = [os.environ["KWI_RELAY_CLIENT_BINARY"], "liveAccountProfileSync"]
                def environment(stage):
                    token = server.issue(self.db, "alpha", stage, "writer", 1)
                    return dict(os.environ, KWI_RELAY_TEST_ORIGIN=f"https://localhost:{relay.server_port}",
                                KWI_RELAY_TEST_WRITER=token, KWI_RELAY_TEST_CERT=cert,
                                QT_QPA_PLATFORM="offscreen", KWI_ACCOUNT_STAGE=stage, KWI_ACCOUNT_CONTROL=str(control))
                subprocess.run(command, env=environment("seed"), check=True, timeout=240)
                with server.connection(self.db) as db:
                    baseline = db.execute("SELECT count(*) FROM profile_revisions WHERE team='alpha'").fetchone()[0]
                    self.assertGreaterEqual(baseline, 2)
                stages = ("edit-command", "edit-directory")
                processes = [subprocess.Popen(command, env=environment(stage)) for stage in stages]
                try:
                    deadline = time.monotonic() + 15
                    while not all((control / (stage + ".ready")).exists() for stage in stages):
                        if any(proc.poll() is not None for proc in processes) or time.monotonic() >= deadline:
                            self.fail("independent device recovery did not reach the common base")
                        time.sleep(0.05)
                    # First device publishes the command edit. The other
                    # still holds the previous common base and separately edits
                    # the directory, requiring a real three-way merge.
                    for stage, proc in zip(stages, processes):
                        (control / (stage + ".go")).touch(exist_ok=False)
                        self.assertEqual(proc.wait(timeout=15), 0)
                finally:
                    for proc in processes:
                        if proc.poll() is None:
                            proc.kill()
                        proc.wait()
                subprocess.run(command, env=environment("verify"), check=True, timeout=240)
                with server.connection(self.db) as db:
                    count = db.execute("SELECT count(*) FROM profile_revisions WHERE team='alpha'").fetchone()[0]
                    self.assertGreaterEqual(count, baseline + 2)
            finally:
                relay.shutdown()
                thread.join(5)

    @unittest.skipUnless(os.environ.get("KWI_RELAY_CLIENT_BINARY") and os.environ.get("KWI_QUALIFY_KEYCHAIN"),
                         "Requires Qt client and isolated native credential store")
    def test_qt_remembered_account_https(self):
        cert, key = (os.path.join(self.temp.name, name) for name in ("remembered-cert.pem", "remembered-key.pem"))
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                        "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost",
                        "-days", "1", "-keyout", key, "-out", cert],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        settings = Path(self.temp.name) / "device"
        settings.mkdir(mode=0o700)
        with server.tls_server(self.db, "127.0.0.1", 0, cert, key) as relay:
            thread = threading.Thread(target=relay.serve_forever, daemon=True)
            thread.start()
            try:
                env = dict(os.environ, KWI_RELAY_TEST_ORIGIN=f"https://localhost:{relay.server_port}",
                           KWI_RELAY_TEST_CERT=cert, KWI_TEST_ACCOUNT_CONFIG=str(settings), QT_QPA_PLATFORM="offscreen")
                env.pop("KWI_RELAY_TEST_WRITER", None)
                env.pop("KWI_TEST_ACCOUNT_PASSPHRASE", None)
                command = [os.environ["KWI_RELAY_CLIENT_BINARY"], "liveRememberedAccount"]
                password = os.urandom(24).hex()
                subprocess.run(command, env=dict(env, KWI_REMEMBERED_STAGE="store",
                               KWI_RELAY_TEST_WRITER=self.writer, KWI_TEST_ACCOUNT_PASSPHRASE=password),
                               check=True, timeout=120)
                for path in settings.rglob("*"):
                    if path.is_file():
                        data = path.read_bytes()
                        self.assertNotIn(self.writer.encode(), data)
                        self.assertNotIn(password.encode(), data)
                for stage in ("resume", "forgotten"):
                    subprocess.run(command, env=dict(env, KWI_REMEMBERED_STAGE=stage), check=True, timeout=120)
            finally:
                relay.shutdown()
                thread.join(5)

    def test_https(self):
        cert, key = (os.path.join(self.temp.name, name) for name in ("cert.pem", "key.pem"))
        subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                        "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost",
                        "-days", "1", "-keyout", key, "-out", cert],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        with server.tls_server(self.db, "127.0.0.1", 0, cert, key) as relay:
            thread = threading.Thread(target=relay.serve_forever, daemon=True)
            thread.start()
            try:
                context = ssl.create_default_context(cafile=cert)
                path = "/v1/teams/alpha/packages"

                def request(method, token, url=path, body=None):
                    conn = http.client.HTTPSConnection("localhost", relay.server_port, context=context, timeout=5)
                    try:
                        conn.request(method, url, body, {"Authorization": "Bearer " + token,
                                                        "Content-Type": "application/octet-stream"})
                        res = conn.getresponse()
                        return res.status, res.read()
                    finally:
                        conn.close()

                self.assertEqual(request("GET", "", "/healthz"), (200, b'{"status":"ok"}'))
                self.assertEqual(request("POST", self.reader, body=self.envelope)[0], 403)
                self.assertEqual(request("GET", self.other)[0], 401)
                code, answer = request("POST", self.writer, body=self.envelope)
                self.assertEqual(code, 201)
                ident = json.loads(answer)["id"]
                self.assertEqual(request("GET", self.reader, path + "/" + ident), (200, self.envelope))
                self.assertEqual(json.loads(request("GET", self.reader)[1])["packages"][0]["id"], ident)
                self.assertEqual(request("GET", self.other, "/v1/teams/beta/packages/" + ident)[0], 404)
                revisions = "/v1/teams/alpha/profile-revisions"
                name = "kwi-live-a-" + "a" * 32 + "-" + "b" * 32 + ".kwisync"
                node = revisions + "/" + name
                self.assertEqual(request("POST", self.reader, node, self.envelope)[0], 403)
                self.assertEqual(request("GET", self.other, revisions)[0], 401)
                self.assertEqual(request("POST", self.writer, node, b"plaintext")[0], 413)
                self.assertEqual(request("POST", self.writer, node, self.envelope)[0], 201)
                self.assertEqual(request("POST", self.writer, node, self.envelope)[0], 200)
                self.assertEqual(request("POST", self.writer, node, b"KWISYNC1" + os.urandom(128))[0], 409)
                self.assertEqual(request("GET", self.reader, node), (200, self.envelope))
                self.assertEqual(json.loads(request("GET", self.reader, revisions)[1])["revisions"],
                                 [{"name": name, "digest": ident, "size": len(self.envelope)}])
                self.assertEqual(request("GET", self.other, node.replace("/alpha/", "/beta/"))[0], 404)
                with server.connection(self.db) as db, db:
                    db.execute("UPDATE members SET revoked=1 WHERE id=?", (self.writer.split(".")[0],))
                self.assertEqual(request("POST", self.writer, node, self.envelope)[0], 401)
            finally:
                relay.shutdown()
                thread.join(5)


if __name__ == "__main__":
    unittest.main()
