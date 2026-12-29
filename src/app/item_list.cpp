#include "app/item_list.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

namespace app {

/// Dahinter liegen die Texte, jeweils mit Nullbyte: Gerät, Name, Bezeichnung, Einheit, Wert, Auswahltexte.
struct ItemList::Node {
    Node *           next;
    float            min;
    float            max;
    core::EntityType type;
    uint16_t         textSize;
    uint8_t          optionCount;
    bool             writable;
    bool             hasRange;

    char * text() {
        return reinterpret_cast<char *>(this + 1);
    }
    const char * text() const {
        return reinterpret_cast<const char *>(this + 1);
    }
};

namespace {

constexpr size_t kFixedTexts = 5;
constexpr size_t kMaxOptions = 64;

const char * following(const char * text) {
    return text + strlen(text) + 1;
}

} // namespace

bool ItemList::add(const char * device, const core::EntityInfo & e, size_t maxBytes) {
    const char * fixed[kFixedTexts] = {device, e.name, e.label, e.unit, e.value};
    size_t       length             = 0;
    size_t       options            = 0;
    for (const char * text : fixed) {
        length += strlen(text) + 1;
    }
    for (JsonVariantConst option : e.options) {
        if (options < kMaxOptions) {
            length += strlen(option | "") + 1;
            options++;
        }
    }
    const size_t size = sizeof(Node) + length;
    if (length > UINT16_MAX || bytes_ + size > maxBytes) {
        return false;
    }
    auto * node = static_cast<Node *>(calloc(1, size)); // kein new: Bei Speichermangel soll das Gerät weiterlaufen
    if (node == nullptr) {
        return false;
    }
    node->min         = e.min;
    node->max         = e.max;
    node->type        = e.type;
    node->textSize    = static_cast<uint16_t>(length);
    node->optionCount = static_cast<uint8_t>(options);
    node->writable    = e.writable;
    node->hasRange    = e.hasRange;

    char *     out    = node->text();
    const auto put = [&out](const char * text) {
        const size_t n = strlen(text) + 1;
        memcpy(out, text, n);
        out += n;
    };
    for (const char * text : fixed) {
        put(text);
    }
    size_t copied = 0;
    for (JsonVariantConst option : e.options) {
        if (copied++ < options) {
            put(option | "");
        }
    }

    append(node, size);
    return true;
}

bool ItemList::addUpdated(const ItemList & source, const char * device, const char * name, const char * value, size_t maxBytes) {
    const Node * old = source.first_;
    while (old && (strcmp(old->text(), device) != 0 || strcmp(following(old->text()), name) != 0)) {
        old = old->next;
    }
    if (old == nullptr) {
        return true;
    }
    const char * oldValue = following(following(following(following(old->text())))); // nach Gerät, Name, Bezeichnung, Einheit
    const size_t before   = static_cast<size_t>(oldValue - old->text());
    const size_t oldSize  = strlen(oldValue) + 1;
    const size_t newSize  = strlen(value) + 1;
    const size_t length   = old->textSize - oldSize + newSize;
    const size_t size     = sizeof(Node) + length;
    if (length > UINT16_MAX || bytes_ + size > maxBytes) {
        return false;
    }
    auto * node = static_cast<Node *>(malloc(size));
    if (node == nullptr) {
        return false;
    }
    *node          = *old;
    node->next     = nullptr;
    node->textSize = static_cast<uint16_t>(length);
    memcpy(node->text(), old->text(), before);
    memcpy(node->text() + before, value, newSize);
    memcpy(node->text() + before + newSize, oldValue + oldSize, old->textSize - before - oldSize);
    append(node, size);
    return true;
}

void ItemList::append(Node * node, size_t size) {
    (last_ ? last_->next : first_) = node;
    last_                          = node;
    count_++;
    bytes_ += size;
}

void ItemList::clear() {
    while (first_) {
        Node * next = first_->next;
        free(first_);
        first_ = next;
    }
    last_  = nullptr;
    count_ = 0;
    bytes_ = 0;
}

void ItemList::swap(ItemList & other) {
    std::swap(first_, other.first_);
    std::swap(last_, other.last_);
    std::swap(count_, other.count_);
    std::swap(bytes_, other.bytes_);
}

const ItemList::Node * ItemList::at(size_t index) const {
    const Node * node = first_;
    while (node && index--) {
        node = node->next;
    }
    return node;
}

bool ItemList::get(size_t index, Item & out) const {
    const Node * node = at(index);
    if (node == nullptr) {
        return false;
    }
    out               = Item{};
    const char * text = node->text();
    const auto   take = [&text](char * target, size_t size) {
        snprintf(target, size, "%s", text);
        text = following(text);
    };
    take(out.device, sizeof(out.device));
    take(out.name, sizeof(out.name));
    take(out.label, sizeof(out.label));
    take(out.unit, sizeof(out.unit));
    take(out.value, sizeof(out.value));
    out.type        = node->type;
    out.writable    = node->writable;
    out.hasRange    = node->hasRange;
    out.min         = node->min;
    out.max         = node->max;
    out.optionCount = node->optionCount;
    return true;
}

bool ItemList::option(size_t index, uint8_t option, char * out, size_t size) const {
    const Node * node = at(index);
    if (node == nullptr || option >= node->optionCount || size == 0) {
        return false;
    }
    const char * text = node->text();
    for (size_t i = 0; i < kFixedTexts + option; i++) {
        text = following(text);
    }
    const int length = snprintf(out, size, "%s", text);
    return length >= 0 && static_cast<size_t>(length) < size; // ein gekürzter Text ließe sich nicht zurückschreiben
}

bool ItemList::equals(const ItemList & other) const {
    if (count_ != other.count_ || bytes_ != other.bytes_) {
        return false;
    }
    for (const Node *a = first_, *b = other.first_; a && b; a = a->next, b = b->next) {
        if (a->textSize != b->textSize || a->optionCount != b->optionCount || a->type != b->type || a->writable != b->writable
            || a->hasRange != b->hasRange || a->min != b->min || a->max != b->max || memcmp(a->text(), b->text(), a->textSize)) {
            return false;
        }
    }
    return true;
}

} // namespace app
