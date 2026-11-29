"""Quick BSP inspector for debugging map rendering: entity classes and shader names.

usage: python bsp_info.py <map.bsp> [filter]
"""
import re
import struct
import sys
from collections import Counter

d = open(sys.argv[1], 'rb').read()
flt = sys.argv[2].lower() if len(sys.argv) > 2 else ''
off, ln = struct.unpack_from('<ii', d, 8)            # lump 0: entities
ents = d[off:off + ln].decode('latin1')
c = Counter(re.findall(r'"classname"\s+"([^"]+)"', ents))
print('entities:', {k: v for k, v in sorted(c.items()) if flt in k.lower()})
for m in re.finditer(r'\{[^{}]*"classname"\s+"(misc_portal[^"]*)"[^{}]*\}', ents):
    print(m.group(0).replace('\n', ' '))
