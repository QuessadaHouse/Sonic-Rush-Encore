"""Generate Encore's localization overlays from the user's own verified dump."""
import base64, hashlib, json, struct, zlib
from pathlib import Path
if __package__:
    from .viewport_art import Rom, Bac, maybe_decompress, lcd_rows
    from . import jp_script
else:
    from viewport_art import Rom, Bac, maybe_decompress, lcd_rows
    import jp_script

SHA = "9fb3c797f08fd69d7f52f1266d2f0ab6c37727a3b4e808910d5d5a9599b26986"
LANGS = ("ENGLISH", "FRENCH", "GERMAN", "ITALIAN", "SPANISH", "JAPANESE", "PORTUGUESE")
def digest(b): return hashlib.sha256(b).hexdigest()
def language_base(rom):
    e = next(e for e in rom.files if e.path == '/act/mnu_opti_eng.bac')
    sheet = Bac(maybe_decompress(rom.data[e.start:e.end]))
    return b''.join(lcd_rows(sheet, [('LANGUAGE', LANGS)]))

def restore(base, entry):
    if digest(base) != entry['base_sha256']: raise ValueError('Localization patch input mismatch')
    raw = zlib.decompress(base64.b64decode(entry['delta'], validate=True))
    out = bytearray(); i = 0
    while i < len(raw):
        command = raw[i]; i += 1
        if command == 0:
            offset, length = struct.unpack_from('<II', raw, i); i += 8
            if offset + length > len(base): raise ValueError('Invalid copy range')
            out += base[offset:offset+length]
        elif command == 1:
            length, = struct.unpack_from('<I', raw, i); i += 4
            if i + length > len(raw): raise ValueError('Invalid literal range')
            out += raw[i:i+length]; i += length
        else: raise ValueError('Invalid patch operation')
        if len(out) > entry['size']: raise ValueError('Oversized patch')
    if len(out) != entry['size'] or digest(out) != entry['sha256']: raise ValueError('Localization output mismatch')
    return bytes(out)

def generate(source, destination):
    rom = Rom.load(source)
    if len(rom.data) != 64*1024*1024 or digest(rom.data) != SHA: raise ValueError('Wrong ROM revision')
    data = json.loads(Path(__file__).with_name('encore-localization.json').read_text(encoding='utf8'))
    if data['rom_sha256'] != SHA: raise ValueError('Unsupported patch revision')
    for name, spec in data['files'].items():
        if name not in {'talk_m_eng.ptbr.bb','language-bars.bin','menus.ptbr.rum',*(f'controls-{x}.rum' for x in ('en','fr','de','it','es','ja'))}: raise ValueError('Unexpected output')
        if 'entries' in spec:
            result = bytearray(b'RUM1'+struct.pack('<I',len(spec['entries'])))
            for e in spec['entries']:
                fid,a,b = e['id'],e['start'],e['end']
                if not(0<=a<b<=len(rom.data)):raise ValueError('Bad ROM range')
                value=restore(rom.data[a:b],e);result+=struct.pack('<IIII',fid,a,b,len(value))+value
        else:
            base = language_base(rom) if name=='language-bars.bin' else rom.data[spec['start']:spec['end']]
            result=restore(base,spec)
        if digest(result)!=spec['sha256']:raise ValueError(f'{name}: final hash mismatch')
        path=destination/name;path.write_bytes(result)
    jp_script.generate(rom,destination)
