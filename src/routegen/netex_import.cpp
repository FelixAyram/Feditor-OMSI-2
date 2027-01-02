// From Feditor Renew, by Technicolor789 (GNU AGPL-3.0): https://github.com/Technicolor789/Feditor-OMSI-2_Renew
#include "routegen/netex_import.hpp"
#include "ui/i18n.hpp"

#include "miniz/miniz.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <unordered_map>
#include <utility>

namespace omsi::routegen {
namespace fs = std::filesystem;
using omsi::ui::i18n::tr_lit;
namespace {

constexpr std::uint64_t kMaxXml = 2ull << 30; // 2 GB decompressed, streaming
constexpr std::size_t kMaxJourneys = 3000000;
constexpr std::size_t kMaxPassing = 30000000;

std::string lower_of(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    const auto e = s.find_last_not_of(" \t\r\n");
    return b == std::string::npos ? std::string() : s.substr(b, e - b + 1);
}
std::string local_name(const std::string& q) {
    const auto c = q.rfind(':');
    return c == std::string::npos ? q : q.substr(c + 1);
}
std::string decode_entities(std::string s) {
    // Numeric references first (&#232; / &#xE8; are common in Italian names),
    // then the named ones. Invalid/out-of-range references are left as-is.
    for (std::size_t p = 0; (p = s.find("&#", p)) != std::string::npos;) {
        const auto semi = s.find(';', p + 2);
        if (semi == std::string::npos || semi - p > 12) break;
        const std::string body = s.substr(p + 2, semi - p - 2);
        char* end = nullptr;
        const long cp = std::strtol(body.c_str(), &end, (!body.empty() && (body[0] == 'x' || body[0] == 'X')) ? 16 : 10);
        if (!end || *end || cp <= 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) { p = semi + 1; continue; }
        std::string u;
        if (cp < 0x80) u += static_cast<char>(cp);
        else if (cp < 0x800) { u += static_cast<char>(0xC0 | (cp >> 6)); u += static_cast<char>(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) { u += static_cast<char>(0xE0 | (cp >> 12)); u += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); u += static_cast<char>(0x80 | (cp & 0x3F)); }
        else { u += static_cast<char>(0xF0 | (cp >> 18)); u += static_cast<char>(0x80 | ((cp >> 12) & 0x3F)); u += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); u += static_cast<char>(0x80 | (cp & 0x3F)); }
        s.replace(p, semi - p + 1, u);
        p += u.size();
    }
    for (const auto& [a, b] : {std::pair{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}})
        for (std::size_t p = 0; (p = s.find(a, p)) != std::string::npos;) s.replace(p, std::strlen(a), b);
    return s;
}
int time_seconds(const std::string& t) { // "HH:MM:SS" (may pass midnight) -> seconds, -1 unknown/invalid
    int h = 0, m = 0, s = 0, used = 0;
    if (std::sscanf(t.c_str(), "%d:%d:%d%n", &h, &m, &s, &used) < 2) return -1;
    if (trim(t.substr(static_cast<std::size_t>(used))).size() > 0) return -1; // trailing junk is not a time
    if (h < 0 || h > 48 || m < 0 || m > 59 || s < 0 || s > 59) return -1;
    return h * 3600 + m * 60 + s;
}
int day_offset_seconds(const std::string& t) { // NeTEx DayOffset: whole days, never atoi overflow
    char* end = nullptr;
    const long d = std::strtol(t.c_str(), &end, 10);
    if (!end || trim(end).size() > 0 || d < 0 || d > 2) return 0;
    return static_cast<int>(d) * 86400;
}
bool coord_of(const std::string& t, double least, double most, double& out) {
    char* end = nullptr;
    const double v = std::strtod(t.c_str(), &end);
    if (!end || trim(end).size() > 0 || !std::isfinite(v) || v < least || v > most) return false;
    out = v;
    return true;
}
std::string gtfs_time(int sec) {
    if (sec < 0) sec = 0;
    char b[16];
    std::snprintf(b, sizeof(b), "%02d:%02d:%02d", sec / 3600, (sec / 60) % 60, sec % 60);
    return b;
}
std::string ymd(const std::string& iso) { // 2026-12-29... -> 20261229
    std::string o;
    for (char c : iso)
        if (std::isdigit(static_cast<unsigned char>(c))) o += c;
        else if (o.size() >= 8) break;
    return o.size() >= 8 ? o.substr(0, 8) : std::string();
}
std::string dmy(const std::string& y) {
    return y.size() == 8 ? y.substr(6, 2) + "/" + y.substr(4, 2) + "/" + y.substr(0, 4) : y;
}
std::string csv_cell(const std::string& s) {
    if (s.find_first_of(",\"\r\n") == std::string::npos) return s;
    std::string o = "\"";
    for (char c : s) o += c == '"' ? "\"\"" : std::string(1, c);
    return o + "\"";
}

struct Operator { std::string id, name; };
struct Line { std::string id, code, name, op, mode; };
struct Stop { std::string id, name; double lat = 0, lon = 0; bool has_xy = false, has_lat = false, has_lon = false; };
struct PatternPoint {
    std::string id, ssp;
    int order = 0;
    bool timing = false, timing_known = false; // IsTimingPoint: an orario stop (PDF 175: 5 of 14)
    bool boarding = true, alighting = true;    // ForBoarding/ForAlighting false = NS, no stop
};
struct Pattern { std::string id, line, route; std::vector<PatternPoint> points; };
struct Passing { std::string point; int arr = -1, dep = -1, order = 0, day_offset = 0; };
struct Journey {
    std::string id, line, pattern, day_type, route, direction;
    int departure = -1;
    std::vector<Passing> passing;
};
struct DayType { std::string id, name; bool days[7] = {true, true, true, true, true, true, true}; bool known = false; };
struct Period { std::string id, from, to; };
struct Assignment { std::string day_type, period, date; bool available = true; };

struct Model {
    std::vector<Operator> operators;
    std::vector<Line> lines;
    std::unordered_map<std::string, Stop> stops;        // ScheduledStopPoint id -> stop
    std::unordered_map<std::string, Stop> places;       // StopPlace/Quay id -> place
    std::unordered_map<std::string, std::string> assign; // SSP id -> Quay/StopPlace id
    std::unordered_map<std::string, std::string> route_line;
    std::vector<Pattern> patterns;
    std::vector<Journey> journeys;
    std::vector<DayType> day_types;
    std::vector<Period> periods;
    std::vector<Assignment> assignments;
    std::string valid_from, valid_to;
    bool saw_netex = false;
};

// Streaming XML event parser: fed decompressed chunks, keeps only the tag
// stack and the object being read. No DOM, so a regional file stays light.
struct Parser {
    Model m;
    std::string buf;
    std::vector<std::string> stack;
    // current objects (index into model vectors, -1 none)
    int op = -1, line = -1, pattern = -1, journey = -1, day_type = -1, period = -1;
    std::string stop_id, place_id; // current ScheduledStopPoint / StopPlace|Quay
    // Nested objects are real NeTEx (Quay inside StopPlace, Line inside a
    // frame with an Operator): remember the parent instead of forgetting it
    // when the child closes, or names/coordinates land on the wrong object.
    std::vector<int> op_stack, line_stack, pattern_stack, journey_stack, day_type_stack, period_stack, assignment_stack;
    std::vector<std::string> stop_stack, place_stack, route_stack;
    std::string assign_ssp, assign_place;
    std::string text;
    std::size_t passing_total = 0;
    bool too_big = false;

