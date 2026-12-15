// Pure settings-store document - see include/app_settings.hpp for the
// contract (G4, card t_509ca024). The exact C++ that ships on the Switch;
// the host suite (tests/app_settings_test.cpp) exercises it directly.
#include "app_settings.hpp"

#include "rapidjson/stringbuffer.h"
#include "rapidjson/writer.h"

namespace appsettings {

    using namespace rapidjson;

    document::document() {
        resetToDefaults();
    }

    void document::resetToDefaults() {
        _doc.reset(new Document());
        _doc->SetObject();
        _doc->AddMember(StringRef(kHideAiGeneratedKey), false, _doc->GetAllocator());
        _doc->AddMember(StringRef(kEnglishOnlyKey), false, _doc->GetAllocator());
        _doc->AddMember(StringRef(kThemeKey), Value("dark", _doc->GetAllocator()), _doc->GetAllocator());
        _doc->AddMember(StringRef(kVerbosePhaseTimingKey), false, _doc->GetAllocator());
        _doc->AddMember(StringRef(kLeftHandedKey), false, _doc->GetAllocator());
        _storage.clear();
        _dirty = false;
    }

    bool document::load(const std::string &bytes) {
        _storage = bytes;
        _doc.reset(new Document()); // fresh document per load (no state reuse)
        _doc->Parse(_storage.c_str());
        if(_doc->HasParseError() || !_doc->IsObject()) {
            resetToDefaults();
            return false;
        }
        _dirty = false;
        auto theme = _doc->FindMember(StringRef(kThemeKey));
        if(theme != _doc->MemberEnd()) {
            bool validTheme = false;
            if(theme->value.IsString()) {
                const std::string value(theme->value.GetString(), theme->value.GetStringLength());
                validTheme = value == "dark" || value == "light" || value == "accent";
            }
            if(!validTheme) {
                theme->value.SetString("dark", _doc->GetAllocator());
                _dirty = true;
            }
        }
        auto verbose = _doc->FindMember(StringRef(kVerbosePhaseTimingKey));
        if(verbose != _doc->MemberEnd() && !verbose->value.IsBool()) {
            verbose->value.SetBool(false);
            _dirty = true;
        }
        auto left = _doc->FindMember(StringRef(kLeftHandedKey));
        if(left != _doc->MemberEnd() && !left->value.IsBool()) {
            left->value.SetBool(false);
            _dirty = true;
        }
        return true;
    }

    std::string document::serialize() const {
        StringBuffer buf;
        Writer<StringBuffer> writer(buf);
        _doc->Accept(writer);
        return std::string(buf.GetString(), buf.GetSize());
    }

    bool document::hideAiGenerated() const {
        auto it = _doc->FindMember(StringRef(kHideAiGeneratedKey));
        if(it != _doc->MemberEnd() && it->value.IsBool())
            return it->value.GetBool();
        return false; // missing or non-bool: default off, commit normalizes
    }

    void document::setHideAiGenerated(bool value) {
        auto it = _doc->FindMember(StringRef(kHideAiGeneratedKey));
        // dirty when a commit is owed: the value changes, or the stored
        // member is missing/non-bool and this write normalizes it
        bool hadBool = (it != _doc->MemberEnd() && it->value.IsBool());
        bool cur = hideAiGenerated();
        if(it != _doc->MemberEnd()) {
            // SetBool replaces the member value in place, so a stored
            // non-bool member is normalized to a bool by the same write
            it->value.SetBool(value);
        } else {
            _doc->AddMember(StringRef(kHideAiGeneratedKey), value, _doc->GetAllocator());
        }
        if(!hadBool || cur != value)
            _dirty = true;
    }

    bool document::englishOnly() const {
        auto it = _doc->FindMember(StringRef(kEnglishOnlyKey));
        if(it != _doc->MemberEnd() && it->value.IsBool())
            return it->value.GetBool();
        return false;
    }

    void document::setEnglishOnly(bool value) {
        auto it = _doc->FindMember(StringRef(kEnglishOnlyKey));
        bool hadBool = (it != _doc->MemberEnd() && it->value.IsBool());
        bool cur = englishOnly();
        if(it != _doc->MemberEnd()) {
            it->value.SetBool(value);
        } else {
            _doc->AddMember(StringRef(kEnglishOnlyKey), value, _doc->GetAllocator());
        }
        if(!hadBool || cur != value)
            _dirty = true;
    }

    std::string document::themeName() const {
        auto it = _doc->FindMember(StringRef(kThemeKey));
        if(it == _doc->MemberEnd() || !it->value.IsString())
            return "dark";
        std::string value(it->value.GetString(), it->value.GetStringLength());
        if(value == "dark" || value == "light" || value == "accent")
            return value;
        return "dark";
    }

    bool document::setTheme(const std::string &value) {
        if(value != "dark" && value != "light" && value != "accent")
            return false;
        auto it = _doc->FindMember(StringRef(kThemeKey));
        const bool hadValidString = it != _doc->MemberEnd() && it->value.IsString();
        const std::string current = themeName();
        if(it == _doc->MemberEnd()) {
            Value stored;
            stored.SetString(value.c_str(), static_cast<SizeType>(value.size()), _doc->GetAllocator());
            _doc->AddMember(StringRef(kThemeKey), stored, _doc->GetAllocator());
        } else {
            it->value.SetString(value.c_str(), static_cast<SizeType>(value.size()), _doc->GetAllocator());
        }
        if(!hadValidString || current != value)
            _dirty = true;
        return true;
    }

    bool document::verbosePhaseTiming() const {
        auto it = _doc->FindMember(StringRef(kVerbosePhaseTimingKey));
        return it != _doc->MemberEnd() && it->value.IsBool() && it->value.GetBool();
    }

    void document::setVerbosePhaseTiming(bool value) {
        auto it = _doc->FindMember(StringRef(kVerbosePhaseTimingKey));
        const bool hadBool = it != _doc->MemberEnd() && it->value.IsBool();
        const bool current = verbosePhaseTiming();
        if(it == _doc->MemberEnd())
            _doc->AddMember(StringRef(kVerbosePhaseTimingKey), value, _doc->GetAllocator());
        else
            it->value.SetBool(value);
        if(!hadBool || current != value)
            _dirty = true;
    }

    bool document::leftHanded() const {
        auto it = _doc->FindMember(StringRef(kLeftHandedKey));
        return it != _doc->MemberEnd() && it->value.IsBool() && it->value.GetBool();
    }

    void document::setLeftHanded(bool value) {
        auto it = _doc->FindMember(StringRef(kLeftHandedKey));
        const bool hadBool = it != _doc->MemberEnd() && it->value.IsBool();
        const bool current = leftHanded();
        if(it == _doc->MemberEnd())
            _doc->AddMember(StringRef(kLeftHandedKey), value, _doc->GetAllocator());
        else
            it->value.SetBool(value);
        if(!hadBool || current != value)
            _dirty = true;
    }
}