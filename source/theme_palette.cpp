#include "theme_palette.hpp"

#include <algorithm>
#include <cmath>

namespace theming {
namespace {

constexpr Palette kDark = {
    {13, 13, 13}, {31, 31, 31}, {102, 102, 102}, {0, 0, 0}, {31, 31, 31},
    {217, 217, 217}, {154, 154, 154}, {127, 178, 229}, {168, 208, 240},
    {125, 201, 127}, {224, 179, 65}, {127, 178, 229}, {224, 108, 92}
};
constexpr Palette kLight = {
    {245, 245, 245}, {217, 217, 217}, {184, 184, 184}, {255, 255, 255}, {195, 195, 195},
    {20, 20, 20}, {74, 77, 82}, {24, 90, 188}, {24, 90, 188}, {15, 92, 34}, {110, 74, 0},
    {20, 78, 148}, {146, 31, 22}
};
constexpr Palette kAccent = {
    {13, 13, 13}, {31, 31, 31}, {102, 102, 102}, {0, 0, 0}, {23, 58, 88},
    {217, 217, 217}, {182, 198, 216}, {127, 178, 229}, {255, 209, 102},
    {125, 201, 127}, {224, 179, 65}, {127, 178, 229}, {224, 108, 92}
};

double linear(unsigned char channel) {
    const double c = static_cast<double>(channel) / 255.0;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double luminance(Rgb color) {
    return 0.2126 * linear(color.r) + 0.7152 * linear(color.g) + 0.0722 * linear(color.b);
}

} // namespace

const Palette &palette(Variant variant) {
    switch(variant) {
        case Variant::Light: return kLight;
        case Variant::Accent: return kAccent;
        case Variant::Dark:
        default: return kDark;
    }
}

const char *variantName(Variant variant) {
    switch(variant) {
        case Variant::Light: return "light";
        case Variant::Accent: return "accent";
        case Variant::Dark:
        default: return "dark";
    }
}

bool parseVariant(const std::string &name, Variant &out) {
    if(name == "dark") {
        out = Variant::Dark;
        return true;
    }
    if(name == "light") {
        out = Variant::Light;
        return true;
    }
    if(name == "accent") {
        out = Variant::Accent;
        return true;
    }
    return false;
}

double contrastRatio(Rgb foreground, Rgb background) {
    const double fg = luminance(foreground);
    const double bg = luminance(background);
    const double lighter = std::max(fg, bg);
    const double darker = std::min(fg, bg);
    return (lighter + 0.05) / (darker + 0.05);
}

} // namespace theming