    static std::string attr(const std::string& tag, const char* name) {
        // Parse attributes properly: a substring search for " ref=" also
        // matches inside another attribute's value and misses ref = "...".
        std::size_t p = tag.find_first_of(" \t\r\n");
        if (p == std::string::npos) return {};
        while (p < tag.size()) {
            while (p < tag.size() && (tag[p] == ' ' || tag[p] == '\t' || tag[p] == '\r' || tag[p] == '\n')) ++p;
            if (p >= tag.size() || tag[p] == '/') break;
            const std::size_t name_begin = p;
            while (p < tag.size() && tag[p] != '=' && tag[p] != ' ' && tag[p] != '\t' && tag[p] != '/') ++p;
            const std::string key = tag.substr(name_begin, p - name_begin);
            while (p < tag.size() && (tag[p] == ' ' || tag[p] == '\t')) ++p;
            std::string value;
            if (p < tag.size() && tag[p] == '=') {
                ++p;
                while (p < tag.size() && (tag[p] == ' ' || tag[p] == '\t')) ++p;
                if (p < tag.size() && (tag[p] == '"' || tag[p] == '\'')) {
                    const char q = tag[p++];
                    const auto e = tag.find(q, p);
                    if (e == std::string::npos) return {};
                    value = tag.substr(p, e - p);
                    p = e + 1;
                } else {
                    const std::size_t vb = p;
                    while (p < tag.size() && tag[p] != ' ' && tag[p] != '\t' && tag[p] != '/') ++p;
                    value = tag.substr(vb, p - vb);
                }
            }
            if (key == name) return decode_entities(value);
        }
        return {};
    }
    bool in(const char* name) const {
        return std::find(stack.begin(), stack.end(), name) != stack.end();
    }
    void feed(const char* data, std::size_t n) {
        buf.append(data, n);
        std::size_t at = 0;
        while (true) {
            const auto lt = buf.find('<', at);
            if (lt == std::string::npos) {
                text.append(buf, at, buf.size() - at);
                if (text.size() > 65536) text.erase(0, text.size() - 65536);
                buf.clear();
                return;
            }
            if (lt > at) text.append(buf, at, lt - at);
            // Comments and CDATA may contain '>' and whole tags: they are not markup.
            if (buf.compare(lt, 4, "<!--") == 0) {
                const auto e = buf.find("-->", lt + 4);
                if (e == std::string::npos) { buf.erase(0, lt); if (buf.size() > (1u << 20)) { too_big = true; buf.clear(); } return; }
                at = e + 3;
                continue;
            }
            if (buf.compare(lt, 9, "<![CDATA[") == 0) {
                const auto e = buf.find("]]>", lt + 9);
                if (e == std::string::npos) { buf.erase(0, lt); if (buf.size() > (1u << 20)) { too_big = true; buf.clear(); } return; }
                text.append(buf, lt + 9, e - lt - 9);
                at = e + 3;
                continue;
            }
            // A '>' inside a quoted attribute value does not end the tag.
            std::size_t gt = std::string::npos;
            char quote = 0;
            for (std::size_t i = lt + 1; i < buf.size(); ++i) {
                if (quote) { if (buf[i] == quote) quote = 0; }
                else if (buf[i] == '"' || buf[i] == '\'') quote = buf[i];
                else if (buf[i] == '>') { gt = i; break; }
            }
            if (gt == std::string::npos) {
                buf.erase(0, lt);
                if (buf.size() > (1u << 20)) { too_big = true; buf.clear(); }
                return;
            }
            handle_tag(buf.substr(lt + 1, gt - lt - 1));
            text.clear();
            at = gt + 1;
        }
    }
    void handle_tag(const std::string& raw) {
        if (raw.empty() || raw[0] == '?' || raw[0] == '!') return; // xml decl, comments, doctype
        const bool closing = raw[0] == '/';
        const bool self_close = !closing && raw.back() == '/';
        std::string body = closing ? raw.substr(1) : raw;
        const auto sp = body.find_first_of(" \t\r\n/");
        const std::string name = local_name(body.substr(0, sp));
        if (name == "PublicationDelivery" || name == "CompositeFrame" || name == "ServiceFrame" ||
            name == "TimetableFrame" || name == "SiteFrame" || name == "ResourceFrame")
            m.saw_netex = true;
        if (closing) {
            close_element(name, trim(decode_entities(text)));
            if (!stack.empty() && stack.back() == name) stack.pop_back();
            else {
                const auto it = std::find(stack.rbegin(), stack.rend(), name);
                if (it != stack.rend()) stack.erase(std::next(it).base(), stack.end());
            }
            return;
        }
        open_element(name, body);
        if (self_close) close_element(name, "");
        else stack.push_back(name);
    }
    void open_element(const std::string& name, const std::string& body) {
        const std::string id = attr(body, "id"), ref = attr(body, "ref");
        const int order = std::atoi(attr(body, "order").c_str());
        if (name == "Operator" || name == "Authority") {
            op_stack.push_back(op);
            m.operators.push_back({id, {}});
            op = static_cast<int>(m.operators.size()) - 1;
        } else if (name == "Line") {
            line_stack.push_back(line);
            m.lines.push_back({id, {}, {}, {}, {}});
            line = static_cast<int>(m.lines.size()) - 1;
        } else if (name == "Route") {
            route_stack.push_back(route_id_);
            route_id_ = id;
        } else if (name == "JourneyPattern" || name == "ServiceJourneyPattern") {
            pattern_stack.push_back(pattern);
            m.patterns.push_back({id, {}, {}, {}});
            pattern = static_cast<int>(m.patterns.size()) - 1;
        } else if (name == "StopPointInJourneyPattern" && pattern >= 0) {
            m.patterns[pattern].points.push_back({id, {}, order});
        } else if (name == "ScheduledStopPoint") {
            stop_stack.push_back(stop_id);
            stop_id = id;
            m.stops.try_emplace(id, Stop{id, {}, 0, 0, false});
        } else if (name == "StopPlace" || name == "Quay") {
            place_stack.push_back(place_id);
            place_id = id;
            m.places.try_emplace(id, Stop{id, {}, 0, 0, false});
        } else if (name == "PassengerStopAssignment" || name == "StopAssignment") {
            assign_ssp.clear(); assign_place.clear();
        } else if (name == "ServiceJourney" || name == "VehicleJourney" || name == "DatedVehicleJourney") {
            journey_stack.push_back(journey);
            if (m.journeys.size() < kMaxJourneys) {
                m.journeys.push_back({id, {}, {}, {}, {}, {}, -1, {}});
                journey = static_cast<int>(m.journeys.size()) - 1;
            } else too_big = true;
        } else if (name == "TimetabledPassingTime" && journey >= 0 && passing_total < kMaxPassing) {
            m.journeys[journey].passing.push_back({{}, -1, -1, order, 0});
            ++passing_total;
        } else if (name == "DayType") {
            day_type_stack.push_back(day_type);
            m.day_types.push_back(DayType{id, {}, {}, false});
            day_type = static_cast<int>(m.day_types.size()) - 1;
        } else if (name == "OperatingPeriod" || name == "UicOperatingPeriod") {
            period_stack.push_back(period);
            m.periods.push_back({id, {}, {}});
            period = static_cast<int>(m.periods.size()) - 1;
        } else if (name == "DayTypeAssignment") {
            assignment_stack.push_back(assignment_);
            m.assignments.push_back({});
            assignment_ = static_cast<int>(m.assignments.size()) - 1;
        }
        // references (attribute ref=), by enclosing object
        if (!ref.empty()) {
            if (name == "OperatorRef" && line >= 0) m.lines[line].op = ref;
            else if (name == "LineRef" && journey >= 0) m.journeys[journey].line = ref;
            else if (name == "LineRef" && pattern >= 0) m.patterns[pattern].line = ref;
            else if (name == "LineRef" && !route_id_.empty()) m.route_line[route_id_] = ref;
            else if ((name == "JourneyPatternRef" || name == "ServiceJourneyPatternRef") && journey >= 0)
                m.journeys[journey].pattern = ref;
            else if (name == "RouteRef" && journey >= 0) m.journeys[journey].route = ref;
            else if (name == "RouteRef" && pattern >= 0) m.patterns[pattern].route = ref;
            else if (name == "DirectionRef" && journey >= 0) m.journeys[journey].direction = ref;
            else if (name == "ScheduledStopPointRef" && pattern >= 0 && !m.patterns[pattern].points.empty() &&
                     in("StopPointInJourneyPattern"))
                m.patterns[pattern].points.back().ssp = ref;
            else if (name == "TimingPointRef" && pattern >= 0 && !m.patterns[pattern].points.empty() &&
                     in("StopPointInJourneyPattern"))
                m.patterns[pattern].points.back().timing = m.patterns[pattern].points.back().timing_known = true;
            else if (name == "ScheduledStopPointRef" && (in("PassengerStopAssignment") || in("StopAssignment")))
                assign_ssp = ref;
            else if ((name == "QuayRef" || name == "StopPlaceRef") &&
                     (in("PassengerStopAssignment") || in("StopAssignment")))
                assign_place = ref;
            else if ((name == "StopPointInJourneyPatternRef" || name == "ScheduledStopPointRef") && journey >= 0 &&
                     !m.journeys[journey].passing.empty() && in("TimetabledPassingTime"))
                m.journeys[journey].passing.back().point = ref;
            else if (name == "DayTypeRef" && journey >= 0 && m.journeys[journey].day_type.empty())
                m.journeys[journey].day_type = ref;
            else if (name == "DayTypeRef" && assignment_ >= 0) m.assignments[assignment_].day_type = ref;
            else if (name == "OperatingPeriodRef" && assignment_ >= 0) m.assignments[assignment_].period = ref;
        }
    }
    std::string route_id_;
    int assignment_ = -1;
    void close_element(const std::string& name, const std::string& value) {
        if (!value.empty()) {
            if (name == "Name" || name == "ShortName") {
                if (in("Operator") || in("Authority")) { if (op >= 0 && (m.operators[op].name.empty() || name == "Name")) m.operators[op].name = value; }
                else if (in("Line")) { if (line >= 0 && (m.lines[line].name.empty() || name == "Name")) m.lines[line].name = value; }
                else if (!stop_id.empty() && in("ScheduledStopPoint")) { if (m.stops[stop_id].name.empty()) m.stops[stop_id].name = value; }
                else if (!place_id.empty() && (in("StopPlace") || in("Quay"))) { if (m.places[place_id].name.empty()) m.places[place_id].name = value; }
                else if (day_type >= 0 && in("DayType") && m.day_types[day_type].name.empty()) m.day_types[day_type].name = value;
            } else if ((name == "PublicCode" || name == "PrivateCode") && line >= 0 && in("Line")) {
                if (m.lines[line].code.empty() || name == "PublicCode") m.lines[line].code = value;
            } else if (name == "TransportMode" && line >= 0 && in("Line")) m.lines[line].mode = lower_of(value);
            else if (name == "Latitude" || name == "Longitude") {
                Stop* s = nullptr;
                if (!stop_id.empty() && in("ScheduledStopPoint")) s = &m.stops[stop_id];
                else if (!place_id.empty() && (in("StopPlace") || in("Quay"))) s = &m.places[place_id];
                if (s) {
                    if (name == "Latitude") s->has_lat = coord_of(value, -90, 90, s->lat);
                    else s->has_lon = coord_of(value, -180, 180, s->lon);
                    s->has_xy = s->has_lat && s->has_lon;
                }
            } else if (name == "DepartureTime" && journey >= 0) {
                if (in("TimetabledPassingTime") && !m.journeys[journey].passing.empty())
                    m.journeys[journey].passing.back().dep = time_seconds(value);
                else if (m.journeys[journey].departure < 0) m.journeys[journey].departure = time_seconds(value);
            } else if (name == "ArrivalTime" && journey >= 0 && in("TimetabledPassingTime") &&
                       !m.journeys[journey].passing.empty())
                m.journeys[journey].passing.back().arr = time_seconds(value);
            else if (name == "DayOffset" && journey >= 0 && in("TimetabledPassingTime") &&
                     !m.journeys[journey].passing.empty()) {
                // DayOffset may come before Arrival/DepartureTime in the XML:
                // store it and apply at conversion, never lose it.
                m.journeys[journey].passing.back().day_offset = day_offset_seconds(value);
            } else if (name == "DaysOfWeek" && day_type >= 0) {
                auto& d = m.day_types[day_type];
                const std::string v = lower_of(value);
                const char* names[7] = {"monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday"};
                bool recognised = false;
                for (int i = 0; i < 7; ++i)
                    if (v.find(names[i]) != std::string::npos) d.days[i] = recognised = true; // OR: several PropertyOfDay add up
                if (v.find("everyday") != std::string::npos) {
                    for (bool& x : d.days) x = true;
                    recognised = true;
                }
                if (v.find("weekend") != std::string::npos) { // NeTEx IT profile: Saturday+Sunday, never "no days"
                    d.days[5] = d.days[6] = true;
                    recognised = true;
                } else if (v.find("weekday") != std::string::npos) {
                    for (int i = 0; i < 5; ++i) d.days[i] = true;
                    recognised = true;
                }
                if (recognised) d.known = true; // unknown token: calendar stays unknown, trips not silently dropped
            } else if (name == "FromDate" || name == "FromDateTime") {
                if (period >= 0 && (in("OperatingPeriod") || in("UicOperatingPeriod"))) m.periods[period].from = ymd(value);
                else if (m.valid_from.empty() || ymd(value) < m.valid_from) m.valid_from = ymd(value);
            } else if (name == "ToDate" || name == "ToDateTime") {
                if (period >= 0 && (in("OperatingPeriod") || in("UicOperatingPeriod"))) m.periods[period].to = ymd(value);
                else if (ymd(value) > m.valid_to) m.valid_to = ymd(value);
            } else if (name == "Date" && assignment_ >= 0 && in("DayTypeAssignment"))
                m.assignments[assignment_].date = ymd(value);
            else if ((name == "IsTimingPoint" || name == "ForBoarding" || name == "ForAlighting") &&
                     pattern >= 0 && !m.patterns[pattern].points.empty() && in("StopPointInJourneyPattern")) {
                auto& pt = m.patterns[pattern].points.back();
                const bool yes = lower_of(value) != "false" && value != "0";
                if (name == "IsTimingPoint") pt.timing = yes, pt.timing_known = true;
                else if (name == "ForBoarding") pt.boarding = yes;
                else pt.alighting = yes;
            } else if (name == "IsAvailable" && assignment_ >= 0)
                m.assignments[assignment_].available = lower_of(value) != "false" && value != "0";
        }
        const auto restore = [](auto& stack, auto& current, auto fallback) {
            current = stack.empty() ? fallback : stack.back();
            if (!stack.empty()) stack.pop_back();
        };
        if (name == "Operator" || name == "Authority") restore(op_stack, op, -1);
        else if (name == "Line") restore(line_stack, line, -1);
        else if (name == "Route") restore(route_stack, route_id_, std::string{});
        else if (name == "JourneyPattern" || name == "ServiceJourneyPattern") restore(pattern_stack, pattern, -1);
        else if (name == "ScheduledStopPoint") restore(stop_stack, stop_id, std::string{});
        else if (name == "StopPlace" || name == "Quay") restore(place_stack, place_id, std::string{});
        else if (name == "PassengerStopAssignment" || name == "StopAssignment") {
            if (!assign_ssp.empty() && !assign_place.empty()) m.assign[assign_ssp] = assign_place;
        } else if (name == "ServiceJourney" || name == "VehicleJourney" || name == "DatedVehicleJourney") restore(journey_stack, journey, -1);
        else if (name == "DayType") restore(day_type_stack, day_type, -1);
        else if (name == "OperatingPeriod" || name == "UicOperatingPeriod") restore(period_stack, period, -1);
        else if (name == "DayTypeAssignment") restore(assignment_stack, assignment_, -1);
    }
};

// Feed the parser from a plain .xml or a gzip .xml.gz, streaming.
bool read_netex(const fs::path& input, Parser& parser, std::uint64_t& xml_bytes, std::string& err) {
    std::ifstream in(input, std::ios::binary);
    if (!in) { err = tr_lit("No se puede leer el archivo NeTEx."); return false; }
    char magic[2]{};
    in.read(magic, 2);
    const bool gz = static_cast<unsigned char>(magic[0]) == 0x1f && static_cast<unsigned char>(magic[1]) == 0x8b;
    in.seekg(0);
    std::vector<char> chunk(1 << 20);
    if (!gz) {
        while (in) {
            in.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
            const auto n = static_cast<std::size_t>(in.gcount());
            xml_bytes += n;
            if (xml_bytes > kMaxXml) { err = tr_lit("El archivo NeTEx es demasiado grande (más de 2 GB)."); return false; }
            if (n) parser.feed(chunk.data(), n);
        }
        return true;
    }
    // gzip member(s), then raw deflate through miniz. A truncated member is
    // an error, never a silently half-read timetable; concatenated members
    // (some exporters) are all read, and every member's CRC32+ISIZE trailer
    // is verified: a download cut at 2.1 of 11.6 MB (Autoguidovie CCISS,
    // Ovi 2026-12-30) must say so in Italian, with the sizes, instead of
    // feeding half a timetable to the parser.
    std::error_code ec;
    const std::uint64_t gz_bytes = fs::file_size(input, ec);
    const auto mb = [](std::uint64_t n) {
        char b[32];
        std::snprintf(b, sizeof(b), "%.1f", static_cast<double>(n) / (1024.0 * 1024.0));
        return std::string(b);
    };
    for (int member = 1;; ++member) {
        std::string head(10, 0);
        in.read(head.data(), 10);
        if (!in || static_cast<unsigned char>(head[0]) != 0x1f || static_cast<unsigned char>(head[1]) != 0x8b ||
            static_cast<unsigned char>(head[2]) != 8) {
            err = tr_lit("El archivo NeTEx (.gz) está cortado o dañado: volvé a bajarlo entero.");
            return false;
        }
        const unsigned flg = static_cast<unsigned char>(head[3]);
        if (flg & 0x04) { // FEXTRA
            char x[2]{}; in.read(x, 2);
            const int len = static_cast<unsigned char>(x[0]) | (static_cast<unsigned char>(x[1]) << 8);
            in.seekg(len, std::ios::cur);
        }
        if (flg & 0x08) { char c; while (in.get(c) && c) {} } // FNAME
        if (flg & 0x10) { char c; while (in.get(c) && c) {} } // FCOMMENT
        if (flg & 0x02) in.seekg(2, std::ios::cur);           // FHCRC
        if (!in) {
            err = tr_lit("El archivo NeTEx (.gz) está cortado o dañado: volvé a bajarlo entero.");
            return false;
        }
        mz_stream zs{};
        if (mz_inflateInit2(&zs, -MZ_DEFAULT_WINDOW_BITS) != MZ_OK) {
            err = tr_lit("No se puede abrir el archivo NeTEx comprimido (.gz).");
            return false;
        }
        std::vector<char> out(1 << 20);
        int status = MZ_OK;
        mz_ulong crc = mz_crc32(0, nullptr, 0);
        std::uint64_t member_bytes = 0;
        while (status == MZ_OK) {
            if (zs.avail_in == 0) {
                in.clear();
                in.read(chunk.data(), static_cast<std::streamsize>(chunk.size()));
                zs.next_in = reinterpret_cast<const unsigned char*>(chunk.data());
                zs.avail_in = static_cast<unsigned int>(in.gcount());
                if (zs.avail_in == 0) break;
            }
            zs.next_out = reinterpret_cast<unsigned char*>(out.data());
            zs.avail_out = static_cast<unsigned int>(out.size());
            status = mz_inflate(&zs, MZ_NO_FLUSH);
            const std::size_t produced = out.size() - zs.avail_out;
            xml_bytes += produced;
            member_bytes += produced;
            if (produced)
                crc = mz_crc32(crc, reinterpret_cast<const unsigned char*>(out.data()), produced);
            if (xml_bytes > kMaxXml) {
                mz_inflateEnd(&zs);
                err = tr_lit("El archivo NeTEx es demasiado grande (más de 2 GB).");
                return false;
            }
            if (produced) parser.feed(out.data(), produced);
        }
        const unsigned leftover = zs.avail_in;
        mz_inflateEnd(&zs);
        if (status != MZ_STREAM_END) {
            err = tr_lit("El archivo NeTEx (.gz) está cortado o dañado: volvé a bajarlo entero.");
            return false;
        }
        // Rewind to just after the deflate stream and read the CRC32+ISIZE
        // trailer instead of skipping it blind: a member that ends exactly
        // at a chunk boundary can still be missing its trailer.
        in.clear();
        in.seekg(-static_cast<std::streamoff>(leftover), std::ios::cur);
        unsigned char trailer[8]{};
        in.read(reinterpret_cast<char*>(trailer), 8);
        if (in.gcount() != 8) {
            err = tr_lit("El archivo NeTEx (.gz) está cortado o dañado: volvé a bajarlo entero.");
            return false;
        }
        const auto le32 = [](const unsigned char* q) {
            return static_cast<std::uint32_t>(q[0]) | (static_cast<std::uint32_t>(q[1]) << 8) |
                   (static_cast<std::uint32_t>(q[2]) << 16) | (static_cast<std::uint32_t>(q[3]) << 24);
        };
        if (le32(trailer) != static_cast<std::uint32_t>(crc) ||
            le32(trailer + 4) != static_cast<std::uint32_t>(member_bytes & 0xffffffffull)) {
            err = tr_lit("El archivo NeTEx (.gz) está cortado o dañado: volvé a bajarlo entero.");
            return false;
        }
        char magic2[2]{};
        in.read(magic2, 2);
        if (in.gcount() == 0) return true;
        if (in.gcount() != 2 || static_cast<unsigned char>(magic2[0]) != 0x1f ||
            static_cast<unsigned char>(magic2[1]) != 0x8b) {
            err = tr_lit("El archivo NeTEx (.gz) está cortado o dañado: volvé a bajarlo entero.");
            return false;
        }
        in.clear();
        in.seekg(-2, std::ios::cur);
        if (!in) { err = tr_lit("El archivo NeTEx (.gz) está cortado o dañado: volvé a bajarlo entero."); return false; }
    }
}

int route_type(const std::string& mode) {
    if (mode == "tram") return 0;
    if (mode == "metro") return 1;
    if (mode == "rail" || mode == "train") return 2;
    if (mode == "ferry" || mode == "water") return 4;
    return 3; // bus/coach and unknown
}

} // namespace

