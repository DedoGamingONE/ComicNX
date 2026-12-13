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
}