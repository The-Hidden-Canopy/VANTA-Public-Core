"""Test exact native legal-install rules in isolated compiler-free CMake projects."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
import verify_licenses

ROOT = Path(__file__).resolve().parents[1]


class LegalPackagingTests(unittest.TestCase):
    def test_source_metadata_and_copies(self):
        self.assertEqual(verify_licenses.verify(ROOT), 0)

    def test_native_legal_install_components(self):
        cmake = shutil.which("cmake")
        self.assertIsNotNone(cmake, "CMake is required for legal-install verification")
        with tempfile.TemporaryDirectory(prefix="vanta-legal-install-") as temporary:
            work = Path(temporary).resolve()
            self.assertTrue(work.is_relative_to(Path(tempfile.gettempdir()).resolve()))
            for scope, destination in verify_licenses.NATIVE_PACKAGES.items():
                with self.subTest(package=scope):
                    source = work / scope.replace("/", "-")
                    source.mkdir()
                    for name in verify_licenses.LEGAL_NAMES:
                        (source / name).write_bytes((ROOT / scope / name).read_bytes())
                    original = (ROOT / scope / "CMakeLists.txt").read_text(encoding="utf-8")
                    start = original.index("# BEGIN VANTA_PUBLIC_LEGAL")
                    end = original.index("# END VANTA_PUBLIC_LEGAL", start)
                    block = original[start:end]
                    (source / "CMakeLists.txt").write_text(
                        "cmake_minimum_required(VERSION 3.25)\nproject(LegalPayload NONE)\n"
                        'set(CMAKE_INSTALL_DATADIR "share")\n' + block, encoding="utf-8")
                    build = source / "build"
                    prefix = source / "installed"
                    for command in ([cmake, "-S", str(source), "-B", str(build)],
                                    [cmake, "--install", str(build), "--prefix", str(prefix), "--component", "vanta_legal"]):
                        result = subprocess.run(command, capture_output=True, text=True, timeout=60)
                        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    installed = prefix / "share" / destination / "legal"
                    self.assertEqual({p.name for p in installed.iterdir()}, set(verify_licenses.LEGAL_NAMES))
                    for name in verify_licenses.LEGAL_NAMES:
                        self.assertEqual((installed / name).read_bytes(), (ROOT / name).read_bytes())
        print(f"Verified {len(verify_licenses.NATIVE_PACKAGES)} isolated native legal installs; no engine compilation.")


if __name__ == "__main__":
    unittest.main()
