#!/usr/bin/env python3
"""Validate lang/zh-TW.* against dict/zh-TW sources. Exit 1 on any failure.

    python3 tools/validate_zh_tw_pack.py
"""
import collections, json, struct, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LANG = ROOT / 'lang'
errors = []
def check(cond, msg):
    if not cond:
        errors.append(msg)

# --- sources ---
pool, cats, lens = [], collections.Counter(), collections.Counter()
for line in (ROOT / 'dict/zh-TW/pool.txt').read_text(encoding='utf-8').splitlines():
    if line.strip() and not line.startswith('#'):
        lv, cat, word = line.split()
        pool.append(word); cats[cat] += 1; lens[len(word)] += 1
check(len(pool) == len(set(pool)), 'pool duplicate words')
check(all(2 <= len(w) <= 5 for w in pool), 'pool word length outside 2-5')

# 于 is classical-correct in 鳳凰于飛, so it is not listed here.
SIMPLIFIED_ONLY = set('国这们为么时过还进远运达选连迟适递逻邓郑邮邻钱铁银铜铝铅锡钢锅锣'
                      '饭馆饺饼馒头条鱼鸟鸡鸭鹅猪猫马龙龟贝见观规视觉亲览触'
                      '话语说读谁课调谈请让认识试诚该详误诱诵诺谋谎谓谦谨谱'
                      '门问间闻闭开关系听声书长发云电风飞车东两严个丰临丽举义乌乐乔习乡买乱争亏亚产亩亲亿仅仆从仓仪价众优伙会伞伟传伤伦伪体佣侠侣侥侦侧侨俭债倾偿储儿兑党兰关兴兹养兽内冈册军农冯冲决况冻净凉减凑凛凤凭凯击凿刘则刚创删别剂剑剥剧劝办务动励劲劳势勋匀区医华协单卖卢卤卫厂厅历厉压厌县双变叹吗吨启吴呕员呛呜咙哑哗哟唛唠啧啬啭啮啰啸喷喽嗫嘤嘱噜团园围图圆圣场坏块坚坛坝坞坟坠垄垒垦垫')
bad = sorted({ch for w in pool for ch in w} & SIMPLIFIED_ONLY)
check(not bad, f'simplified-only chars in pool: {"".join(bad)}')

# --- .lang / .toml ---
lang = (LANG / 'zh-TW.lang').read_text(encoding='utf-8')
for needle in ('name 繁體中文（注音選字）', 'menu Zhuyin', 'glyphs 52 64 56 1',
               'reference_only 1', 'ime_commit 1'):
    check(needle in lang, f'.lang missing {needle!r}')
check('letter ' not in lang and 'ascii ' not in lang, '.lang should have no letter/ascii lines')
toml = (LANG / 'zh-TW.toml').read_text(encoding='utf-8')
check('ime_commit = true' in toml, '.toml missing ime_commit')

# --- .map ---
map_lines = (LANG / 'zh-TW.map').read_text(encoding='utf-8').splitlines()
check(map_lines[0] == 'glyphs 52 64 56 1', '.map header')
glyph_char = {}
for line in map_lines[1:]:
    cp, gid = map(int, line.split())
    check(gid not in glyph_char, f'.map duplicate glyph {gid}')
    glyph_char[gid] = chr(cp)
check(sorted(glyph_char) == list(range(len(glyph_char))), '.map glyph ids not contiguous')

# --- .atlas (HGL2, same decode as typing_language.cpp LoadGlyphAtlas) ---
data = (LANG / 'zh-TW.atlas').read_bytes()
check(data[:4] == b'HGL2', '.atlas magic')
aw, ah, count = struct.unpack_from('<III', data, 4)
check(count == len(glyph_char), f'.atlas glyph count {count} != .map {len(glyph_char)}')
rects = [struct.unpack_from('<HHHH', data, 16 + 8 * i) for i in range(count)]
for x, y, w, h in rects:
    check(x + w <= aw and y + h <= ah, 'atlas rect out of bounds')
