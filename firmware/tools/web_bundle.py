"""Build or verify a portable, uncompressed logger web bundle (USTAR).

Extract releases beneath /www/bundles on SD, then activate through /recovery.
The same archive can be uploaded directly through the recovery interface.
"""
import argparse
import hashlib
import io
import json
from pathlib import Path, PurePosixPath
import re
import tarfile


CAPABILITIES = ["config", "sensors", "files", "orientation", "recording_profiles"]
CONFIG_API_VERSION = 2
MAX_FILES = 32
MAX_MANIFEST = 8192
MAX_FILE = 4 * 1024 * 1024
MAX_PACKAGE = 16 * 1024 * 1024


def safe_path(value):
    parts = PurePosixPath(value).parts
    return (0 < len(value) <= 95 and not value.startswith("/") and "\\" not in value
            and all(re.fullmatch(r"[A-Za-z0-9_.-]+", part) and part not in (".", "..") and not part.endswith(".") for part in parts)
            and "/".join(parts) == value)


def build(source, output, version):
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]{0,19}", version):
        raise ValueError("version must be 1-20 letters, numbers, dots, underscores or hyphens")
    files = sorted(p for p in source.rglob("*") if p.is_file() and p.suffix in (".html", ".css", ".js", ".json", ".svg", ".png", ".ico"))
    if not 1 <= len(files) <= MAX_FILES or source / "index.html" not in files:
        raise ValueError("bundle requires index.html and at most 32 files")
    entries = []
    for path in files:
        name = path.relative_to(source).as_posix()
        if path.is_symlink() or not safe_path(name) or name.lower() == "manifest.json" or path.stat().st_size > MAX_FILE:
            raise ValueError(f"unsupported asset: {name}")
        entries.append(dict(path=name, size=path.stat().st_size, sha256=hashlib.sha256(path.read_bytes()).hexdigest()))
    compatibility = dict(api_min=1, api_max=1, config_api_min=CONFIG_API_VERSION,
                         config_api_max=CONFIG_API_VERSION, requires=CAPABILITIES)
    digest = hashlib.sha256(json.dumps(dict(files=entries, **compatibility), sort_keys=True).encode()).hexdigest()[:10]
    bundle = f"{version}-{digest}"
    manifest = dict(schema="bodaqs.web.v1", bundle=bundle, api_min=1, api_max=1,
                    config_api_min=CONFIG_API_VERSION, config_api_max=CONFIG_API_VERSION,
                    requires=CAPABILITIES, files=entries)
    if any(len(bundle) + 1 + len(entry["path"]) > 95 for entry in entries):
        raise ValueError("bundle prefix and asset path exceed 95 bytes")
    encoded = json.dumps(manifest, separators=(",", ":")).encode()
    if len(encoded) > MAX_MANIFEST:
        raise ValueError("manifest exceeds 8192 bytes")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tarfile.open(output, "w", format=tarfile.USTAR_FORMAT) as archive:
        info = tarfile.TarInfo(f"{bundle}/manifest.json")
        info.size = len(encoded)
        archive.addfile(info, io.BytesIO(encoded))
        for path, entry in zip(files, entries):
            info = tarfile.TarInfo(f"{bundle}/{entry['path']}")
            info.size = entry["size"]
            archive.addfile(info, path.open("rb"))
    if output.stat().st_size > MAX_PACKAGE:
        output.unlink()
        raise ValueError("archive exceeds 16 MiB")
    return bundle


def verify(path):
    if path.stat().st_size > MAX_PACKAGE:
        raise ValueError("archive exceeds 16 MiB")
    with tarfile.open(path, "r:") as archive:
        members = archive.getmembers()
        if not members or not members[0].name.endswith("/manifest.json") or members[0].size > MAX_MANIFEST:
            raise ValueError("manifest must be the first member and bounded")
        manifest = json.load(archive.extractfile(members[0]))
        bundle = manifest["bundle"]
        if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]{0,30}", bundle):
            raise ValueError("invalid bundle identifier")
        if manifest["schema"] != "bodaqs.web.v1" or not manifest["api_min"] <= 1 <= manifest["api_max"]:
            raise ValueError("incompatible manifest")
        if not manifest.get("config_api_min", 0) <= CONFIG_API_VERSION <= manifest.get("config_api_max", 0):
            raise ValueError("incompatible configuration contract")
        if not set(manifest["requires"]).issubset(CAPABILITIES):
            raise ValueError("unsupported capability")
        entries = manifest["files"]
        if not 1 <= len(entries) <= MAX_FILES or len(members) != len(entries) + 1:
            raise ValueError("member count differs from manifest")
        expected = {f"{bundle}/manifest.json": None}
        for entry in entries:
            if not safe_path(entry["path"]) or entry["path"].lower() == "manifest.json" or not 0 <= entry["size"] <= MAX_FILE:
                raise ValueError("unsafe manifest path or size")
            name = f"{bundle}/{entry['path']}"
            if name.lower() in {key.lower() for key in expected}:
                raise ValueError("duplicate manifest path")
            expected[name] = entry
        if f"{bundle}/index.html" not in expected:
            raise ValueError("missing index.html")
        seen = set()
        for member in members:
            if not member.isfile() or member.name not in expected or member.name in seen:
                raise ValueError("unexpected, duplicate or non-file archive member")
            seen.add(member.name)
            entry = expected[member.name]
            if entry and (member.size != entry["size"] or hashlib.sha256(archive.extractfile(member).read()).hexdigest() != entry["sha256"]):
                raise ValueError(f"asset integrity failed: {member.name}")
        return bundle


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    release = sub.add_parser("build")
    release.add_argument("--source", type=Path, default=Path(__file__).resolve().parents[1] / "www/app")
    release.add_argument("--output", type=Path, required=True)
    release.add_argument("--version", default="0.1.0")
    check = sub.add_parser("verify")
    check.add_argument("archive", type=Path)
    args = parser.parse_args()
    try:
        bundle = build(args.source, args.output, args.version) if args.command == "build" else verify(args.archive)
        print(bundle)
    except (ValueError, KeyError, TypeError, OSError, tarfile.TarError, json.JSONDecodeError) as error:
        parser.exit(1, f"Bundle rejected: {error}\n")


if __name__ == "__main__":
    main()
