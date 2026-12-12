"""End-to-end tests for the Cooper-Software package build.

The suite runs ``tools/build.py``, then parses every produced ``.cupk`` with
``cuco`` from the CuKernel checkout and checks the source manifest, the
package metadata, and every ``prog/`` CuEx member.  No QEMU or booted kernel
is required.
"""

from __future__ import annotations

import hashlib
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD_PACKAGES = ROOT / "build" / "packages"
SOURCE_PACKAGES = ROOT / "packages"
CUKERNEL_ROOT = Path(os.environ.get("CUKERNEL_ROOT", r"J:\CuKernel"))
SOURCE_DATE_EPOCH = "315532800"

for directory in (
    CUKERNEL_ROOT / "tools",
    CUKERNEL_ROOT / "tools" / "cuco",
    CUKERNEL_ROOT / "tools" / "mxa",
):
    location = str(directory)
    if location not in sys.path:
        sys.path.insert(0, location)

try:
    import cuco  # type: ignore[import-not-found]
    import mxa  # type: ignore[import-not-found]
except Exception as exc:  # pragma: no cover - broken checkout
    raise unittest.SkipTest(
        f"cannot import cuco/mxa from {CUKERNEL_ROOT}: {exc}"
    )


def environment() -> dict[str, str]:
    env = dict(os.environ)
    env["SOURCE_DATE_EPOCH"] = SOURCE_DATE_EPOCH
    return env


def run_build(*arguments: str) -> subprocess.CompletedProcess:
    command = [sys.executable, str(ROOT / "tools" / "build.py"), *arguments]
    return subprocess.run(
        command,
        cwd=str(ROOT),
        env=environment(),
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        check=False,
    )


def read_manifests() -> dict[str, dict]:
    manifests: dict[str, dict] = {}
    for directory in sorted(SOURCE_PACKAGES.iterdir()):
        manifest_path = directory / "package.json"
        if not manifest_path.is_file():
            continue
        data = json.loads(manifest_path.read_text(encoding="utf-8"))
        manifests[data["name"]] = data
    return manifests


def package_hashes() -> dict[str, str]:
    hashes: dict[str, str] = {}
    for path in sorted(BUILD_PACKAGES.glob("*.cupk")):
        hashes[path.name] = hashlib.sha256(path.read_bytes()).hexdigest()
    return hashes


class PackageBuildTests(unittest.TestCase):
    maxDiff = None

    @classmethod
    def setUpClass(cls) -> None:
        cls.manifests = read_manifests()
        result = run_build()
        if result.returncode != 0:
            raise AssertionError(
                "tools/build.py failed\n"
                f"stdout:\n{result.stdout}\nstderr:\n{result.stderr}"
            )

    def test_check_mode(self) -> None:
        result = run_build("--check")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("PACKAGE", result.stdout)
        self.assertIn("VERSION", result.stdout)
        for name in self.manifests:
            self.assertIn(name, result.stdout)

    def test_every_package_is_built(self) -> None:
        built = {path.stem for path in BUILD_PACKAGES.glob("*.cupk")}
        self.assertEqual(built, set(self.manifests))

    def test_metadata_and_prog_members(self) -> None:
        for name, manifest in self.manifests.items():
            with self.subTest(package=name):
                path = BUILD_PACKAGES / f"{name}.cupk"
                self.assertTrue(path.is_file(), path)
                parsed = cuco.parse_cupk(path)

                self.assertEqual(parsed["name"], name)
                self.assertEqual(parsed["belonging"], name)
                self.assertEqual(parsed["version"], manifest["version"])
                self.assertEqual(parsed["arch"], manifest["arch"])
                self.assertEqual(parsed["description"], manifest["description"])
                self.assertEqual(parsed["auto"], {})
                self.assertEqual(parsed["icon"], {})
                self.assertEqual(
                    [dependency["name"] for dependency in parsed["dependencies"]],
                    manifest.get("relying", []),
                )

                expected_programs = {
                    f"{Path(source).stem}.cuex"
                    for source in manifest["programs"]
                }
                self.assertEqual(set(parsed["prog"]), expected_programs)
                self.assertGreaterEqual(len(parsed["prog"]), 1)

    def test_every_prog_is_a_cuex_for_cu_x86_64(self) -> None:
        for name in self.manifests:
            parsed = cuco.parse_cupk(BUILD_PACKAGES / f"{name}.cupk")
            for member, payload in sorted(parsed["prog"].items()):
                with self.subTest(package=name, program=member):
                    self.assertGreater(len(payload), 0)
                    self.assertEqual(payload[:8], b"MXA\x00\x00\x00\x00\x00")
                    self._assert_cuex_magic(payload)

    def _assert_cuex_magic(self, payload: bytes) -> None:
        descriptor, temporary = tempfile.mkstemp(prefix="cupk-", suffix=".cuex")
        try:
            with os.fdopen(descriptor, "wb") as stream:
                stream.write(payload)
            with mxa.MxaReader(temporary) as archive:
                archive.verify()
                magic = archive.read_member("root/magic", verify=False)
        finally:
            try:
                os.unlink(temporary)
            except OSError:
                pass

        self.assertEqual(len(magic), 64)
        self.assertEqual(magic[:8], b"CUEX\x00\x00\x00\x00")
        self.assertEqual(magic[44], 1, "CuMagic arch must be x86_64 (1)")
        self.assertEqual(magic[46], 1, "CuMagic sys must be cu (1)")

    def test_build_is_deterministic(self) -> None:
        first = package_hashes()
        result = run_build()
        self.assertEqual(result.returncode, 0, result.stderr)
        second = package_hashes()
        self.assertEqual(first, second)


if __name__ == "__main__":
    unittest.main()
