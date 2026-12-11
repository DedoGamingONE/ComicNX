// F1 gate correction (t_63fd27a8): the pinned-TTF witness measured THROUGH
// THE REAL RENDERER METRIC BRIDGE.
//
// The review finding this suite fixes: test_f1_pinned_ttf_witness consumed
// fontTools-generated per-glyph side tables via tableWidthFn — a synthetic
// width function, not the path E2 production uses. On-device every header
// fit runs through pu::ui::render::GetTextWidth(MakeDefaultFontName(40), s)
// -> pu::ui::render::GetTextDimensions -> pu::ttf::Font::GetTextDimensions
// -> SDL_ttf -> FreeType. On the Switch that chain is Plutonium's own
// vendored SDL2_ttf layer (Plutonium/source/pu/sdl2/sdl2_CustomTtf.c) on top
// of FreeType; this suite COMPILES THOSE REAL FILES (plus the real
// pu/ttf/ttf_Font.hpp class) into the harness via
// tests/host_bridge/build_bridge.sh, against REAL pinned upstream builds of
// exactly the devkitPro portlibs versions (SDL2 2.28.5, FreeType 2.13.3 —
// pins + fetch procedure in that script), and measures the witness corpus
// with fonts loaded through the real pu::ttf::Font path at pixel size 40.
//
// The documented exact-font exception (t_d020d8f1) is unchanged: the
// on-device DefaultFont@40 slot is the Switch SYSTEM SHARED FONT resolved at
// runtime through the pl service (AddDefaultAllSharedFonts ->
// plGetSharedFontByType); its binary exists only on hardware, so the pinned
// PUBLIC ANALOGUES below remain the honest ceiling, and the device-run phase
// bracket remains the empirical verifier for the console-font case. No
// on-device claims are made here.
//
// Contract (mirrors + extends the pinned witness in text_fit_test.cpp — that
// suite's fontTools tables are RETAINED as the conservative UPPER BOUNDS and
// this suite asserts the bridge numbers against them):
//   - sha256 pins: the pinned ARCHIVES (unchanged pins) and now the committed
//     pinned font BINARIES under tests/fixtures/fonts/ (regenerated +
//     verified by tools/f1_ttf_witness.py, which verifies the archive pins
//     BEFORE extracting them).
//   - every witness token (worst-realistic perform bracket, guard-fired
//     boundary, init-failure) measures > 0 and <= the 1000 px band THROUGH
//     THE BRIDGE;
//   - every composed corpus line measures OVER the band THROUGH THE BRIDGE
//     (the survival branch genuinely engages);
//   - the exact fitLineWithProtected output under the bridge callback RETAINS
//     the whole token and fits the band;
//   - no skip path: unreadable fixture, pin mismatch, parse failure,
//     TTF_Init failure, font-load failure, a zero measurement, a lost token
//     or a bridge measurement ABOVE its upper-bound table all FAIL the suite.
//
// Host mirrors (documented, minimal): the font-name -> Font registry plus
// GetTextDimensions/GetTextWidth/AddFont bodies are copied verbatim from
// Plutonium's render_Renderer.cpp (lines ~296-352); render_Renderer.cpp as a
// whole cannot link host-side because its renderer-init path drags in the
// graphics backend. The font objects stored in the registry are REAL
// pu::ttf::Font instances created with the real pu::ui::MakeDefaultFontName.
// The only other host shims are in tests/host_bridge/shim (libnx typedef
// header + compile-only SDL2_* headers whose symbols the chain never calls).

#include "text_fit.hpp"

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

#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// ----------------------------------------------------------------------
// check harness (same style as text_fit_test.cpp)
// ----------------------------------------------------------------------
static int checks = 0;
static int failures = 0;
static void check(bool ok, const std::string &what) {
    checks++;
    if (!ok) { failures++; std::printf("FAIL: %s\n", what.c_str()); }
}

// ----------------------------------------------------------------------
// sha256 (FIPS 180-4) — used to verify the committed font binaries against
// the pins baked into the generator fixture (and restated below).
// ----------------------------------------------------------------------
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

