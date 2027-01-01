"""Build the optional "English (Japanese Script)" overlays from the user's own ROM.

The text in jp-script-en.json is an English fan translation of the Japanese
script by Windii Gaylord (https://www.youtube.com/@WindiiGitlord). This module contributes no artwork: every glyph, palette and
speaker label comes from the verified USA dump the player supplies, and
jp-script-en.json only says where in that dump each letter is drawn.

Outputs, both optional and used only while that language is selected:
  talk_m_eng.jpscript.bb   the 684 dialogue pages (NitroFS file 1638)
  captions.jpscript.rum    voiced scene captions (file 1090) and the ending captions
"""
import hashlib, json, struct
from pathlib import Path

TALK, POLY = 1638, 1090
FILES = ('talk_m_eng.jpscript.bb', 'captions.jpscript.rum')
# Most tiles any language of the original game uses on each kind of page.
TALK_TILES, POLY_TILES, ENDING_TILES = 108, 107, 78
OUTLINE = [(y, x) for y in range(-2, 3) for x in range(-2, 3) if abs(y) + abs(x) < 4]


def unpack(data, at):
    size = data[at + 1] | data[at + 2] << 8 | data[at + 3] << 16
    kind, at = data[at], at + 4
    if kind == 0: return data[at:at + size]
    if kind != 0x10: raise ValueError('Unknown page compression')
    out = bytearray()
    while len(out) < size:
        flags = data[at]; at += 1
        for bit in range(8):
            if len(out) >= size: break
            if flags & (0x80 >> bit):
                pair = data[at] << 8 | data[at + 1]; at += 2
                back = (pair & 4095) + 1
                for _ in range((pair >> 12) + 3): out.append(out[-back])
            else: out.append(data[at]); at += 1
    return bytes(out)


def pack(data):
    out, at, last = bytearray(struct.pack('<I', len(data) << 8 | 0x10)), 0, {}
    while at < len(data):
        head = len(out); out.append(0)
        for bit in range(8):
            if at >= len(data): break
            best = (0, 0)
            # A distance of one byte is not safe for 16-bit VRAM writes.
            for start in reversed(last.get(data[at:at + 3], ())):
                if at - start > 4096: break
                if at - start < 2: continue
                n = 3
                while n < 18 and at + n < len(data) and data[start + n] == data[at + n]: n += 1
                if n > best[0]: best = (n, at - start)
                if n == 18: break
            step = best[0] or 1
            if best[0]:
                out[head] |= 0x80 >> bit
                out += struct.pack('>H', (best[0] - 3) << 12 | best[1] - 1)
            else: out.append(data[at])
            for k in range(at, at + step): last.setdefault(data[k:k + 3], []).append(k)
            at += step
    while len(out) % 4: out.append(0)
    return bytes(out)


def split(bank):
    count, = struct.unpack_from('<I', bank, 4)
    spans = [struct.unpack_from('<II', bank, 8 + 8 * i) for i in range(count)]
    return [bank[a:a + n] for a, n in spans]


def join(pages):
    out, at = bytearray(b'BB\0\0' + struct.pack('<I', len(pages))), 8 + 8 * len(pages)
    for page in pages: out += struct.pack('<II', at, len(page)); at += len(page)
    return bytes(out) + b''.join(pages)


