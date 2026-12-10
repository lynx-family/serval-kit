# Copyright 2026 The Lynx Authors. All rights reserved.
# Licensed under the Apache License, Version 2.0.

import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
from urllib.parse import quote
from urllib.request import urlopen
from zipfile import ZipFile

from resolve_release import STABLE_VERSION, github_get, resolve_release


def stream_sha256(stream):
    digest = hashlib.sha256()
    for chunk in iter(lambda: stream.read(1024 * 1024), b""):
        digest.update(chunk)
    return digest.hexdigest()


def file_sha256(path):
    with path.open("rb") as stream:
        return stream_sha256(stream)


def asset_paths(directory, artifact, version):
    return directory / f"{artifact}-android-{version}.aar", directory / f"{artifact}-{version}.zip"


def verify_bundle(bundle, aar, artifact, version, *, recover_aar=False):
    prefix = f"org/lynxsdk/lynx/{artifact}/{version}/{artifact}-{version}"
    entry = prefix + ".aar"
    with ZipFile(bundle) as archive:
        names = archive.namelist()
        required = (entry, entry + ".asc", prefix + ".pom", prefix + ".pom.asc")
        if any(names.count(name) != 1 or not archive.getinfo(name).file_size for name in required):
            raise ValueError(f"Expected one signed AAR and POM for {artifact}:{version} in the bundle")
        with archive.open(entry) as bundled:
            if recover_aar:
                with aar.open("xb") as output:
                    shutil.copyfileobj(bundled, output)
            elif stream_sha256(bundled) != file_sha256(aar):
                raise ValueError("The release AAR differs from the signed Maven bundle")


def download_verified(asset, path, download):
    digest = asset.get("digest") or ""
    if asset.get("state") != "uploaded" or not re.fullmatch(r"sha256:[0-9a-f]{64}", digest):
        raise ValueError(f"GitHub did not provide a SHA-256 digest for {path.name}")
    with download(path.name) as source, path.open("xb") as output:
        shutil.copyfileobj(source, output)
    if digest != "sha256:" + file_sha256(path):
        raise ValueError(f"GitHub release asset checksum mismatch: {path.name}")


def restore(directory, artifact, version, assets, download):
    aar, bundle = asset_paths(directory, artifact, version)
    existing = {asset["name"]: asset for asset in assets}
    if bundle.name not in existing:
        if aar.name in existing:
            raise ValueError("The GitHub release has an AAR without its original signed Maven ZIP")
        return {}
    directory.mkdir(parents=True, exist_ok=True)
    download_verified(existing[bundle.name], bundle, download)
    has_aar = aar.name in existing
    if has_aar:
        download_verified(existing[aar.name], aar, download)
    verify_bundle(bundle, aar, artifact, version, recover_aar=not has_aar)
    return {
        "restored": "true",
        "complete": str(has_aar).lower(),
        "aar": str(aar),
        "bundle": str(bundle),
    }


def verify_uploaded(directory, artifact, version, assets):
    existing = {asset["name"]: asset for asset in assets}
    for path in asset_paths(directory, artifact, version):
        asset = existing.get(path.name, {})
        if asset.get("state") != "uploaded" or asset.get("digest") != "sha256:" + file_sha256(path):
            raise ValueError(f"The GitHub release does not contain the local artifact: {path.name}")


def main():
    parser = argparse.ArgumentParser(description="Verify or recover a regular Android release")
    parser.add_argument("command", choices=("restore", "verify", "verify-upload"))
    parser.add_argument("--artifact", required=True, choices=("servalsvg", "serval_markdown"))
    parser.add_argument("--version", required=True)
    parser.add_argument("--directory", required=True, type=Path)
    args = parser.parse_args()
    if not re.fullmatch(STABLE_VERSION, args.version):
        parser.error("Expected an a.b.c release version")
    directory = args.directory.resolve()
    if args.command == "verify":
        aar, bundle = asset_paths(directory, args.artifact, args.version)
        verify_bundle(bundle, aar, args.artifact, args.version)
        return

    plan = resolve_release(args.version, "stable", github_get)
    if plan["source_sha"] != os.environ["RELEASE_SOURCE_SHA"]:
        raise ValueError("Release no longer points at the planned source commit")
    # The assets are public. Download the named file without forwarding the API token.
    base = f'{os.environ["GITHUB_SERVER_URL"]}/{os.environ["GITHUB_REPOSITORY"]}'
    assets = github_get(f'releases/tags/{quote(args.version, safe="")}')["assets"]

    if args.command == "verify-upload":
        verify_uploaded(directory, args.artifact, args.version, assets)
        return

    def download(name):
        url = f'{base}/releases/download/{quote(args.version, safe="")}/{quote(name, safe="")}'
        return urlopen(url, timeout=60)

    outputs = restore(directory, args.artifact, args.version, assets, download)
    with open(os.environ["GITHUB_OUTPUT"], "a") as output:
        for name, value in outputs.items():
            print(f"{name}={value}", file=output)


if __name__ == "__main__":
    main()
