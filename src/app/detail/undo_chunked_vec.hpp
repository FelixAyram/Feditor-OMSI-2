#pragma once
// Undo steps share what did not change (map editor, EditorSnapshot::objects / splines).
//
// Each step used to copy every object and street of the loaded map: 32 steps of a big map were hundreds of MB, so the
// stack was capped at 32. ChunkedVec keeps the list in fixed chunks of immutable items; a new capture compares each
// chunk with the same chunk of the previous capture and, when every item in it is equal, points at it instead of
// copying. Moving 10 objects copies the few chunks they are in. Reading looks like a const std::vector (size,
// operator[], range-for); a step goes back into the editor by converting to std::vector. Editing the items in place
// goes through mutate() (it unshares).
#include "omsi/map_types.hpp"

#include <algorithm>
#include <cstring>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

namespace omsi::app::undo_detail {

// Every field (a missed field would let a changed item share the old chunk: the undo would bring back the wrong value).
inline bool rules_equal(const std::vector<map::PathRuleEntry>& a, const std::vector<map::PathRuleEntry>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i].path_index != b[i].path_index || a[i].kill != b[i].kill || a[i].keyword != b[i].keyword ||
            a[i].value != b[i].value || a[i].extra != b[i].extra)
            return false;
    return true;
}
template <class V>
inline bool raw_equal(const V& a, const V& b) { return std::memcmp(&a, &b, sizeof(V)) == 0; } // (plain float vectors)

struct ObjEq {
    bool operator()(const map::MapObjectInst& a, const map::MapObjectInst& b) const {
        return a.id == b.id && a.flags == b.flags && a.obj_type == b.obj_type && a.varparent_id == b.varparent_id &&
               a.align_terrain == b.align_terrain && a.string_line_count == b.string_line_count &&
               raw_equal(a.position, b.position) && raw_equal(a.rotation_deg, b.rotation_deg) &&
               a.tree_height == b.tree_height && a.tree_aspect == b.tree_aspect && a.sco_path == b.sco_path &&
               a.tree_texture == b.tree_texture && a.strings == b.strings && rules_equal(a.path_rules, b.path_rules);
    }
};
struct SplEq {
    bool operator()(const map::SplineInst& a, const map::SplineInst& b) const {
        return a.id == b.id && a.flags == b.flags && a.next_id == b.next_id && a.prev_id == b.prev_id &&
               raw_equal(a.position, b.position) && a.heading_deg == b.heading_deg && a.length == b.length &&
               a.radius == b.radius && a.start_grad == b.start_grad && a.end_grad == b.end_grad &&
               a.is_spline_h == b.is_spline_h && a.use_delta_height == b.use_delta_height &&
               a.delta_height == b.delta_height && a.cant_start == b.cant_start && a.cant_end == b.cant_end &&
               a.skew_start == b.skew_start && a.skew_end == b.skew_end && a.local_length == b.local_length &&
               a.length_accum == b.length_accum && a.mirror == b.mirror && a.terrain_align == b.terrain_align &&
               a.set_id == b.set_id && a.set_index == b.set_index && a.set_count == b.set_count && a.set_dx == b.set_dx &&
               a.set_dy == b.set_dy && a.set_dz == b.set_dz && a.set_heading == b.set_heading &&
               a.set_length == b.set_length && a.set_radius == b.set_radius && a.set_clearance == b.set_clearance &&
               a.set_flags == b.set_flags && a.set_sig == b.set_sig && a.set_collapsed == b.set_collapsed &&
               a.sli_path == b.sli_path && rules_equal(a.path_rules, b.path_rules);
    }
};

// Slot: which list of the step it is (objects, streets, the edited copies...): each has its own previous capture.
template <class T, class Eq, int Slot = 0>
class ChunkedVec {
  public:
    // Chunks end where the item's id says so (content-defined, about 128 items): deleting or inserting one item
    // changes only its chunk - the boundaries after it stay where they were and those chunks are still shared.
    // (Fixed 256-item chunks shifted with every delete in the middle: every chunk after it was a new copy.)
    static constexpr std::size_t kMinChunk = 32, kMaxChunk = 512;
    using Chunk = std::vector<T>;
    using ChunkPtr = std::shared_ptr<const Chunk>;

    class const_iterator {
      public:
        const_iterator(const ChunkedVec* v, std::size_t ci, std::size_t off) : v_(v), ci_(ci), off_(off) {}
        const T& operator*() const { return (*v_->chunks_[ci_])[off_]; }
        const T* operator->() const { return &(*v_->chunks_[ci_])[off_]; }
        const_iterator& operator++() {
            if (++off_ >= v_->chunks_[ci_]->size()) {
                ++ci_;
                off_ = 0;
            }
            return *this;
        }
        bool operator!=(const const_iterator& o) const { return ci_ != o.ci_ || off_ != o.off_; }
        bool operator==(const const_iterator& o) const { return !(*this != o); }