class Page:
    """A BBG page: tiles, tile map and palette. `eight` selects 8-bit tiles."""
    def __init__(self, data):
        self.data = data
        tiles, table, palette, self.kind, self.geometry = struct.unpack_from('<5I', data, 8)
        self.tail = data[palette:]
        self.w, self.h = self.geometry & 0xffff, self.geometry >> 16
        self.tiles = unpack(data, tiles)
        self.map = struct.unpack(f'<{self.w * self.h}H', unpack(data, table)[:2 * self.w * self.h])

    def pixels(self, eight):
        size, base = (64, 0) if eight else (32, 256)
        rows = [bytearray(self.w * 8) for _ in range(self.h * 8)]
        for n, entry in enumerate(self.map):
            at = ((entry & 1023) - base) * size
            tile = self.tiles[at:at + size]
            if not eight: tile = bytes(v for b in tile for v in (b & 15, b >> 4))
            for y in range(8):
                line = tile[8 * (7 - y if entry & 2048 else y):][:8]
                rows[n // self.w * 8 + y][n % self.w * 8:n % self.w * 8 + 8] = line[::-1] if entry & 1024 else line
        return rows

    def encode(self, rows, eight, limit):
        size, base, bits = (64, 0, 0) if eight else (32, 256, 14 << 12)
        tiles, seen, table = [bytes(size)], {}, []
        for n in range(self.w * self.h):
            x, y = n % self.w * 8, n // self.w * 8
            tile = b''.join(bytes(rows[y + k][x:x + 8]) for k in range(8))
            if not eight: tile = bytes(tile[k] | tile[k + 1] << 4 for k in range(0, 64, 2))
            if tile not in seen: seen[tile] = len(tiles); tiles.append(tile)
            table.append(bits | base + seen[tile])
        if len(tiles) > limit: raise ValueError('Page needs more tiles than the game provides')
        art = pack(b''.join(tiles))
        layout = struct.pack('<I', 2 * len(table) << 8) + struct.pack(f'<{len(table)}H', *table)
        tables, palette = 32 + len(art), 32 + len(art) + len(layout)
        total = palette + len(self.tail)
        return struct.pack('<8I', 0x474242, total, 32, tables, palette, self.kind, self.geometry, 0) + art + layout + self.tail


class Font:
    def __init__(self, pages, spec):
        self.kern, self.space, self.glyphs, cache = spec['kern'], spec['space'], {}, {}
        for char, (page, line, x, width) in spec['glyphs'].items():
            if page not in cache: cache[page] = pages[page].pixels(False)
            rows = cache[page][4 + 16 * line:20 + 16 * line]
            self.glyphs[char] = [[row[x + k] == 15 for k in range(width)] for row in rows]
        # The original script has no dash longer than a hyphen.
        self.glyphs['\u2014'] = [[row[0]] * 7 for row in self.glyphs['-']]

    def draw(self, text):
        points, x, previous = [], 0, None
        for char in text:
            if char == ' ': x += self.space; previous = None; continue
            if previous: x += self.kern[previous + char]
            glyph = self.glyphs[char]
            points += [(y, x + k) for y, row in enumerate(glyph) for k, ink in enumerate(row) if ink]
            x += len(glyph[0]); previous = char
        return points, x


def talk_page(page, font, lines):
    rows = [bytearray(b'\x0e' * 128) for _ in range(56)]
    for n, line in enumerate(lines):
        points, width = font.draw(line)
        if width > 128 or n > 2: raise ValueError(f'Dialogue does not fit: {line}')
        for y, x in points: rows[4 + 16 * n + y][x] = 15
    return page.encode(rows, False, TALK_TILES)


def caption_page(page, font, left, lines, ending):
    """Keep the speaker's own label and replace only what is said."""
    rows, ink, paper = page.pixels(True), [], 240 if ending else 0
    for row in rows: row[left - 6:] = bytes([paper]) * (len(row) - left + 6)
    for n, line in enumerate(lines):
        points, width = font.draw(line)
        if left + width > 252 or n > 1: raise ValueError(f'Caption does not fit: {line}')
        ink += [((9 if ending else 8) + 16 * n + y, left + x) for y, x in points]
    if not ending:
        for y, x in ink:
            for a, b in OUTLINE: rows[y + a][x + b] = 240
    for y, x in ink: rows[y][x] = 255
    return page.encode(rows, True, ENDING_TILES if ending else POLY_TILES)


def generate(rom, destination):
    spec = json.loads(Path(__file__).with_name('jp-script-en.json').read_text(encoding='utf8'))
    def entry(index):
        e = rom.files[index]
        return e, rom.data[e.start:e.end]
    talk = split(entry(TALK)[1]); pages = [Page(p) for p in talk]
    font = Font(pages, spec['font'])
    for index, lines in spec['talk'].items(): talk[int(index)] = talk_page(pages[int(index)], font, lines)
    changed = {}
    poly = split(entry(POLY)[1])
    for index, (left, lines) in spec['captions'].items():
        poly[int(index)] = caption_page(Page(poly[int(index)]), font, left, lines, False)
    changed[POLY] = join(poly)
    for index, (left, lines) in spec['endings'].items():
        changed[int(index)] = caption_page(Page(entry(int(index))[1]), font, left, lines, True)
    pack_file = bytearray(b'RUM1' + struct.pack('<I', len(changed)))
    for index, value in changed.items():
        e = rom.files[index]
        pack_file += struct.pack('<IIII', index, e.start, e.end, len(value)) + value
    for name, value in zip(FILES, (join(talk), bytes(pack_file))):
        digest = hashlib.sha256(value).hexdigest()
        if spec['sha256'].get(name) != digest: raise ValueError(f'{name}: final hash mismatch')
        (Path(destination) / name).write_bytes(value)
