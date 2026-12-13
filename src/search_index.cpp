#include "search_index.hpp"

#include "i18n_local.hpp"

#include <string.h>

namespace settings {

namespace {

bool is_sep_char(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == ';' ||
           c == '/' || c == '-' || c == '_' || c == '.';
}

/* Splits a folded query into non-empty whitespace-separated tokens. */
void split_tokens(const ui::String &folded, ui::Vec<ui::String> &out) {
    out.clear();
    const char *s = folded.c_str();
    size_t len = folded.size();
    size_t i = 0;
    while (i < len) {
        while (i < len && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) {
            i++;
        }
        size_t start = i;
        while (i < len && s[i] != ' ' && s[i] != '\t' && s[i] != '\r' && s[i] != '\n') {
            i++;
        }
        if (i > start) {
            out.push_back(ui::String(s + start, i - start));
        }
    }
}

/* Returns match quality in haystack: 3=exact, 2=prefix/word-start, 1=substring, 0=none. */
int32_t match_field(const ui::String &haystack, const ui::String &tok) {
    if (haystack.empty() || tok.empty()) {
        return 0;
    }
    if (haystack == tok) {
        return 3;
    }
    size_t pos = haystack.find(tok.c_str(), 0);
    if (pos == ui::String::NPOS) {
        return 0;
    }
    if (pos == 0) {
        return 2;
    }
    /* Check if any occurrence starts on a word boundary. */
    size_t cur = pos;
    while (cur != ui::String::NPOS) {
        if (cur == 0 || is_sep_char(haystack[cur - 1])) {
            return 2;
        }
        cur = haystack.find(tok.c_str(), cur + 1);
    }
    return 1;
}

} // namespace

void SearchIndex::add(SearchItem item) {
    IndexedItem idx;
    idx.folded_title_en = fold_ascii_lower(item.title_en.c_str());
    idx.folded_title_es = fold_ascii_lower(item.title_es.c_str());
    idx.folded_desc_en = fold_ascii_lower(item.desc_en.c_str());
    idx.folded_desc_es = fold_ascii_lower(item.desc_es.c_str());
    idx.folded_cat_en = fold_ascii_lower(item.category_en.c_str());
    idx.folded_cat_es = fold_ascii_lower(item.category_es.c_str());
    if (!item.setting_id.empty()) {
        ui::String tk = ui::String::format("settings.search.%s.title", item.setting_id.c_str());
        ui::String dk = ui::String::format("settings.search.%s.desc", item.setting_id.c_str());
        ui::String ck = ui::String::format("settings.search.%s.cat", item.setting_id.c_str());
        idx.folded_title_act = fold_ascii_lower(tr_or(tk.c_str(), ""));
        idx.folded_desc_act = fold_ascii_lower(tr_or(dk.c_str(), ""));
        idx.folded_cat_act = fold_ascii_lower(tr_or(ck.c_str(), ""));
    }
    idx.folded_keywords = fold_ascii_lower(item.keywords.c_str());
    idx.folded_id = fold_ascii_lower(item.setting_id.c_str());
    idx.item = ui::move(item);
    items_.push_back(ui::move(idx));
}

int32_t SearchIndex::score_item(const IndexedItem &e, const ui::Vec<ui::String> &tokens,
                                bool prefer_es) const {
    const ui::String &t_pri = prefer_es ? e.folded_title_es : e.folded_title_en;
    const ui::String &t_alt = prefer_es ? e.folded_title_en : e.folded_title_es;
    const ui::String &d_pri = prefer_es ? e.folded_desc_es : e.folded_desc_en;
    const ui::String &d_alt = prefer_es ? e.folded_desc_en : e.folded_desc_es;
    const ui::String &c_pri = prefer_es ? e.folded_cat_es : e.folded_cat_en;
    const ui::String &c_alt = prefer_es ? e.folded_cat_en : e.folded_cat_es;

    int32_t total = 0;
    for (size_t ti = 0; ti < tokens.size(); ti++) {
        const ui::String &tok = tokens[ti];
        int32_t best = 0;

        int32_t m_tp = match_field(t_pri, tok);
        if (m_tp == 3) best = ui::max(best, 200);
        else if (m_tp == 2) best = ui::max(best, 120);
        else if (m_tp == 1) best = ui::max(best, 70);

        int32_t m_tact = match_field(e.folded_title_act, tok);
        if (m_tact == 3) best = ui::max(best, 200);
        else if (m_tact == 2) best = ui::max(best, 120);
        else if (m_tact == 1) best = ui::max(best, 70);

        int32_t m_ta = match_field(t_alt, tok);
        if (m_ta == 3) best = ui::max(best, 170);
        else if (m_ta == 2) best = ui::max(best, 95);
        else if (m_ta == 1) best = ui::max(best, 55);

        int32_t m_kw = match_field(e.folded_keywords, tok);
        if (m_kw >= 2) best = ui::max(best, 80);
        else if (m_kw == 1) best = ui::max(best, 45);

        int32_t m_cp = match_field(c_pri, tok);
        int32_t m_ca = match_field(c_alt, tok);
        int32_t m_cact = match_field(e.folded_cat_act, tok);
        if (m_cp >= 2 || m_ca >= 2 || m_cact >= 2) best = ui::max(best, 50);
        else if (m_cp == 1 || m_ca == 1 || m_cact == 1) best = ui::max(best, 30);

        int32_t m_dp = match_field(d_pri, tok);
        int32_t m_da = match_field(d_alt, tok);
        int32_t m_dact = match_field(e.folded_desc_act, tok);
        if (m_dp >= 1 || m_da >= 1 || m_dact >= 1) best = ui::max(best, 25);

        if (match_field(e.folded_id, tok) >= 1) {
            best = ui::max(best, 35);
        }

        if (best == 0) {
            return 0; /* All tokens must match. */
        }
        total += best;
    }
    return total;
}

void SearchIndex::query(const char *raw_query, ui::Vec<SearchHit> &out, size_t max_results) const {
    out.clear();
    if (max_results == 0 || items_.empty()) {
        return;
    }

    ui::String folded = fold_ascii_lower(raw_query ? raw_query : "");
    ui::Vec<ui::String> tokens;
    split_tokens(folded, tokens);

    if (tokens.empty()) {
        size_t limit = ui::min(max_results, items_.size());
        for (size_t i = 0; i < limit; i++) {
            SearchHit h;
            h.item = &items_[i].item;
            h.score = 10;
            if (h.item->value_provider) {
                h.live_value = h.item->value_provider();
            }
            out.push_back(ui::move(h));
        }
        return;
    }

    bool prefer_es = is_spanish_locale();
    for (size_t i = 0; i < items_.size(); i++) {
        int32_t sc = score_item(items_[i], tokens, prefer_es);
        if (sc <= 0) {
            continue;
        }
        SearchHit h;
        h.item = &items_[i].item;
        h.score = sc;
        if (h.item->value_provider) {
            h.live_value = h.item->value_provider();
        }
        /* Insert in descending score order (stable on ties). */
        size_t pos = out.size();
        while (pos > 0 && out[pos - 1].score < h.score) {
            pos--;
        }
        if (pos < max_results) {
            out.insert(pos, ui::move(h));
            if (out.size() > max_results) {
                out.pop_back();
            }
        }
    }
}

} // namespace settings
