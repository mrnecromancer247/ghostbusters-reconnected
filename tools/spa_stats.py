"""Dump the LIVE stats view schema (XDBF section XVC2) from an uncompressed XEX2 image.
usage: python -I spa_stats.py <xex> [out.txt]
Layouts follow xenia-netplay (kernel/xam/xdbf/spa_info.h, xdbf_io.h):
  XDBF header {magic 'XDBF', version, entry_table_len, entry_count, free_table_len, free_count}
  entry {u16 section, u64 id, u32 offset, u32 size}; section 1 = metadata, id 'XVC2'.
  XVC2: XdbfSectionHeader {magic, version, size}, u16 shared_count,
        shared_count x { SharedViewMetaTableEntry {u16 columns, u16 rows, u32, u32},
                         ViewFieldEntry (0x20) x (columns + rows),
                         XPBM section {magic, version, size} + {contexts_count, properties_count} + ids },
        u16 views_count, StatsViewTableEntry (0x10) {id, flags, u16 shared_index, u16 string_id, u32}.
  ViewFieldEntry {size, property_id, flags, u16 attribute_id, u16 string_id, u16 aggregation, u8 ordinal,
                  u8 field_type, u32 format_type, u32, u32}.
"""
import struct
import sys

AGG = {0x8001: 'LAST', 0x8003: 'SUM', 0x8009: 'MIN', 0x800B: 'MAX'}

xex = sys.argv[1]
d = open(xex, 'rb').read()
img = d[struct.unpack('>I', d[8:12])[0]:]
out = []


def p(*a):
    out.append(' '.join(str(x) for x in a))


pos = 0
found = 0
while True:
    pos = img.find(b'XDBF', pos)
    if pos < 0:
        break
    try:
        magic, ver, etl, ec, ftl, fc = struct.unpack('>4sIIIII', img[pos:pos + 24])
    except struct.error:
        break
    if ver != 0x10000 or ec > 4096 or etl < ec:
        pos += 4
        continue
    entries_at = pos + 24
    data_at = entries_at + etl * 18 + ftl * 8
    for i in range(ec):
        sec, eid, off, size = struct.unpack('>HQII', img[entries_at + 18 * i:entries_at + 18 * i + 18])
        if sec == 1 and eid == 0x58564332:  # 'XVC2'
            found += 1
            x = data_at + off
            mg, vv, sz = struct.unpack('>4sII', img[x:x + 12])
            p('XDBF at image+0x%X, XVC2 at +0x%X size %d magic %s ver %d' % (pos, x, size, mg, vv))
            q = x + 12
            nshared, = struct.unpack('>H', img[q:q + 2]); q += 2
            shared = []
            for s in range(nshared):
                cols, rows, _, _ = struct.unpack('>HHII', img[q:q + 12]); q += 12
                fields = []
                for f in range(cols + rows):
                    (fsz, prop, flags, attr, strid, agg, ordn, ftype, fmt, _, _) = struct.unpack(
                        '>IIIHHHBBIII', img[q:q + 0x20])
                    fields.append(('col' if f < cols else 'row', prop, flags, attr, agg, ordn, ftype, fmt))
                    q += 0x20
                pm, pv, psz = struct.unpack('>4sII', img[q:q + 12])
                nctx, nprop = struct.unpack('>II', img[q + 12:q + 20])
                ids = struct.unpack('>%dI' % (nctx + nprop), img[q + 20:q + 20 + 4 * (nctx + nprop)])
                shared.append((fields, ids[:nctx], ids[nctx:]))
                q += psz + 4
            nviews, = struct.unpack('>H', img[q:q + 2]); q += 2
            for v in range(nviews):
                vid, vflags, sidx, strid, _ = struct.unpack('>IIHHI', img[q:q + 16]); q += 16
                p('\nVIEW %d (0x%X) flags=0x%X shared=%d' % (vid, vid, vflags, sidx))
                if sidx < len(shared):
                    fields, ctxs, props = shared[sidx]
                    for (kind, prop, flags, attr, agg, ordn, ftype, fmt) in fields:
                        p('  %s attr=0x%04X prop=0x%08X agg=%s ord=%d type=%d fmt=0x%X flags=%d' % (
                            kind, attr, prop, AGG.get(agg, hex(agg)), ordn, ftype, fmt, flags))
                    p('  property bag: contexts=%s properties=%s' % (
                        ' '.join('%08X' % c for c in ctxs), ' '.join('%08X' % c for c in props)))
    pos += 4

if not found:
    p('no XVC2 section found')
text = '\n'.join(out)
print(text)
if len(sys.argv) > 2:
    open(sys.argv[2], 'w').write(text + '\n')
