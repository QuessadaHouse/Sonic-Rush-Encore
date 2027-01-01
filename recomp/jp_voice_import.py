"""Import mapped Japanese voice samples from user's verified cartridges only."""
from pathlib import Path
import hashlib
import json
import os
import struct
import sys
import tempfile
from cartridge import Rom

USA = "9fb3c797f08fd69d7f52f1266d2f0ab6c37727a3b4e808910d5d5a9599b26986"
JAPAN = "90cb9fac515a53228c3e771262c73df0f94a818861eed06fbd29d06916c41e1c"

def digest(data):
    return hashlib.sha256(data).hexdigest()

def u32(data, off):
    return struct.unpack_from("<I", data, off)[0]

def sample(rom, file, aid, sid):
    data = rom.data[file.start:file.end]
    if data[:4] != b"SDAT":
        raise ValueError("Invalid sound archive")
    fat = u32(data, 32)
    if data[fat:fat+4] != b"FAT " or aid >= u32(data, fat+8):
        raise ValueError("Invalid archive index")
    start, size = struct.unpack_from("<II", data, fat+12+16*aid)
    swar = data[start:start+size]
    if len(swar) != size or swar[:4] != b"SWAR":
        raise ValueError("Invalid wave archive")
    count = u32(swar, 0x38)
    if sid >= count:
        raise ValueError("Invalid voice sample index")
    a = u32(swar, 0x3c+4*sid)
    b = u32(swar, 0x40+4*sid) if sid+1 < count else len(swar)
    if not 0x3c+4*count <= a < b <= len(swar):
        raise ValueError("Invalid voice sample range")
    return swar[a:b]

def build(usa_path, jp_path):
    def verified_rom(path, identity, message):
        path = Path(path)
        if not path.is_file() or path.stat().st_size != 64*1024*1024:
            raise ValueError(message)
        with path.open("rb") as stream:
            data = stream.read(64*1024*1024+1)
        if len(data) != 64*1024*1024 or digest(data) != identity:
            raise ValueError(message)
        return Rom(data)
    us = verified_rom(usa_path, USA, "USA multilanguage revision 0 ROM required")
    jp = verified_rom(jp_path, JAPAN, "Original Japanese release ROM required")
    ui = {f.path:(i,f) for i,f in enumerate(us.files)}
    ji = {f.path:f for f in jp.files}
    manifest = json.loads(Path(__file__).with_name("jp-voice-manifest.json").read_text())
    entries = {}
    for path,cue,aid,sid,source_hash,jid,jsid,target_hash in manifest:
        fid, uf = ui[path]
        original = sample(us, uf, aid, sid)
        replacement = sample(jp, ji[path], jid, jsid)
        key = (fid, aid, sid)
        if key in entries or digest(original) != source_hash or digest(replacement) != target_hash:
            raise ValueError(f"Unverified voice: {path}/{cue}")
        entries[key] = replacement
    if len(entries) != 425:
        raise ValueError("Incomplete voice manifest")
    out = bytearray(b"RJV1"+struct.pack("<I",len(entries)))
    for (fid,aid,sid), data in sorted(entries.items()):
        out += struct.pack("<IIII",fid,aid,sid,len(data))
        out += data
    return bytes(out)

def main():
    if len(sys.argv)!=4:
        raise ValueError("Usage: jp_voice_import.py USA.nds Japan.nds installation-directory")
    data = build(sys.argv[1],sys.argv[2])
    out = Path(sys.argv[3])/"voice-jp.rjv"
    fd,temp = tempfile.mkstemp(prefix="voice-jp-",dir=out.parent)
    try:
        with os.fdopen(fd,"wb") as stream:
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temp,out)
    finally:
        if os.path.exists(temp):
            os.unlink(temp)
    print("Imported 425 verified Japanese voice references, including the title cue. English remains available.")

if __name__=="__main__":
    try:
        main()
    except (OSError,ValueError,KeyError,struct.error) as e:
        print(str(e),file=sys.stderr)
        sys.exit(1)
