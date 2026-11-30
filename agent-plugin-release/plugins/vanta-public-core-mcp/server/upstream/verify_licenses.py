"""Read-only check of legal text, copies and package metadata; no rights audit."""
from pathlib import Path
import hashlib
import sys
import tomllib
import xml.etree.ElementTree as ET

LEGAL_NAMES = ("LICENSE", "OPEN_CANOPY_CONTRACT.md", "ATTRIBUTION.md")
SCOPES = ('', 'foundation', 'sdk', 'utilities', 'ui', 'windows', 'formats', 'runtime', 'renderer', 'audio', 'examples/audio-renderer', 'sdk/packages/vanta-cpp', 'sdk/packages/vanta-python', 'sdk/packages/vanta-rs', 'sdk/packages/vanta-rs/vanta', 'sdk/packages/vanta-rs/vanta-sys', 'sdk/packages/vanta-rs/vanta-module', 'sdk/packages/vanta-dotnet/src/Vanta.Game', 'sdk/packages/vanta-dotnet/src/Vanta.Interop', 'renderer/examples', 'audio/examples', 'examples/runtime-renderer', 'examples/installed-consumer', 'sdk/examples/plugin', 'sdk/examples/rust', 'sdk/examples/dotnet', 'sdk/templates/cpp-game', 'sdk/templates/python-game')
NATIVE_PACKAGES = {'foundation': 'vanta-foundation', 'sdk': 'vanta-sdk', 'utilities': 'vanta-utilities', 'ui': 'vanta-ui-models', 'windows': 'vanta-windows-ui-support', 'formats': 'vanta-formats', 'runtime': 'vanta-public-runtime', 'renderer': 'vanta-public-renderer', 'audio': 'vanta-public-audio', 'examples/audio-renderer': 'vanta-public-audio-render'}
CANONICAL_SHA256 = {
    "LICENSE": "c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4",
    "OPEN_CANOPY_CONTRACT.md": "71b3e9e86fbd131c0f5854bbec41a149467131dadb7f7ee4f47e2b3c17bc76e7",
}


def verify(root):
    root = Path(root).resolve()
    errors = []
    canonical = {}
    for name in LEGAL_NAMES:
        path = root / name
        if not path.is_file():
            errors.append("Missing root legal document: " + name)
            continue
        canonical[name] = path.read_bytes()
        if name in CANONICAL_SHA256 and hashlib.sha256(canonical[name]).hexdigest() != CANONICAL_SHA256[name]:
            errors.append("Canonical legal text changed: " + name)
    for scope in SCOPES:
        for name in LEGAL_NAMES:
            path = root / scope / name
            if not path.is_file() or path.read_bytes() != canonical.get(name):
                errors.append("Legal copy missing or different: " + path.relative_to(root).as_posix())
    for scope, destination in NATIVE_PACKAGES.items():
        path = root / scope / "CMakeLists.txt"
        source = path.read_text(encoding="utf-8")
        start = source.find("# BEGIN VANTA_PUBLIC_LEGAL")
        end = source.find("# END VANTA_PUBLIC_LEGAL", start)
        block = source[start:end] if 0 <= start < end else ""
        required = ["${CMAKE_CURRENT_SOURCE_DIR}/" + name for name in LEGAL_NAMES]
        required += ["${CMAKE_INSTALL_DATADIR}/" + destination + "/legal", "COMPONENT vanta_legal"]
        if not all(part in block for part in required):
            errors.append("Native legal install rule missing: " + scope)
    for crate in ("vanta", "vanta-sys", "vanta-module"):
        path = root / "sdk/packages/vanta-rs" / crate / "Cargo.toml"
        if tomllib.loads(path.read_text(encoding="utf-8"))["package"].get("license") != "Apache-2.0":
            errors.append("Rust license expression missing: " + crate)
    python = tomllib.loads((root / "sdk/packages/vanta-python/pyproject.toml").read_text(encoding="utf-8"))
    if python["project"].get("license") != {"file": "LICENSE"}:
        errors.append("Python source license metadata missing")
    if set(python["tool"]["setuptools"].get("license-files", ())) != set(LEGAL_NAMES):
        errors.append("Python source legal-file configuration missing")
    for name in ("Vanta.Game", "Vanta.Interop"):
        path = root / "sdk/packages/vanta-dotnet/src" / name / (name + ".csproj")
        project = ET.parse(path).getroot()
        if project.findtext(".//PackageLicenseExpression") != "Apache-2.0":
            errors.append("NuGet license expression missing: " + name)
        packed = {element.attrib.get("Include") for element in project.findall(".//None")
                  if element.attrib.get("Pack") == "true" and element.attrib.get("PackagePath") == ""}
        if not set(LEGAL_NAMES).issubset(packed):
            errors.append("NuGet legal payload missing: " + name)
    wheel_source = (root / "sdk/tools/package_bindings.py").read_text(encoding="utf-8")
    if "License-Expression: Apache-2.0" not in wheel_source or 'info + "licenses/" + name' not in wheel_source:
        errors.append("Standard-library wheel legal metadata/payload missing")
    for message in errors:
        print(message, file=sys.stderr)
    if errors:
        return 1
    print(f"Verified {len(SCOPES)} legal-document scopes and native/Python/Rust/.NET metadata.")
    print("This checks delivery consistency, not ownership, secret clearance or publication approval.")
    return 0


if __name__ == "__main__":
    raise SystemExit(verify(Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]))
