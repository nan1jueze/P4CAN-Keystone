# -*- coding: utf-8 -*-
"""ESP-IDF NVS reader: brute-force scan for entry records.

The page entry bitmap is not trusted; instead every 32-byte slot after the
32-byte page header is tested for a well-formed record (known type, sane span,
printable null-padded key). Good enough to inspect our own namespaces.
"""
import struct, sys, pathlib

PAGE, ENTRY = 4096, 32
TYPES = {0x01: 'u8', 0x81: 'i8', 0x02: 'u16', 0x82: 'i16', 0x04: 'u32', 0x84: 'i32',
         0x08: 'u64', 0x88: 'i64', 0x21: 'str', 0x42: 'blob', 0x48: 'blob_data',
         0x49: 'blob_idx'}
FIXED = {'u8': 'B', 'i8': 'b', 'u16': 'H', 'i16': 'h', 'u32': 'I', 'i32': 'i',
         'u64': 'Q', 'i64': 'q'}


def key_ok(raw):
    body = raw.split(b'\x00')[0]
    if not body or len(body) > 15:
        return False
    return all(0x21 <= c < 0x7F for c in body)


def parse(path):
    data = pathlib.Path(path).read_bytes()
    ns_map = {}
    rows = []
    for p in range(0, len(data), PAGE):
        page = data[p:p + PAGE]
        if struct.unpack_from('<I', page, 0)[0] == 0xFFFFFFFF:
            continue
        for off in range(32, PAGE - ENTRY + 1, ENTRY):
            ns, typ, span, chunk = struct.unpack_from('<BBBB', page, off)
            if typ not in TYPES or not (1 <= span <= 127):
                continue
            keyraw = page[off + 8:off + 24]
            if not key_ok(keyraw):
                continue
            key = keyraw.split(b'\x00')[0].decode()
            body = page[off + 24:off + span * ENTRY]
            if len(body) < 1:
                continue
            name = TYPES[typ]
            if name in FIXED:
                val = struct.unpack_from('<' + FIXED[name], body, 0)[0]
            elif name == 'str':
                ln = struct.unpack_from('<H', body, 0)[0]
                val = body[2:2 + ln].decode('utf8', 'replace')
            elif name in ('blob', 'blob_data'):
                ln = struct.unpack_from('<H', body, 0)[0]
                val = body[2:2 + ln]
            else:
                val = body
            if ns == 0 and name == 'u8':
                ns_map[key] = val
                continue
            rows.append((p // PAGE, off, ns, key, name, val, chunk))
    out = []
    for page, off, ns, key, name, val, chunk in rows:
        nsname = next((k for k, v in ns_map.items() if v == ns), 'ns%d' % ns)
        out.append((page, off, nsname, key, name, val, chunk))
    return ns_map, out


if __name__ == '__main__':
    ns_map, rows = parse(sys.argv[1])
    print('namespaces:', ns_map)
    print()
    for page, off, ns, key, typ, val, chunk in sorted(rows, key=lambda r: (r[2], r[3], r[0], r[1])):
        if isinstance(val, bytes):
            show = val.hex() if len(val) <= 48 else val[:48].hex() + '...(%d B)' % len(val)
        else:
            show = repr(val)
        print('%-12s %-20s %-9s chunk=%-3d %s' % (ns, key, typ, chunk, show))
