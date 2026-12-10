# Copyright 2026 The Lynx Authors. All rights reserved.
# Licensed under the Apache License, Version 2.0.

import unittest

from resolve_release import resolve_release


COMMIT = "a" * 40
ANNOTATED_TAG = "b" * 40


class ResolveReleaseTest(unittest.TestCase):
    def resolve(self, tag, prerelease, expected, *, draft=False, annotated=False):
        responses = {
            f"releases/tags/{tag}": {
                "tag_name": tag,
                "prerelease": prerelease,
                "draft": draft,
            },
            f"git/ref/tags/{tag}": {
                "object": {"type": "tag", "sha": ANNOTATED_TAG}
                if annotated
                else {"type": "commit", "sha": COMMIT}
            },
            f"git/tags/{ANNOTATED_TAG}": {"object": {"type": "commit", "sha": COMMIT}},
        }
        return resolve_release(tag, expected, responses.__getitem__)

    def test_prerelease_tags_use_snapshot_versions(self):
        for tag in ("1.2.3", "1.2.3-rc.1", "1.2.3-alpha.2"):
            with self.subTest(tag=tag):
                self.assertEqual(
                    self.resolve(tag, True, "prerelease", annotated=True),
                    {
                        "tag": tag,
                        "version": tag + "-SNAPSHOT",
                        "channel": "prerelease",
                        "source_sha": COMMIT,
                    },
                )

    def test_regular_release_uses_the_plain_tag_version(self):
        plan = self.resolve("1.2.3", False, "stable")
        self.assertEqual(plan["version"], "1.2.3")
        self.assertEqual(plan["source_sha"], COMMIT)

    def test_regular_release_rejects_rc_and_alpha_tags(self):
        for tag in ("1.2.3-rc.1", "1.2.3-alpha.1"):
            with self.subTest(tag=tag), self.assertRaisesRegex(ValueError, "requires an a.b.c tag"):
                self.resolve(tag, False, "stable")

    def test_invalid_tag_fails_before_calling_github(self):
        for tag in ("1.2", "1.2.3-SNAPSHOT", "1.2.3+test", "1.2.3\n"):
            with self.subTest(tag=tag), self.assertRaisesRegex(ValueError, "Expected an"):
                resolve_release(tag, "prerelease", self.fail)

    def test_version_segments_reject_leading_zeros(self):
        for tag in ("01.2.3", "1.02.3", "1.2.03", "01.2.3-rc.1", "1.2.3-alpha.01"):
            with self.subTest(tag=tag), self.assertRaisesRegex(ValueError, "Expected an"):
                resolve_release(tag, "prerelease", self.fail)
        for tag in ("0.0.0", "0.1.0-rc.0"):
            with self.subTest(tag=tag):
                self.assertEqual(self.resolve(tag, True, "prerelease")["version"], tag + "-SNAPSHOT")

    def test_mismatched_or_unpublished_release_fails(self):
        for prerelease, expected in ((True, "stable"), (False, "prerelease")):
            with self.subTest(prerelease=prerelease), self.assertRaisesRegex(ValueError, "channel"):
                self.resolve("1.2.3", prerelease, expected)
        with self.assertRaisesRegex(ValueError, "published GitHub Release"):
            self.resolve("1.2.3", True, "prerelease", draft=True)
        with self.assertRaisesRegex(ValueError, "valid prerelease flag"):
            self.resolve("1.2.3", None, "prerelease")


if __name__ == "__main__":
    unittest.main()
