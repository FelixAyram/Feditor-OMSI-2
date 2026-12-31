// Part of footprints.cpp: the GlobalBuildingAtlas of the Technical University of Munich (Zhu et al.,
// https://doi.org/10.14459/2025mp1782307, CC BY-NC 4.0): 2.75 billion buildings of the whole world, each with a height
// guessed from satellite pictures. Read from the copy on Source Cooperative, GeoParquet files of 5 x 5 degrees: of them only
// the list of their pieces and the few pieces that lie at the place are asked for.

namespace omsi::routegen {

extern "C" {
std::size_t ZSTD_decompress(void* dst, std::size_t room, const void* src, std::size_t size);
unsigned ZSTD_isError(std::size_t code);
}

namespace {

const char* const kAtlas = "https://data.source.coop/tge-labs/globalbuildingatlas-lod1/";

// ---- Thrift's compact protocol, as a parquet file describes itself in ----
struct Thrift {
    const std::uint8_t *p, *end;
    bool ok = true;
    std::uint64_t num() {
        std::uint64_t v = 0;
        ok = varint(p, end, v) && ok;
        return v;
    }
    std::int64_t whole() { return zigzag(num()); }
    std::string_view text() {
        const auto n = num();
        if (!ok || n > static_cast<std::uint64_t>(end - p)) return ok = false, std::string_view();
        const std::string_view s(reinterpret_cast<const char*>(p), static_cast<std::size_t>(n));
        p += n;
        return s;
    }
    int byte() { return p < end ? *p++ : (ok = false, 0); }
    // each field of a struct: f(its number, its type) reads it and says so, or it is passed over
    template <class F> void fields(F&& f) {
        for (int id = 0; ok;) {
            const int h = byte();
            if (!ok || h == 0) return;
            id = (h >> 4) ? id + (h >> 4) : static_cast<int>(whole());
            if (!f(id, h & 15)) skip(h & 15);
        }
    }
    template <class F> void list(F&& f) { // f(the type) reads one
        const int h = byte();
        std::uint64_t n = static_cast<std::uint64_t>(h >> 4);
        if (n == 15) n = num();
        for (std::uint64_t i = 0; ok && i < n && p < end; ++i) f(h & 15);
    }
    void skip(int type, int deep = 0) {
        if (deep > 16) ok = false;
        if (!ok || type == 1 || type == 2) return;
        if (type == 3) byte();
        else if (type >= 4 && type <= 6) (void)num();
        else if (type == 7) end - p >= 8 ? void(p += 8) : void(ok = false);
        else if (type == 8) (void)text();
        else if (type == 9 || type == 10) list([&](int t) { t <= 2 ? void(byte()) : skip(t, deep + 1); });
        else if (type == 12) fields([&](int, int t) { return skip(t, deep + 1), true; });
        else ok = false;
    }
};

struct Chunk { // a column of a piece, in the file
    std::uint64_t at = 0, size = 0;
};
struct Piece { // some 16 000 buildings that lie together
    Chunk height, shape;
    double w = 0, s = 0, e = 0, n = 0;
};

std::vector<Piece> pieces_of(const std::uint8_t* p, std::size_t size) {
    std::vector<Piece> out;
    Thrift t{p, p + size};
    const auto real = [](std::string_view s) {
        double v = std::nan("");
        if (s.size() == 8) std::memcpy(&v, s.data(), 8);
        return v;
    };
    t.fields([&](int id, int type) {
        if (id != 4 || type != 9) return false;
        t.list([&](int) { // a row group
            Piece q;
            int known = 0;
            t.fields([&](int g, int gt) {
                if (g != 1 || gt != 9) return false;
                t.list([&](int) { // a column
                    t.fields([&](int c, int ct) {
                        if (c != 3 || ct != 12) return false;
                        std::string path;
                        std::uint64_t data = 0, words = 0, packed = 0;
                        std::string_view lo, hi;
                        t.fields([&](int m, int mt) {
                            if (m == 3 && mt == 9) t.list([&](int) { path += (path.empty() ? "" : ".") + std::string(t.text()); });
                            else if (m == 7 && mt == 6) packed = static_cast<std::uint64_t>(t.whole());
                            else if (m == 9 && mt == 6) data = static_cast<std::uint64_t>(t.whole());
                            else if (m == 11 && mt == 6) words = static_cast<std::uint64_t>(t.whole());
                            else if (m == 12 && mt == 12)
                                t.fields([&](int s, int st) {
                                    if (st != 8 || (s != 1 && s != 2 && s != 5 && s != 6)) return false;
                                    ((s == 1 || s == 5) ? hi : lo) = t.text();
                                    return true;
                                });
                            else return false;
                            return true;
                        });
                        const Chunk k{words && words < data ? words : data, packed};
                        if (path == "height") q.height = k, known |= 1;
                        else if (path == "geometry") q.shape = k, known |= 2;
                        else if (path == "bbox.xmin") q.w = real(lo), known |= 4;
                        else if (path == "bbox.ymin") q.s = real(lo), known |= 8;
                        else if (path == "bbox.xmax") q.e = real(hi), known |= 16;
                        else if (path == "bbox.ymax") q.n = real(hi), known |= 32;
                        return true;
                    });
                });
                return true;
            });
            if (known == 63 && q.w <= q.e && q.s <= q.n && q.shape.size < (1u << 28) && q.height.size < (1u << 26)) out.push_back(q);
        });
        return true;
    });
    if (!t.ok) out.clear();
    return out;
}

// ---- a column's values ----

bool unzstd(const std::uint8_t* p, std::size_t n, std::size_t whole, Bytes& out) {
    if (whole > (1u << 29)) return false;
    out.resize(whole);
    const std::size_t got = ZSTD_decompress(out.data(), out.size(), p, n);
    return !ZSTD_isError(got) && got == whole;
}
// Numbers of some bits each: runs of one, and packed eight at a time.
bool hybrid(const std::uint8_t* p, const std::uint8_t* end, int bits, std::size_t n, std::vector<std::uint32_t>& out) {
    out.clear();
    if (bits > 32) return false;
    while (out.size() < n) {
        std::uint64_t h = 0;
        if (!varint(p, end, h)) return false;
        if (h & 1) {
            const std::uint64_t many = (h >> 1) * 8;
            if ((h >> 1) > static_cast<std::uint64_t>(end - p) + 1) return false;
            std::uint64_t acc = 0;
            int have = 0;
            for (std::uint64_t i = 0; i < many; ++i) {
                while (have < bits) acc |= static_cast<std::uint64_t>(p < end ? *p++ : 0) << have, have += 8; // (the last ones may be cut short)
                if (out.size() < n) out.push_back(static_cast<std::uint32_t>(acc & ((std::uint64_t{1} << bits) - 1)));
                acc >>= bits, have -= bits;
            }
        } else {
            std::uint32_t v = 0;
            for (int i = 0; i < (bits + 7) / 8; ++i) v |= static_cast<std::uint32_t>(p < end ? *p++ : 0) << (8 * i);
            const std::uint64_t many = h >> 1;
            if (many == 0) return false;
            out.insert(out.end(), static_cast<std::size_t>((std::min)(many, static_cast<std::uint64_t>(n - out.size()))), v);
        }
    }
    return true;
}
// f(row, its bytes): every value that is there, doubles (wide 8) or byte strings (wide 0).
template <class F> bool column(const Bytes& b, int wide, F&& f) {
    const std::uint8_t *p = b.data(), *end = p + b.size();
    Bytes words;                       // the dictionary, unpacked,
    std::vector<std::string_view> word; // and its words
    const auto take = [&](const std::uint8_t*& q, const std::uint8_t* to, std::string_view& v) {
        std::uint32_t n = static_cast<std::uint32_t>(wide);
        if (!wide) {
            if (to - q < 4) return false;
            std::memcpy(&n, q, 4), q += 4;
        }
        if (n > static_cast<std::uint64_t>(to - q)) return false;
        v = {reinterpret_cast<const char*>(q), n}, q += n;
        return true;
    };
    std::size_t row = 0;
    while (p < end) {
        int type = -1, how = 0;
        std::uint64_t whole = 0, packed = 0, n = 0, defs = 0, reps = 0;
        bool zipped = true;
        Thrift t{p, end};
        t.fields([&](int id, int ty) {
            if (id == 1) type = static_cast<int>(t.whole());
            else if (id == 2) whole = static_cast<std::uint64_t>(t.whole());
            else if (id == 3) packed = static_cast<std::uint64_t>(t.whole());
            else if ((id == 5 || id == 7 || id == 8) && ty == 12)
                t.fields([&](int k, int kt) {
                    if (k == 1) n = static_cast<std::uint64_t>(t.whole());
                    else if (k == (id == 8 ? 4 : 2)) how = static_cast<int>(t.whole());
                    else if (id == 8 && k == 5) defs = static_cast<std::uint64_t>(t.whole());
                    else if (id == 8 && k == 6) reps = static_cast<std::uint64_t>(t.whole());
                    else if (id == 8 && k == 7) zipped = kt == 1;
                    else return false;
                    return true;
                });
            else return false;
            return true;
        });
        if (!t.ok || packed > static_cast<std::uint64_t>(end - t.p) || n > (1u << 24)) return false;
        const std::uint8_t* at = t.p;
        p = at + packed;
        if (type == 2) {
            if (!unzstd(at, static_cast<std::size_t>(packed), static_cast<std::size_t>(whole), words)) return false;
            const std::uint8_t *q = words.data(), *to = q + words.size();
            word.resize(static_cast<std::size_t>(n));
            for (auto& w : word)
                if (!take(q, to, w)) return false;
            continue;
        }
        if (type != 0 && type != 3) continue;
        Bytes page;
        std::vector<std::uint32_t> there, which;
        const std::uint8_t *q = nullptr, *to = nullptr;
        if (type == 0) { // (the levels are packed with the values)
            if (!unzstd(at, static_cast<std::size_t>(packed), static_cast<std::size_t>(whole), page) || page.size() < 4) return false;
            std::uint32_t len = 0;
            std::memcpy(&len, page.data(), 4);
            if (len > page.size() - 4 || !hybrid(page.data() + 4, page.data() + 4 + len, 1, static_cast<std::size_t>(n), there)) return false;
            q = page.data() + 4 + len, to = page.data() + page.size();
        } else {
            if (defs + reps > packed || defs + reps > whole || !hybrid(at + reps, at + reps + defs, 1, static_cast<std::size_t>(n), there)) return false;
            at += defs + reps, packed -= defs + reps, whole -= defs + reps;
            if (!zipped) q = at, to = at + packed;
            else if (unzstd(at, static_cast<std::size_t>(packed), static_cast<std::size_t>(whole), page)) q = page.data(), to = q + page.size();
            else return false;
        }
        const bool by_word = how == 2 || how == 8;
        if (!by_word && how != 0) return false;
        if (by_word) {
            const auto some = static_cast<std::size_t>(std::count(there.begin(), there.end(), 1u));
            if (some && (q >= to || !hybrid(q + 1, to, *q, some, which))) return false;
        }
        std::size_t k = 0;
        for (const auto d : there) {
            std::string_view v;
            if (d) {
                if (by_word) {
                    if (which[k] >= word.size()) return false;
                    v = word[which[k++]];
                } else if (!take(q, to, v)) return false;
                f(row, v);
            }
            ++row;
        }
    }
    return true;
}

// The outer rings of a WKB (multi)polygon, lon lat.
void shapes(std::string_view b, std::vector<std::vector<LatLon>>& out) {
    std::size_t p = 0;
    const auto u32 = [&](std::uint32_t& v) {
        if (b.size() - p < 4) return false;
        std::memcpy(&v, b.data() + p, 4);
        return p += 4, true;
    };
    std::uint32_t left = 1;
    for (bool top = true; left > 0; --left) {
        std::uint32_t type = 0, rings = 0, n = 0;
        if (p >= b.size() || b[p++] != 1 || !u32(type) || !u32(rings)) return; // (little endian, as everybody writes it)
        if (top && type == 6) {
            left = rings + 1, top = false;
            continue;
        }
        top = false;
        if (type != 3) return;
        for (std::uint32_t r = 0; r < rings; ++r) {
            if (!u32(n) || n > (b.size() - p) / 16) return;
            std::vector<LatLon> o;
            for (std::uint32_t i = 0; i < n; ++i, p += 16) {
                double x = 0, y = 0;
                std::memcpy(&x, b.data() + p, 8), std::memcpy(&y, b.data() + p + 8, 8);
                o.push_back({y, x});
            }
            if (r > 0) continue; // (a courtyard)
            if (o.size() > 1 && o.front() == o.back()) o.pop_back();
            if (o.size() >= 3) out.push_back(std::move(o));
        }
    }
}

std::string atlas_name(int w, int s) { // of the 5 x 5 degrees from there
    char b[40];
    std::snprintf(b, sizeof(b), "%c%03d_%c%02d_%c%03d_%c%02d", w < 0 ? 'w' : 'e', std::abs(w), s + 5 < 0 ? 's' : 'n', std::abs(s + 5), w + 5 < 0 ? 'w' : 'e', std::abs(w + 5), s < 0 ? 's' : 'n', std::abs(s));
    return b;
}
} // namespace

bool load_atlas(const std::vector<Box>& boxes, const fs::path& cache, const std::function<bool()>& stop, std::vector<Footprint>& out, std::string& err) {
    if (boxes.empty()) return err = "no place", false;
    const fs::path dir = cache / "atlas";
    std::set<std::pair<int, int>> files;
    for (const auto& b : boxes)
        for (int x = static_cast<int>(std::floor(b.w / 5)); x <= static_cast<int>(std::floor(b.e / 5)); ++x)
            for (int y = static_cast<int>(std::floor(b.s / 5)); y <= static_cast<int>(std::floor(b.n / 5)); ++y) files.insert({x * 5, y * 5});
    const auto meets = [&](double w, double s, double e, double n) {
        return std::any_of(boxes.begin(), boxes.end(), [&](const Box& b) { return w <= b.e && e >= b.w && s <= b.n && n >= b.s; });
    };
    struct Need {
        std::string file;
        Piece p;
    };
    std::vector<Need> need;
    for (const auto& [w, s] : files) {
        const std::string name = atlas_name(w, s);
        const fs::path kept = dir / (name + ".lista");
        const std::string url = kAtlas + name + ".parquet";
        Bytes list = read_file(kept);
        if (list.empty() && !stop()) {
            // (its end: how long the description is, then the mark; most of them fit in the first try)
            const std::wstring u(url.begin(), url.end());
            const auto tail = [&](std::size_t n) -> Bytes {
                for (int k = 0; k < 3 && !stop(); ++k) {
                    if (k) Sleep(500 * k);
                    auto r = http::http_get(u, L"Range: bytes=-" + std::to_wstring(n) + L"\r\n");
                    if (r.status == 206 && !r.body.empty() && r.body.size() <= n) return std::move(r.body);
                    if (r.status >= 400 && r.status < 500 && r.status != 408 && r.status != 429) break; // (open sea: no such file)
                }
                return {};
            };
            Bytes b = tail(700000);
            std::uint32_t n = 0;
            const auto closed = [&] { return b.size() > 8 && std::memcmp(b.data() + b.size() - 4, "PAR1", 4) == 0; };
            if (closed()) std::memcpy(&n, b.data() + b.size() - 8, 4);
            if (n + 8 > b.size() && n < (1u << 26)) b = tail(n + 8);
            if (!closed() || n == 0 || n + 8 > b.size()) {
                if (err.empty()) err = "no answer for " + name;
                continue;
            }
            const auto v = pieces_of(b.data() + b.size() - 8 - n, n);
            if (v.empty()) {
                err = "not understood: " + name;
                continue;
            }
            const auto* q = reinterpret_cast<const std::uint8_t*>(v.data());
            list.assign(q, q + v.size() * sizeof(Piece));
            write_file(kept, list.data(), list.size());
        }
        std::vector<Piece> v(list.size() / sizeof(Piece));
        if (!v.empty()) std::memcpy(v.data(), list.data(), v.size() * sizeof(Piece));
        for (const auto& q : v)
            if (meets(q.w, q.s, q.e, q.n)) need.push_back({name, q});
    }
    if (need.empty()) return err.empty();
    std::vector<std::vector<Footprint>> got(need.size());
    std::atomic<int> lost{0};
    several(static_cast<int>(need.size()), 6, stop, [&](int i) {
        const auto& [name, q] = need[static_cast<std::size_t>(i)];
        const auto part = [&](const Chunk& c, const char* what) {
            const fs::path f = dir / name / (std::to_string(q.shape.at) + what);
            Bytes b = read_file(f);
            if (b.size() == c.size) return b;
            b = fetch(kAtlas + name + ".parquet", stop, c.at, c.size);
            if (!b.empty()) write_file(f, b.data(), b.size());
            return b;
        };
        const Bytes high = part(q.height, ".alto"), shape = part(q.shape, ".forma");
        std::vector<float> h;
        const auto fill = [&](std::size_t row, std::string_view v) {
            double x = 0;
            std::memcpy(&x, v.data(), 8);
            if (h.size() <= row) h.resize(row + 1, 0.f);
            h[row] = std::isfinite(x) && x > 0 && x < 900 ? static_cast<float>(x) : 0.f;
        };
        if (high.empty() || shape.empty() || !column(high, 8, fill)) {
            ++lost;
            return;
        }
        std::vector<std::vector<LatLon>> r;
        const bool ok = column(shape, 0, [&](std::size_t row, std::string_view v) {
            r.clear();
            shapes(v, r);
            for (std::size_t k = 0; k < r.size(); ++k) {
                double s = 90, w = 180, n = -90, e = -180;
                for (const auto& [la, lo] : r[k]) s = (std::min)(s, la), n = (std::max)(n, la), w = (std::min)(w, lo), e = (std::max)(e, lo);
                if (!meets(w, s, e, n)) continue;
                Footprint f;
                f.key = fnv(std::string(v)) + k * 16;
                f.guess = row < h.size() ? h[row] : 0;
                f.outer = std::move(r[k]);
                got[static_cast<std::size_t>(i)].push_back(std::move(f));
            }
        });
        lost += !ok;
    });
    if (stop()) return err = "stopped", false;
    for (auto& g : got) out.insert(out.end(), std::make_move_iterator(g.begin()), std::make_move_iterator(g.end()));
    if (lost) err = std::to_string(lost) + " of " + std::to_string(need.size()) + " pieces missing";
    return lost < static_cast<int>(need.size());
}

std::pair<int, int> add_atlas(std::vector<Footprint>& prints, std::vector<Footprint>&& atlas) {
    const auto square = [](double la, double lo) { return std::pair{static_cast<int>(std::floor(la * 2000)), static_cast<int>(std::floor(lo * 2000))}; };
    std::map<std::pair<int, int>, std::vector<int>> by;
    const auto put = [&](std::size_t i) {
        double s = 90, w = 180, n = -90, e = -180;
        for (const auto& [la, lo] : prints[i].outer) s = (std::min)(s, la), n = (std::max)(n, la), w = (std::min)(w, lo), e = (std::max)(e, lo);
        const auto p = square(s, w), q = square(n, e);
        if (q.first - p.first > 60 || q.second - p.second > 60) return; // (no building is that large)
        for (int y = p.first; y <= q.first; ++y)
            for (int x = p.second; x <= q.second; ++x) by[{y, x}].push_back(static_cast<int>(i));
    };
    for (std::size_t i = 0; i < prints.size(); ++i) put(i);
    const auto within = [](const std::vector<LatLon>& r, const LatLon& c) {
        bool in = false;
        for (std::size_t i = 0, j = r.size() - 1; i < r.size(); j = i++)
            if ((r[i].first > c.first) != (r[j].first > c.first) && c.second < (r[j].second - r[i].second) * (c.first - r[i].first) / (r[j].first - r[i].first) + r[i].second) in = !in;
        return in;
    };
    const auto middle = [](const std::vector<LatLon>& r) {
        LatLon c{};
        for (const auto& p : r) c.first += p.first / static_cast<double>(r.size()), c.second += p.second / static_cast<double>(r.size());
        return c;
    };
    const auto over = [&](const LatLon& p) {
        const auto it = by.find(square(p.first, p.second));
        if (it != by.end())
            for (const int i : it->second)
                if (within(prints[static_cast<std::size_t>(i)].outer, p)) return i;
        return -1;
    };
    int high = 0, more = 0;
    std::vector<Footprint> fresh;
    for (auto& f : atlas) {
        if (f.outer.size() < 3) continue;
        const LatLon c = middle(f.outer);
        std::set<int> on; // (its middle and most of the way to its corners: a wall it shares is no meeting)
        if (const int i = over(c); i >= 0) on.insert(i);
        for (const auto& p : f.outer)
            if (const int i = over({c.first + (p.first - c.first) * 0.75, c.second + (p.second - c.second) * 0.75}); i >= 0) on.insert(i);
        if (on.empty()) // (a smaller one inside it)
            if (const auto it = by.find(square(c.first, c.second)); it != by.end())
                for (const int i : it->second)
                    if (within(f.outer, middle(prints[static_cast<std::size_t>(i)].outer))) on.insert(i);
        if (on.empty()) {
            fresh.push_back(std::move(f));
            continue;
        }
        for (const int i : on) {
            auto& q = prints[static_cast<std::size_t>(i)];
            if (f.guess > 0 && q.guess <= 0 && (within(q.outer, c) || within(f.outer, middle(q.outer)))) q.guess = f.guess, high += q.height <= 0 && q.floors <= 0;
        }
    }
    more = static_cast<int>(fresh.size());
    prints.insert(prints.end(), std::make_move_iterator(fresh.begin()), std::make_move_iterator(fresh.end()));
    return {high, more};
}

} // namespace omsi::routegen
