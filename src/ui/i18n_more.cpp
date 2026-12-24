#include "ui/i18n.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

// Every language after English, looked up by the English text.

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
const Pair kIt[] = {
#include "ui/detail/i18n_it.inc"
};
const Pair kPl[] = {
#include "ui/detail/i18n_pl.inc"
};
const Pair kUk[] = {
#include "ui/detail/i18n_uk.inc"
};
const Pair kCs[] = {
#include "ui/detail/i18n_cs.inc"
};
const Pair kTr[] = {
#include "ui/detail/i18n_tr.inc"
};
const Pair kHu[] = {
#include "ui/detail/i18n_hu.inc"
};
const Pair kKo[] = {
#include "ui/detail/i18n_ko.inc"
};
const Pair kJa[] = {
#include "ui/detail/i18n_ja.inc"
};
const Pair kNl[] = {
#include "ui/detail/i18n_nl.inc"
};
const Pair kRo[] = {
#include "ui/detail/i18n_ro.inc"
};
const Pair kLb[] = {
#include "ui/detail/i18n_lb.inc"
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
    case Lang::It: {
        static const Map m = make_map(kIt);
        return &m;
    }
    case Lang::Pl: {
        static const Map m = make_map(kPl);
        return &m;
    }
    case Lang::Uk: {
        static const Map m = make_map(kUk);
        return &m;
    }
    case Lang::Cs: {
        static const Map m = make_map(kCs);
        return &m;
    }
    case Lang::Tr: {
        static const Map m = make_map(kTr);
        return &m;
    }
    case Lang::Hu: {
        static const Map m = make_map(kHu);
        return &m;
    }
    case Lang::Ko: {
        static const Map m = make_map(kKo);
        return &m;
    }
    case Lang::Ja: {
        static const Map m = make_map(kJa);
        return &m;
    }
    case Lang::Nl: {
        static const Map m = make_map(kNl);
        return &m;
    }
    case Lang::Ro: {
        static const Map m = make_map(kRo);
        return &m;
    }
    case Lang::Lb: {
        static const Map m = make_map(kLb);
        return &m;
    }
    default: return nullptr;
    }
}

} // namespace

int lang_from_windows() {
    switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
    case LANG_SPANISH: return static_cast<int>(Lang::Es);
    case LANG_ENGLISH: return static_cast<int>(Lang::En);
    case LANG_GERMAN: return static_cast<int>(Lang::De);
    case LANG_FRENCH: return static_cast<int>(Lang::Fr);
    case LANG_PORTUGUESE: return static_cast<int>(Lang::Pt);
    case LANG_RUSSIAN: return static_cast<int>(Lang::Ru);
    case LANG_CHINESE: return static_cast<int>(Lang::Zh);
    case LANG_ITALIAN: return static_cast<int>(Lang::It);
    case LANG_POLISH: return static_cast<int>(Lang::Pl);
    case LANG_UKRAINIAN: return static_cast<int>(Lang::Uk);
    case LANG_CZECH: return static_cast<int>(Lang::Cs);
    case LANG_TURKISH: return static_cast<int>(Lang::Tr);
    case LANG_HUNGARIAN: return static_cast<int>(Lang::Hu);
    case LANG_KOREAN: return static_cast<int>(Lang::Ko);
    case LANG_JAPANESE: return static_cast<int>(Lang::Ja);
    case LANG_DUTCH: return static_cast<int>(Lang::Nl);
    case LANG_ROMANIAN: return static_cast<int>(Lang::Ro);
    case LANG_LUXEMBOURGISH: return static_cast<int>(Lang::Lb);
    default: return -1;
    }
}

const char* from_english(Lang l, const char* en) {
    const Map* m = en ? map_of(l) : nullptr;
    if (!m) return en;
    const auto it = m->find(std::string_view(en));
    return it == m->end() ? en : it->second;
}

} // namespace omsi::ui::i18n
