#include "engine/textures.hpp"

#include "engine/etc2.hpp"
#include "engine/gl.hpp"
#include "gfx/common/texture_files.hpp"
#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>

namespace feditor {
namespace fs = std::filesystem;
namespace {
constexpr char k_mark[8] = {'F', 'E', 'D', 'T', 'E', 'X', '0', '2'};
std::uint64_t hash(const std::string& s) {
    std::uint64_t h = 1469598103934665603ull;
    for (const unsigned char c : s) h = (h ^ c) * 1099511628211ull;
    return h;
}
// half the size, the colours weighed by their alpha
void halve(const std::vector<std::uint8_t>& a, int w, int h, std::vector<std::uint8_t>& o, int nw, int nh) {
    o.resize(static_cast<std::size_t>(nw) * static_cast<std::size_t>(nh) * 4);
    for (int y = 0; y < nh; ++y)
        for (int x = 0; x < nw; ++x) {
            const int x0 = std::min(x * 2, w - 1), x1 = std::min(x0 + 1, w - 1), y0 = std::min(y * 2, h - 1), y1 = std::min(y0 + 1, h - 1);
            const auto at = [&](int xx, int yy) { return &a[(static_cast<std::size_t>(yy) * static_cast<std::size_t>(w) + static_cast<std::size_t>(xx)) * 4]; };
            const std::uint8_t* q[4] = {at(x0, y0), at(x1, y0), at(x0, y1), at(x1, y1)};
            const int s = q[0][3] + q[1][3] + q[2][3] + q[3][3];
            std::uint8_t* d = &o[(static_cast<std::size_t>(y) * static_cast<std::size_t>(nw) + static_cast<std::size_t>(x)) * 4];
            for (int c = 0; c < 3; ++c)
                d[c] = static_cast<std::uint8_t>(s ? (q[0][c] * q[0][3] + q[1][c] * q[1][3] + q[2][c] * q[2][3] + q[3][c] * q[3][3]) / s : (q[0][c] + q[1][c] + q[2][c] + q[3][c]) / 4);
            d[3] = static_cast<std::uint8_t>(s / 4);
        }
}
// an old card takes no compressed picture with transparency: four bits for each colour
std::vector<std::uint8_t> encode(const std::uint8_t* px, int w, int h, bool alpha) {
    if (!caps.es2 || (!alpha && caps.etc1)) return encode_etc2(px, w, h, alpha);
    std::vector<std::uint8_t> o(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 2);
    const auto four = [](std::uint8_t v) { return static_cast<unsigned>(v * 15 + 127) / 255u; };
    for (std::size_t i = 0; i < o.size() / 2; ++i, px += 4) {
        const unsigned v = alpha ? four(px[0]) << 12 | four(px[1]) << 8 | four(px[2]) << 4 | four(px[3]) : (px[0] >> 3u) << 11 | (px[1] >> 2u) << 5 | px[2] >> 3u;
        o[i * 2] = static_cast<std::uint8_t>(v), o[i * 2 + 1] = static_cast<std::uint8_t>(v >> 8);
    }
    return o;
}
std::size_t size_of(int w, int h, bool alpha) { return !caps.es2 || (!alpha && caps.etc1) ? etc2_size(w, h, alpha) : static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 2; }
// to sides that are powers of two
void square(std::vector<std::uint8_t>& px, int& w, int& h) {
    const auto near = [](int v) { int p = 1; while (p * 3 / 2 < v) p *= 2; return p; };
    const int nw = near(w), nh = near(h);
    if (nw == w && nh == h) return;
    std::vector<std::uint8_t> o(static_cast<std::size_t>(nw) * static_cast<std::size_t>(nh) * 4);
    for (int y = 0; y < nh; ++y)
        for (int x = 0; x < nw; ++x) std::memcpy(&o[(static_cast<std::size_t>(y) * static_cast<std::size_t>(nw) + static_cast<std::size_t>(x)) * 4], &px[(static_cast<std::size_t>(y * h / nh) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x * w / nw)) * 4], 4);
    px.swap(o), w = nw, h = nh;
}
} // namespace

Texture* Textures::get(const fs::path& file, bool alpha, const fs::path& mask) {
    std::string key = omsi::path_utf8(file) + (alpha ? "|a" : "|o");
    if (alpha && !mask.empty()) key += omsi::path_utf8(mask);
    for (char& c : key)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    std::lock_guard lk(mu_);
    auto& t = all_[key];
    if (!t) {
        t = std::make_unique<Texture>();
        t->key = key, t->file = file, t->alpha = alpha;
        if (alpha) t->mask = mask;
    }
    return t.get();
}
Texture* Textures::get_own(const std::string& key, std::shared_ptr<std::vector<std::uint8_t>> rgba, int w, int h) {
    std::lock_guard lk(mu_);
    auto& t = all_["#" + key];
    if (!t) {
        t = std::make_unique<Texture>();
        t->key = key, t->alpha = true, t->own = std::move(rgba), t->own_w = w, t->own_h = h;
    }
    return t.get();
}

