# SPDX-License-Identifier: GPL-3.0-only
import hashlib
import http.client
import json
import os
import ssl
import subprocess
import tempfile
import threading
import unittest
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