NetexPreview convert_netex_file(const fs::path& input, const fs::path& gtfs_out) {
    NetexPreview out;
    Parser parser;
    if (!read_netex(input, parser, out.xml_bytes, out.error)) return out;
    Model& m = parser.m;
    if (!m.saw_netex || (m.lines.empty() && m.journeys.empty())) {
        out.error = tr_lit("El archivo no parece un NeTEx con líneas y viajes.");
        return out;
    }
    if (parser.too_big) out.notes = "too many journeys, the rest left out; ";
    // Duplicate ids (same object repeated across frames): merge fields instead
    // of letting an empty first copy shadow the complete later one.
    {
        std::map<std::string, std::size_t> seen;
        std::vector<Operator> merged;
        for (auto& op : m.operators) {
            const auto [it, fresh] = seen.try_emplace(op.id, merged.size());
            if (fresh || op.id.empty()) { if (!op.id.empty()) seen[op.id] = merged.size(); merged.push_back(std::move(op)); }
            else if (merged[it->second].name.empty()) merged[it->second].name = std::move(op.name);
        }
        m.operators = std::move(merged);
    }
    {
        std::map<std::string, std::size_t> seen;
        std::vector<Line> merged;
        for (auto& l : m.lines) {
            const auto [it, fresh] = seen.try_emplace(l.id, merged.size());
            if (fresh || l.id.empty()) { if (!l.id.empty()) seen[l.id] = merged.size(); merged.push_back(std::move(l)); }
            else {
                auto& o = merged[it->second];
                if (o.code.empty()) o.code = std::move(l.code);
                if (o.name.empty()) o.name = std::move(l.name);
                if (o.op.empty()) o.op = std::move(l.op);
                if (o.mode.empty()) o.mode = std::move(l.mode);
            }
        }
        m.lines = std::move(merged);
    }
    {
        std::map<std::string, std::size_t> seen;
        std::vector<DayType> merged;
        for (auto& d : m.day_types) {
            const auto [it, fresh] = seen.try_emplace(d.id, merged.size());
            if (fresh || d.id.empty()) { if (!d.id.empty()) seen[d.id] = merged.size(); merged.push_back(std::move(d)); }
            else {
                auto& o = merged[it->second];
                if (o.name.empty()) o.name = std::move(d.name);
                if (!o.known && d.known) { for (int i = 0; i < 7; ++i) o.days[i] = d.days[i]; o.known = true; }
            }
        }
        m.day_types = std::move(merged);
    }
    // Pavia fix (Ovi 2026-12-29, tutta Pavia): NeTEx refs and ids often differ
    // only by version/prefix (IT:AGI:Line:175: vs ...:175:1, ref without the
    // version). Exact lookup lost whole towns of journeys, leaving routes in
    // routes.txt with no trips -> preview said the line was no longer in its
    // company's file. Resolve exact first, then by the id's tail segments.
    // NeTEx ids are usually CODSPACE:Type:LocalId[:Version]. The old tail-only
    // match compared the VERSION ("1") for versioned ids and the local id for
    // unversioned refs, so Pavia lines still vanished. Normalize by dropping
    // a trailing numeric version segment, then index full id, Type:LocalId
    // and LocalId; a key shared by two ids is ambiguous and never guessed.
    // Indexed once: the old per-journey scan of every id was quadratic.
    const auto id_keys = [](const std::string& id) {
        std::vector<std::string> seg;
        for (std::size_t a = 0; a <= id.size();) {
            const auto b = id.find(':', a);
            seg.push_back(id.substr(a, b == std::string::npos ? b : b - a));
            if (b == std::string::npos) break;
            a = b + 1;
        }
        while (!seg.empty() && seg.back().empty()) seg.pop_back();
        const auto numeric = [](const std::string& x) {
            return !x.empty() && std::all_of(x.begin(), x.end(), [](char c) { return c >= '0' && c <= '9'; });
        };
        if (seg.size() >= 3 && numeric(seg.back())) seg.pop_back(); // version
        std::vector<std::string> keys;
        if (seg.empty()) return keys;
        std::string full;
        for (std::size_t i = 0; i < seg.size(); ++i) full += (i ? ":" : "") + seg[i];
        keys.push_back(full);
        if (seg.size() >= 2) keys.push_back(seg[seg.size() - 2] + ":" + seg.back());
        if (!numeric(seg.back()) || seg.size() == 1) keys.push_back(seg.back());
        return keys;
    };
    const auto make_canon = [&](const std::set<std::string>& ids) {
        auto by_key = std::make_shared<std::unordered_map<std::string, std::string>>();
        for (const auto& id : ids)
            for (const auto& key : id_keys(id)) {
                const auto [it, fresh] = by_key->try_emplace(key, id);
                if (!fresh && it->second != id) it->second.clear(); // ambiguous
            }
        return [ids, by_key, id_keys](const std::string& ref) -> std::string {
            if (ref.empty() || ids.count(ref)) return ref;
            for (const auto& key : id_keys(ref)) {
                const auto it = by_key->find(key);
                if (it != by_key->end() && !it->second.empty()) return it->second;
            }
            return ref;
        };
    };
    // resolve pattern points and stop coordinates through assignments
    std::set<std::string> line_ids_all, route_ids_all, stop_ids_all, place_ids_all, pattern_ids_all;
    for (const auto& l : m.lines) if (!l.id.empty()) line_ids_all.insert(l.id);
    for (const auto& [rid, lid] : m.route_line) { (void)lid; route_ids_all.insert(rid); }
    for (const auto& [id, st] : m.stops) { (void)st; stop_ids_all.insert(id); }
    for (const auto& [id, st] : m.places) { (void)st; place_ids_all.insert(id); }
    for (const auto& pp : m.patterns) if (!pp.id.empty()) pattern_ids_all.insert(pp.id);
    const auto canon_line = make_canon(line_ids_all);
    const auto canon_route = make_canon(route_ids_all);
    const auto canon_stop = make_canon(stop_ids_all);
    const auto canon_place = make_canon(place_ids_all);
    const auto canon_pattern = make_canon(pattern_ids_all);
    std::unordered_map<std::string, std::string> assign_canon;
    for (const auto& [ssp, place] : m.assign) assign_canon[canon_stop(ssp)] = canon_place(place);
    std::unordered_map<std::string, const Pattern*> pattern_by_id;
    std::unordered_map<std::string, std::string> point_ssp;
    for (auto& p : m.patterns) {
        p.route = canon_route(p.route);
        if (p.line.empty() && !p.route.empty()) p.line = m.route_line[p.route];
        p.line = canon_line(p.line);
        for (auto& pt : p.points) pt.ssp = canon_stop(pt.ssp);
        std::stable_sort(p.points.begin(), p.points.end(),
                  [](const PatternPoint& a, const PatternPoint& b) { return a.order < b.order; });
        if (!pattern_by_id.count(p.id)) pattern_by_id[p.id] = &p; // first pattern wins, duplicates do not shadow
        for (const auto& pt : p.points)
            if (!pt.id.empty() && !pt.ssp.empty()) point_ssp.try_emplace(pt.id, pt.ssp);
    }
    std::set<std::string> point_ids_all;
    for (const auto& [id, ssp] : point_ssp) { (void)ssp; point_ids_all.insert(id); }
    const auto canon_point = make_canon(point_ids_all);
    const auto stop_of = [&](const std::string& raw_ssp) -> Stop {
        const std::string ssp = canon_stop(raw_ssp);
        Stop s{ssp, {}, 0, 0, false, false, false};
        if (const auto it = m.stops.find(ssp); it != m.stops.end()) s = it->second;
        if (const auto a = assign_canon.find(ssp); a != assign_canon.end())
            if (const auto p = m.places.find(a->second); p != m.places.end()) {
                if (s.name.empty()) s.name = p->second.name;
                if (!s.has_xy && p->second.has_xy) { s.lat = p->second.lat; s.lon = p->second.lon; s.has_xy = true; s.has_lat = s.has_lon = true; }
            }
        if (s.name.empty()) s.name = ssp;
        return s;
    };

    // calendar bounds
    std::string from = m.valid_from, to = m.valid_to;
    for (const auto& p : m.periods) {
        if (!p.from.empty() && (from.empty() || p.from < from)) from = p.from;
        if (!p.to.empty() && p.to > to) to = p.to;
    }
    bool default_calendar = false;
    if (from.empty() || to.empty() || to < from) {
        from = "20260101"; to = "20261231"; default_calendar = true;
    }
    out.period = dmy(from) + " - " + dmy(to);
    // build GTFS tables in memory (text; regional files stay manageable)
    std::string agency = "agency_id,agency_name,agency_url,agency_timezone,agency_lang\n";
    std::set<std::string> agency_ids;
    for (const auto& op : m.operators) {
        if (op.id.empty() || !agency_ids.insert(op.id).second) continue;
        agency += csv_cell(op.id) + "," + csv_cell(op.name.empty() ? op.id : op.name) + ",,Europe/Rome,it\n";
        if (out.operators < 4) out.agency += (out.agency.empty() ? "" : ", ") + (op.name.empty() ? op.id : op.name);
        ++out.operators;
    }
    if (out.operators == 0) {
        agency_ids.insert("netex");
        agency += "netex,Operatore NeTEx,,Europe/Rome,it\n";
        out.agency = "Operatore NeTEx (non dichiarato nel file)";
        out.operators = 1;
    } else if (out.operators > 4) out.agency += " e altri " + std::to_string(out.operators - 4) + " operatori";
    const auto canon_agency = make_canon(agency_ids);
    std::string routes = "route_id,agency_id,route_short_name,route_long_name,route_type\n";
    std::map<std::string, std::string> route_rows; // line id -> routes.txt row (emitted only with trips)
    std::map<std::string, std::string> route_labels;
    std::set<std::string> line_ids;
    for (const auto& l : m.lines) {
        if (l.id.empty() || !line_ids.insert(l.id).second) continue;
        std::string op = canon_agency(l.op);
        if (!agency_ids.count(op)) op.clear();
        if (op.empty()) op = *agency_ids.begin();
        route_rows[l.id] = csv_cell(l.id) + "," + csv_cell(op) + "," + csv_cell(l.code) + "," + csv_cell(l.name) + "," +
                           std::to_string(route_type(l.mode)) + "\n";
        route_labels[l.id] = l.code.empty() ? l.name : l.code + (l.name.empty() ? "" : " - " + l.name);
    }
    std::string stops = "stop_id,stop_name,stop_lat,stop_lon\n";
    std::set<std::string> stop_ids;
    std::set<std::string> stops_without_xy;
    const auto add_stop = [&](const std::string& ssp) {
        if (ssp.empty() || !stop_ids.insert(ssp).second) return;
        const Stop s = stop_of(ssp);
        if (!s.has_xy) stops_without_xy.insert(ssp);
        char xy[64];
        std::snprintf(xy, sizeof(xy), "%.6f,%.6f", s.lat, s.lon);
        stops += csv_cell(ssp) + "," + csv_cell(s.name) + "," + xy + "\n";
        ++out.stops;
    };
    // Only stops a converted trip uses: listing every ScheduledStopPoint
    // inflated the preview and exported unused 0,0 stops into the finder.
    std::set<std::string> service_ids_all, period_ids_all;
    for (const auto& d : m.day_types) if (!d.id.empty()) service_ids_all.insert(d.id);
    for (const auto& pp : m.periods) if (!pp.id.empty()) period_ids_all.insert(pp.id);
    const auto canon_service = make_canon(service_ids_all);
    const auto canon_period = make_canon(period_ids_all);
    std::string calendar = "service_id,monday,tuesday,wednesday,thursday,friday,saturday,sunday,start_date,end_date\n";
    std::set<std::string> service_ids;
    std::unordered_map<std::string, const Period*> period_by_id0;
    for (const auto& pp : m.periods) period_by_id0[pp.id] = &pp;
    for (const auto& d : m.day_types) {
        if (d.id.empty() || !service_ids.insert(d.id).second) continue;
        bool days[7] = {d.days[0], d.days[1], d.days[2], d.days[3], d.days[4], d.days[5], d.days[6]};
        bool known = d.known;
        if (!known) { // Italian day-type names: feriale/scolastico, sabato, festivo/domenica
            const std::string n = lower_of(d.name + " " + d.id);
            if (n.find("ferial") != std::string::npos || n.find("scolastic") != std::string::npos ||
                n.find("weekday") != std::string::npos) {
                for (int i = 0; i < 7; ++i) days[i] = i < 5;
                known = true;
            } else if (n.find("sabato") != std::string::npos || n.find("saturday") != std::string::npos) {
                for (int i = 0; i < 7; ++i) days[i] = i == 5;
                known = true;
            } else if (n.find("festiv") != std::string::npos || n.find("domenica") != std::string::npos ||
                       n.find("sunday") != std::string::npos) {
                for (int i = 0; i < 7; ++i) days[i] = i == 6;
                known = true;
            }
        }
        std::string dfrom = from, dto = to; // OperatingPeriod assignment bounds
        bool first_period = true;
        for (const auto& a : m.assignments) {
            if (canon_service(a.day_type) != d.id) continue;
            const auto it = period_by_id0.find(canon_period(a.period));
            if (it == period_by_id0.end()) continue;
            // Several periods are a union, not an intersection: intersecting
            // disjoint school/holiday periods erased the service entirely.
            if (first_period) {
                if (!it->second->from.empty()) dfrom = it->second->from;
                if (!it->second->to.empty()) dto = it->second->to;
                first_period = false;
            } else {
                if (!it->second->from.empty() && it->second->from < dfrom) dfrom = it->second->from;
                if (!it->second->to.empty() && it->second->to > dto) dto = it->second->to;
            }
        }
        if (dto < dfrom) dfrom = from, dto = to;
        calendar += csv_cell(d.id);
        for (bool x : days) calendar += (!known || x) ? ",1" : ",0"; // unknown days: daily, noted below
        calendar += "," + dfrom + "," + dto + "\n";
    }
    if (service_ids.empty()) {
        calendar += "netex_daily,1,1,1,1,1,1,1," + from + "," + to + "\n";
        service_ids.insert("netex_daily");
        default_calendar = true;
    }
    std::unordered_map<std::string, const Period*> period_by_id;
    for (const auto& p : m.periods) period_by_id[p.id] = &p;
    std::string calendar_dates = "service_id,date,exception_type\n";
    {
        std::map<std::pair<std::string, std::string>, bool> exceptions; // duplicates/conflicts: last assignment wins
        for (const auto& a : m.assignments) {
            const std::string dt = canon_service(a.day_type);
            if (dt.empty() || !service_ids.count(dt) || a.date.empty()) continue;
            exceptions[{dt, a.date}] = a.available;
        }
        for (const auto& [key, available] : exceptions)
            calendar_dates += csv_cell(key.first) + "," + key.second + (available ? ",1\n" : ",2\n");
    }
    std::string trips = "route_id,service_id,trip_id,trip_headsign,direction_id\n";
    std::string stop_times = "trip_id,arrival_time,departure_time,stop_id,stop_sequence,timepoint\n";
    std::set<std::string> trip_ids;
    std::map<std::string, std::pair<std::string, std::string>> termini; // line -> first termini pair seen
    int skipped = 0, merged_intermediate = 0;
    std::map<std::string, std::map<std::string, int>> dir_seen; // line -> DirectionRef -> 0/1
    std::set<std::string> lines_with_trips;
    for (const auto& j : m.journeys) {
        std::string line = canon_line(j.line);
        const Pattern* pattern = nullptr;
        if (const auto it = pattern_by_id.find(canon_pattern(j.pattern)); it != pattern_by_id.end()) pattern = it->second;
        if (!line_ids.count(line) && pattern) line = canon_line(pattern->line);
        if (!line_ids.count(line) && pattern && !pattern->route.empty())
            line = canon_line(m.route_line[canon_route(pattern->route)]);
        if (!line_ids.count(line) && !j.route.empty())
            line = canon_line(m.route_line[canon_route(j.route)]);
        if (line.empty() || !line_ids.count(line) || j.id.empty()) { ++skipped; continue; }
        std::string trip_id = j.id; // repeated journey id (versions): keep both, unique GTFS id
        for (int n = 2; !trip_ids.insert(trip_id).second; ++n) trip_id = j.id + "#" + std::to_string(n);
        // Passing times are only the orario/timepoint stops (official PDF
        // 175: Pavia, Certosa, Casarile, Binasco, Milano = 5), while the
        // JourneyPattern holds every stop of the itinerario (14). Taking
        // passing alone lost the intermediate real stops, so merge the
        // pattern segment between the first and last passing stop: that
        // segment bound never stretches a journey past the stops its own
        // passing times prove (Ovi 2026-12-30: 175 corse are whole-line,
        // NS included; no Binasco-Pavia tronco starting at Binasco).
        // A timing point the journey does not pass is NS (no stop) and is
        // not re-added; boarding=alighting=false points are not stops.
        struct SeqStop { std::string ssp; int arr, dep; bool timed; };
        std::vector<SeqStop> seq;
        if (!j.passing.empty()) {
            std::vector<Passing> passing = j.passing;
            std::stable_sort(passing.begin(), passing.end(),
                      [](const Passing& a, const Passing& b) { return a.order < b.order; });
            std::vector<SeqStop> timed;
            for (const auto& p : passing) {
                std::string ssp = p.point;
                if (const auto it = point_ssp.find(canon_point(ssp)); it != point_ssp.end()) ssp = it->second;
                ssp = canon_stop(ssp);
                const int arr = p.arr >= 0 ? p.arr + p.day_offset : -1;
                const int dep = p.dep >= 0 ? p.dep + p.day_offset : -1;
                if (!ssp.empty()) timed.push_back({ssp, arr, dep, true});
            }
            seq = timed;
            if (pattern && pattern->points.size() > timed.size() && timed.size() >= 2) {
                std::vector<int> at(timed.size(), -1); // pattern index of each passing stop
                std::size_t scan = 0;
                for (std::size_t i = 0; i < timed.size(); ++i)
                    for (std::size_t k = scan; k < pattern->points.size(); ++k)
                        if (pattern->points[k].ssp == timed[i].ssp) { at[i] = static_cast<int>(k); scan = k + 1; break; }
                if (std::all_of(at.begin(), at.end(), [](int k) { return k >= 0; })) {
                    std::vector<SeqStop> merged;
                    std::size_t next = 0;
                    for (int k = at.front(); k <= at.back(); ++k) {
                        const auto& pt = pattern->points[static_cast<std::size_t>(k)];
                        if (next < timed.size() && at[next] == k) { merged.push_back(timed[next++]); continue; }
                        if (pt.ssp.empty() || (!pt.boarding && !pt.alighting)) continue; // NS / not a stop
                        if (pt.timing_known && pt.timing) continue; // orario stop skipped by this corsa (NS)
                        merged.push_back({pt.ssp, -1, -1, false});
                    }
                    if (merged.size() > timed.size()) { seq = std::move(merged); ++merged_intermediate; }
                }
            }
        } else if (pattern && j.departure >= 0) {
            for (const auto& pt : pattern->points)
                if (!pt.ssp.empty() && (pt.boarding || pt.alighting))
                    seq.push_back({pt.ssp, j.departure, j.departure, seq.empty()});
        }
        if (seq.size() < 2) { ++skipped; continue; }
        const std::string svc = canon_service(j.day_type);
        const std::string service = service_ids.count(svc) ? svc : *service_ids.begin();
        std::string headsign;
        if (const Stop last = stop_of(seq.back().ssp); !last.name.empty()) headsign = last.name;
        // Direction: explicit DirectionRef wins (inbound/return = 1);
        // otherwise the reverse termini pair of the same line is direction 1,
        // so andata/ritorno both reach the preview instead of one pattern.
        const std::string dir_ref = lower_of(j.direction);
        int direction = (dir_ref.find("inbound") != std::string::npos || dir_ref.find("return") != std::string::npos ||
                         dir_ref.find("ritorno") != std::string::npos) ? 1 : 0;
        if (!dir_ref.empty() && dir_ref.find("outbound") == std::string::npos &&
            dir_ref.find("andata") == std::string::npos && direction == 0) {
            // opaque DirectionRef ids (Pavia: ...:Direction:1 / :2): first seen
            // of the line is 0, the other is 1, consistently.
            auto& seen = dir_seen[line];
            const auto it = seen.find(dir_ref);
            if (it != seen.end()) direction = it->second;
            else direction = seen[dir_ref] = seen.empty() ? 0 : 1;
        }
        if (direction == 0 && dir_ref.empty()) {
            const auto ends = std::pair<std::string, std::string>{seq.front().ssp, seq.back().ssp};
            const auto it = termini.find(line);
            if (it == termini.end()) termini[line] = ends;
            else if (it->second.first == ends.second && it->second.second == ends.first && ends.first != ends.second) direction = 1;
        }
        trips += csv_cell(line) + "," + csv_cell(service) + "," + csv_cell(trip_id) + "," + csv_cell(headsign) + "," + std::to_string(direction) + "\n";
        // Intermediate stops have no orario: interpolate between the
        // neighbouring timepoints (marked timepoint=0 in the GTFS), never
        // stamp them all with the previous timepoint's hour.
        for (std::size_t a = 0; a < seq.size();) {
            if (seq[a].arr >= 0 || seq[a].dep >= 0) { ++a; continue; }
            std::size_t b = a;
            while (b < seq.size() && seq[b].arr < 0 && seq[b].dep < 0) ++b;
            const int t0 = a > 0 ? (std::max)(seq[a - 1].arr, seq[a - 1].dep) : -1;
            const int t1 = b < seq.size() ? (seq[b].arr >= 0 ? seq[b].arr : seq[b].dep) : -1;
            for (std::size_t i = a; i < b; ++i) {
                const int t = t0 >= 0 && t1 > t0
                    ? t0 + static_cast<int>((t1 - t0) * static_cast<double>(i - a + 1) / static_cast<double>(b - a + 1))
                    : (std::max)(t0, t1);
                seq[i].arr = seq[i].dep = t;
            }
            a = b;
        }
        int last_time = j.departure >= 0 ? j.departure : 0;
        for (std::size_t i = 0; i < seq.size(); ++i) {
            add_stop(seq[i].ssp);
            int arr = seq[i].arr, dep = seq[i].dep;
            if (arr < 0) arr = dep >= 0 ? dep : last_time;
            if (dep < 0) dep = arr;
            if (arr < last_time && i > 0) arr = last_time; // keep times monotonic for the finder
            if (dep < arr) dep = arr;
            last_time = dep;
            stop_times += csv_cell(trip_id) + "," + gtfs_time(arr) + "," + gtfs_time(dep) + "," +
                          csv_cell(seq[i].ssp) + "," + std::to_string(i + 1) + "," + (seq[i].timed ? "1" : "0") + "\n";
        }
        ++out.trips;
        lines_with_trips.insert(line);
    }
    for (const auto& [lid, row] : route_rows) {
        if (!lines_with_trips.count(lid)) continue; // phantom line: no journeys, never list it
        routes += row;
        ++out.routes;
        if (!route_labels[lid].empty() && out.sample_routes.size() < 12) out.sample_routes.push_back(route_labels[lid]);
    }
    if (route_rows.size() > lines_with_trips.size())
        out.notes += std::to_string(route_rows.size() - lines_with_trips.size()) +
                     " lines without journeys left out; ";
    if (out.routes == 0 || out.trips == 0 || out.stops == 0) {
        out.error = tr_lit("El NeTEx se leyó, pero no trae líneas, viajes y paradas que se puedan usar.");
        return out;
    }
    if (skipped) out.notes += std::to_string(skipped) + " journeys without a line or times skipped; ";
    if (merged_intermediate) out.notes += std::to_string(merged_intermediate) +
        " journeys with their stops between timing points from the pattern; ";
    if (!stops_without_xy.empty())
        out.notes += std::to_string(stops_without_xy.size()) + " stops without a place; ";
    if (default_calendar || std::any_of(m.day_types.begin(), m.day_types.end(), [](const DayType& d) { return !d.known; })) out.notes += "calendar not complete, a default one used; ";
    out.notes += "no shapes: from stop to stop";
    const std::string feed_info =
        "feed_publisher_name,feed_publisher_url,feed_lang,feed_start_date,feed_end_date\n"
        "Feditor (from NeTEx),https://github.com/FelixAyram/Feditor-OMSI-2,en," + from + "," + to + "\n";
    // write the GTFS zip atomically through miniz (heap, then file)
    mz_zip_archive zip{};
    if (!mz_zip_writer_init_heap(&zip, 0, 1 << 20)) {
        out.error = tr_lit("No se pudo guardar el NeTEx convertido.");
        return out;
    }
    const std::pair<const char*, const std::string*> files[] = {
        {"agency.txt", &agency}, {"routes.txt", &routes}, {"stops.txt", &stops},
        {"trips.txt", &trips},   {"stop_times.txt", &stop_times}, {"calendar.txt", &calendar},
        {"calendar_dates.txt", &calendar_dates}, {"feed_info.txt", &feed_info},
    };
    bool ok = true;
    for (const auto& [name, body] : files)
        ok = ok && mz_zip_writer_add_mem(&zip, name, body->data(), body->size(), 6);
    void* heap = nullptr;
    std::size_t heap_size = 0;
    ok = ok && mz_zip_writer_finalize_heap_archive(&zip, &heap, &heap_size);
    if (ok) {
        std::error_code ec;
        fs::create_directories(gtfs_out.parent_path(), ec);
        fs::path part = gtfs_out;
        part += ".part";
        std::ofstream f(part, std::ios::binary);
        f.write(static_cast<const char*>(heap), static_cast<std::streamsize>(heap_size));
        f.flush();
        ok = static_cast<bool>(f);
        f.close();
        if (ok) {
            fs::rename(part, gtfs_out, ec);
            if (ec) { // Windows rename may refuse an existing target: only now replace it
                std::error_code ec2;
                fs::remove(gtfs_out, ec2);
                ec.clear();
                fs::rename(part, gtfs_out, ec);
            }
            ok = !ec && fs::exists(gtfs_out, ec);
        }
    }
    mz_zip_writer_end(&zip);
    if (!ok) {
        out.error = tr_lit("No se pudo guardar el NeTEx convertido.");
        return out;
    }
    out.gtfs_zip = gtfs_out;
    return out;
}

} // namespace omsi::routegen