Texture* Textures::slot(const std::string& key) {
    std::lock_guard lk(mu_);
    auto& t = all_["##" + key];
    if (!t) t = std::make_unique<Texture>(), t->key = key, t->alpha = true, t->state = Texture::State::failed;
    return t.get();
}
bool Textures::renew(Texture* t, std::vector<std::uint8_t> px, int w, int h) {
    if (!t || t->state == Texture::State::asked || w < 1 || h < 1 || px.size() < static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4) return false;
    if (t->gl) bytes_ -= t->bytes;
    else glGenTextures(1, &t->gl), ++live_;
    glBindTexture(GL_TEXTURE_2D, t->gl);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    if (!caps.es2) glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    else if (!caps.npot) glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE), glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    t->bytes = static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4, bytes_ += t->bytes;
    t->state = Texture::State::ready, t->used = frame_;
    t->own = std::make_shared<std::vector<std::uint8_t>>(std::move(px)), t->own_w = w, t->own_h = h;
    return true;
}

void Textures::make(Texture* t, int edge) {
    Done d{t, t->alpha, {}};
    std::error_code ec;
    fs::path kept;
    if (!t->own) {
        const auto when = fs::last_write_time(t->file, ec).time_since_epoch().count();
        const auto size = fs::file_size(t->file, ec);
        char name[40];
        std::snprintf(name, sizeof name, "%016llx.etc", static_cast<unsigned long long>(hash(t->key + "|" + std::to_string(static_cast<long long>(when)) + "|" + std::to_string(size) + "|" + std::to_string(edge) + (caps.es2 ? caps.etc1 ? "|1" : "|0" : ""))));
        kept = cache_ / name;
        if (std::ifstream f(kept, std::ios::binary); f) {
            char mark[8];
            std::int32_t head[3];
            if (f.read(mark, 8) && !std::memcmp(mark, k_mark, 8) && f.read(reinterpret_cast<char*>(head), 12) && head[2] > 0 && head[2] < 16) {
                d.alpha = head[1] != 0;
                for (int i = 0; i < head[2]; ++i) {
                    std::int32_t wh[2];
                    if (!f.read(reinterpret_cast<char*>(wh), 8) || wh[0] < 1 || wh[1] < 1 || wh[0] > 4096 || wh[1] > 4096) break;
                    Level l{wh[0], wh[1], std::vector<std::uint8_t>(size_of(wh[0], wh[1], d.alpha))};
                    if (!f.read(reinterpret_cast<char*>(l.data.data()), static_cast<std::streamsize>(l.data.size()))) break;
                    d.levels.push_back(std::move(l));
                }
                if (d.levels.size() != static_cast<std::size_t>(head[2])) d.levels.clear();
            }
        }
    }
    if (d.levels.empty()) {
        std::vector<std::uint8_t> px;
        int w = 0, h = 0;
        if (t->own) px = *t->own, w = t->own_w, h = t->own_h;
        else if (auto im = omsi::gfx::dx12::load_image_cpu_rgba_max(t->file, static_cast<std::uint32_t>(edge))) {
            px = std::move(im->rgba), w = static_cast<int>(im->width), h = static_cast<int>(im->height);
        } else omsi::log::warn("picture not readable: " + omsi::path_utf8(t->file));
        if (w > 0) {
            if (!t->mask.empty())
                if (const auto k = omsi::gfx::dx12::load_image_cpu_rgba_max(t->mask, static_cast<std::uint32_t>(edge)); k && k->width && k->height)
                    for (int y = 0; y < h; ++y)
                        for (int x = 0; x < w; ++x) {
                            const auto kx = static_cast<std::size_t>(x) * k->width / static_cast<std::size_t>(w), ky = static_cast<std::size_t>(y) * k->height / static_cast<std::size_t>(h);
                            px[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4 + 3] = k->rgba[(ky * k->width + kx) * 4 + 3];
                        }
            d.alpha = false;
            if (t->alpha)
                for (std::size_t i = 3; i < px.size() && !d.alpha; i += 4) d.alpha = px[i] < 250;
            if (!d.alpha)
                for (std::size_t i = 3; i < px.size(); i += 4) px[i] = 255;
            if (caps.es2) square(px, w, h);
            for (;;) {
                d.levels.push_back({w, h, encode(px.data(), w, h, d.alpha)});
                if (w == 1 && h == 1) break;
                const int nw = std::max(1, w / 2), nh = std::max(1, h / 2);
                std::vector<std::uint8_t> half;
                halve(px, w, h, half, nw, nh);
                px.swap(half), w = nw, h = nh;
            }
            if (!kept.empty()) { // (under another name until it is whole: the app may be closed meanwhile)
                auto part = kept;
                part += "." + std::to_string(gettid());
                std::ofstream f(part, std::ios::binary);
                const std::int32_t head[3] = {edge, d.alpha, static_cast<std::int32_t>(d.levels.size())};
                f.write(k_mark, 8).write(reinterpret_cast<const char*>(head), 12);
                for (const auto& l : d.levels) {
                    const std::int32_t wh[2] = {l.w, l.h};
                    f.write(reinterpret_cast<const char*>(wh), 8).write(reinterpret_cast<const char*>(l.data.data()), static_cast<std::streamsize>(l.data.size()));
                }
                f.close();
                if (f) fs::rename(part, kept, ec);
                else fs::remove(part, ec);
            }
        }
    }
    std::lock_guard lk(mu_);
    done_.push_back(std::move(d));
}

