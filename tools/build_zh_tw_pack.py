#!/usr/bin/env python3
"""Build the zh-TW (Traditional Chinese, Zhuyin IME commit) language pack.

Why not tools/import_typing_language.py: that pipeline goes dict -> builddict.py
hidden blocks (hanzi + pinyin/jyutping reading, Shift-JIS charset table from
todhanzi.py, Droid Sans Fallback atlas). An ime_commit pack has no Latin reading
at all: one hanzi = one placeholder cell, spans glyph:i:i+1. Extending the
importer would touch builddict/todpinyin/todlang/importer; this standalone
generator emits the same runtime formats directly and is reproducible:

    python3 tools/build_zh_tw_pack.py [--font PATH] [--font-index N]

Inputs : dict/zh-TW/pool.txt, dict/zh-TW/special.txt (next to this pack root)
Outputs: lang/zh-TW.{bank,lang,atlas,map,keys,toml}
Font   : Noto Sans CJK TC (SIL OFL 1.1; generated glyph images may be
         redistributed). Default TTC index 3 = TC face of NotoSansCJK-Regular.
Measure: 30 per hanzi (rank A = <=2*measure frames = 1.0 s/hanzi at 60 Hz;
         B/C/D = 1.3/1.6/1.9 s/hanzi). Recalibrate in Batch 2b.
Cells  : text[i] = 'a' + (codepoint(word[i]) % 26). Not a reading; it keeps
         same-first-hanzi words on the same first cell (the assignWord
         first-cell conflict check then also avoids same-first-hanzi enemies)
         and keeps record texts mostly distinct for editor/.keys identity.
"""
import argparse, json, random, struct, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GLYPH_SIZE, BASELINE, BOX_HEIGHT, PAD = 56, 52, 64, 1  # glyphs 52 64 56 1, as zh/yue/ja
MEASURE_PER_CHAR = 30
LEVEL_BANKS = {  # pool level -> bank names (tuples share content, as builddict POOL_LEVELS)
    '010': ['Z000L010'], '020': ['Z000L020'], '030': ['Z000L030'], '040': ['Z000L040'],
    '050': ['Z000L050'], '060': ['Z000L060'], '070': ['Z000L070'], '080': ['Z000L080'],
    '090': ['Z000L090'], '100': ['Z000L100', 'Z000L110'], '120': ['Z000L120', 'Z000L130'],
    '140': ['Z000L140', 'Z000L150'], '160': ['Z000L160', 'Z000L170'],
    '180': ['Z000L180', 'Z000L190', 'Z000L200'],
}
# Special-bank families of the English data (name range, record count):
# group2 ZE00, group3 ZE01 quiz, group4 ZE02, group5 ZE03 tricky,
# group6 ZE04 stories, group7 ZE05 sets, group8 ZE06 choices, group9/10 ZE07 drill.
SPECIAL_FAMILIES = [
    ('ZE00', 101, 110, 3), ('ZE01', 101, 198, 19), ('ZE02', 101, 101, 75),
    ('ZE03', 101, 101, 120), ('ZE04', 101, 287, 4), ('ZE05', 101, 188, 10),
    ('ZE06', 101, 175, 4),
]
DRILL_BANKS = [('ZE07L101', 209), ('ZE07L102', 209), ('ZE07L201', 239), ('ZE07L202', 239)]


def cells(word):
    return ''.join(chr(ord('a') + ord(ch) % 26) for ch in word)


def record(word, flags=0):
    return (MEASURE_PER_CHAR * len(word), flags, word)


def read_pool():
    pool, seen = {}, set()
    for n, line in enumerate((ROOT / 'dict/zh-TW/pool.txt').read_text(encoding='utf-8').splitlines(), 1):
        if not line.strip() or line.startswith('#'):
            continue
        level, cat, word = line.split()
        assert level in LEVEL_BANKS, f'pool.txt:{n} bad level {level}'
        assert cat in ('日常', '成語', '迷因', '諧音'), f'pool.txt:{n} bad category {cat}'
        assert 2 <= len(word) <= 5, f'pool.txt:{n} length {word}'
        assert word not in seen, f'pool.txt:{n} duplicate {word}'
        seen.add(word)
        pool.setdefault(level, []).append((cat, word))
    return pool