// ----------------------------------------------------------------------
// minimal JSON subset reader for exactly the generator's shape (same code as
// tests/text_fit_test.cpp — duplicated so that suite stays byte-stable under
// review; the fixture gained ttf_file/ttf_sha256 members only)
// ----------------------------------------------------------------------
struct JsonNode {
    bool isObj = false;
    bool isStr = false;
    long long num = 0;
    std::string str;
    std::vector<std::pair<std::string, JsonNode>> members;
    const JsonNode *find(const std::string &key) const {
        for (std::size_t i = 0; i < members.size(); i++)
            if (members[i].first == key) return &members[i].second;
        return nullptr;
    }
};

struct JsonParser {
    const std::string *src;
    std::size_t pos = 0;
    bool bad = false;
    void ws() { // whitespace only (spaces/tabs/CRLF — the fixture is CRLF)
        while (pos < src->size() && ((*src)[pos] == ' ' || (*src)[pos] == '\t' ||
               (*src)[pos] == '\n' || (*src)[pos] == '\r'))
            pos++;
    }
    std::string str_lit() { // at opening quote
        pos++;
        std::string out;
        while (pos < src->size()) {
            char c = (*src)[pos++];
            if (c == '"') return out;
            if (c == '\\') {
                char e = (*src)[pos++];
                if (e == '"') out += '"';
                else if (e == '\\') out += '\\';
                else if (e == 'n') out += '\n';
                else if (e == 'r') out += '\r';
                else if (e == 't') out += '\t';
                else bad = true;
            } else out += c;
        }
        bad = true; return out;
    }
    JsonNode value() {
        JsonNode n;
        ws();
        char c = pos < src->size() ? (*src)[pos] : '\0';
        if (c == '{') {
            pos++; n.isObj = true;
            for (;;) {
                ws();
                if (pos >= src->size()) { bad = true; return n; }
                if ((*src)[pos] == '}') { pos++; return n; }
                std::string k = str_lit();
                ws();
                if (pos >= src->size() || (*src)[pos] != ':') { bad = true; return n; }
                pos++;
                n.members.push_back(std::make_pair(k, value()));
                ws();
                if (pos < src->size() && (*src)[pos] == ',') { pos++; continue; }
                if (pos < src->size() && (*src)[pos] == '}') { pos++; return n; }
                bad = true; return n;
            }
        }
        if (c == '"') { n.isStr = true; n.str = str_lit(); return n; }
        std::size_t start = pos;
        if ((*src)[pos] == '-') pos++;
        while (pos < src->size() && (*src)[pos] >= '0' && (*src)[pos] <= '9') pos++;
        if (pos == start) { bad = true; return n; }
        n.num = strtoll(src->substr(start, pos - start).c_str(), nullptr, 10);
        return n;
    }
};

static bool readFile(const std::string &path, std::string &out) {
    std::FILE *f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[4096];
    std::size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    std::fclose(f);
    return true;
}

// ----------------------------------------------------------------------
// the REAL renderer metric bridge, compiled in from Plutonium sources
// ----------------------------------------------------------------------
namespace bridge {

// Verbatim copy of render_Renderer.cpp's font registry + metric functions
// (the parts the E2 fit path touches). The .cpp itself is not host-linkable.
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

} // namespace bridge

// ----------------------------------------------------------------------
// pins — archive pins are the same values pinned in text_fit_test.cpp and
// tools/f1_ttf_witness.py (tests/README.md carries the table); the binary
// pins match the committed fixture binaries generated by that tool.
// ----------------------------------------------------------------------
struct PinnedWitness {
    const char *archive;    // key inside tests/fixtures/ttf_witness.json
    const char *sha256;     // archive pin (unchanged)
    const char *ttf_file;   // committed binary under <fixtures>/fonts/
    const char *ttf_sha256; // binary pin (filled from the pinned generator)
};
static const PinnedWitness PINNED_WITNESS[] = {
    {"roboto-v2.138.zip",
     "c825453253f590cfe62557733e7173f9a421fff103b00f57d33c4ad28ae53baf",
     "roboto-regular.ttf",
     "797e35f7f5d6020a5c6ea13b42ecd668bcfb3bbc4baa0e74773527e5b6cb3174"},
    {"dejavu-fonts-ttf-2.37.tar.bz2",
     "fa9ca4d13871dd122f61258a80d01751d603b4d3ee14095d65453b4e846e17d7",
     "dejavu-sans.ttf",
     "7da195a74c55bef988d0d48f9508bd5d849425c1770dba5d7bfc6ce9ed848954"},
};

