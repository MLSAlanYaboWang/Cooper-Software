#!/usr/bin/env python3
"""Build every Cooper-Software CuPk package for x86_64.

Each package directory contains ``package.json`` (the source manifest) and
freestanding C++ programs.  Programs are compiled for
``x86_64-unknown-none-elf`` against ``lib/libcu.hpp`` and ``lib/start.cpp``,
linked by CuLinker into CuEx images, then packed by ``cuco.build_cupk`` into
``build/packages/<name>.cupk``.

Tool discovery (environment overrides):
    CXX            default F:\\LLVM\\bin\\clang++.exe
    LD             default F:\\LLVM\\bin\\ld.lld.exe      (recorded, not used)
    CULINKER       default J:\\CuKernel\\tools\\linker\\culinker.py
    CUKERNEL_ROOT  default J:\\CuKernel

The driver adds ``<CUKERNEL_ROOT>/tools/cuco`` and
``<CUKERNEL_ROOT>/tools/mxa`` to ``sys.path`` and imports ``cuco``.

Output is deterministic: SOURCE_DATE_EPOCH defaults to 315532800
(1980-01-01T00:00:00Z) and ``build/`` is removed at the start of every
build.  ``--check`` is read-only.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import struct
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LIB_DIR = ROOT / "lib"
PACKAGES_DIR = ROOT / "packages"
BUILD_DIR = ROOT / "build"
PACKAGES_OUT = BUILD_DIR / "packages"
DEFAULT_SOURCE_DATE_EPOCH = "315532800"

NAME_RE = re.compile(r"[A-Za-z0-9][A-Za-z0-9._-]*\Z")
VERSION_RE = re.compile(r"(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\Z")

COMPILE_FLAGS = [
    "--target=x86_64-unknown-none-elf",
    "-std=c++20",
    "-ffreestanding",
    "-fno-exceptions",
    "-fno-rtti",
    "-fno-pic",
    "-fno-pie",
    "-fno-stack-protector",
    "-fno-builtin",
    "-mcmodel=large",
    "-mgeneral-regs-only",
    "-mno-mmx",
    "-mno-sse",
    "-mno-sse2",
    "-mno-avx",
    "-mno-avx2",
    "-mno-80387",
    "-O2",
    "-Wall",
    "-Wextra",
    "-Wpedantic",
    "-Werror",
]


class BuildError(Exception):
    """A deterministic, user-facing build failure."""


# ---------------------------------------------------------------------------
# Tool discovery and imports
# ---------------------------------------------------------------------------


@dataclass(frozen=True)
class Tools:
    cxx: Path
    ld: Path
    culinker: Path
    kernel_root: Path


def discover_tools() -> Tools:
    def env_path(name: str, default: str) -> Path:
        value = os.environ.get(name)
        return Path(value) if value else Path(default)

    tools = Tools(
        cxx=env_path("CXX", r"F:\LLVM\bin\clang++.exe"),
        ld=env_path("LD", r"F:\LLVM\bin\ld.lld.exe"),
        culinker=env_path(
            "CULINKER", r"J:\CuKernel\tools\linker\culinker.py"
        ),
        kernel_root=env_path("CUKERNEL_ROOT", r"J:\CuKernel"),
    )
    if not tools.cxx.is_file():
        raise BuildError(
            f"clang++ not found at {tools.cxx}; set CXX to the compiler path"
        )
    if not tools.culinker.is_file():
        raise BuildError(
            f"CuLinker not found at {tools.culinker}; set CULINKER to "
            "tools/linker/culinker.py"
        )
    if not tools.kernel_root.is_dir():
        raise BuildError(
            f"CuKernel root not found at {tools.kernel_root}; set "
            "CUKERNEL_ROOT"
        )
    return tools


_TOOLCHAIN: tuple[object, object] | None = None


def load_cuco(tools: Tools) -> tuple[object, object]:
    """Import cuco and mxa from the CuKernel checkout."""
    global _TOOLCHAIN
    if _TOOLCHAIN is not None:
        return _TOOLCHAIN

    tools_dir = tools.kernel_root / "tools"
    cuco_dir = tools_dir / "cuco"
    mxa_dir = tools_dir / "mxa"
    for directory, label in (
        (cuco_dir, "cuco"),
        (tools_dir, "tools (cuco parent)"),
        (mxa_dir, "mxa"),
    ):
        if not directory.is_dir():
            raise BuildError(
                f"cannot find the {label} directory at {directory}; check "
                "CUKERNEL_ROOT"
            )
        location = str(directory)
        if location not in sys.path:
            sys.path.insert(0, location)

    try:
        import cuco  # type: ignore[import-not-found]
        import mxa  # type: ignore[import-not-found]
    except Exception as exc:  # pragma: no cover - broken checkout
        raise BuildError(
            "cannot import cuco/mxa from "
            f"{tools.kernel_root / 'tools'}: {exc}"
        ) from exc

    _TOOLCHAIN = (cuco, mxa)
    return _TOOLCHAIN


# ---------------------------------------------------------------------------
# Source manifests
# ---------------------------------------------------------------------------


@dataclass
class Package:
    directory: Path
    name: str
    version: str
    arch: str
    description: str
    relying: list[str]
    programs: list[Path]
    auto: list[Path] = field(default_factory=list)

    @property
    def program_names(self) -> list[str]:
        return [source.stem for source in self.programs]


def _require_text(data: dict, key: str, where: Path) -> str:
    value = data.get(key)
    if not isinstance(value, str) or not value:
        raise BuildError(f"{where}: field {key!r} must be non-empty text")
    return value


def _string_list(data: dict, key: str, where: Path, required: bool) -> list[str]:
    if key not in data and not required:
        return []
    value = data.get(key)
    if not isinstance(value, list) or not all(isinstance(item, str) for item in value):
        raise BuildError(f"{where}: field {key!r} must be a list of strings")
    return list(value)


def load_package(directory: Path) -> Package:
    manifest_path = directory / "package.json"
    if not manifest_path.is_file():
        raise BuildError(f"{manifest_path}: file is missing")
    try:
        data = json.loads(manifest_path.read_text(encoding="utf-8"))
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as exc:
        raise BuildError(f"{manifest_path}: cannot read package.json: {exc}") from exc
    if not isinstance(data, dict):
        raise BuildError(f"{manifest_path}: the top level must be an object")

    name = _require_text(data, "name", manifest_path)
    if not NAME_RE.fullmatch(name):
        raise BuildError(
            f"{manifest_path}: name {name!r} must start with a letter or digit "
            "and contain only letters, digits, '.', '_' or '-'"
        )
    version = _require_text(data, "version", manifest_path)
    if not VERSION_RE.fullmatch(version):
        raise BuildError(
            f"{manifest_path}: version {version!r} is not MAJOR.MINOR.PATCH"
        )
    arch = _require_text(data, "arch", manifest_path)
    if arch not in ("x86_64", "aarch64", "all"):
        raise BuildError(
            f"{manifest_path}: arch {arch!r} must be x86_64, aarch64 or all"
        )
    description = data.get("description", "")
    if not isinstance(description, str):
        raise BuildError(f"{manifest_path}: field 'description' must be text")
    relying = _string_list(data, "relying", manifest_path, required=False)

    sources = _string_list(data, "programs", manifest_path, required=True)
    if not sources:
        raise BuildError(f"{manifest_path}: 'programs' must list at least one source")
    programs: list[Path] = []
    stems: set[str] = set()
    for relative in sources:
        source = (directory / relative).resolve()
        try:
            source.relative_to(directory.resolve())
        except ValueError:
            raise BuildError(
                f"{manifest_path}: program source {relative!r} escapes the package"
            )
        if source.suffix.lower() not in (".cpp", ".cc", ".cxx"):
            raise BuildError(
                f"{manifest_path}: program source {relative!r} must be C++"
            )
        if not source.is_file():
            raise BuildError(f"{manifest_path}: program source {relative!r} is missing")
        if source.stem in stems:
            raise BuildError(
                f"{manifest_path}: duplicate program name {source.stem!r}"
            )
        stems.add(source.stem)
        programs.append(source)

    auto_relatives = _string_list(data, "auto", manifest_path, required=False)
    auto: list[Path] = []
    for relative in auto_relatives:
        source = (directory / relative).resolve()
        try:
            source.relative_to(directory.resolve())
        except ValueError:
            raise BuildError(
                f"{manifest_path}: AutoRun script {relative!r} escapes the package"
            )
        if source.suffix.lower() != ".cush":
            raise BuildError(
                f"{manifest_path}: AutoRun script {relative!r} must end with .cush"
            )
        if not source.is_file():
            raise BuildError(
                f"{manifest_path}: AutoRun script {relative!r} is missing"
            )
        auto.append(source)

    return Package(
        directory=directory,
        name=name,
        version=version,
        arch=arch,
        description=description,
        relying=relying,
        programs=programs,
        auto=auto,
    )


def load_packages() -> list[Package]:
    if not PACKAGES_DIR.is_dir():
        raise BuildError(f"packages directory is missing: {PACKAGES_DIR}")
    packages: list[Package] = []
    seen: set[str] = set()
    for directory in sorted(PACKAGES_DIR.iterdir(), key=lambda item: item.name.lower()):
        if not directory.is_dir() or not (directory / "package.json").is_file():
            continue
        package = load_package(directory)
        if package.name in seen:
            raise BuildError(f"duplicate package name {package.name!r}")
        seen.add(package.name)
        packages.append(package)
    if not packages:
        raise BuildError(f"no packages found under {PACKAGES_DIR}")
    return packages


# ---------------------------------------------------------------------------
# Compilation, linking, verification
# ---------------------------------------------------------------------------


def _run(command: list[str], env: dict[str, str], what: str) -> subprocess.CompletedProcess:
    try:
        return subprocess.run(
            command,
            cwd=str(ROOT),
            env=env,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            check=False,
        )
    except OSError as exc:
        raise BuildError(f"cannot run {what}: {exc}") from exc


def compile_source(source: Path, output: Path, tools: Tools, env: dict[str, str]) -> None:
    output.parent.mkdir(parents=True, exist_ok=True)
    command = [
        str(tools.cxx),
        *COMPILE_FLAGS,
        "-I",
        str(LIB_DIR),
        "-c",
        str(source),
        "-o",
        str(output),
    ]
    result = _run(command, env, f"clang++ on {source.name}")
    if result.returncode != 0:
        raise BuildError(
            f"compilation failed for {source}:\n{result.stdout.strip()}"
        )


_SHIM_WARNED = False


def _link_with_compatibility_shim(
    objects: list[Path],
    output: Path,
    tools: Tools,
    env: dict[str, str],
) -> None:
    """Link with the in-memory fix for the known CuMagic layout bug.

    The real CuLinker is always tried first.  A working checkout never uses
    this path.  If the linker's ``_pack_magic`` packs 15 struct fields for 14
    values (the arch/sys edit), this shim supplies the documented 64-byte
    CuMagic layout, with arch at byte 44 and sys at byte 46.  The kernel
    tool sources are never modified.
    """
    global _SHIM_WARNED
    if not _SHIM_WARNED:
        print(
            "[build] warning: CuLinker's CuMagic packer is broken; using an "
            "in-memory compatibility shim (arch at offset 44, sys at 46)",
            file=sys.stderr,
        )
        _SHIM_WARNED = True

    import importlib.util

    specification = importlib.util.spec_from_file_location(
        "culinker_compat", str(tools.culinker)
    )
    if specification is None or specification.loader is None:
        raise BuildError(f"cannot load CuLinker from {tools.culinker}")
    module = importlib.util.module_from_spec(specification)
    sys.modules[specification.name] = module
    try:
        specification.loader.exec_module(module)
    except Exception as exc:
        raise BuildError(f"cannot import CuLinker for the compatibility shim: {exc}") from exc

    def pack_magic(image, manifest_size: int, string_size: int) -> bytes:
        flags = module.MAGIC_FLAG_PIE if image.pie else 0
        body = struct.pack(
            "<8sHHHHIIIIQIHHI",
            module.MAGIC_CUEX,
            module.FORMAT_VERSION,
            module.MAGIC_SIZE,
            module.KIND_CUEX,
            flags,
            module.ABI_SYSV_AMD64,
            manifest_size,
            string_size,
            image.entry_segment,
            image.entry_offset,
            0,
            image.arch,
            image.sys,
            0,
        )
        return body + b"\x00" * (module.MAGIC_SIZE - len(body))

    module._pack_magic = pack_magic
    arguments = [str(path) for path in objects]
    arguments += [
        "-o",
        str(output),
        "--entry",
        "_start",
        "--image-base",
        "0x10000000000",
        "--arch",
        "x86_64",
        "--sys",
        "cu",
        "--no-verify",
        "--quiet",
    ]
    previous = {key: os.environ.get(key) for key in ("SOURCE_DATE_EPOCH",)}
    os.environ.update(env)
    try:
        status = module.main(arguments)
    finally:
        for key, value in previous.items():
            if value is None:
                os.environ.pop(key, None)
            else:
                os.environ[key] = value
    if status != 0:
        raise BuildError(f"CuLinker compatibility link failed for {output.name}")


def link_image(objects: list[Path], output: Path, tools: Tools, env: dict[str, str]) -> None:
    output.parent.mkdir(parents=True, exist_ok=True)
    command = [
        sys.executable,
        str(tools.culinker),
        *[str(path) for path in objects],
        "-o",
        str(output),
        "--entry",
        "_start",
        "--image-base",
        "0x10000000000",
        "--arch",
        "x86_64",
        "--sys",
        "cu",
        "--quiet",
    ]
    result = _run(command, env, "CuLinker")
    if result.returncode == 0:
        return
    combined = result.stdout or ""
    if "pack expected 15 items for packing" in combined:
        _link_with_compatibility_shim(objects, output, tools, env)
        return
    raise BuildError(
        f"CuLinker failed for {output.name}:\n{combined.strip()}"
    )


def verify_cuex(path: Path, mxa_module: object) -> None:
    try:
        with mxa_module.MxaReader(str(path)) as archive:
            archive.verify()
            magic = archive.read_member("root/magic", verify=False)
    except Exception as exc:
        raise BuildError(f"{path}: invalid CuEx container: {exc}") from exc

    if len(magic) != 64:
        raise BuildError(f"{path}: root/magic is {len(magic)} bytes, expected 64")
    if magic[:8] != b"CUEX\x00\x00\x00\x00":
        raise BuildError(f"{path}: root/magic does not start with CUEX")
    if magic[44] != 1:
        raise BuildError(
            f"{path}: CuMagic arch at offset 44 is {magic[44]}, expected 1 "
            "(x86_64)"
        )
    if magic[46] != 1:
        raise BuildError(
            f"{path}: CuMagic sys at offset 46 is {magic[46]}, expected 1 (cu)"
        )


# ---------------------------------------------------------------------------
# Package build
# ---------------------------------------------------------------------------


def _verify_package(parsed: dict, package: Package) -> None:
    problems: list[str] = []
    if parsed.get("name") != package.name:
        problems.append(
            f"name is {parsed.get('name')!r}, expected {package.name!r}"
        )
    if parsed.get("version") != package.version:
        problems.append(
            f"version is {parsed.get('version')!r}, expected {package.version!r}"
        )
    if parsed.get("arch") != package.arch:
        problems.append(
            f"arch is {parsed.get('arch')!r}, expected {package.arch!r}"
        )
    expected_programs = {f"{source.stem}.cuex" for source in package.programs}
    if set(parsed.get("prog", {})) != expected_programs:
        problems.append(
            "prog members are "
            f"{sorted(parsed.get('prog', {}))}, expected "
            f"{sorted(expected_programs)}"
        )
    if parsed.get("rely") != "\n".join(package.relying):
        problems.append(
            f"rely is {parsed.get('rely')!r}, expected "
            f"{chr(10).join(package.relying)!r}"
        )
    if problems:
        raise BuildError(
            f"packed package {package.name} failed verification: "
            + "; ".join(problems)
        )


def build_package(
    package: Package,
    tools: Tools,
    cuco_module: object,
    mxa_module: object,
    start_object: Path,
    keep_clang: bool,
    env: dict[str, str],
) -> Path:
    if package.arch != "x86_64":
        raise BuildError(
            f"package {package.name}: arch {package.arch!r} is not supported by "
            "this x86_64-only repository"
        )

    object_directory = BUILD_DIR / "obj" / package.name
    cuex_directory = BUILD_DIR / "cuex" / package.name
    object_directory.mkdir(parents=True, exist_ok=True)
    cuex_directory.mkdir(parents=True, exist_ok=True)

    prog: dict[str, bytes] = {}
    for source in package.programs:
        object_path = object_directory / f"{source.stem}.o"
        cuex_path = cuex_directory / f"{source.stem}.cuex"
        compile_source(source, object_path, tools, env)
        link_image([start_object, object_path], cuex_path, tools, env)
        verify_cuex(cuex_path, mxa_module)
        prog[f"{source.stem}.cuex"] = cuex_path.read_bytes()
        if not keep_clang:
            object_path.unlink(missing_ok=True)

    auto: dict[str, bytes] = {}
    for script in package.auto:
        relative = script.relative_to(package.directory.resolve()).as_posix()
        auto[relative] = script.read_bytes()

    blob = cuco_module.build_cupk(
        belonging=package.name,
        arch=package.arch,
        version=package.version,
        rely=package.relying,
        prog=prog,
        auto=auto or None,
        icon=None,
        description=package.description,
    )
    parsed = cuco_module.parse_cupk(blob)
    _verify_package(parsed, package)

    PACKAGES_OUT.mkdir(parents=True, exist_ok=True)
    output = PACKAGES_OUT / f"{package.name}.cupk"
    temporary = output.with_suffix(".cupk.tmp")
    temporary.write_bytes(blob)
    os.replace(temporary, output)
    return output


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------


def print_table(packages: list[Package]) -> None:
    rows = [("PACKAGE", "VERSION", "ARCH", "PROGRAMS", "RELY")]
    for package in packages:
        rely = ",".join(package.relying) if package.relying else "-"
        rows.append(
            (
                package.name,
                package.version,
                package.arch,
                str(len(package.programs)),
                rely,
            )
        )
    widths = [max(len(row[column]) for row in rows) for column in range(4)]
    for row in rows:
        print(
            f"{row[0]:<{widths[0]}}  {row[1]:<{widths[1]}}  "
            f"{row[2]:<{widths[2]}}  {row[3]:<{widths[3]}}  {row[4]}"
        )


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="build.py",
        description="Build Cooper-Software CuPk packages for x86_64.",
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="validate the source manifests, print the package table and exit",
    )
    parser.add_argument(
        "--package",
        metavar="NAME",
        help="build only the named package (belonging)",
    )
    parser.add_argument(
        "--keep-clang",
        action="store_true",
        help="keep the intermediate clang object files under build/obj/",
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    arguments = parser.parse_args(argv)

    try:
        tools = discover_tools()
        cuco_module, mxa_module = load_cuco(tools)
        packages = load_packages()

        if arguments.package:
            selected = [
                package
                for package in packages
                if package.name == arguments.package
                or package.directory.name == arguments.package
            ]
            if not selected:
                raise BuildError(
                    f"unknown package {arguments.package!r}; available: "
                    + ", ".join(package.name for package in packages)
                )
            packages = selected

        if arguments.check:
            print_table(packages)
            print()
            print(f"CXX:       {tools.cxx}")
            print(f"LD:        {tools.ld}")
            print(f"CULINKER:  {tools.culinker}")
            print(f"CuKernel:  {tools.kernel_root}")
            print(f"cuco:      {getattr(cuco_module, '__version__', 'unknown')}")
            return 0

        os.environ.setdefault("SOURCE_DATE_EPOCH", DEFAULT_SOURCE_DATE_EPOCH)
        env = dict(os.environ)
        env["SOURCE_DATE_EPOCH"] = env.get(
            "SOURCE_DATE_EPOCH", DEFAULT_SOURCE_DATE_EPOCH
        )

        if BUILD_DIR.exists():
            shutil.rmtree(BUILD_DIR)
        PACKAGES_OUT.mkdir(parents=True, exist_ok=True)
        object_root = BUILD_DIR / "obj"
        object_root.mkdir(parents=True, exist_ok=True)

        start_object = object_root / "start.o"
        compile_source(LIB_DIR / "start.cpp", start_object, tools, env)

        for package in packages:
            output = build_package(
                package,
                tools,
                cuco_module,
                mxa_module,
                start_object,
                arguments.keep_clang,
                env,
            )
            print(
                f"built {package.name} {package.version} "
                f"({len(package.programs)} program(s)) -> {output}"
            )

        if not arguments.keep_clang and object_root.exists():
            shutil.rmtree(object_root)
        return 0

    except BuildError as exc:
        print(f"build: error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
