#!/usr/bin/env python3
"""Notify Matrix of a GitHub issue or pull request event."""

import json
import os
import sys
from html import escape
from urllib.error import HTTPError, URLError
from urllib.parse import quote
from urllib.request import Request, urlopen


ICONS = {"opened": "🟢", "reopened": "🔵", "closed": "🔴", "merged": "🟣"}


def message(event):
    kind = "issue" if "issue" in event else "pull_request"
    item = event[kind]
    label = kind.replace("_", " ")
    action = event["action"]
    if action == "closed" and kind == "pull_request" and item["merged"]:
        action = "merged"
    icon = ICONS[action]
    actor = event["sender"]["login"]
    number = item["number"]
    title = item["title"]
    link = item["html_url"]
    return {
        "msgtype": "m.notice",
        "body": f"{icon} [wlframe-bot] {actor} {action} {label} #{number}\n{title}\n{link}",
        "format": "org.matrix.custom.html",
        "formatted_body": (
            f"{icon} <strong>[wlframe-bot]</strong> {escape(actor)} {action} "
            f"{label} <strong>#{number}</strong><br>"
            f'<a href="{escape(link)}">{escape(title)}</a>'
        ),
    }


def fail(detail):
    # Keep server-provided text inside a single GitHub Actions annotation.
    detail = " ".join(detail.splitlines()).replace("%", "%25")
    print(f"::error title=Matrix notification failed::{detail}", file=sys.stderr)
    raise SystemExit(1)


def http_failure(error, server, room, token):
    try:
        body = json.loads(error.read(8192))
    except (ValueError, OSError, RecursionError):
        body = None

    detail = f"Matrix PUT m.room.message failed (HTTP {error.code})."
    code = None
    if isinstance(body, dict):
        code = body.get("errcode")
        for key in ("errcode", "error", "soft_logout", "retry_after_ms"):
            value = body.get(key)
            if isinstance(value, (str, bool, int)):
                detail += f" {key}={value}"
    else:
        detail += " No readable Matrix JSON error. Check the homeserver URL and proxy."

    if code == "M_UNKNOWN_TOKEN":
        detail += " Verify MATRIX_ACCESS_TOKEN belongs to MATRIX_HOMESERVER and renew it if expired or revoked."
    elif code == "M_MISSING_TOKEN":
        detail += " Check that the reverse proxy forwards the Authorization header."
    elif error.code == 401:
        detail += " Check MATRIX_ACCESS_TOKEN, the homeserver URL and proxy authentication."
    elif error.code == 403:
        detail += " Check MATRIX_ROOM_ID, bot membership and permission to send messages."

    for secret in (token, room, server):
        detail = detail.replace(secret, "***").replace(quote(secret, safe=""), "***")
    return detail[:1024]


def send(payload, server, room, token, txn):
    if not room.startswith("!"):
        fail("MATRIX_ROOM_ID must be a room ID starting with !")
    if not server.startswith("https://"):
        fail("MATRIX_HOMESERVER must start with https://")
    if not token or any(c.isspace() for c in token):
        fail("Set MATRIX_ACCESS_TOKEN to the raw token without whitespace or a Bearer prefix.")
    room = quote(room, safe="")
    request = Request(
        f"{server.rstrip('/')}/_matrix/client/v3/rooms/{room}/send/m.room.message/{txn}",
        method="PUT",
        headers={"Authorization": "Bearer " + token, "Content-Type": "application/json"},
        data=json.dumps(payload).encode(),
    )
    with urlopen(request, timeout=30) as response:
        if not json.load(response).get("event_id"):
            fail("Matrix did not return an event ID")


def main():
    with open(os.environ["GITHUB_EVENT_PATH"], encoding="utf-8") as f:
        payload = message(json.load(f))

    server = os.environ["MATRIX_HOMESERVER"]
    room = os.environ["MATRIX_ROOM_ID"]
    token = os.environ["MATRIX_ACCESS_TOKEN"]
    # Reuse the transaction ID on workflow reruns to avoid duplicate messages.
    txn = f"github-{os.environ['GITHUB_REPOSITORY_ID']}-{os.environ['GITHUB_RUN_ID']}"
    try:
        send(payload, server, room, token, txn)
    except HTTPError as error:
        fail(http_failure(error, server, room, token))
    except (URLError, TimeoutError) as error:
        fail(f"Matrix connection failed: {error}")
    except (ValueError, AttributeError):
        fail("Invalid Matrix request URL or JSON response. Check MATRIX_HOMESERVER.")
    print("Matrix notification sent.")


if __name__ == "__main__":
    main()
