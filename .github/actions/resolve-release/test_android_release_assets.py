# Copyright 2026 The Lynx Authors. All rights reserved.
# Licensed under the Apache License, Version 2.0.

import hashlib
import io
from pathlib import Path
import tempfile
import unittest
from zipfile import ZipFile

from android_release_assets import asset_paths, restore, verify_bundle, verify_uploaded


class AndroidReleaseAssetsTest(unittest.TestCase):
    version = "1.2.3"
    artifact = "serval_markdown"
    aar_bytes = b"assembled AAR"

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.directory = Path(temporary.name)
        self.aar, self.bundle = asset_paths(self.directory, self.artifact, self.version)
        archive = io.BytesIO()
        prefix = f"org/lynxsdk/lynx/{self.artifact}/{self.version}/{self.artifact}-{self.version}"
        with ZipFile(archive, "w") as bundle:
            bundle.writestr(prefix + ".aar", self.aar_bytes)
            bundle.writestr(prefix + ".aar.asc", b"signature")
            bundle.writestr(prefix + ".pom", b"pom")
            bundle.writestr(prefix + ".pom.asc", b"signature")
        self.remote = {self.aar.name: self.aar_bytes, self.bundle.name: archive.getvalue()}

    def metadata(self, *paths):
        return [
            {
                "name": path.name,
                "state": "uploaded",
                "digest": "sha256:" + hashlib.sha256(self.remote[path.name]).hexdigest(),
            }
            for path in paths
        ]

    def restore(self, assets):
        return restore(self.directory, self.artifact, self.version, assets,
                       lambda name: io.BytesIO(self.remote[name]))

    def test_reuse_both_original_assets(self):
        assets = self.metadata(self.aar, self.bundle)
        result = self.restore(assets)
        self.assertEqual(result["restored"], "true")
        self.assertEqual(result["complete"], "true")
        self.assertEqual(self.aar.read_bytes(), self.aar_bytes)
        self.assertEqual(self.bundle.read_bytes(), self.remote[self.bundle.name])
        verify_uploaded(self.directory, self.artifact, self.version, assets)

    def test_recover_missing_aar_from_the_bundle(self):
        result = self.restore(self.metadata(self.bundle))
        self.assertEqual(result["complete"], "false")
        self.assertEqual(self.aar.read_bytes(), self.aar_bytes)
        verify_uploaded(self.directory, self.artifact, self.version, self.metadata(self.aar, self.bundle))

    def test_missing_bundle_cannot_replace_an_existing_aar(self):
        self.assertEqual(self.restore([]), {})
        with self.assertRaisesRegex(ValueError, "without its original signed Maven ZIP"):
            self.restore(self.metadata(self.aar))

    def test_download_must_match_github_digest(self):
        metadata = self.metadata(self.bundle)
        self.remote[self.bundle.name] = b"changed during download"
        with self.assertRaisesRegex(ValueError, "checksum mismatch"):
            self.restore(metadata)

    def test_independent_aar_must_match_the_bundle(self):
        self.remote[self.aar.name] = b"another build"
        with self.assertRaisesRegex(ValueError, "differs from"):
            self.restore(self.metadata(self.aar, self.bundle))

    def test_pre_publish_check_rejects_missing_or_changed_assets(self):
        self.restore(self.metadata(self.aar, self.bundle))
        with self.assertRaisesRegex(ValueError, "does not contain"):
            verify_uploaded(self.directory, self.artifact, self.version, self.metadata(self.bundle))
        self.bundle.write_bytes(b"changed after preparation")
        with self.assertRaisesRegex(ValueError, "does not contain"):
            verify_uploaded(self.directory, self.artifact, self.version, self.metadata(self.aar, self.bundle))

    def test_bundle_requires_signed_artifacts(self):
        with ZipFile(self.bundle, "w") as bundle:
            bundle.writestr("unrelated.aar", self.aar_bytes)
        with self.assertRaisesRegex(ValueError, "Expected one signed AAR and POM"):
            verify_bundle(self.bundle, self.aar, self.artifact, self.version)


if __name__ == "__main__":
    unittest.main()
