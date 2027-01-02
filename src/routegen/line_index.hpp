#pragma once
// The bus lines of a whole country, found by their number or by any word of theirs, with no city to name ("Mapa desde una
// línea"). Of each agency's file only the small tables that list its lines are fetched, by ranges: a few KB out of up to
// 2 GB. What was read stays on disk (gtfs/indice/<country>.tsv): the next search is immediate and needs no connection.
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "routegen/osm_data.hpp"

namespace omsi::routegen {

struct LineHit {
    IndexLine line;
    std::shared_ptr<const Feed> feed; // the file it is in
    std::filesystem::path zip;        // that file, when it is one of the user's own
    std::uint64_t size = 0;           // of the whole file
    bool here = false;                // already on disk
    int rank = 9;                     // 0 the very number, 1 a branch of it, 2 its number and the other words, 3 the words
                                      // in its company or its place, 4 in where it goes
    std::string id;                   // the same line in another search
    // The same number of the same company, from or to one of its ends: a line of more than 50 km is often registered by
    // sections (the X93 is three, in the files of two regions).
    struct Kin {
        IndexLine line;
        std::shared_ptr<const Feed> feed;
        std::uint64_t size = 0;
    };
    std::vector<Kin> kin;
    [[nodiscard]] const std::string& firm() const { return line.op.empty() ? feed->provider : line.op; }
};

// All of it runs on threads of its own; nothing here waits.
class LineFinder {
public:
    struct State;
    struct View {
        std::string cc, text, zone; // what it answers
        bool own = false;           // the lines of a file of the user's own
        std::vector<LineHit> hits;  // company by company, the ones with the very number first
        bool loose = false;         // nothing has all the words: these ones have the number
        int found = 0;              // with the ones that did not fit in `hits`
        std::map<std::string, int> zones; // of all that were found: how many in each
        int files = 0, left = 0;    // the country's files, the ones still to be read
        int lines = 0;              // in the files read
        std::vector<std::string> silent; // the agencies that did not answer
        bool reading = false, stopped = false, first = false; // first: nothing was kept of this country
        double mb = 0;              // fetched so far
        std::string error;
        // nobody publishes it, but OpenStreetMap knows of it: 0 not asked, 1 asking, 2 answered, 3 did not answer
        int osm_state = 0;
        std::vector<LineVariant> osm;
    };
    struct Countries {
        std::vector<std::string> recent;  // the last one used first
        std::map<std::string, int> files; // how many agencies' files each one has (empty: not known yet)
        bool ready = false;               // `recent` was read
    };

    LineFinder();
    ~LineFinder();
    LineFinder(const LineFinder&) = delete;
    LineFinder& operator=(const LineFinder&) = delete;

    void start(const std::filesystem::path& cache); // the folder of the agencies' files
    void country(const std::string& cc);            // reads its index, and what is missing of it
    void own(const std::filesystem::path& zip);     // instead of a country, one file
    void ask(const std::string& text, const std::string& zone); // zone: only there ("" all)
    void try_osm(); // nobody publishes it: does OpenStreetMap know of it?
    void retry(); // the ones that did not answer, the ones left out by stop()
    void stop();
    void again(); // the same question (a file was fetched meanwhile)
    [[nodiscard]] std::shared_ptr<const View> view() const; // never null
    [[nodiscard]] std::shared_ptr<const Countries> countries() const;

private:
    void begin(const std::string& cc, const std::filesystem::path& zip);
    std::shared_ptr<State> s_;
};

// The ways of a line of the index, the most used first, out of its agency's file, fetched when it is not here yet. s: how
// far it is, its error, and to stop it. Blocking. A line its file names but tells no stops of comes from OpenStreetMap
// (osm_id: not official).
[[nodiscard]] std::vector<LineVariant> ways_of(const LineHit& h, const std::string& cc, const std::filesystem::path& cache, const std::shared_ptr<Sweep>& s);
// The sections `more` that go on from the ways `v`, or come up to them, put after them (LineVariant::part 1). more: of the
// same number and company, the most used first.
void join_ways(std::vector<LineVariant>& v, std::vector<LineVariant> more);
// Of a line's ways, the ones a map takes: the way it goes most and, where it is known, the way back; with the sections that
// go on from them, where its company runs it by parts.
[[nodiscard]] std::vector<std::size_t> there_and_back(const std::vector<LineVariant>& v);
// "Bus Station", "Market Place Stop B": there is one in every town.
[[nodiscard]] bool no_town_said(const std::string& stop);
// Where a file's stops are, its middle and its edges (n == s: it has none).
[[nodiscard]] CityHit where_of(const std::filesystem::path& zip);
// The country Windows is set to, "AR".
[[nodiscard]] std::string home_country();

} // namespace omsi::routegen
