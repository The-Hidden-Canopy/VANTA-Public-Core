"""Verify the source snapshot without writing files or accessing the network."""
from pathlib import Path
import hashlib
import json
import sys

# The independently installable Loop package is intentionally counted; other
# root examples and review tooling remain outside package line totals.
PACKAGES = ("foundation", "sdk", "utilities", "ui", "windows", "formats",
            "runtime", "renderer", "audio", "examples/audio-renderer")
CODE_SUFFIXES = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".rs", ".cs", ".py", ".pyi", ".inc"}
GENERATED_PACKAGE_MANIFESTS = {"sdk/candidate-manifest.json"}
LEGAL_DOCUMENT_NAMES = {"LICENSE", "OPEN_CANOPY_CONTRACT.md", "ATTRIBUTION.md"}


def package_statistics(records):
    """Physical source-package counts, excluding generated package manifests."""
    result = {}
    for package in PACKAGES:
        members = {name: value for name, value in records.items()
                   if name.startswith(package + "/") and name not in GENERATED_PACKAGE_MANIFESTS
                   and Path(name).name not in LEGAL_DOCUMENT_NAMES}
        result[package] = {
            "file_count": len(members),
            "physical_source_text_lines": sum(value["physical_lines"] for value in members.values()),
            "code_lines_including_tests": sum(value["physical_lines"] for name, value in members.items()
                                              if Path(name).suffix.lower() in CODE_SUFFIXES),
        }
    return result


def is_link(path):
    return path.is_symlink() or getattr(path, "is_junction", lambda: False)()


def snapshot_paths(root):
    """Prune root Git metadata; never follow source links or Git worktree targets."""
    pending = [root]
    while pending:
        directory = pending.pop()
        for path in sorted(directory.iterdir()):
            linked = is_link(path)
            if directory == root and path.name == ".git" and not linked:
                # Ordinary Git directories and worktree administrative files are
                # not delivered source. Do not read them or traverse their targets.
                if path.is_dir() or path.is_file():
                    continue
            yield path
            if not linked and path.is_dir():
                pending.append(path)


def verify(root):
    root = root.resolve()
    manifest_path = root / "REVIEW-MANIFEST.json"
    if is_link(manifest_path) or not manifest_path.is_file():
        print("Review manifest must be an ordinary file, not a link or special file", file=sys.stderr)
        return 1
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    expected = manifest["files"]
    actual = set()
    observed = {}
    errors = []
    git_metadata = root / ".git"
    if is_link(git_metadata) or (git_metadata.exists() and not (git_metadata.is_dir() or git_metadata.is_file())):
        errors.append("Git metadata must be an ordinary directory or file, not a link or special file")
    for path in snapshot_paths(root):
        relative = path.relative_to(root).as_posix()
        if is_link(path):
            errors.append("Link is not allowed: " + relative)
            continue
        if path.is_dir():
            continue
        if not path.is_file():
            errors.append("Special file is not allowed: " + relative)
            continue
        if relative == "REVIEW-MANIFEST.json":
            continue
        actual.add(relative)
        record = expected.get(relative)
        if record is None:
            errors.append("Unexpected file: " + relative)
            continue
        data = path.read_bytes()
        observed[relative] = {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest(),
                              "physical_lines": len(data.splitlines())}
        if observed[relative] != record:
            errors.append("Content mismatch: " + relative)
    errors.extend("Missing file: " + relative for relative in sorted(set(expected) - actual))
    if manifest["file_count_excluding_this_manifest"] != len(actual):
        errors.append("File count does not match the source snapshot")
    packages = package_statistics(observed)
    if manifest["packages"] != packages:
        errors.append("Package accounting does not match the source snapshot")
    physical_lines = sum(value["physical_source_text_lines"] for value in packages.values())
    code_lines = sum(value["code_lines_including_tests"] for value in packages.values())
    if manifest["source_text_lines_including_tests_build_docs"] != physical_lines:
        errors.append("Total package physical-line count is incorrect")
    if manifest["code_lines_including_tests"] != code_lines:
        errors.append("Total code/test-file physical-line count is incorrect")
    if manifest.get("gap_to_40000_source_text_lines") != max(0, 40000 - physical_lines):
        errors.append("Historical line-target gap is incorrect")
    if errors:
        for error in errors:
            print(error, file=sys.stderr)
        return 1
    print(f"Verified {len(actual)} source files against the review manifest.")
    print("This integrity check does not establish licensing or publication approval.")
    return 0


if __name__ == "__main__":
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]
    raise SystemExit(verify(root))
