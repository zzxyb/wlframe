#!/usr/bin/env python3
"""Notify Matrix of a GitHub pull request event."""

import json
import os
from html import escape
from urllib.error import HTTPError, URLError
from urllib.parse import quote
from urllib.request import Request, urlopen


ICONS = {"opened": "🟢", "reopened": "🔵", "closed": "🔴", "merged": "🟣"}


def message(event):
    pr = event["pull_request"]
    action = event["action"]
    if action == "closed" and pr["merged"]:
        action = "merged"
    icon = ICONS[action]
    actor = event["sender"]["login"]
    number = pr["number"]
    title = pr["title"]
    link = pr["html_url"]
    return {
        "msgtype": "m.notice",
        "body": f"{icon} [wlframe-bot] {actor} {action} pull request #{number}\n{title}\n{link}",
        "format": "org.matrix.custom.html",
        "formatted_body": (
            f"{icon} <strong>[wlframe-bot]</strong> {escape(actor)} {action} "
            f"pull request <strong>#{number}</strong><br>"
            f'<a href="{escape(link)}">{escape(title)}</a>'
        ),
    }


def send(payload, server, room, token, txn):
    if not room.startswith("!") or not token or not server.startswith("https://"):
        raise SystemExit("Check the Matrix room ID, access token and HTTPS server.")
    room = quote(room, safe="")
    request = Request(
        f"{server.rstrip('/')}/_matrix/client/v3/rooms/{room}/send/m.room.message/{txn}",
        method="PUT",
        headers={"Authorization": "Bearer " + token, "Content-Type": "application/json"},
        data=json.dumps(payload).encode(),
    )
    with urlopen(request, timeout=30) as response:
        if not json.load(response).get("event_id"):
            raise SystemExit("Matrix did not return an event ID")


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
        raise SystemExit(f"Matrix HTTP {error.code}: {error.reason}") from None
    except (URLError, TimeoutError) as error:
        raise SystemExit(f"Matrix connection failed: {error}") from None
    print("Matrix notification sent.")


if __name__ == "__main__":
    main()
