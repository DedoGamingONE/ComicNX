# F1-rework witness tool (t_356250aa, review finding 1): exact renderer TTF
# path witness. The device measures header text through
# pu::ui::render::GetTextWidth(MakeDefaultFontName(40), s) ->
# pu::ttf::Font::GetTextDimensions -> SDL_ttf TTF_SizeUTF8 -> FreeType. The
# renderer's DefaultFont@40 slot on-device is the system shared font, so the
# reproducible host witness measures the pinned real-font binaries below
# through fontTools at the same pixel size, with a per-glyph conservative
# upper bound: max(advance, outline right edge) scaled 40/upem, +1 px/glyph
# FreeType-rounding slack. Roboto is the closest public analogue of the
# shared font and the bound font; DejaVu Sans (decisively wider) cross-checks.
#
# t_d020d8f1 documented exception: the Switch system shared font itself is
# resolved on-device at runtime through the pl service
# (AddDefaultAllSharedFonts -> plGetSharedFontByType) and no binary for it
# exists in the repo or the devkitPro toolchain (both searched
# 2026-12-11), so the exact console font CANNOT be measured on this host. These analogues are
# the reproducible upper bound; tests/text_fit_test.cpp consumes THIS
# tool's committed output (tests/fixtures/ttf_witness.json) and asserts the
# sha256 pins below; the device-run phase bracket is the empirical verifier
# for the console-font case.
#
# t_63fd27a8 (gate correction): the tool now ALSO extracts the pinned TTF
# binaries to tests/fixtures/fonts/ (committed) and records their sha256 in
# the fixture (ttf_file/ttf_sha256 members; table/sha256/pixel_size members
# unchanged). tests/text_fit_bridge_test.cpp measures the witness corpus
# THROUGH THE REAL RENDERER BRIDGE on those binaries (real Plutonium
# pu::ttf::Font + its vendored SDL2_ttf layer + real pinned FreeType — see
# tests/host_bridge/build_bridge.sh); tests/text_fit_test.cpp keeps
# consuming the tables as conservative UPPER BOUNDS and the bridge suite
# asserts bridge measurements stay under them.
#
# Run from the repo root:
#   uv run --with fontTools python tools/f1_ttf_witness.py
#   (downloads the two pinned release archives into the cache, verifies
#    sha256, extracts the pinned TTFs into tests/fixtures/fonts/, prints the
#    witness transcript and writes ttf_witness.json)
import hashlib, io, json, os, sys, urllib.request
import zipfile, tarfile
from fontTools.ttLib import TTFont

CACHE = "ttf_cache"
FONT_OUT_DIR = "tests/fixtures/fonts"
ARCHIVES = {
    "dejavu-fonts-ttf-2.37.tar.bz2": (
        "https://github.com/dejavu-fonts/dejavu-fonts/releases/download/version_2_37/dejavu-fonts-ttf-2.37.tar.bz2",
        "fa9ca4d13871dd122f61258a80d01751d603b4d3ee14095d65453b4e846e17d7",
        "dejavu-fonts-ttf-2.37/ttf/DejaVuSans.ttf",
        "dejavu-sans.ttf"),
    "roboto-v2.138.zip": (
        "https://github.com/googlefonts/roboto/releases/download/v2.138/roboto-android.zip",
        "c825453253f590cfe62557733e7173f9a421fff103b00f57d33c4ad28ae53baf",
        "Roboto-Regular.ttf",
        "roboto-regular.ttf"),
}
PIXEL_SIZE = 40   # pu::ui::MakeDefaultFontName(40) — the header font slot
TOKENS = {
    "worst-realistic perform bracket": "[d30,c30,t30,f300,T300,#28]",
    "guard-fired boundary token": "[d1,c29,t29,f59,T60,#28]",
    "init-failure token": "[t/n,#2]",
}
# Composed corpus exactly as tests/text_fit_test.cpp builds it (HINTS etc.).
HINTS = "  X: options  L/R: page  B: exit"
MSG = "network error - connection stalled or lost"
BR = "[d30,c30,t30,f300,T300,#28]"
GUARD = "[d1,c29,t29,f59,T60,#28]"
def det(tok): return "Timeout was reached " + tok
CORPUS = [
    ("device screenshot line", "all sort by: date (page: 1/1)  [" + MSG + ": " + det(BR) + "]" + HINTS, BR),
    ("longest real (64-char tag)", "x"*64 + " sort by: popular (page: 999/9999)  [" + MSG + ": " + det(BR) + "]" + HINTS, BR),
    ("multi-word query", "a long multi word search query that the user typed on purpose to stress the header fit sort by: popular (page: 999/9999)  [" + MSG + ": " + det(BR) + "]" + HINTS, BR),
    ("guard-fired boundary line", "yuri sort by: date (page: 3/50)  [" + MSG + ": Timeout was reached " + GUARD + "]" + HINTS, GUARD),
    ("init-failure line (F1-rework)", "all sort by: date (page: 1/1)  [" + MSG + ": Unable to initialize CURL [t/n,#2]]" + HINTS, "[t/n,#2]"),
]

