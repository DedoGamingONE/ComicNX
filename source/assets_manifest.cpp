#include "assets_manifest.hpp"

#include "rapidjson/document.h"

#include <set>

namespace assets {
namespace {

bool allowedPathChar(unsigned char ch) {
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
           (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' ||
           ch == ' ' || ch == '-';
}

std::string memberName(const rapidjson::Value::Member &member) {
    return std::string(member.name.GetString(), member.name.GetStringLength());
}

std::string stringMember(const rapidjson::Value &object, const char *name) {
    auto it = object.FindMember(name);
    if(it == object.MemberEnd() || !it->value.IsString())
        return std::string();
    return std::string(it->value.GetString(), it->value.GetStringLength());
}

} // namespace

bool isKnownSlot(const std::string &id) {
    return id == "credits_splash" || id == "credits_splash_explicit" ||
           id == "credits_watermark" || id == "credits_strip" ||
           id == "badge_anal_filter" || id == "hidden_reveal" ||
           id == "easter_studio_shigeki" || id == "easter_photo_1" ||
           id == "easter_photo_2";
}

std::string embeddedFallbackPath(const std::string &id) {
    if(id == "credits_splash") return "romfs:/Studio Shigeki Promotional_Art_01.png";
    if(id == "credits_splash_explicit") return "romfs:/Zelda_AFK-nude_3840x2160.png";
    if(id == "credits_watermark") return "romfs:/feature_02.png";
    if(id == "credits_strip") return "romfs:/Patreon_banner.png";
    return std::string();
}

std::string normalizeAssetPath(const std::string &path) {
    if(path.empty() || path.front() == ' ' || path.back() == ' ' ||
       path.front() == '/' || path.back() == '/')
        return std::string();

    std::string normalized;
    std::string segment;
    for(size_t i = 0; i <= path.size(); ++i) {
        if(i == path.size() || path[i] == '/') {
            if(segment == "..")
                return std::string();
            if(!segment.empty() && segment != ".") {
                if(!normalized.empty())
                    normalized.push_back('/');
                normalized += segment;
            }
            segment.clear();
            continue;
        }
        const unsigned char ch = static_cast<unsigned char>(path[i]);
        if(ch < 0x20 || ch == 0x7f || ch == '\\' || !allowedPathChar(ch))
            return std::string();
        segment.push_back(static_cast<char>(ch));
    }

    if(normalized.empty())
        return std::string();
    const size_t slash = normalized.find_last_of('/');
    const size_t dot = normalized.find_last_of('.');
    if(dot == std::string::npos || (slash != std::string::npos && dot < slash))
        return std::string();
    const std::string extension = normalized.substr(dot);
    if(extension != ".png" && extension != ".jpg" && extension != ".jpeg" && extension != ".webp")
        return std::string();
    return normalized;
}

Manifest parseManifest(const std::string &json) {
    Manifest result;
    rapidjson::Document doc;
    doc.Parse(json.c_str());
    if(doc.HasParseError() || !doc.IsObject()) {
        result.warnings.push_back("manifest parse failed");
        return result;
    }
    auto version = doc.FindMember("schema_version");
    if(version == doc.MemberEnd() || !version->value.IsInt() || version->value.GetInt() != 1) {
        result.warnings.push_back("unsupported or missing schema_version");
        return result;
    }
    auto entries = doc.FindMember("entries");
    if(entries != doc.MemberEnd() && !entries->value.IsArray()) {
        result.warnings.push_back("entries is not an array");
        return result;
    }

    result.valid = true;
    for(auto it = doc.MemberBegin(); it != doc.MemberEnd(); ++it) {
        const std::string name = memberName(*it);
        if(name != "schema_version" && name != "entries")
            result.warnings.push_back("unknown top-level member: " + name);
    }
    if(entries == doc.MemberEnd())
        return result;

    std::set<std::string> seenIds;
    for(const auto &entry : entries->value.GetArray()) {
        if(!entry.IsObject()) {
            result.warnings.push_back("non-object asset entry ignored");
            continue;
        }
        for(auto it = entry.MemberBegin(); it != entry.MemberEnd(); ++it) {
            const std::string name = memberName(*it);
            if(name != "id" && name != "path" && name != "note")
                result.warnings.push_back("unknown entry member: " + name);
        }
        const std::string id = stringMember(entry, "id");
        if(id.empty()) {
            result.warnings.push_back("asset entry missing string id");
            continue;
        }
        if(!seenIds.insert(id).second) {
            result.warnings.push_back("duplicate asset slot ignored: " + id);
            continue;
        }
        if(!isKnownSlot(id)) {
            result.warnings.push_back("unknown asset slot ignored: " + id);
            continue;
        }
        const std::string rawPath = stringMember(entry, "path");
        if(rawPath.empty()) {
            result.warnings.push_back("asset entry missing string path: " + id);
            continue;
        }
        const std::string path = normalizeAssetPath(rawPath);
        if(path.empty()) {
            result.warnings.push_back("invalid asset path ignored: " + id);
            continue;
        }
        result.entries.emplace(id, path);
    }
    return result;
}

} // namespace assets
