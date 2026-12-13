#include "page_registry.hpp"

#include "i18n_local.hpp"

#include <string.h>

namespace settings {

const char *page_title(const PageMeta &m) {
    if (!m.id || !m.id[0]) {
        return loc_str(m.title_en, m.title_es);
    }
    ui::String key = ui::String::format("settings.page.%s.title", m.id);
    return tr_or(key.c_str(), loc_str(m.title_en, m.title_es));
}

const char *page_subtitle(const PageMeta &m) {
    if (!m.id || !m.id[0]) {
        return loc_str(m.subtitle_en, m.subtitle_es);
    }
    ui::String key = ui::String::format("settings.page.%s.subtitle", m.id);
    return tr_or(key.c_str(), loc_str(m.subtitle_en, m.subtitle_es));
}

PageRegistry::~PageRegistry() {
    for (size_t i = 0; i < pages_.size(); i++) {
        delete pages_[i];
    }
    pages_.clear();
}

bool PageRegistry::register_page(SettingsPage *page) {
    if (!page) {
        return false;
    }
    PageMeta m = page->meta();
    if (!m.id || !m.id[0]) {
        delete page;
        return false;
    }
    if (m.is_available && !m.is_available()) {
        delete page;
        return false;
    }
    if (find(m.id)) {
        delete page;
        return false;
    }
    size_t pos = pages_.size();
    while (pos > 0 && pages_[pos - 1]->meta().order > m.order) {
        pos--;
    }
    return pages_.insert(pos, page);
}

SettingsPage *PageRegistry::find(const char *id) const {
    int32_t idx = index_of(id);
    return idx >= 0 ? pages_[static_cast<size_t>(idx)] : nullptr;
}

int32_t PageRegistry::index_of(const char *id) const {
    if (!id || !id[0]) {
        return -1;
    }
    for (size_t i = 0; i < pages_.size(); i++) {
        const char *pid = pages_[i]->meta().id;
        if (pid && strcmp(pid, id) == 0) {
            return static_cast<int32_t>(i);
        }
    }
    return -1;
}

void PageRegistry::rebuild_search_index(SearchIndex &index, const ConfigStore *cfg) const {
    index.clear();
    for (size_t i = 0; i < pages_.size(); i++) {
        pages_[i]->set_search_config(cfg);
        pages_[i]->register_search(index);
    }
}

bool PageRegistry::navigate(const char *page_id, const char *setting_id) {
    if (!find(page_id)) {
        return false;
    }
    const char *sid = setting_id ? setting_id : "";
    /* Avoid pushing duplicate consecutive entries for the exact same page + setting. */
    if (history_pos_ >= 0 && static_cast<size_t>(history_pos_) < history_.size()) {
        const NavHistoryEntry &cur = history_[static_cast<size_t>(history_pos_)];
        if (cur.page_id == page_id && cur.setting_id == sid) {
            return true;
        }
    }
    /* Drop any forward branch when navigating to a new target. */
    while (history_.size() > static_cast<size_t>(history_pos_ + 1)) {
        history_.pop_back();
    }
    if (history_.size() >= MAX_HISTORY) {
        history_.erase(0);
        if (history_pos_ > 0) {
            history_pos_--;
        }
    }
    NavHistoryEntry entry;
    entry.page_id = page_id;
    entry.setting_id = sid;
    history_.push_back(ui::move(entry));
    history_pos_ = static_cast<int32_t>(history_.size()) - 1;
    return true;
}

bool PageRegistry::go_back() {
    if (!can_go_back()) {
        return false;
    }
    history_pos_--;
    return true;
}

bool PageRegistry::go_forward() {
    if (!can_go_forward()) {
        return false;
    }
    history_pos_++;
    return true;
}

const char *PageRegistry::current_page_id() const {
    if (history_pos_ < 0 || static_cast<size_t>(history_pos_) >= history_.size()) {
        return "";
    }
    return history_[static_cast<size_t>(history_pos_)].page_id.c_str();
}

const char *PageRegistry::current_setting_id() const {
    if (history_pos_ < 0 || static_cast<size_t>(history_pos_) >= history_.size()) {
        return "";
    }
    return history_[static_cast<size_t>(history_pos_)].setting_id.c_str();
}

SettingsPage *PageRegistry::current_page() const {
    const char *pid = current_page_id();
    return pid[0] ? find(pid) : nullptr;
}

} // namespace settings