void Textures::ask(Texture* t, float urgency) {
    t->state = Texture::State::asked;
    {
        std::lock_guard lk(mu_);
        ++asked_;
    }
    jobs_.add(urgency, [this, t, edge = max_edge_] { make(t, edge); });
}

bool Textures::bind(Texture* t, float urgency) {
    if (!white_) {
        const std::uint8_t px[4] = {255, 255, 255, 255};
        glGenTextures(1, &white_);
        glBindTexture(GL_TEXTURE_2D, white_);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    }
    if (t) {
        t->used = frame_;
        if (t->state == Texture::State::ready) return glBindTexture(GL_TEXTURE_2D, t->gl), true;
        if (t->state == Texture::State::none) ask(t, urgency);
    }
    glBindTexture(GL_TEXTURE_2D, white_);
    return !t || t->state == Texture::State::failed;
}

void Textures::upload(std::size_t budget) {
    for (std::size_t sent = 0; sent < budget;) {
        Done d;
        {
            std::lock_guard lk(mu_);
            if (done_.empty()) break;
            d = std::move(done_.front());
            done_.pop_front();
            --asked_;
        }
        if (d.levels.empty()) {
            d.t->state = Texture::State::failed;
            continue;
        }
        glGenTextures(1, &d.t->gl);
        glBindTexture(GL_TEXTURE_2D, d.t->gl);
        std::size_t n = 0;
        for (std::size_t i = 0; i < d.levels.size(); ++i) {
            const auto& l = d.levels[i];
            const auto level = static_cast<GLint>(i);
            if (!caps.es2 || (!d.alpha && caps.etc1)) { // (what encode_etc2 writes without transparency is ETC1 too)
                const GLenum kind = caps.es2 ? 0x8D64 /* GL_ETC1_RGB8_OES */ : d.alpha ? GL_COMPRESSED_RGBA8_ETC2_EAC : GL_COMPRESSED_RGB8_ETC2;
                glCompressedTexImage2D(GL_TEXTURE_2D, level, kind, l.w, l.h, 0, static_cast<GLsizei>(l.data.size()), l.data.data());
            } else {
                const GLenum kind = d.alpha ? GL_RGBA : GL_RGB;
                glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
                glTexImage2D(GL_TEXTURE_2D, level, static_cast<GLint>(kind), l.w, l.h, 0, kind, d.alpha ? GL_UNSIGNED_SHORT_4_4_4_4 : GL_UNSIGNED_SHORT_5_6_5, l.data.data());
            }
            n += l.data.size();
        }
        if (!caps.es2) glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, static_cast<GLint>(d.levels.size()) - 1);
        if (aniso_ > 1 && caps.aniso > 1) glTexParameterf(GL_TEXTURE_2D, 0x84FE /* ...MAX_ANISOTROPY_EXT */, std::min(aniso_, caps.aniso));
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, caps.es2 ? GL_LINEAR_MIPMAP_NEAREST : GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        d.t->bytes = n, d.t->state = Texture::State::ready, d.t->used = frame_;
        bytes_ += n, ++live_, sent += n;
    }
    if (bytes_ > max_bytes_) trim(max_bytes_ - max_bytes_ / 8);
}

void Textures::trim(std::size_t to) {
    std::vector<Texture*> v;
    {
        std::lock_guard lk(mu_);
        for (auto& [k, t] : all_)
            if (t->state == Texture::State::ready && t->used + 2 < frame_) v.push_back(t.get());
    }
    std::sort(v.begin(), v.end(), [](const Texture* a, const Texture* b) { return a->used < b->used; });
    for (Texture* t : v) {
        if (bytes_ <= to) break;
        glDeleteTextures(1, &t->gl);
        bytes_ -= t->bytes, --live_;
        t->gl = 0, t->bytes = 0, t->state = Texture::State::none;
    }
}
void Textures::forget_gl() {
    std::lock_guard lk(mu_);
    for (auto& [k, t] : all_)
        if (t->state == Texture::State::ready) t->gl = 0, t->bytes = 0, t->state = Texture::State::none;
    white_ = 0, bytes_ = 0, live_ = 0;
}
void Textures::release_all() {
    frame_ += 4;
    trim(0);
    if (white_) glDeleteTextures(1, &white_);
    white_ = 0;
}
std::size_t Textures::waiting() {
    std::lock_guard lk(mu_);
    return asked_;
}
} // namespace feditor