// ----------------------------------------------------------------------
// witness corpus — byte-identical to tests/text_fit_test.cpp's
// test_f1_pinned_ttf_witness construction (HINTS/MSG/det).
// ----------------------------------------------------------------------
static const char *const HINTS = "  X: options  L/R: page  B: exit";
static const char *const MSG = "network error - connection stalled or lost";
static const char *const BR = "[d30,c30,t30,f300,T300,#28]";     // worst realistic bracket
static const char *const GUARD = "[d1,c29,t29,f59,T60,#28]";     // guard-fired boundary token
static const char *const INIT = "[t/n,#2]";                      // curl_easy_init failure token
static std::string det(const std::string &tok) { return "Timeout was reached " + tok; }

struct CorpusItem { const char *name; std::string line; std::string token; };
static std::vector<CorpusItem> corpus() {
    const std::string msg(MSG), br(BR), guard(GUARD), init(INIT);
    return {
        {"device screenshot line", "all sort by: date (page: 1/1)  [" + msg + ": " + det(br) + "]" + HINTS, br},
        {"longest real (64-char tag)", std::string(64, 'x') + " sort by: popular (page: 999/9999)  [" + msg + ": " + det(br) + "]" + HINTS, br},
        {"multi-word query", "a long multi word search query that the user typed on purpose to stress the header fit sort by: popular (page: 999/9999)  [" + msg + ": " + det(br) + "]" + HINTS, br},
        {"guard-fired boundary line", "yuri sort by: date (page: 3/50)  [" + msg + ": Timeout was reached " + guard + "]" + HINTS, guard},
        {"init-failure line (F1-rework)", "all sort by: date (page: 1/1)  [" + msg + ": Unable to initialize CURL [t/n,#2]]" + HINTS, init},
    };
}

static std::map<char, int> tableFromJson(const JsonNode *font) {
    std::map<char, int> tbl;
    const JsonNode *t = font ? font->find("table") : nullptr;
    if (!t || !t->isObj) return tbl;
    for (std::size_t i = 0; i < t->members.size(); i++) {
        const std::string &k = t->members[i].first;
        if (k.size() == 1) tbl[k[0]] = (int)t->members[i].second.num;
    }
    return tbl;
}

// Upper-bound table sum for a string (retained fontTools evidence; the
// bridge measurement must stay at or under it).
static int tableSum(const std::map<char, int> &tbl, const std::string &s) {
    int w = 0;
    for (char c : s) {
        std::map<char, int>::const_iterator it = tbl.find(c);
        if (it == tbl.end()) return -1; // outside the pinned metric table
        w += it->second;
    }
    return w;
}

