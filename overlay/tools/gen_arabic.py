# Writes src/arabic_table.inc: each Arabic letter's joined forms (alone, at a word's end, start and middle), from the
# Unicode data that comes with Python. Run from overlay: python tools/gen_arabic.py
import unicodedata

forms, ligatures = {}, {}
KIND = {'<isolated>': 0, '<final>': 1, '<initial>': 2, '<medial>': 3}
for cp in list(range(0xFB50, 0xFDFD)) + list(range(0xFE70, 0xFEFD)):
    parts = unicodedata.decomposition(chr(cp)).split()
    if not parts or parts[0] not in KIND:
        continue
    letters = [int(p, 16) for p in parts[1:]]
    if len(letters) == 1 and 0x621 <= letters[0] <= 0x6D5:
        forms.setdefault(letters[0], [0] * 4)[KIND[parts[0]]] = cp
    elif len(letters) == 2 and letters[0] == 0x644 and cp >= 0xFEF5:
        ligatures.setdefault(letters[1], [0] * 2)[KIND[parts[0]]] = cp   # lam and an alef are always written as one
lines = ['// Written by tools/gen_arabic.py from the Unicode data: the letter, then alone, end, start and middle (0: never joined so)']
lines += ['X(0x%04X, 0x%04X, 0x%04X, 0x%04X, 0x%04X)' % ((k,) + tuple(v)) for k, v in sorted(forms.items())]
lines += ['// Lam followed by this alef: alone, and at a word\'s end']
lines += ['L(0x%04X, 0x%04X, 0x%04X)' % ((k,) + tuple(v)) for k, v in sorted(ligatures.items())]
open('src/arabic_table.inc', 'w', encoding='ascii', newline='\n').write('\n'.join(lines) + '\n')
print(len(forms), 'letters', len(ligatures), 'ligatures')
