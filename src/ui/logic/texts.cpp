#include "ui/logic/texts.h"

#include <cstring>

namespace ui {
namespace {

size_t current = 0;

} // namespace

void setLanguage(const char * code) {
    current = 0;
    for (size_t i = 0; i < kLanguageCount; i++) {
        if (!strcmp(kLanguages[i].code, code)) {
            current = i;
        }
    }
}

size_t language() {
    return current;
}

const char * tr(Text text) {
    return kLanguages[current].texts[static_cast<size_t>(text)];
}

} // namespace ui