int main(int argc, char **argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0); // keep progress visible even on crashes
    const std::string fixturesDir = argc > 1 ? argv[1] : "tests/fixtures";
    check(textfit::HEADER_BAND_WIDTH == 1000, "band constant is 1000 px");

    const std::string fixturePath = fixturesDir + "/ttf_witness.json";
    std::string raw;
    check(readFile(fixturePath, raw), "bridge witness: committed fixture must be readable: " + fixturePath);
    JsonParser p; p.src = &raw;
    const JsonNode root = p.value();
    check(!p.bad && root.isObj, "bridge witness: fixture must parse as JSON");

    int total = 0;
    if (!raw.empty() && !p.bad && root.isObj) {
        for (std::size_t wi = 0; wi < 2; wi++) {
            const PinnedWitness &pin = PINNED_WITNESS[wi];
            const std::string ctx = std::string(pin.archive);
            const JsonNode *fontNode = root.find(pin.archive);
            check(fontNode != nullptr, "fixture entry present for " + ctx);
            if (!fontNode) continue;
            const JsonNode *sha = fontNode->find("sha256");
            const JsonNode *px = fontNode->find("pixel_size");
            const JsonNode *ttfFile = fontNode->find("ttf_file");
            const JsonNode *ttfSha = fontNode->find("ttf_sha256");
            check(sha && sha->isStr && sha->str == pin.sha256, "bridge witness: ARCHIVE sha256 pin must match: " + ctx);
            check(px && px->num == 40, "bridge witness: fixture pixel_size must be 40 for " + ctx);
            check(ttfFile && ttfFile->isStr && ttfFile->str == pin.ttf_file, "bridge witness: fixture ttf_file must match: " + ctx);
            check(ttfSha && ttfSha->isStr && ttfSha->str == pin.ttf_sha256, "bridge witness: fixture binary sha256 must match the pin: " + ctx);
            std::string bin;
            const std::string binPath = fixturesDir + "/fonts/" + pin.ttf_file;
            check(readFile(binPath, bin), "bridge witness: committed font binary must be readable: " + binPath);
            check(!bin.empty() && sha::hex(bin) == pin.ttf_sha256, "bridge witness: committed font binary sha256 must equal the pin: " + ctx);
            std::map<char, int> table = tableFromJson(fontNode);
            check(!table.empty(), "bridge witness: upper-bound table must be non-empty: " + ctx);

            // ---- load the pinned binary through the REAL chain ----
            check(TTF_Init() == 0, std::string("bridge witness: TTF_Init must succeed (real sdl2_CustomTtf.c): ") + ctx);
            auto font = std::make_shared<pu::ttf::Font>(40);
            const s32 idx = font->LoadFromFile(binPath);
            check(idx != pu::ttf::Font::InvalidFontFaceIndex, "bridge witness: real pu::ttf::Font LoadFromFile must succeed: " + ctx);
            auto regFont = font;
            check(bridge::AddFont(pu::ui::MakeDefaultFontName(40), regFont), "bridge witness: registry AddFont must succeed: " + ctx);

            const std::string name = pu::ui::MakeDefaultFontName(40);
            textfit::WidthFn wf = [&](const std::string &s) { return (int)bridge::GetTextWidth(name, s); };

            std::printf("[bridge/%s] TTF via real pu::ttf::Font -> SDL_ttf -> FreeType, name=%s\n", ctx.c_str(), name.c_str());
            // tokens measured through the bridge
            const char *tokens[3] = {BR, GUARD, INIT};
            for (const char *tok : tokens) {
                const int px = wf(tok);
                check(px > 0, "bridge witness: token measurement must be non-zero (non-vacuous): " + ctx);
                check(px <= textfit::HEADER_BAND_WIDTH, "bridge witness: token must measure <= the 1000 px band THROUGH THE BRIDGE: " + ctx);
                std::printf("[bridge/%s] TOKEN %s: %d px <= 1000 (bound %d)\n", ctx.c_str(), tok, px, tableSum(table, tok));
            }
            for (const CorpusItem &c : corpus()) {
                const std::string cctx = std::string(c.name) + " @bridge-" + ctx;
                bool covered = true;
                for (char ch : c.line)
                    if (ch != '\n' && table.find(ch) == table.end()) covered = false;
                check(covered, "bridge witness: corpus fully covered by upper-bound table: " + cctx);
                const int tok_px = wf(c.token);
                const int line_px = wf(c.line);
                check(tok_px > 0 && line_px > 0, "bridge witness: measurements must be non-zero (non-vacuous): " + cctx);
                check(tok_px <= textfit::HEADER_BAND_WIDTH, "bridge witness: token must measure <= the 1000 px band THROUGH THE BRIDGE: " + cctx);
                check(line_px > textfit::HEADER_BAND_WIDTH, "bridge witness: composed line must measure OVER the band THROUGH THE BRIDGE (survival branch engaged): " + cctx);
                const std::string out = textfit::fitLineWithProtected(c.line, textfit::HEADER_BAND_WIDTH, wf);
                check((int)wf(out) <= textfit::HEADER_BAND_WIDTH, "bridge witness: fitted output must fit the band: " + cctx);
                check(out.find(c.token) != std::string::npos, "bridge witness: exact fitted output must retain the whole token: " + cctx);
                // upper-bound cross-check: the retained fontTools table must
                // bound the real bridge measurement (its whole point)
                check(line_px <= tableSum(table, c.line), "bridge witness: bridge measurement must stay <= the retained upper bound: " + cctx);
                std::printf("[bridge/%s] %s: token %d px, line %d px (bound %d), fitted %zu chars, token retained\n",
                            ctx.c_str(), c.name, tok_px, line_px, tableSum(table, c.line), out.size());
                total++;
            }
            bridge::g_FontTable.clear();
            font.reset(); regFont.reset(); // unload HERE via real Font dtor -> TTF_CloseFont, while TTF is still init'd
            TTF_Quit();
        }
    }
    check(total == 10, "bridge witness: both pinned fonts must have been measured (10 corpus lines)");
    std::printf("bridge witness: %d checks, %d failures\n", checks, failures);
    if (failures == 0) { std::printf("ALL PASS\n"); return 0; }
    std::printf("FAILURES: %d\n", failures);
    return 1;
}
