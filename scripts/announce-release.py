#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 SnapeTech contributors
# SPDX-License-Identifier: CC0-1.0
"""Post a published release once to each configured Discord channel."""

import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
from urllib.error import HTTPError, URLError
from urllib.request import HTTPRedirectHandler, Request, build_opener


USER_AGENT = "DiscordBot (https://github.com/snapetech-org/kwiNG, 1.0)"


class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        return None


def gh(*args):
    return subprocess.run(["gh", *args], check=True, text=True, capture_output=True).stdout


def validate_webhook(webhook):
    if not re.fullmatch(r"https://discord\.com/api/webhooks/[0-9]+/[A-Za-z0-9_-]+", webhook):
        raise ValueError("Invalid Discord webhook URL")


def post(webhook, payload):
    validate_webhook(webhook)
    request = Request(
        webhook + "?wait=true",
        data=json.dumps(payload, ensure_ascii=False).encode(),
        headers={"Content-Type": "application/json", "User-Agent": USER_AGENT},
        method="POST",
    )
    try:
        with build_opener(NoRedirect).open(request, timeout=30) as response:
            message = json.load(response)
    except HTTPError as exc:
        raise RuntimeError(f"Discord returned HTTP {exc.code}") from None
    except (URLError, TimeoutError, ValueError):
        raise RuntimeError("Discord delivery could not be confirmed") from None
    ids = {key: message.get(key) for key in ("id", "channel_id")}
    if not all(re.fullmatch(r"[0-9]+", str(value)) for value in ids.values()):
        raise RuntimeError("Discord returned no verifiable message receipt")
    return ids


def announce(release, route, webhook, scratch):
    tag = release["tag_name"]
    url = release["html_url"]
    body = (release.get("body") or "").strip()
    summary = body if len(body) <= 3500 else body[:3500].rsplit("\n", 1)[0] + "\n\n[Read all release notes](" + url + ")"
    description = (
        f"[Download kwiNG or read the changelog]({url})." if route == "kwing" else summary
    )
    receipt = scratch / f"discord-{route}-receipt.json"
    identity = {"release_id": release["id"], "tag": tag, "route": route,
                "sha256": hashlib.sha256(description.encode()).hexdigest()}
    if any(asset["name"] == receipt.name for asset in release["assets"]):
        gh("release", "download", tag, "--pattern", receipt.name, "--output", str(receipt))
        saved = json.loads(receipt.read_text())
        if all(saved.get(key) == value for key, value in identity.items()) and saved.get("message"):
            print(f"{route}: already announced")
            return
        raise RuntimeError(f"{route}: previous delivery is uncertain or the notes changed")
    if not webhook:
        raise RuntimeError(f"{route}: webhook secret is missing")
    # Reserve the route on the release before posting so reruns cannot duplicate an uncertain POST.
    receipt.write_text(json.dumps(identity) + "\n")
    gh("release", "upload", tag, str(receipt))
    message = post(webhook, {
        "username": "kwiNG Releases",
        "allowed_mentions": {"parse": []},
        "embeds": [{"title": f"kwiNG {tag[1:]}", "url": url, "description": description, "color": 0xC99055}],
    })
    receipt.write_text(json.dumps({**identity, "message": message}) + "\n")
    gh("release", "upload", tag, str(receipt), "--clobber")
    print(f"{route}: Discord confirmed delivery")


def main():
    tag = os.environ["RELEASE_TAG"]
    if not re.fullmatch(r"v\d+\.\d+\.\d+", tag):
        raise ValueError("Expected a vMAJOR.MINOR.PATCH release tag")
    release = json.loads(gh("api", f"repos/{os.environ['GH_REPO']}/releases/tags/{tag}"))
    routes = (("kwing", "DISCORD_KWING_WEBHOOK"), ("changelog", "DISCORD_CHANGELOG_WEBHOOK"))
    if os.environ.get("VERIFY_ONLY") == "true":
        channels = set()
        for route, secret in routes:
            webhook = os.environ.get(secret, "")
            validate_webhook(webhook)
            try:
                request = Request(webhook, headers={"User-Agent": USER_AGENT})
                with build_opener(NoRedirect).open(request, timeout=15) as response:
                    destination = json.load(response)
            except HTTPError as exc:
                raise RuntimeError(f"{route}: Discord verification returned HTTP {exc.code}") from None
            except (URLError, TimeoutError, ValueError):
                raise RuntimeError(f"{route}: could not verify the Discord webhook") from None
            channel = destination.get("channel_id")
            if not re.fullmatch(r"[0-9]+", str(channel)) or channel in channels:
                raise ValueError("Expected two distinct Discord channels")
            channels.add(channel)
            print(f"{route}: verified")
        return 0
    if release["draft"] or release["prerelease"] or not (release.get("body") or "").strip():
        raise ValueError("Expected a published stable release with notes")
    scratch = Path(os.environ["RUNNER_TEMP"])
    failed = False
    for route, secret in routes:
        try:
            announce(release, route, os.environ.get(secret, ""), scratch)
        except subprocess.CalledProcessError:
            print(f"{route}: could not save or verify the GitHub receipt", file=sys.stderr)
            failed = True
        except (RuntimeError, ValueError) as exc:
            print(exc, file=sys.stderr)
            failed = True
    return int(failed)


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (RuntimeError, ValueError) as exc:
        sys.exit(str(exc))
    except subprocess.CalledProcessError:
        sys.exit("Could not read the release from GitHub")
