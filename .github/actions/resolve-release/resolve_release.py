# Copyright 2026 The Lynx Authors. All rights reserved.
# Licensed under the Apache License, Version 2.0.

import json
import os
import re
from urllib.parse import quote
from urllib.request import Request, urlopen

VERSION_NUMBER = r"(?:0|[1-9][0-9]*)"
STABLE_VERSION = rf"{VERSION_NUMBER}\.{VERSION_NUMBER}\.{VERSION_NUMBER}"
TAG = re.compile(rf"{STABLE_VERSION}(?:-(?:rc|alpha)\.{VERSION_NUMBER})?")


def resolve_release(tag, expected_channel, get):
    if not TAG.fullmatch(tag):
        raise ValueError("Expected an a.b.c, a.b.c-rc.N, or a.b.c-alpha.N tag")
    release = get("releases/tags/" + quote(tag, safe=""))
    if release.get("tag_name") != tag or release.get("draft") is not False:
        raise ValueError("The tag must have a published GitHub Release")
    prerelease = release.get("prerelease")
    if not isinstance(prerelease, bool):
        raise ValueError("GitHub did not return a valid prerelease flag")
    channel = "prerelease" if prerelease else "stable"
    if channel != expected_channel:
        raise ValueError(f"GitHub Release channel is {channel}, expected {expected_channel}")
    if not prerelease and not re.fullmatch(STABLE_VERSION, tag):
        raise ValueError("A regular GitHub Release requires an a.b.c tag")

    target = get("git/ref/tags/" + quote(tag, safe=""))["object"]
    visited = set()
    while target["type"] == "tag":
        sha = target["sha"]
        if not re.fullmatch(r"[0-9a-f]{40}", sha) or sha in visited:
            raise ValueError("GitHub returned an invalid annotated tag")
        visited.add(sha)
        target = get("git/tags/" + sha)["object"]
    if target["type"] != "commit" or not re.fullmatch(r"[0-9a-f]{40}", target["sha"]):
        raise ValueError("The release tag must point to a commit")
    return {
        "tag": tag,
        "version": tag + "-SNAPSHOT" if prerelease else tag,
        "channel": channel,
        "source_sha": target["sha"],
    }


def github_get(path):
    api = os.environ["GITHUB_API_URL"]
    repository = os.environ["GITHUB_REPOSITORY"]
    request = Request(
        f"{api}/repos/{repository}/{path}",
        headers={
            "Accept": "application/vnd.github+json",
            "Authorization": "Bearer " + os.environ["GH_TOKEN"],
        },
    )
    with urlopen(request, timeout=30) as response:
        return json.load(response)


def main():
    plan = resolve_release(os.environ["RELEASE_TAG"], os.environ["EXPECTED_CHANNEL"], github_get)
    with open(os.environ["GITHUB_OUTPUT"], "a") as output:
        for key, value in plan.items():
            print(f"{key}={value}", file=output)


if __name__ == "__main__":
    main()
