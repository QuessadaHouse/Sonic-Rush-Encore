"""Use Wesley's supplied multiresolution Windows icon; retain an explicit PNG fallback."""
from pathlib import Path
from struct import pack, unpack_from


def write_icon(path):
    icon = Path("assets/sonic-rush-encore.ico")
    if icon.is_file():
        data = icon.read_bytes()
        if len(data) < 6:
            raise ValueError("Invalid Windows icon")
        reserved, kind, count = unpack_from("<HHH", data)
        if reserved != 0 or kind != 1 or count < 1 or len(data) < 6 + count * 16:
            raise ValueError("Invalid Windows icon directory")
        for i in range(count):
            _, _, _, _, _, _, length, offset = unpack_from("<BBBBHHII", data, 6 + i * 16)
            if not length or offset < 6 + count * 16 or offset + length > len(data):
                raise ValueError("Invalid Windows icon image")
        path.write_bytes(data)
        return
    png = Path("assets/sonic-rush-encore-icon.png").read_bytes()
    if png[:8] != b"\x89PNG\r\n\x1a\n" or png[16:24] != pack(">II", 256, 256):
        raise ValueError("Expected a 256 by 256 public icon PNG")
    path.write_bytes(pack("<HHHBBBBHHII", 0, 1, 1, 0, 0, 0, 0, 1, 32, len(png), 22) + png)
