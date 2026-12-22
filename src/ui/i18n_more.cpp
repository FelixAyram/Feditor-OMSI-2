#include "ui/i18n.hpp"

// German, French, Portuguese, Russian and Chinese, looked up by the English text.

namespace omsi::ui::i18n {
namespace {

struct Pair {
    const char* en;
    const char* t;
};

const Pair kDe[] = {
#include "ui/detail/i18n_de.inc"
};
const Pair kFr[] = {
#include "ui/detail/i18n_fr.inc"
};
const Pair kPt[] = {
#include "ui/detail/i18n_pt.inc"
};
const Pair kRu[] = {
#include "ui/detail/i18n_ru.inc"
};
const Pair kZh[] = {
#include "ui/detail/i18n_zh.inc"
};

using Map = std::unordered_map<std::string_view, const char*>;

template <std::size_t N>
Map make_map(const Pair (&a)[N]) {
    Map m;
    m.reserve(N);
    for (const Pair& p : a) m.emplace(p.en, p.t);
    return m;
}

const Map* map_of(Lang l) { // each one is built the first time it is used
    switch (l) {
    case Lang::De: {
        static const Map m = make_map(kDe);
        return &m;
    }
    case Lang::Fr: {
        static const Map m = make_map(kFr);
        return &m;
    }
    case Lang::Pt: {
        static const Map m = make_map(kPt);
        return &m;
    }
    case Lang::Ru: {
        static const Map m = make_map(kRu);
        return &m;
    }
    case Lang::Zh: {
        static const Map m = make_map(kZh);
        return &m;
    }
    default: return nullptr;
    }
}

} // namespace

const char* from_english(Lang l, const char* en) {
    const Map* m = en ? map_of(l) : nullptr;
    if (!m) return en;
    const auto it = m->find(std::string_view(en));
    return it == m->end() ? en : it->second;
}

} // namespace omsi::ui::i18n