alpha, at = bytearray(), 16 + 8 * count
while at < len(data):
    tok = data[at]; at += 1
    if tok >= 128:
        alpha += b'\0' * (tok - 127)
    else:
        alpha += data[at:at + tok + 1]; at += tok + 1
check(len(alpha) == aw * ah, f'atlas alpha size {len(alpha)} != {aw * ah}')
for gid, (x, y, w, h) in enumerate(rects):
    ink = sum(1 for yy in range(y, y + h) for xx in range(x, x + w) if alpha[yy * aw + xx])
    check(ink > 0, f'glyph {gid} ({glyph_char.get(gid)}) has no ink')

# --- .bank ---
banks, order = {}, []
cur, pending = None, None
for line in (LANG / 'zh-TW.bank').read_text(encoding='utf-8').splitlines():
    if line.startswith('bank '):
        parts = line.split()
        cur = parts[1]; order.append(cur)
        banks[cur] = {'declared': int(parts[2]), 'placeholder': 'placeholder' in parts[3:], 'recs': []}
        pending = None
    elif line.startswith('@ '):
        check(pending is not None, f'{cur}: @ without record')
        spans = [tuple(map(int, item.split(':'))) for item in line[2:].split()]
        pending['spans'] = spans
        pending = None
    elif line:
        measure, flags, text = line.split(' ', 2)
        pending = {'measure': int(measure), 'flags': int(flags), 'text': text, 'spans': None}
        banks[cur]['recs'].append(pending)

def cells(word):
    return ''.join(chr(ord('a') + ord(ch) % 26) for ch in word)

total = 0
for name, bank in banks.items():
    check(len(bank['recs']) == bank['declared'], f'{name}: {len(bank["recs"])} != declared {bank["declared"]}')
    words = []
    for rec in bank['recs']:
        total += 1
        check(rec['spans'] is not None, f'{name}: record without @ spans')
        if not rec['spans']:
            continue
        word = ''.join(glyph_char.get(g, '?') for g, _a, _b in rec['spans'])
        words.append(word)
        check([ (a, b) for _g, a, b in rec['spans']] == [(i, i + 1) for i in range(len(word))],
              f'{name}: span offsets not i:i+1 for {word}')
        check(len(rec['text']) == len(word), f'{name}: text/span length mismatch {word}')
        check(rec['text'] == cells(word), f'{name}: placeholder cells mismatch {word}')
        check((1 if name == 'KEYS' else 2) <= len(word) <= 5, f'{name}: word length {word}')
        check(rec['measure'] == 30 * len(word), f'{name}: measure {rec["measure"]} for {word}')
        check(all(0 <= g < count for g, _a, _b in rec['spans']), f'{name}: glyph id out of range {word}')
    check(len(words) == len(set(words)), f'{name}: duplicate words inside bank')
    bank['words'] = words

# Expected bank inventory (English template counts).
expected = {f'Z000L{lv}': None for lv in
            ('010', '020', '030', '040', '050', '060', '070', '080', '090', '100', '110',
             '120', '130', '140', '150', '160', '170', '180', '190', '200')}
for fam, lo, hi, cnt in [('ZE00', 101, 110, 3), ('ZE01', 101, 198, 19), ('ZE02', 101, 101, 75),
                         ('ZE03', 101, 101, 120), ('ZE04', 101, 287, 4), ('ZE05', 101, 188, 10),
                         ('ZE06', 101, 175, 4)]:
    for lvl in range(lo, hi + 1):
        expected[f'{fam}L{lvl}'] = cnt
expected.update({'ZB01L101': 3, 'ZB01L201': 3, 'ZB01L202': 3, 'ZB01L301': 3,
                 'ZE07L101': 209, 'ZE07L102': 209, 'ZE07L201': 239, 'ZE07L202': 239,
                 'KEYS': None, 'SHORT': 41, 'ABBREVIATIONS': 60, 'HOME_KEYS': 2,
                 'NUMBER_KEYS': 9, 'ZERO_KEY': 1, 'SYMBOL_KEYS': 9})