def read_special():
    banks, cur = {}, None
    for line in (ROOT / 'dict/zh-TW/special.txt').read_text(encoding='utf-8').splitlines():
        if not line.strip() or line.startswith('#'):
            continue
        if line.startswith('['):
            cur = line.strip('[]')
            banks[cur] = []
        else:
            banks[cur].append(line.strip())
    return banks


def placeholder_words(bank, count, pool_words, lo, hi, first_lo=None, first_hi=None):
    """Deterministic pool words for a placeholder bank, no repeat inside the bank."""
    rng = random.Random(f'zh-TW:{bank}')
    fits = [w for w in pool_words if lo <= len(w) <= hi]
    out, used = [], set()
    for i in range(count):
        cand = fits
        if i == 0 and first_lo:
            cand = [w for w in pool_words if first_lo <= len(w) <= first_hi]
        cand = [w for w in cand if w not in used] or cand
        w = rng.choice(cand)
        used.add(w)
        out.append(w)
    return out


def build_banks(pool, special):
    """[(name, placeholder?, [(measure, flags, word), ...]), ...] in output order."""
    banks = []
    pool_words = [w for lv in LEVEL_BANKS for _, w in pool[lv]]
    for lv, names in LEVEL_BANKS.items():
        recs = [record(w) for _, w in pool[lv]]
        for name in names:
            banks.append((name, False, recs))
    # Boss banks (group 1) are real.
    for name in ('ZB01L101', 'ZB01L201', 'ZB01L202', 'ZB01L301'):
        banks.append((name, False, [record(w) for w in special[name]]))
    # Special families: the L101 bank of ZE01/04/05/06 is real (special.txt);
    # every other bank is a placeholder filled from the pool, same record count
    # (and ZE06 flags) as the English bank, so ime mode never falls back to
    # English words it cannot type. Precedent: tools/make_placeholder_banks.py.
    length_rule = {  # (min, max, first-min, first-max) hanzi per record
        'ZE00': (2, 2, None, None), 'ZE01': (2, 3, 4, 5), 'ZE02': (2, 2, None, None),
        'ZE03': (3, 5, None, None), 'ZE04': (4, 5, None, None), 'ZE05': (2, 3, None, None),
        'ZE06': (4, 5, None, None),
    }
    for fam, lo, hi, count in SPECIAL_FAMILIES:
        for lvl in range(lo, hi + 1):
            name = f'{fam}L{lvl}'
            if name in special:
                words = special[name]
                assert len(words) == count, f'{name}: {len(words)} != {count}'
                flags = [0, 0, 1, 2] if fam == 'ZE06' else [0] * count
                banks.append((name, False, [record(w, f) for w, f in zip(words, flags)]))
            else:
                a, b, fa, fb = length_rule[fam]
                words = placeholder_words(name, count, pool_words, a, b, fa, fb)
                flags = [0, 0, 1, 2] if fam == 'ZE06' else [0] * count
                banks.append((name, True, [record(w, f) for w, f in zip(words, flags)]))
    for name, count in DRILL_BANKS:
        words = placeholder_words(name, count, pool_words, 2, 3)
        banks.append((name, True, [record(w) for w in words]))
    # Built-in banks the game draws in Arcade (one-key projectiles, SHORT,
    # ABBREVIATIONS) and Drill; counts/flags as the English builtins.
    low = [w for lv in LEVEL_BANKS for _, w in pool[lv] if len(w) <= 3]  # >=148 short words
    assert len(low) >= 148, len(low)
    # One-key/projectile events (Batch 2b): reaction words, single hanzi and
    # verbs, restoring the original single-letter event's quick rhythm.
    keys_words = ('閃 躲 跑 跳 蹲 擋 衝 退 滾 爬 抓 推 拉 劈 砍 射 丟 接 停 看 聽 '
                  '小心 危險 快跑 趴下 閃開 躲開 後退 前進 衝啊 快閃 擋住 抓住 '
                  '推開 拉開 跳開 蹲下 站住 回頭 低頭 抬頭 伸手 收手 閉眼 睜眼 '
                  '快躲 快跳 快衝 快退').split()
    assert len(keys_words) >= 40 and len(set(keys_words)) == len(keys_words)
    banks.append(('KEYS', False, [record(w, 256) for w in keys_words]))
    banks.append(('SHORT', False, [record(w, 512) for w in low[26:67]]))
    banks.append(('ABBREVIATIONS', False, [record(w) for w in low[67:127]]))
    banks.append(('HOME_KEYS', False, [record(w) for w in low[127:129]]))
    banks.append(('NUMBER_KEYS', False, [record(w) for w in low[129:138]]))
    banks.append(('ZERO_KEY', False, [record(low[138])]))
    banks.append(('SYMBOL_KEYS', False, [record(w) for w in low[139:148]]))
    # STAFF_A/STAFF_B intentionally absent: English staff names via fallback.
    return banks


