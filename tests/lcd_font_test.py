"""Check the committed LVGL-format fallback bitmap and Unicode mapping."""
from pathlib import Path
import re
source = Path("include/HeatControlLcdFont.h").read_text()
bitmap = bytes(int(v,16) for v in re.findall(
    r"0x[0-9a-f]{2}",source.split("germanBitmap[] = {")[1].split("};")[0]))
offsets = [int(v,16) for v in re.findall(
    r"0x[0-9a-f]+",source.split("germanUnicode[] = {")[1].split("};")[0])]
cmap = re.search(r"\{(0x[0-9a-f]+), (0x[0-9a-f]+), 1, germanUnicode, nullptr, (\d+), LV_FONT_FMT_TXT_CMAP_SPARSE_TINY\}",source)
assert cmap
base, length, count = [int(cmap[i],0) for i in range(1,4)]
assert offsets == sorted(set(offsets))
assert count == len(offsets) and offsets[-1] < length
assert {chr(base+x) for x in offsets} == set("ÄÖÜäöüßẞ–—…")
last = 0
for i,m in enumerate(re.finditer(
    r"\{(\d+), (\d+), (\d+), (\d+), (-?\d+), (-?\d+)\}, // U\+([0-9A-F]+)",source)):
    offset,adv,w,h,x,y=[int(m[j]) for j in range(1,7)]
    assert int(m[7],16) == base+offsets[i]
    assert offset == last and 0 < adv and w > 0 and h > 0
    assert y+h <= 13 and y >= -3
    last=offset+(w*h+1)//2
    assert last <= len(bitmap)
    pixels=[(bitmap[offset+n//2] >> (4 if n%2==0 else 0))&15 for n in range(w*h)]
    assert max(pixels) >= 8
    if chr(base+offsets[i]) in "ÄÖÜäöü":
        # Each diacritic has two separate painted groups in the upper rows.
        top=[max(pixels[r*w+c] for r in range(3)) for c in range(w)]
        runs=sum(v>=5 and (j==0 or top[j-1]<5) for j,v in enumerate(top))
        assert runs == 2, (chr(base+offsets[i]),top)
assert i+1 == count and last == len(bitmap)
main=Path("src/main.cpp").read_text()
assert '&lv_font_montserrat_14' not in main
assert 'Keine Störung' in main
assert 'lv_font_get_glyph_dsc(heatcontrol_lcd_font::font()' in main
assert 'DISPLAY: Zeichensatz Deutsch' in main
print(f"LCD font: {count} Unicode glyphs, {len(bitmap)} bitmap bytes, bounds/umlaut dots OK")