def fetch(name):
    os.makedirs(CACHE, exist_ok=True)
    p = os.path.join(CACHE, name)
    url, sha, member, _out_name = ARCHIVES[name]
    if not os.path.exists(p):
        urllib.request.urlretrieve(url, p)
    h = hashlib.sha256(open(p, "rb").read()).hexdigest()
    if h != sha:
        sys.exit(f"sha256 pin mismatch for {name}: {h}")
    if name.endswith(".zip"):
        data = zipfile.ZipFile(p).read(member)
    else:
        data = tarfile.open(p).extractfile(member).read()
    return h, data

def adv_table(data):
    f = TTFont(io.BytesIO(data))
    upem = f["head"].unitsPerEm
    cmap = f.getBestCmap()
    hmtx = f["hmtx"].metrics
    gs = f.getGlyphSet()
    from fontTools.pens.boundsPen import BoundsPen
    table = {}
    for cp in range(0x20, 0x7F):
        g = cmap.get(cp)
        if g is None:
            continue
        adv = hmtx[g][0]
        pen = BoundsPen(gs)
        gs[g].draw(pen)
        r = pen.bounds[2] if pen.bounds else 0
        v = max(adv, r)                       # per-glyph upper bound in font units
        table[chr(cp)] = int(v * PIXEL_SIZE / upem) + 1  # +1 rounding slack
    return table

def main():
    out = {}
    os.makedirs(FONT_OUT_DIR, exist_ok=True)
    for name in ARCHIVES:
        sha, data = fetch(name)
        out_name = ARCHIVES[name][3]
        bin_path = os.path.join(FONT_OUT_DIR, out_name)
        bin_sha = hashlib.sha256(data).hexdigest()
        with open(bin_path, "wb") as fh:
            fh.write(data)
        table = adv_table(data)
        out[name] = {"sha256": sha, "pixel_size": PIXEL_SIZE, "table": table,
                     "ttf_file": out_name, "ttf_sha256": bin_sha}
        print(f"== {name} archive-sha256={sha}")
        print(f"   binary {bin_path} ttf-sha256={bin_sha}")
        for tn, tok in TOKENS.items():
            w = sum(table[c] for c in tok)
            print(f"   TOKEN {tn} ({len(tok)} ch): bound {w} px -> {'PASS <=1000' if w <= 1000 else 'FAIL'}")
        for cn, line, tok in CORPUS:
            w = sum(table[c] for c in line)
            print(f"   corpus {cn}: bound {w} px ({'fits band' if w <= 1000 else 'needs survival branch'})")
    json.dump(out, open("ttf_witness.json", "w"), sort_keys=True, indent=0)
    print("wrote ttf_witness.json")

if __name__ == "__main__":
    sys.exit(main())
