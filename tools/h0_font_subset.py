#!/usr/bin/env python3
# H0 (t_6cad7efa): deterministic regeneration tool for the committed icon-font
# subsets. Subset == Modified Version under SIL OFL 1.1; the family/fullname/PS
# name fields carry no upstream Reserved Font Name (renamed per the OFL
# Modified-Version rule), the upstream license texts are committed alongside.
#
# Pipeline: fontTools.subset (default options) from the pinned upstream
# original, then nameID 1/4/6 rewrite for platform 3/1/0x409. NOT byte
# deterministic across runs on this machine (fontTools 4.69.1); provenance =
# upstream sha pin + semantic checks (cmap == pinned set, renamed names) + the
# committed bytes frozen by sha256 pin in tests/h0_font_audit_test.cpp. Do not
# re-run over committed fixtures without updating the pins. Upstream originals
# are committed under tests/fixtures/fonts/upstream/ as the provenance record
# (docs/feature_design_v21.md appendix A).
import hashlib, os, sys
from fontTools.subset import Subsetter, Options
from fontTools.ttLib import TTFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FIX = os.path.join(ROOT, "tests", "fixtures", "fonts")
UP = os.path.join(FIX, "upstream")

JOBS = [
    {
        "out": "cni-button-font.ttf",
        "upstream_sha": "742889883800bac0b4540113b42e65df72057dcddda204a6400d86f3b7745ed2",
        "upstream_file": "PromptFont-1.10/promptfont.ttf",
        "family": "ComicNX Button Font",
        "unicodes": [0x21D3,0x21D2,0x21D0,0x21D1,0x21CE,0x219F,0x21A1,0x219E,0x21A0,0x219C,0x219D,0x219A,0x219B,0x21FD,0x21FE,0x21F9,0x21FA],
        "regenerate": False,  # H0 bytes pinned; verified against upstream below
    },
    {
        "out": "cni-ui-icons.otf",
        "upstream_sha": "d247dd2e4fb1d4b48c8b9af075037227f5441238e20320e0f222c093a107611c",
        "upstream_file": "fontawesome-free-6.7.2-desktop/otfs/Font Awesome 6 Free-Solid-900.otf",
        "family": "ComicNX UI Icons",
        "unicodes": [0xF0AC,0xF518,0xF1AB,0xF544,0xF0A0,0xF0ED,0xF019,0xF0CA,0xF3FD,0xF252,0xF1C0,0xF07C,0xF1EB,0xE069,0xF127,0xF012,0xF06E,0xF070,0xF0B0,0xF058,0xF06A,0xF057,0xF05E,0x2B50,0xF02E,0x2699,0xE2CA],
        "regenerate": True,  # audit fix: add gear U+2699 (was missing from the H0 binary)
    },
]

def sha(p):
    return hashlib.sha256(open(p, "rb").read()).hexdigest()

for job in JOBS:
    up_path = os.path.join(UP, job["upstream_file"])
    assert sha(up_path) == job["upstream_sha"], job["out"] + ": upstream sha pin mismatch: " + up_path
    f = TTFont(up_path)
    opt = Options()
    subset = Subsetter(options=opt)
    subset.populate(unicodes=job["unicodes"])
    subset.subset(f)
    n = f["name"]
    n.setName(job["family"], 1, 3, 1, 0x409)
    n.setName(job["family"], 4, 3, 1, 0x409)
    n.setName(job["family"].replace(" ", ""), 6, 3, 1, 0x409)
    out = os.path.join(FIX, job["out"])
    f.save(out + ".regen")
    same = sha(out + ".regen") == sha(out)
    print("%s: regen %s committed (byte-identical=%s) new_sha=%s" % (job["out"], "MATCHES" if same else "DIFFERS", same, sha(out + ".regen")))
    if job["regenerate"]:
        os.replace(out + ".regen", out)
        print("  wrote", out, "sha256", sha(out))
    else:
        os.remove(out + ".regen")
        print("  committed left untouched")
