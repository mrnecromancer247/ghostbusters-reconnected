# Lists the title's statistics in registration order (sub_82439D78 calls in the static
# initializers of the recompiled code) with the LIVE view/attribute each persisted one is packed in.
# usage: python -I tools/stat_names.py <generated dir> <image (mp_v2.img, base 0x82000000)>
import re
import sys
from pathlib import Path

gen, img_path = Path(sys.argv[1]), sys.argv[2]
img = open(img_path, 'rb').read()
BASE = 0x82000000

func_re = re.compile(r'DEFINE_REX_FUNC\(sub_([0-9A-F]{8})\)')
regs = re.compile(r'ctx\.r(\d+)\.s64 = (-?\d+);')
add = re.compile(r'ctx\.r3\.s64 = ctx\.r(\d+)\.s64 \+ (-?\d+);')

found = []
for f in sorted(gen.glob('gbmp_recomp.*.cpp')):
    text = f.read_text(errors='replace')
    for m in func_re.finditer(text):
        start = m.end()
        end = text.find('DEFINE_REX_FUNC(', start)
        body = text[start:end if end > 0 else len(text)]
        call = body.find('sub_82439D78(ctx, base);')
        if call < 0:
            continue
        pre = body[:call]
        r = {}
        for rm in regs.finditer(pre):
            r[int(rm.group(1))] = int(rm.group(2))
        am = list(add.finditer(pre))
        if not am:
            continue
        hi = r.get(int(am[-1].group(1)), 0)
        addr = (hi + int(am[-1].group(2))) & 0xFFFFFFFF
        off = addr - BASE
        name = img[off:img.index(b'\0', off)].decode('ascii', 'replace') if 0 <= off < len(img) else '?'
        found.append((int(m.group(1), 16), name, [r.get(i) for i in (4, 5, 6, 7, 8)]))

found.sort()
view, attr = 1, 0
for fn, name, args in found:
    persisted = args[4] == 1
    where = ''
    if persisted:
        attr += 1
        if view == 1 and attr > 61:
            view, attr = 2, 1
        where = f'view {view} attr 0x{attr:02X}'
    print(f'{fn:08X} {name:40s} r4..r8={args} {where}')
print(len(found), 'stats')
