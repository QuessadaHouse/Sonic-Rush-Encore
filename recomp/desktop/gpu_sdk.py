"""Pinned Windows development SDKs for the two SDL GPU backends."""
from pathlib import Path
import hashlib
import os
import subprocess
import urllib.request
import zipfile

SDK = "SDL3-3.4.20"
ARCHIVES = [
    ("libsdl-org/SDL", "release-3.4.20", "SDL3-devel-3.4.20-mingw.zip",
     "5d321d3d2d499cfabad3023921e4b56bbec03558060f4e195ce626d200126442"),
    ("microsoft/DirectXShaderCompiler", "v1.10.2611", "dxc_2026_11_26.zip",
     "c3a3a2ae487b80907671eb2b141749a875fe316f50de228d1bf20eb96374f113"),
]


def verify_cached_member(package, item, gpu):
    member = package.getinfo(item)
    target = gpu / item
    # A validated archive does not imply that already-extracted
    # tools are intact. Refuse redirected or modified cached files.
    if not target.resolve().is_relative_to(gpu.resolve()):
        raise ValueError("GPU SDK archive path escapes cache: " + item)
    for path_part in (target, *target.parents):
        if path_part == gpu.parent:
            break
        if path_part.is_symlink() or (hasattr(path_part, "is_junction") and path_part.is_junction()):
            raise ValueError("Redirected GPU SDK cache path: " + item)
    if not target.exists():
        package.extract(member, gpu)
    if member.is_dir():
        if not target.is_dir():
            raise ValueError("Missing GPU SDK directory: " + item)
        return
    if not target.is_file():
        raise ValueError("Missing GPU SDK cache file: " + item)
    with package.open(member) as expected, target.open("rb") as actual:
        if hashlib.file_digest(expected, "sha256").digest() != hashlib.file_digest(actual, "sha256").digest():
            raise ValueError("GPU SDK cache integrity check failed: " + item)


def prepare(out, here):
    gpu = out / "gpu"
    cache = Path(os.environ.get("RUSH_GPU_CACHE", out))
    cache.mkdir(parents=True,exist_ok=True)
    for repo, tag, name, sha in ARCHIVES:
        path = cache / name
        if not path.exists():
            url = f"https://github.com/{repo}/releases/download/{tag}/{name}"
            tmp = path.with_suffix(".part")
            urllib.request.urlretrieve(url, tmp)
            if hashlib.sha256(tmp.read_bytes()).hexdigest() != sha:
                raise ValueError(name)
            tmp.replace(path)
        if hashlib.sha256(path.read_bytes()).hexdigest() != sha:
            raise ValueError(name)
        with zipfile.ZipFile(path) as package:
            for item in package.namelist():
                if ("x86_64-w64-mingw32/" in item or "bin/x64/" in item or "LICENSE" in item):
                    verify_cached_member(package, item, gpu)
    dxc = gpu / "bin/x64/dxc.exe"
    arrays = []
    for fmt in ("dxil", "spirv"):
        for entry, profile in (("vertex","vs_6_0"),("pixel","ps_6_0")):
            shader = out / (entry+"."+fmt)
            args = ["-spirv"] if fmt=="spirv" else []
            subprocess.run([dxc, "-T",profile, "-E",entry,"-DSDL_GPU=1",*args,
                            "-Fo",shader,here/"display.hlsl"],check=True)
            arrays.append(f"static const unsigned char {entry}_{fmt}[]={{"+
                          ",".join(map(str,shader.read_bytes()))+"};\n")
    target = out / "modern.inc"
    contents = "".join(arrays)
    if not target.exists() or target.read_text() != contents:
        target.write_text(contents)
    return gpu / SDK / "x86_64-w64-mingw32"
