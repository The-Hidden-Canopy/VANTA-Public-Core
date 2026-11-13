"""Build optional binding candidates using local dependencies. Never publishes."""
from __future__ import annotations

import argparse
import base64
import csv
import io
import zipfile
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import venv


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--wheelhouse", type=Path, help="Deprecated; public pure-Python wheel uses only the standard library")
    args = parser.parse_args()
    root = args.source.resolve(strict=True)
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    env = os.environ.copy()
    env.update({"CARGO_HOME": str(out / "cargo-home"), "DOTNET_CLI_TELEMETRY_OPTOUT": "1",
                "DOTNET_SKIP_FIRST_TIME_EXPERIENCE": "1", "NUGET_PACKAGES": str(out / "nuget-cache")})
    for name in list(env):
        if any(word in name.upper() for word in ("TOKEN", "SECRET", "PASSWORD", "CREDENTIAL")):
            env.pop(name)
    logs = out / "logs"
    logs.mkdir()
    records = []

    def run(name, command, cwd=out):
        result = subprocess.run([str(v) for v in command], cwd=cwd, env=env,
                                capture_output=True, text=True, errors="replace", timeout=300)
        (logs / f"{name}.log").write_text(result.stdout + result.stderr, encoding="utf-8")
        records.append({"name": name, "command": [str(v) for v in command], "exit_code": result.returncode})
        print(f"{name}: exit {result.returncode}", flush=True)
        if result.returncode:
            raise RuntimeError(f"{name} failed; inspect local log")

    receipt = {"release_approved": False, "scope": "offline wrapper packaging and local context examples; no engine runtime acceptance",
               "records": records, "passed": False}
    try:
        # Work only on copies; packaging must not contaminate the source manifest.
        work = out / "work"
        shutil.copytree(root / "packages", work / "packages")
        shutil.copytree(root / "examples", work / "examples")
        config = out / "NuGet.Config"
        config.write_text('<configuration><packageSources><clear /></packageSources></configuration>\n', encoding="utf-8")
        feed = out / "nuget"
        feed.mkdir()
        dotnet = shutil.which("dotnet") or str(Path(os.environ.get("ProgramFiles", "")) / "dotnet/dotnet.exe")
        for package in ("Vanta.Interop", "Vanta.Game"):
            project = work / "packages/vanta-dotnet/src" / package / f"{package}.csproj"
            run(f"dotnet-pack-{package}", [dotnet, "pack", project, "-c", "Release", "-o", feed,
                    "--configfile", config, f"-p:PathMap={work}=/_/vanta-sdk", "--nologo"])
        sample = work / "examples/dotnet/OutsideGame.csproj"
        run("dotnet-restore-external", [dotnet, "restore", sample, "--configfile", config, "--source", feed])
        run("dotnet-build-external", [dotnet, "build", sample, "-c", "Release", "--no-restore", "--nologo"])
        run("dotnet-run-external", [dotnet, "run", "--project", sample, "-c", "Release", "--no-build", "--no-restore"])

        cargo = shutil.which("cargo") or str(Path.home() / ".cargo/bin/cargo.exe")
        rust = work / "packages/vanta-rs"
        run("rust-test", [cargo, "test", "--manifest-path", rust / "Cargo.toml", "--locked", "--offline", "--target-dir", out / "rust-target"])
        # Ship a version-pinned directory source. Consumer dependencies have no
        # checkout paths, registry account or development workspace dependency.
        kit = out / "rust-kit"
        vendor = kit / "vendor"
        for package in ("vanta-sys", "vanta"):
            target = vendor / f"{package}-0.1.0"
            shutil.copytree(rust / package, target)
            manifest_path = target / "Cargo.toml"
            text = manifest_path.read_text(encoding="utf-8").replace(', path = "../vanta-sys"', '')
            manifest_path.write_text(text, encoding="utf-8")
            checksums = {p.relative_to(target).as_posix(): sha(p) for p in target.rglob("*") if p.is_file()}
            (target / ".cargo-checksum.json").write_text(json.dumps({"files": checksums, "package": None}), encoding="utf-8")
        rust_example = kit / "example"
        shutil.copytree(work / "examples/rust", rust_example)
        (rust_example / ".cargo").mkdir()
        (rust_example / ".cargo/config.toml").write_text(
            '[source.crates-io]\nreplace-with = "vanta-candidate"\n[source.vanta-candidate]\ndirectory = '
            + '"../vendor"\n', encoding="utf-8")
        run("rust-external", [cargo, "run", "--offline", "--target-dir", out / "rust-external-target"], rust_example)
        relocated_kit = out / "relocated-rust-kit"
        shutil.move(str(kit), relocated_kit)
        run("rust-relocated", [cargo, "run", "--offline", "--target-dir", out / "rust-relocated-target"], relocated_kit / "example")
        shutil.move(str(relocated_kit), kit)

        # Pure Python source needs no compiler or external build dependency.
        # Emit the standard wheel layout and RECORD hashes using the stdlib.
        wheels = out / "wheels"
        wheels.mkdir()
        payload = {"vanta/" + p.name: p.read_bytes() for p in (work / "packages/vanta-python/vanta").iterdir() if p.is_file()}
        info = "vanta_python-0.1.0.dist-info/"
        legal_names = ("LICENSE", "OPEN_CANOPY_CONTRACT.md", "ATTRIBUTION.md")
        for name in legal_names:
            payload[info + "licenses/" + name] = (work / "packages/vanta-python" / name).read_bytes()
        payload[info + "METADATA"] = (
            "Metadata-Version: 2.4\nName: vanta-python\nVersion: 0.1.0\n"
            "Requires-Python: >=3.11\nLicense-Expression: Apache-2.0\n"
            + "".join("License-File: " + name + "\n" for name in legal_names)
            + "\nStandalone public local services.\n").encode()
        payload[info + "WHEEL"] = b"Wheel-Version: 1.0\nGenerator: vanta-public-stdlib\nRoot-Is-Purelib: true\nTag: py3-none-any\n"
        rows = io.StringIO(newline="")
        writer = csv.writer(rows, lineterminator="\n")
        for name, data in sorted(payload.items()):
            digest = base64.urlsafe_b64encode(hashlib.sha256(data).digest()).rstrip(b"=").decode()
            writer.writerow((name, "sha256=" + digest, len(data)))
        writer.writerow((info + "RECORD", "", ""))
        payload[info + "RECORD"] = rows.getvalue().encode()
        with zipfile.ZipFile(wheels / "vanta_python-0.1.0-py3-none-any.whl", "w", compression=zipfile.ZIP_DEFLATED) as archive:
            for name, data in sorted(payload.items()):
                archive.writestr(name, data)
        consumer = out / "python-consumer"
        venv.EnvBuilder(with_pip=True).create(consumer)
        python = consumer / ("Scripts/python.exe" if os.name == "nt" else "bin/python")
        run("python-install", [python, "-m", "pip", "install", "--no-index", "--find-links", wheels, "vanta-python==0.1.0"])
        run("python-import", [python, "-I", "-c", "import vanta; s=vanta.LocalServices(); s.add(1,1,lambda b:b); assert s.invoke(1,1,b'public')==b'public'; print('installed public services passed')"])
        sample_python = out / "python-example"
        shutil.copytree(root / "templates/python-game", sample_python)
        run("python-external", [python, "-I", sample_python / "main.py"])
        receipt["artifacts"] = {p.relative_to(out).as_posix(): sha(p)
                                for folder in (wheels, feed) for p in folder.iterdir() if p.is_file()}
        receipt["passed"] = True
    finally:
        (out / "receipt.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
