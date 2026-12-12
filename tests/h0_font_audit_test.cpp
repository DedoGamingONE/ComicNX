// H0 (t_fe0c2c3b): icon-font audit through the REAL renderer metric bridge.
//
// Same real chain as tests/text_fit_bridge_test.cpp (built by
// tests/host_bridge/build_bridge.sh): real Plutonium pu::ttf::Font + its
// vendored SDL2_ttf layer (sdl2_CustomTtf.c) + pinned upstream FreeType
// 2.13.3 and SDL2 2.28.5 builds; the only shims are the libnx typedef header
// and compile-only SDL2_* headers whose symbols this path never calls (the
// metrics chain runs real FreeType through the custom ttf layer's own FT
// calls). No fontTools side tables are consulted here: every glyph below is
// MEASURED through the bridge at the sizes the v2.1.0 UI actually uses
// (27 px = Small row/hint/status size, 37 px = MediumLarge row-title size).
//
// Contract (no skip path; every failure fails the suite):
//   - the committed subset binaries under tests/fixtures/fonts/ sha256-match
//     the pins below (pins recorded in docs/feature_design_v21.md appendix A);
//   - TTF_Init succeeds once; every fixture LoadFromFile succeeds; every
//     pinned codepoint is real-chain covered (pu::ttf::Font::FindValidFontFor
//     resolves it and TTF_GlyphIsProvided confirms it on the face) and
//     measures width > 0 and height > 0 THROUGH THE BRIDGE at BOTH sizes (the
//     sizes row badges, button glyphs and the status bar render at) and the
//     fontTools cmap precheck in appendix A must have confirmed every pinned
//     codepoint present in the committed subset before the run;
//   - per size each font reports its baseline pair (TTF_FontAscent/
//     TTF_FontDescent) and line skip THROUGH THE BRIDGE, and every pinned
//     glyph reports its ink bounds and advance through TTF_GlyphMetrics; an
//     empty ink box fails the suite;
//   - the .notdef baseline codepoint (U+10FFFF, absent from both fonts) is
//     measured at each size for reference only (a real glyph may coincidentally
//     share the .notdef advance, so equality is NOT a failure signal);
//   - fonts are destroyed (real dtor -> TTF_CloseFont) while TTF is still
//     init'd, and TTF_Quit runs exactly once at the end (same discipline as
//     tests/text_fit_bridge_test.cpp).
//
// The rename audit trail (OFL: a Modified Version of an RFN font must not
// carry the RFN): cni-button-font.ttf family "ComicNX Button Font" (subset of
// PromptFont v1.10, SIL OFL 1.1, upstream LICENSE committed as
// LICENSE-PromptFont.txt); cni-ui-icons.otf family "ComicNX UI Icons"
// (subset of Font Awesome 6 Free Solid 6.7.2, font files SIL OFL 1.1 with
// RFN "Font Awesome", upstream LICENSE committed as LICENSE-Font-Awesome.txt).

#include <pu/ttf/ttf_Font.hpp>
#include <pu/ui/ui_Types.hpp>

/* Link-time stub for the renderer's surface->texture helper: declared by
 * render_Renderer.hpp and referenced by OTHER ttf_Font.cpp members (texture
 * drawing), never by the metric path this suite executes (GetTextDimensions
 * -> SDL_ttf -> FreeType only). The real definition lives in
 * render_Renderer.cpp, which drags the graphics backend into a host link. */
namespace pu::ui::render
{
    SDL_Texture *ConvertToTexture(SDL_Surface *)
    {
        return nullptr;
    }
}

#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

static int checks = 0;
static int failures = 0;
static void check(bool ok, const std::string &what) {
    checks++;
    if (!ok) { failures++; std::printf("FAIL: %s\n", what.c_str()); }
}