      private:
        const ChunkedVec* v_;
        std::size_t ci_, off_;
    };

    ChunkedVec() = default;
    ChunkedVec(const std::vector<T>& v) { pack(v); } // NOLINT (as a vector would)
    ChunkedVec& operator=(const std::vector<T>& v) {
        pack(v);
        return *this;
    }
    // back into the editor: edit_objects = std::move(snap.objects)
    operator std::vector<T>() const { // NOLINT
        std::vector<T> out;
        out.reserve(n_);
        for (const auto& c : chunks_) out.insert(out.end(), c->begin(), c->end());
        return out;
    }

    std::size_t size() const { return n_; }
    bool empty() const { return n_ == 0; }
    const T& operator[](std::size_t i) const {
        // starts_[k] = index of the first item of chunk k
        const auto it = std::upper_bound(starts_.begin(), starts_.end(), i);
        const std::size_t k = static_cast<std::size_t>(it - starts_.begin()) - 1;
        return (*chunks_[k])[i - starts_[k]];
    }
    const_iterator begin() const { return {this, 0, 0}; }
    const_iterator end() const { return {this, chunks_.size(), 0}; }
    void clear() {
        chunks_.clear();
        starts_.clear();
        n_ = 0;
    }
    void push_back(const T& x) {
        if (chunks_.empty() || chunks_.back()->size() >= kMaxChunk) {
            auto c = std::make_shared<Chunk>();
            c->push_back(x);
            starts_.push_back(n_);
            chunks_.push_back(std::move(c));
        } else if (chunks_.back().use_count() == 1) {
            // only this list holds it (it was made as a non-const vector): appended in place
            const_cast<Chunk&>(*chunks_.back()).push_back(x);
        } else {
            auto c = std::make_shared<Chunk>(*chunks_.back()); // (shared with another step: a copy of it)
            c->push_back(x);
            chunks_.back() = std::move(c);
        }
        ++n_;
    }
    // Edit every item in place (unshares all the chunks).
    template <class F>
    void mutate(F&& f) {
        for (auto& cp : chunks_) {
            auto c = std::make_shared<Chunk>(*cp);
            for (auto& x : *c) f(x);
            cp = std::move(c);
        }
    }
    // What this list costs: each chunk divided among everything that holds it (steps and the sharing cache), so the
    // sum over the whole stack is about the real memory.
    std::size_t bytes() const {
        std::size_t b = 0;
        for (const auto& c : chunks_) {
            const long n = c.use_count();
            b += c->size() * (sizeof(T) + 64) / static_cast<std::size_t>(n > 0 ? n : 1);
        }
        return b;
    }

  private:
    static bool cut_after(const T& x, std::size_t n) {
        if (n >= kMaxChunk) return true;
        if (n < kMinChunk) return false;
        const std::uint32_t h = static_cast<std::uint32_t>(x.id) * 2654435761u;
        return ((h >> 16) & 127u) == 0;
    }
    void pack(const std::vector<T>& v) {
        // the previous capture of this list: a chunk with the same first id and the same items is shared
        auto& last = last_capture();
        const Eq eq;
        std::vector<ChunkPtr> out;
        std::vector<std::size_t> starts;
        std::size_t base = 0;
        while (base < v.size()) {
            std::size_t m = 1;
            while (base + m < v.size() && !cut_after(v[base + m - 1], m)) ++m;
            ChunkPtr use;
            if (const auto it = last.find(v[base].id); it != last.end() && it->second->size() == m) {
                const Chunk& old = *it->second;
                bool same = true;
                for (std::size_t j = 0; same && j < m; ++j) same = eq(old[j], v[base + j]);
                if (same) use = it->second;
            }
            if (!use)
                use = std::make_shared<Chunk>(v.begin() + static_cast<std::ptrdiff_t>(base),
                                              v.begin() + static_cast<std::ptrdiff_t>(base + m));
            starts.push_back(base);
            out.push_back(std::move(use));
            base += m;
        }
        last.clear();
        for (const auto& c : out) last.emplace(c->front().id, c); // (first id of each chunk: unique while ids are)
        chunks_ = std::move(out);
        starts_ = std::move(starts);
        n_ = v.size();
    }
    static std::unordered_map<std::int32_t, ChunkPtr>& last_capture() {
        static std::unordered_map<std::int32_t, ChunkPtr> s; // (main thread only: captures happen there)
        return s;
    }

    std::vector<ChunkPtr> chunks_;
    std::vector<std::size_t> starts_;
    std::size_t n_ = 0;
};

} // namespace omsi::app::undo_detail
