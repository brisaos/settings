#ifndef BRISA_SETTINGS_SEARCH_INDEX_HPP
#define BRISA_SETTINGS_SEARCH_INDEX_HPP

#include "base.hpp"

#include <stddef.h>
#include <stdint.h>

namespace settings {

/* One searchable setting registered by a SettingsPage. */
struct SearchItem {
    ui::String setting_id;
    ui::String page_id;
    ui::String icon;
    ui::String title_en;
    ui::String title_es;
    ui::String desc_en;
    ui::String desc_es;
    ui::String category_en;
    ui::String category_es;
    ui::String keywords;
    ui::Callback<ui::String()> value_provider;
};

struct SearchHit {
    const SearchItem *item = nullptr;
    int32_t score = 0;
    ui::String live_value;
};

/* Global bilingual search index with Spanish accent-folding, synonyms, and live value badges. */
class SearchIndex {
  public:
    SearchIndex() = default;

    void clear() { items_.clear(); }
    size_t count() const { return items_.size(); }
    const SearchItem &at(size_t index) const { return items_[index].item; }

    void add(SearchItem item);

    /* Queries all registered settings; empty query returns featured entries up to max_results. */
    void query(const char *raw_query, ui::Vec<SearchHit> &out, size_t max_results = 12) const;

  private:
    struct IndexedItem {
        SearchItem item;
        ui::String folded_title_en;
        ui::String folded_title_es;
        ui::String folded_title_act;
        ui::String folded_desc_en;
        ui::String folded_desc_es;
        ui::String folded_desc_act;
        ui::String folded_cat_en;
        ui::String folded_cat_es;
        ui::String folded_cat_act;
        ui::String folded_keywords;
        ui::String folded_id;
    };

    int32_t score_item(const IndexedItem &entry, const ui::Vec<ui::String> &tokens,
                       bool prefer_es) const;

    ui::Vec<IndexedItem> items_;
};

} // namespace settings

#endif
