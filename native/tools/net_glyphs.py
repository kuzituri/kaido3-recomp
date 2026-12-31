"""Writes src/ui/net_glyphs.h: the glyph codes (cell numbers of the fonts TOC 19068 / 19069) of the characters that scenes/net_panel.cpp uses.
The codes were read off the font sheet; a character that is not in the rows below has to be added here."""
import pathlib, re
SRC = pathlib.Path(__file__).resolve().parent.parent / 'src'
T = {' ': 0, '　': 0, '、': 131, '。': 132, 'ー': 134, '△': 99}
T.update({c: 1 + i for i, c in enumerate('0123456789')})
T.update({c: 11 + i for i, c in enumerate("!\"#%&'()*+,-./:;<=>?@[")})
T.update({chr(65 + i): 37 + i for i in range(26)})
T.update({chr(97 + i): 63 + i for i in range(26)})
KANA = 'ぁあぃいぅうぇえおかがきぎくぐけげこごさざしじすずせぜそぞただちっつづてでとどなにぬねのはばぱひびふぶぷへべほぼぽまみむめもゃやゅゆょよらりるれろわをんァアィイゥウェエォオカガキギクグケゲコゴサザシジスズセゼソゾタダチッツテデトドナニヌネノハバパヒビピフブプヘベペホボポマミムメモャヤュユョヨラリルレロワンヴヶ'
T.update({c: 137 + i for i, c in enumerate(KANA)})
T.update({'違': 322, '一': 327, '外': 442, '作': 881, '始': 915, '事': 941, '自': 953, '車': 980, '取': 990, '手': 992, '終': 1014, '準': 1043, '信': 1124, '新': 1131, '切': 1215, '接': 1216, '先': 1226, '戦': 1231, '選': 1245, '相': 1279, '送': 1287, '続': 1309, '対': 1325, '待': 1328, '台': 1340, '断': 1377, '中': 1399, '通': 1433, '途': 1487, '度': 1490, '同': 1525, '読': 1538, '届': 1541, '内': 1551, '入': 1565, '版': 1631, '備': 1659, '必': 1666, '不': 1685, '復': 1705, '分': 1713, '閉': 1724, '変': 1730, '返': 1734})
T.update({'容': 1883, '要': 1892, '明': 1823, '応': 376, '答': 1510})

text = (SRC / 'scenes/net_panel.cpp').read_text(encoding='utf-8')
used = {c for t in re.findall(r'"([^"\n]*)"', text) for c in t}
used |= {chr(c) for c in range(0x20, 0x7F) if chr(c) in T}
missing = [c for c in used if ord(c) > 0x7F and c not in T]
assert not missing, missing
rows = sorted((ord(c), T[c]) for c in used if c in T)
out = ['#pragma once', '// Written by native/tools/net_glyphs.py: characters of scenes/net_panel.cpp and their cells in the fonts of the game (TOC 19068, 19069).',
       '#include <cstdint>', '', 'namespace ui {', '', 'struct NetGlyph {', '    uint32_t unicode;', '    uint16_t code;', '};', 'inline constexpr NetGlyph kNetGlyphs[] = {']
for i in range(0, len(rows), 10):
    out.append('    ' + ' '.join('{0x%X, %d},' % r for r in rows[i:i + 10]))
out += ['};', '', '}  // namespace ui', '']
(SRC / 'ui/net_glyphs.h').write_text('\n'.join(out), encoding='utf-8')
print(len(rows), 'characters')
