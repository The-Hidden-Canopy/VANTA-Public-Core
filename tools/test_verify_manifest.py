"""Small synthetic tests for the read-only source manifest verifier."""
from contextlib import redirect_stderr, redirect_stdout
import hashlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.dont_write_bytecode = True
import verify_manifest


class ManifestTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="vanta-manifest-")
        self.root = Path(self.temporary.name)
        self.add("foundation/include/example.hpp", b"// comment\nint value;\n")
        self.add("foundation/README.md", b"Description\n")
        self.add("sdk/candidate-manifest.json", b"{}\n")
        self.add("examples/main.cpp", b"int main() {}\n")
        self.write_manifest()

    def tearDown(self):
        self.temporary.cleanup()

    def add(self, relative, data):
        target = self.root / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)

    def write_manifest(self):
        records = {}
        for path in verify_manifest.snapshot_paths(self.root):
            if path.is_file() and path.name != "REVIEW-MANIFEST.json":
                data = path.read_bytes()
                records[path.relative_to(self.root).as_posix()] = {
                    "bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(),
                    "physical_lines": len(data.splitlines())}
        packages = verify_manifest.package_statistics(records)
        total = sum(value["physical_source_text_lines"] for value in packages.values())
        self.manifest = {"files": records, "packages": packages,
                         "file_count_excluding_this_manifest": len(records),
                         "source_text_lines_including_tests_build_docs": total,
                         "code_lines_including_tests": sum(value["code_lines_including_tests"] for value in packages.values()),
                         "gap_to_40000_source_text_lines": max(0, 40000 - total)}
        self.save_manifest()

    def save_manifest(self):
        (self.root / "REVIEW-MANIFEST.json").write_text(json.dumps(self.manifest), encoding="utf-8")

    def verify(self):
        with redirect_stdout(io.StringIO()), redirect_stderr(io.StringIO()):
            return verify_manifest.verify(self.root)

    def test_correct_snapshot_and_accounting(self):
        self.assertEqual(self.verify(), 0)
        self.assertEqual(self.manifest["source_text_lines_including_tests_build_docs"], 3)
        self.assertEqual(self.manifest["code_lines_including_tests"], 2)
        self.assertEqual(self.manifest["packages"]["sdk"]["file_count"], 0)

    def test_audio_package_is_counted(self):
        self.add("audio/include/vanta/public_audio/example.hpp", b"int audio;\n")
        self.add("audio/README.md", b"Audio documentation\n")
        self.write_manifest()
        self.assertEqual(self.verify(), 0)
        self.assertEqual(self.manifest["packages"]["audio"]["file_count"], 2)
        self.assertEqual(self.manifest["source_text_lines_including_tests_build_docs"], 5)
        self.assertEqual(self.manifest["code_lines_including_tests"], 3)

    def test_reusable_loop_counted_but_other_examples_excluded(self):
        self.add("examples/audio-renderer/include/loop.hpp", b"int loop;\n")
        self.add("examples/audio-renderer/README.md", b"Loop documentation\n")
        self.add("examples/audio-renderer-extra/main.cpp", b"int ignored;\n")
        self.write_manifest()
        self.assertEqual(self.verify(), 0)
        self.assertEqual(self.manifest["packages"]["examples/audio-renderer"]["file_count"], 2)
        self.assertEqual(self.manifest["source_text_lines_including_tests_build_docs"], 5)
        self.assertEqual(self.manifest["code_lines_including_tests"], 3)

    def test_replicated_legal_documents_do_not_inflate_source_lines(self):
        for name in verify_manifest.LEGAL_DOCUMENT_NAMES:
            self.add("audio/" + name, b"Legal text\n" * 50)
        self.write_manifest()
        self.assertEqual(self.verify(), 0)
        self.assertEqual(self.manifest["source_text_lines_including_tests_build_docs"], 3)
        self.assertEqual(self.manifest["packages"]["audio"]["file_count"], 0)

    def test_changed_content(self):
        self.add("foundation/include/example.hpp", b"// changed\nint value;\n")
        self.assertEqual(self.verify(), 1)

    def test_unexpected_file(self):
        self.add("unlisted.txt", b"unexpected")
        self.assertEqual(self.verify(), 1)

    def test_missing_file(self):
        (self.root / "foundation/README.md").unlink()
        self.assertEqual(self.verify(), 1)

    def test_forged_physical_lines(self):
        self.manifest["files"]["foundation/include/example.hpp"]["physical_lines"] = 999
        self.save_manifest()
        self.assertEqual(self.verify(), 1)

    def test_forged_totals(self):
        self.manifest["source_text_lines_including_tests_build_docs"] += 1
        self.save_manifest()
        self.assertEqual(self.verify(), 1)

    def test_forged_package_count(self):
        self.manifest["packages"]["foundation"]["file_count"] += 1
        self.save_manifest()
        self.assertEqual(self.verify(), 1)

    def test_git_worktree_metadata_is_not_followed(self):
        self.add(".git", b"gitdir: nonexistent-external-target\n")
        self.write_manifest()
        self.assertEqual(self.verify(), 0)
        self.assertNotIn(".git", self.manifest["files"])

    def test_normal_git_directory_is_pruned(self):
        self.add(".git/HEAD", b"ref: refs/heads/main\n")
        self.add(".git/objects/administrative", b"not source\n")
        self.write_manifest()
        original = Path.iterdir
        def guarded(path):
            if path == self.root / ".git":
                raise AssertionError("Git metadata must not be traversed")
            return original(path)
        with patch.object(Path, "iterdir", guarded):
            self.assertEqual(self.verify(), 0)
        self.assertFalse(any(name.startswith(".git/") for name in self.manifest["files"]))

    def test_nested_git_directory_is_not_ignored(self):
        self.add("foundation/.git/HEAD", b"not root metadata\n")
        self.assertEqual(self.verify(), 1)

    def test_source_symlink_is_rejected(self):
        target = self.root / "foundation/README.md"
        original = Path.is_symlink
        with patch.object(Path, "is_symlink", lambda path: path == target or original(path)):
            self.assertEqual(self.verify(), 1)

    def test_git_symlink_is_rejected_without_traversal(self):
        self.add(".git/HEAD", b"metadata\n")
        original = Path.is_symlink
        with patch.object(Path, "is_symlink", lambda path: path == self.root / ".git" or original(path)):
            self.assertEqual(self.verify(), 1)

    def test_git_junction_is_rejected_without_traversal(self):
        self.add(".git/HEAD", b"metadata\n")
        with patch.object(Path, "is_junction", lambda path: path == self.root / ".git", create=True):
            self.assertEqual(self.verify(), 1)

    def test_manifest_symlink_is_rejected_before_read(self):
        target = self.root / "REVIEW-MANIFEST.json"
        original_link = Path.is_symlink
        original_read = Path.read_text
        def guarded_read(path, *args, **kwargs):
            if path == target:
                raise AssertionError("Linked manifest must not be read")
            return original_read(path, *args, **kwargs)
        with patch.object(Path, "is_symlink", lambda path: path == target or original_link(path)), \
             patch.object(Path, "read_text", guarded_read):
            self.assertEqual(self.verify(), 1)

    def test_unlisted_special_source_file_is_rejected(self):
        self.add("unlisted.special", b"fixture")
        target = self.root / "unlisted.special"
        original = Path.is_file
        with patch.object(Path, "is_file", lambda path: path != target and original(path)):
            self.assertEqual(self.verify(), 1)


if __name__ == "__main__":
    unittest.main()
