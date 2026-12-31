"""Reuse the PNG frames of the Windows icon in the portable desktop builds."""
from pathlib import Path
import struct

data = Path(__file__).with_name('Tilewood.ico').read_bytes()
frames = {}
for i in range(struct.unpack_from('<H', data, 4)[0]):
    width, height, size, offset = struct.unpack_from('<BB6xII', data, 6 + 16*i)
    png = data[offset:offset+size]
    if width != height or not png.startswith(b'\x89PNG\r\n\x1a\n'):
        raise ValueError('Expected square PNG icon frames')
    frames[width or 256] = png

if not {16, 20, 24, 32, 48, 64, 128, 256} <= frames.keys():
    raise ValueError('Missing desktop icon sizes')

# GTK uses a single embedded icon. AppKit loads its icon from the bundle.
with Path('native/icon.h').open('w', encoding='ascii') as out:
    out.write('static const unsigned char icon_png[]={\n')
    for start in range(0, len(frames[128]), 24):
        out.write(','.join(map(str, frames[128][start:start+24])) + ',\n')
    out.write('};\n')

def chunk(kind, payload):
    return struct.pack('>4sI', kind, 8+len(payload)) + payload

icons = b''.join(chunk(kind, frames[n]) for kind,n in
                 [(b'icp4',16),(b'icp5',32),(b'icp6',64),(b'ic07',128),(b'ic08',256)])
Path('Tilewood.icns').write_bytes(chunk(b'icns', icons))
