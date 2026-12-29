/**
 * @file item_list.h
 * Kompakte Liste von Entitäten: je Eintrag ein Speicherblock mit allen Texten hintereinander.
 */
#pragma once

#include <cstddef>
#include <cstdint>

#include "app/heating_service.h"

namespace app {

class ItemList {
  public:
    ItemList() = default;
    ~ItemList() {
        clear();
    }
    ItemList(const ItemList &)             = delete;
    ItemList & operator=(const ItemList &) = delete;

    /// false, wenn der Speicher nicht reicht oder maxBytes überschritten wäre
    bool   add(const char * device, const core::EntityInfo & entity, size_t maxBytes);
    /// Übernimmt einen Eintrag aus "source" mit neuem Wert. false, wenn der Speicher nicht reicht; fehlt der Eintrag, geschieht nichts.
    bool   addUpdated(const ItemList & source, const char * device, const char * name, const char * value, size_t maxBytes);
    void   clear();
    void   swap(ItemList & other);
    size_t size() const {
        return count_;
    }
    size_t bytes() const {
        return bytes_;
    }
    bool get(size_t index, Item & out) const;
    bool option(size_t index, uint8_t option, char * out, size_t size) const;
    bool equals(const ItemList & other) const;

  private:
    struct Node;
    const Node * at(size_t index) const;
    void         append(Node * node, size_t size);

    Node * first_ = nullptr;
    Node * last_  = nullptr;
    size_t count_ = 0;
    size_t bytes_ = 0;
};

} // namespace app
