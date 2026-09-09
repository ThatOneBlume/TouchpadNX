"""Package verified local outputs; never writes to a console or external drive."""
from pathlib import Path
import hashlib
import json
import shutil
import struct
import subprocess
import zipfile

ROOT = Path(__file__).resolve().parent.parent
DIST = ROOT / "dist"
VERSION = "0.3.2"
TITLE = "00FF54504E580001"


def pfs_entries(data):
    assert data[:4] == b"PFS0", "Invalid sysmodule container"
    count, strings_size = struct.unpack_from("<II", data, 4)
    assert 0 < count < 20
    strings = 16 + count * 24
    base = strings + strings_size
    result = {}
    for index in range(count):
        offset, size, name, _ = struct.unpack_from("<QQII", data, 16 + index * 24)
        assert name < strings_size and base + offset + size <= len(data)
        filename = data[strings + name:strings + strings_size].split(b"\0", 1)[0].decode()
        result[filename] = data[base + offset:base + offset + size]
    return result


def tracked(directory):
    """Source archives can be repackaged without any .git directories."""
    if (directory / ".git").exists():
        raw = subprocess.check_output(["git", "-C", str(directory), "ls-files", "-z"])
        return [directory / name.decode("utf-8") for name in raw.split(b"\0") if name]
    return sorted(path for path in directory.rglob("*") if path.is_file())


def main():
    DIST.mkdir(exist_ok=True)
    nsp = ROOT / "sysmodule/out/nintendo_nx_arm64_armv8a/release/TouchpadNX.nsp"
    ovl = ROOT / "overlay/TouchpadNX.ovl"
    nro = ROOT / "diagnostic/TouchpadNX-Diagnostic.nro"
    entries = pfs_entries(nsp.read_bytes())
    assert entries["main"][:4] == b"NSO0"
    npdm = entries["main.npdm"]
    assert npdm[:4] == b"META"
    aci_offset = struct.unpack_from("<I", npdm, 0x70)[0]
    assert npdm[aci_offset:aci_offset + 4] == b"ACI0"
    assert struct.unpack_from("<Q", npdm, aci_offset + 0x10)[0] == int(TITLE, 16)
    for path in (ovl, nro):
        assert path.read_bytes()[0x10:0x14] == b"NRO0", f"Invalid NRO: {path}"

    sd = DIST / "sdcard"
    content = f"atmosphere/contents/{TITLE}"
    binaries = {
        f"{content}/exefs.nsp": nsp,
        "switch/.overlays/TouchpadNX.ovl": ovl,
        "switch/TouchpadNX/TouchpadNX-Diagnostic.nro": nro,
    }
    metadata = {f"{content}/mitm.lst": b"hid\n", f"{content}/flags/boot2.flag": b""}
    for relative, source in binaries.items():
        destination = sd / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, destination)
    for relative, value in metadata.items():
        destination = sd / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        destination.write_bytes(value)

    documents = ["README.md", "README_RU.md", "CHANGELOG.md", "LICENSE", "LICENSE-libtesla", "LICENSE-libnx.md", "THIRD_PARTY.md",
                 "dependencies.lock.json", "docs/DEVELOPMENT.md", "docs/HARDWARE-CHECK.md"]
    archive = DIST / f"TouchpadNX-{VERSION}-experimental.zip"
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for relative in sorted([*binaries, *metadata]):
            z.write(sd / relative, "sdcard/" + relative)
        for relative in documents:
            z.write(ROOT / relative, relative)
        manifest = "".join(f"{hashlib.sha256((sd / name).read_bytes()).hexdigest()}  sdcard/{name}\n"
                           for name in sorted([*binaries, *metadata]))
        z.writestr("SHA256SUMS.txt", manifest)
    with zipfile.ZipFile(archive) as z:
        assert z.testzip() is None
        assert "sdcard/switch/.overlays/TouchpadNX.ovl" in z.namelist()
        assert z.read(f"sdcard/{content}/mitm.lst") == b"hid\n"
        for relative, source in binaries.items():
            assert z.read("sdcard/" + relative) == source.read_bytes()

    shutil.copyfile(nro, DIST / nro.name)
    lock = json.loads((ROOT / "dependencies.lock.json").read_text(encoding="utf-8"))
    sources = DIST / f"TouchpadNX-{VERSION}-source.zip"
    own = []
    allowed_suffixes = {".cpp", ".hpp", ".h", ".json", ".mk", ".ps1", ".py", ".md", ".txt"}
    for folder in ("common", "sysmodule", "overlay", "diagnostic", "scripts", "tests", "docs"):
        for path in (ROOT / folder).rglob("*"):
            relative = path.relative_to(ROOT)
            if path.is_file() and not any(p in {"build", "out", "__pycache__"} for p in relative.parts):
                if path.suffix in allowed_suffixes or path.name == "Makefile":
                    own.append(path)
    own += [ROOT / name for name in documents if "/" not in name]
    own.append(ROOT / ".gitignore")
    with zipfile.ZipFile(sources, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for path in sorted(set(own)):
            z.write(path, "TouchpadNX/" + path.relative_to(ROOT).as_posix())
        for source in lock["sources"]:
            directory = ROOT / source["path"]
            assert directory.is_dir(), f"Missing corresponding source: {directory}"
            if (directory / ".git").exists():
                revision = subprocess.check_output(["git", "-C", str(directory), "rev-parse", "HEAD"], text=True).strip()
                assert revision == source["commit"], f"Unexpected source revision: {source['name']}"
            for path in tracked(directory):
                if path.is_file():
                    z.write(path, "TouchpadNX/" + path.relative_to(ROOT).as_posix())
    with zipfile.ZipFile(sources) as z:
        assert z.testzip() is None
        for source in lock["sources"]:
            assert any(n.startswith("TouchpadNX/" + source["path"] + "/") for n in z.namelist())

    artifacts = (archive, DIST / nro.name, sources)
    (DIST / "SHA256SUMS.txt").write_text("".join(
        f"{hashlib.sha256(path.read_bytes()).hexdigest()}  {path.name}\n" for path in artifacts), encoding="ascii")
    for path in artifacts:
        print(f"Verified: {path.name} ({path.stat().st_size:,} bytes)")


if __name__ == "__main__":
    main()