def rle(raw):  # same encoding as tools/import_typing_language.py
    out, i, n = bytearray(), 0, len(raw)
    while i < n:
        if raw[i] == 0:
            j = i
            while j < n and raw[j] == 0 and j - i < 128:
                j += 1
            out.append(127 + (j - i)); i = j
        else:
            j = i
            while j < n and raw[j] != 0 and j - i < 128:
                j += 1
            out.append(j - i - 1); out += raw[i:j]; i = j
    return bytes(out)


def build_atlas(chars, font_path, font_index):
    from PIL import Image, ImageDraw, ImageFont
    font = ImageFont.truetype(font_path, GLYPH_SIZE, index=font_index)
    images = []
    for ch in chars:
        width = int(font.getlength(ch)) + 2 * PAD + 8
        img = Image.new('L', (width, BOX_HEIGHT), 0)
        ImageDraw.Draw(img).text((PAD, BASELINE), ch, font=font, fill=255, anchor='ls')
        assert img.getbbox(), f'no ink for {ch!r} (font missing glyph?)'
        images.append(img)
    WIDTH = 4096  # Batch 2b: ~5.5k glyphs; loader caps both dims at 8192
    x = y = row = 0
    placed = []
    for img in images:
        w, h = img.size
        if x + w > WIDTH:
            x, y, row = 0, y + row, 0
        placed.append((x, y, w, h)); x += w; row = max(row, h)
    height = 1
    while height < y + row:
        height *= 2
    sheet = Image.new('L', (WIDTH, height), 0)
    for img, (px, py, _w, _h) in zip(images, placed):
        sheet.paste(img, (px, py))
    data = b'HGL2' + struct.pack('<III', WIDTH, height, len(placed))
    data += b''.join(struct.pack('<HHHH', *r) for r in placed) + rle(sheet.tobytes())
    return data, (WIDTH, height)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--font', default='/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc')
    ap.add_argument('--font-index', type=int, default=3, help='TTC face index (3 = Noto Sans CJK TC)')
    args = ap.parse_args()

    pool, special = read_pool(), read_special()
    banks = build_banks(pool, special)

    # Glyph ids in first-appearance order over the output banks.
    glyph_id, chars = {}, []
    for _name, _ph, recs in banks:
        for _m, _f, word in recs:
            for ch in word:
                if ch not in glyph_id:
                    glyph_id[ch] = len(chars)
                    chars.append(ch)

    # Extra glyphs appended after the bank hanzi (existing ids unchanged):
    # the game draws the IME composition string itself (SDL hint
    # IME_IMPLEMENTED_UI=composition), and a Zhuyin composition contains
    # bopomofo symbols and tone marks that no bank word uses. U+25A1 is
    # the fallback box for a composition character with no glyph.
    extra = [chr(cp) for cp in range(0x3105, 0x312A)]  # ㄅ..ㄩ
    extra += ['ˇ', 'ˊ', 'ˋ', '˙', '□']  # tone marks + fallback box
    # Composition coverage (Batch 2b): the IME's predicted hanzi are drawn
    # from this atlas, and bank words alone left most homophone predictions
    # as □. Append the Big5 common-character range (A440-C67E, the Taiwan
    # standard common set, ~5,400 hanzi) so daily composition almost always
    # renders. Appended after bank/bopomofo glyphs; □ stays as fallback.
    for hi in range(0xA4, 0xC7):
        for lo in list(range(0x40, 0x7F)) + list(range(0xA1, 0xFF)):
            try:
                ch = bytes([hi, lo]).decode('big5')
            except UnicodeDecodeError:
                continue
            if len(ch) == 1 and 0x4E00 <= ord(ch) <= 0x9FFF:
                extra.append(ch)
    for ch in extra:
        if ch not in glyph_id:
            glyph_id[ch] = len(chars)
            chars.append(ch)

    out = ROOT / 'lang'
    out.mkdir(exist_ok=True)

    lines = []
    for name, placeholder, recs in banks:
        lines.append(f'bank {name} {len(recs)}' + (' placeholder' if placeholder else ''))
        for measure, flags, word in recs:
            lines.append(f'{measure} {flags} {cells(word)}')
            lines.append('@ ' + ' '.join(f'{glyph_id[ch]}:{i}:{i + 1}' for i, ch in enumerate(word)))
    (out / 'zh-TW.bank').write_text('\n'.join(lines) + '\n', encoding='utf-8')

    # No letter/ascii lines: ime mode types no Latin (cf. yue.lang, which also
    # has none). menu is the <=9-char ASCII Options name; name is shown in full.
    (out / 'zh-TW.lang').write_text(
        'name 繁體中文（注音選字）\n'
        'menu Zhuyin\n'
        f'glyphs {BASELINE} {BOX_HEIGHT} {GLYPH_SIZE} {PAD}\n'
        'reference_only 1\n'
        'ime_commit 1\n', encoding='utf-8')

    atlas, (aw, ah) = build_atlas(chars, args.font, args.font_index)
    (out / 'zh-TW.atlas').write_bytes(atlas)
    (out / 'zh-TW.map').write_text(
        f'glyphs {BASELINE} {BOX_HEIGHT} {GLYPH_SIZE} {PAD}\n' +
        ''.join(f'{ord(ch)} {glyph_id[ch]}\n' for ch in chars), encoding='utf-8')

    # .keys: pool banks only (Z000* + KEYS/SHORT/ABBREVIATIONS), identity =
    # cell text + symbol spans, as tools/make_key_registry.py --packs writes.
    keys = {}
    for name, placeholder, recs in banks:
        if placeholder or not (name.startswith('Z000') or name in ('KEYS', 'SHORT', 'ABBREVIATIONS')):
            continue
        keys[name] = {
            'kind': 'pool', 'next': len(recs) + 1,
            'keys': [[f'zh-TW.{name}.{i + 1:04d}',
                      cells(w) + '|' + ','.join(f'{ch}:{j}:{j + 1}' for j, ch in enumerate(w))]
                     for i, (_m, _f, w) in enumerate(recs)],
        }
    (out / 'zh-TW.keys').write_text(json.dumps(
        {'format': 'todi18n-pack-keys', 'version': 1, 'language': 'zh-TW', 'banks': keys},
        ensure_ascii=False, indent=2) + '\n', encoding='utf-8')

    # Source profile for a future importer route; today's runtime files above
    # are generated by this script, not by import_typing_language.py.
    (out / 'zh-TW.toml').write_text(
        '# Traditional Chinese (Taiwan) language profile; see lang/de.toml for the field descriptions.\n'
        '# Typed with a system Zhuyin IME (Microsoft New Zhuyin): the committed hanzi are the\n'
        '# input, there is no Latin reading line. One hanzi = one placeholder cell\n'
        '# (text[i] = a + codepoint % 26), spans glyph:i:i+1, progress = hanzi completed.\n'
        '# Runtime files are generated by dict/zh-TW + tools/build_zh_tw_pack.py in the pack;\n'
        '# import_typing_language.py would need ime_commit pass-through (cf. telex) to build this.\n\n'
        'name = "繁體中文（注音選字）"\n'
        'menu = "Zhuyin"\n'
        'weight = 5\n'
        'hanzi = true\n'
        'hanzi_set = "big5"\n'
        'ime_commit = true\n', encoding='utf-8')

    total = sum(len(r) for _n, _p, r in banks)
    print(f'zh-TW: {len(banks)} banks, {total} records, {len(chars)} glyphs, atlas {aw}x{ah}')
    for name, placeholder, recs in banks:
        if not placeholder:
            print(f'  {name}: {len(recs)}')


if __name__ == '__main__':
    main()