// sha256 (FIPS 180-4), same implementation as tests/text_fit_bridge_test.cpp
namespace sha {
static const uint32_t K[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u};
static inline uint32_t ror(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
static std::string hex(const std::string &msg) {
    uint32_t h[8] = {0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
                     0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
    std::string data = msg;
    uint64_t bits = (uint64_t)data.size() * 8;
    data.push_back((char)0x80);
    while (data.size() % 64 != 56) data.push_back(0);
    for (int i = 7; i >= 0; i--) data.push_back((char)((bits >> (i * 8)) & 0xff));
    for (size_t off = 0; off < data.size(); off += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; i++)
            w[i] = ((uint32_t)(uint8_t)data[off + i * 4] << 24) | ((uint32_t)(uint8_t)data[off + i * 4 + 1] << 16) |
                   ((uint32_t)(uint8_t)data[off + i * 4 + 2] << 8) | ((uint32_t)(uint8_t)data[off + i * 4 + 3]);
        for (int i = 16; i < 64; i++) {
            uint32_t s0 = ror(w[i-15],7) ^ ror(w[i-15],18) ^ (w[i-15] >> 3);
            uint32_t s1 = ror(w[i-2],17) ^ ror(w[i-2],19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 64; i++) {
            uint32_t S1 = ror(e,6) ^ ror(e,11) ^ ror(e,25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t t1 = hh + S1 + ch + K[i] + w[i];
            uint32_t S0 = ror(a,2) ^ ror(a,13) ^ ror(a,22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }
    char out[65];
    for (int i = 0; i < 8; i++) std::sprintf(out + i * 8, "%08x", h[i]);
    out[64] = 0;
    return out;
}
} // namespace sha

static bool readFile(const std::string &path, std::string &out) {
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[4096];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}

// font-name -> Font registry + AddFont/GetTextDimensions/GetTextWidth bodies
// copied verbatim from Plutonium's render_Renderer.cpp (same mirror the F1
// bridge suite uses; render_Renderer.cpp itself cannot link host-side).
static std::vector<std::pair<std::string, std::shared_ptr<pu::ttf::Font>>> g_FontTable;

static bool AddFont(const std::string &font_name, std::shared_ptr<pu::ttf::Font> &font) {
    for (std::size_t i = 0; i < g_FontTable.size(); i++)
        if (g_FontTable[i].first == font_name) return false;
    g_FontTable.push_back(std::make_pair(font_name, std::move(font)));
    return true;
}

static bool GetTextDimensions(const std::string &font_name, const std::string &text,
                              s32 &out_width, s32 &out_height) {
        for(auto &[name, font]: g_FontTable) {
            if(name == font_name) {
                const auto [w, h] = font->GetTextDimensions(text);
                out_width = w;
                out_height = h;
                return true;
            }
        }
        return false;
}

static s32 GetTextWidth(const std::string &font_name, const std::string &text) {
    s32 width = 0;
    s32 dummy;
    GetTextDimensions(font_name, text, width, dummy);
    return width;
}

static std::string utf8(uint32_t cp) {
    std::string s;
    if (cp < 0x80) s += (char)cp;
    else if (cp < 0x800) { s += (char)(0xC0 | (cp >> 6)); s += (char)(0x80 | (cp & 0x3F)); }
    else if (cp < 0x10000) { s += (char)(0xE0 | (cp >> 12)); s += (char)(0x80 | ((cp >> 6) & 0x3F)); s += (char)(0x80 | (cp & 0x3F)); }
    else { s += (char)(0xF0 | (cp >> 18)); s += (char)(0x80 | ((cp >> 12) & 0x3F)); s += (char)(0x80 | ((cp >> 6) & 0x3F)); s += (char)(0x80 | (cp & 0x3F)); }
    return s;
}

struct FontAudit {
    const char *file;        // under tests/fixtures/fonts/
    const char *sha256;      // pin (docs/feature_design_v21.md appendix A)
    const uint32_t *cps;     // pinned codepoints (the app-visible glyph set)
    size_t n;
};

// cni-button-font.ttf: subset of PromptFont v1.10 (SIL OFL 1.1), renamed per
// OFL Modified-Version rule. Glyph roles from the upstream glyph table.
static const uint32_t BUTTON_CPS[] = {
    0x21D3, // Button A
    0x21D2, // Button B
    0x21D0, // Button X
    0x21D1, // Button Y
    0x21CE, // Dpad (cross)
    0x219F, // Dpad up
    0x21A1, // Dpad down
    0x219E, // Dpad left
    0x21A0, // Dpad right
    0x219C, // L
    0x219D, // R
    0x219A, // ZL
    0x219B, // ZR
    0x21FD, // Minus
    0x21FE, // Plus
    0x21F9, // Home/Menu
    0x21FA, // Share/Capture
};

// cni-ui-icons.otf: subset of Font Awesome 6 Free Solid 6.7.2 (font files
// SIL OFL 1.1 with RFN "Font Awesome"), renamed per the same rule.
static const uint32_t ICON_CPS[] = {
    0xF0AC, // globe (site badge: e-hentai)
    0xF518, // book-open (site badge: nhentai)
    0xF1AB, // language (language badge)
    0xF544, // robot (AI badge default; SD asset slot 'cute badge' may override)
    0xF0A0, // hard-drive (offline/cached badge)
    0xF0ED, // cloud-arrow-down (download/queue badge)
    0xF019, // download
    0xF0CA, // list-ul (queue depth)
    0xF3FD, // gauge-high (activity)
    0xF252, // hourglass-half (work in flight)
    0xF1C0, // database (cache state)
    0xF07C, // folder-open (cache present)
    0xF1EB, // wifi (network state)
    0xE069, // plane-slash (network offline)
    0xF127, // link-slash (no connection)
    0xF012, // signal (connection quality)
    0xF06E, // eye (visible)
    0xF070, // eye-slash (filtered)
    0xF0B0, // filter (filter active)
    0xF058, // circle-check (ok)
    0xF06A, // circle-exclamation (warn)
    0xF057, // circle-xmark (error)
    0xF05E, // ban (blocked)
    0x2B50, // star
    0xF02E, // bookmark
    0x2699, // gear (settings)
    0xE2CA, // wand-magic-sparkles (AI badge alt; SD asset slot 'cute badge' may override)
};

static const uint32_t NOTDEF_CP = 0x10FFFF; // absent from both fonts

int main(int argc, char **argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const std::string fixturesDir = argc > 1 ? argv[1] : "tests/fixtures";

    FontAudit audits[] = {
        {"cni-button-font.ttf", "0f33305d97787f14e701b01748cfaa95ea9dd03f42d81d9f474be3b1f8a18967", BUTTON_CPS, sizeof(BUTTON_CPS)/sizeof(uint32_t)},
        {"cni-ui-icons.otf",    "ba24b61a4da6d3f84cab09829025c9a8b3135a3e3cd1de1b81c2534e79fec79a", ICON_CPS,  sizeof(ICON_CPS)/sizeof(uint32_t)},
    };
    const u32 SIZES[] = {27, 37}; // the sizes row badges / button glyphs / status bar render at

    check(TTF_Init() == 0, "TTF_Init must succeed (real sdl2_CustomTtf.c)");

    for (const FontAudit &a : audits) {
        const std::string path = fixturesDir + "/fonts/" + a.file;
        std::string raw;
        check(readFile(path, raw), "fixture readable: " + path);
        if (raw.empty()) continue;
        check(sha::hex(raw) == a.sha256, std::string("fixture sha256 matches pin: ") + a.file);

        for (u32 sz : SIZES) {
            // real chain: pu::ttf::Font -> SDL_ttf -> FreeType, registered
            // through the verbatim renderer AddFont mirror
            auto font = std::make_shared<pu::ttf::Font>(sz);
            const s32 idx = font->LoadFromFile(path);
            check(idx != pu::ttf::Font::InvalidFontFaceIndex, std::string("LoadFromFile must succeed: ") + a.file + " @ " + std::to_string(sz));
            if (idx == pu::ttf::Font::InvalidFontFaceIndex) continue;
            std::string name = std::string(a.file) + "@" + std::to_string(sz);
            auto regFont = font;
            check(AddFont(name, regFont), std::string("AddFont mirror must succeed: ") + name);

            // real-chain handle for the pinned face (same lookup the renderer
            // performs per glyph); every pinned cp is cmap-present so the
            // first one must resolve
            auto handle = font->FindValidFontFor(static_cast<Uint16>(a.cps[0]));
            check(handle != nullptr, std::string("FindValidFontFor must resolve the pinned face: ") + a.file + " @ " + std::to_string(sz));

            if (handle) {
                std::printf("[%s @ %u px] baseline (bridge): ascent=%d descent=%d lineskip=%d\n",
                            a.file, sz, TTF_FontAscent(handle), TTF_FontDescent(handle), TTF_FontLineSkip(handle));
            }
            const s32 base_w = GetTextWidth(name, utf8(NOTDEF_CP));
            std::printf("[%s @ %u px] .notdef baseline: %d px\n", a.file, sz, base_w);
            for (size_t i = 0; i < a.n; i++) {
                const std::string s = utf8(a.cps[i]);
                s32 w = 0, h = 0;
                const bool ok = GetTextDimensions(name, s, w, h);
                const std::string ctx = std::string(a.file) + " U+" + [&]{ char b[8]; std::sprintf(b, "%04X", a.cps[i]); return std::string(b); }() + " @ " + std::to_string(sz);
                check(ok, "bridge lookup must resolve font: " + ctx);
                check(w > 0 && h > 0, "glyph must measure non-zero THROUGH THE BRIDGE: " + ctx);
                if (handle) {
                    check(TTF_GlyphIsProvided(handle, static_cast<Uint16>(a.cps[i])) != 0, "real chain must provide glyph: " + ctx);
                    int minx = 0, miny = 0, maxx = 0, maxy = 0, adv = 0;
                    // vendor signature order: minx, maxx, miny, maxy, advance
                    const int gm = TTF_GlyphMetrics(handle, static_cast<Uint16>(a.cps[i]), &minx, &maxx, &miny, &maxy, &adv);
                    check(gm == 0, "TTF_GlyphMetrics must succeed THROUGH THE BRIDGE: " + ctx);
                    check(maxx > minx && maxy > miny, "ink box must be non-empty THROUGH THE BRIDGE: " + ctx);
                    std::printf("[%s @ %u px] U+%04X: %d x %d px ink(minx=%d,maxx=%d,miny=%d,maxy=%d) adv=%d\n",
                                a.file, sz, a.cps[i], w, h, minx, maxx, miny, maxy, adv);
                }
            }
            // drop the test-local reference; the registry mirror still owns
            // the Font, and the erase below destroys it (real dtor ->
            // TTF_CloseFont) while TTF is still init'd
            font.reset();
            g_FontTable.erase(std::remove_if(g_FontTable.begin(), g_FontTable.end(),
                            [](const std::pair<std::string, std::shared_ptr<pu::ttf::Font>> &e){ return e.second.unique(); }),
                          g_FontTable.end());
        }
    }
    TTF_Quit();

    std::printf("\nh0_font_audit: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