check(set(banks) == set(expected),
      f'bank inventory mismatch: extra={sorted(set(banks) - set(expected))[:5]} missing={sorted(set(expected) - set(banks))[:5]}')
for name, cnt in expected.items():
    if cnt is not None and name in banks:
        check(len(banks[name]['recs']) == cnt, f'{name}: count {len(banks[name]["recs"])} != English {cnt}')
for name in ('ZE01L101', 'ZE04L101', 'ZE05L101', 'ZE06L101'):
    check(not banks[name]['placeholder'], f'{name} should be real, not placeholder')
check([r['flags'] for r in banks['ZE06L101']['recs']] == [0, 0, 1, 2], 'ZE06L101 flags')
check(all(r['flags'] == 256 for r in banks['KEYS']['recs']), 'KEYS flags 256')
check(len(banks['KEYS']['recs']) >= 40, 'KEYS reaction pool under 40')
check(any(len(w) == 1 for w in banks['KEYS']['words']), 'KEYS has no single-hanzi words')
check(all(r['flags'] == 512 for r in banks['SHORT']['recs']), 'SHORT flags 512')
# Pool words all present in Z000 banks, each exactly in its level bank(s).
z000_words = [w for n, b in banks.items() if n.startswith('Z000') for w in b['words']]
check(set(pool) <= set(z000_words), 'pool word missing from Z000 banks')
# Every used char is in map/atlas (by construction of word reconstruction) and vice versa.
used = {ch for b in banks.values() for w in b['words'] for ch in w}
# Map is a superset of bank chars: bopomofo + tone marks + □ + the Big5
# common set for IME composition rendering (Batch 2b).
check(used <= set(glyph_char.values()), 'map missing used chars')
check(len(glyph_char) >= 5000, f'composition glyph coverage only {len(glyph_char)}')
check(all(chr(cp) in glyph_char.values() for cp in range(0x3105, 0x312A)), 'bopomofo glyphs missing')
check('□' in glyph_char.values(), 'fallback box glyph missing')
non_big5 = []
for ch in sorted(used):
    try:
        ch.encode('big5')
    except UnicodeEncodeError:
        non_big5.append(ch)

# --- .keys ---
keys = json.loads((LANG / 'zh-TW.keys').read_text(encoding='utf-8'))
check(keys['format'] == 'todi18n-pack-keys' and keys['language'] == 'zh-TW', '.keys header')
pool_banks = {n for n, b in banks.items()
              if not b['placeholder'] and (n.startswith('Z000') or n in ('KEYS', 'SHORT', 'ABBREVIATIONS'))}
check(set(keys['banks']) == pool_banks, '.keys bank set != pool banks')
for name, entry in keys['banks'].items():
    check(entry['kind'] == 'pool' and entry['next'] == len(entry['keys']) + 1, f'.keys {name} next')
    check(len(entry['keys']) == len(banks[name]['recs']), f'.keys {name} count')
    for i, ((key, identity), word) in enumerate(zip(entry['keys'], banks[name]['words'])):
        check(key == f'zh-TW.{name}.{i + 1:04d}', f'.keys {name} key name')
        want = cells(word) + '|' + ','.join(f'{ch}:{j}:{j + 1}' for j, ch in enumerate(word))
        check(identity == want, f'.keys {name} identity {identity} != {want}')

print(f'banks={len(banks)} records={total} glyphs={len(glyph_char)} pool={len(pool)} '
      f'categories={dict(cats)} lengths={dict(sorted(lens.items()))}')
print(f'placeholder banks={sum(b["placeholder"] for b in banks.values())} '
      f'real banks={sum(not b["placeholder"] for b in banks.values())}')
print(f'non-Big5 chars ({len(non_big5)}): {"".join(non_big5) or "-"}')
if errors:
    print(f'FAIL {len(errors)}:')
    for e in errors[:40]:
        print(' -', e)
    sys.exit(1)
print('OK')
