// Host-test stub: minimal stand-in for Plutonium's ui_Types.hpp so that
// model.hpp (and therefore the pure site_eh parser module) compiles on a host
// toolchain without libnx/Plutonium. Only used by tests/site_eh_test.cpp.
#pragma once

namespace pu {
namespace ui {
    struct Color {
        unsigned char r = 0, g = 0, b = 0, a = 255;
        Color() {}
        Color(unsigned char r_, unsigned char g_, unsigned char b_, unsigned char a_ = 255)
            : r(r_), g(g_), b(b_), a(a_) {}
        static Color FromHex(const char*) { return Color(); }
    };
}
}