// Part of street_look.cpp: how the rest of the world paints its streets, what it writes on them, and the few letters of
// China, Japan and Korea those words need, as strokes of a brush (word_ink's private characters, under ' ').

// ---- the letters ----
enum Brush : char { bGong = 1, bJiao, bZhuan, bYong, bChe, bZhuanOld, bBa, bSu, bBeo, bSeu, bJeon, bYongKo, bTing, bTo, bMa, bRe, bJeong, bJi, kBrushes };
constexpr BrushStroke kGong[] = {{4, 0.8f, 0.8f, 5}, {6, 0.8f, 9.2f, 5}, {5, 4.6f, 2.4f, 9}, {2.4f, 9, 8, 8.6f}, {6.6f, 6.6f, 8.6f, 9.6f}};
constexpr BrushStroke kJiao[] = {{5, 0.2f, 5, 1.8f}, {0.8f, 2.1f, 9.2f, 2.1f}, {3.4f, 3.2f, 1.4f, 5.2f}, {6.6f, 3.2f, 8.6f, 5.2f}, {7.2f, 4.8f, 4.6f, 8}, {4.6f, 8, 0.8f, 9.7f}, {2.8f, 4.8f, 5.4f, 8}, {5.4f, 8, 9.2f, 9.7f}};
constexpr BrushStroke kZhuan[] = {{1.6f, 1.7f, 8.4f, 1.7f}, {0.6f, 3.9f, 9.4f, 3.9f}, {4.8f, 0.3f, 3.2f, 6}, {3.2f, 6, 8, 6}, {8, 6, 5.6f, 8.2f}, {3.2f, 7.4f, 6.8f, 9.7f}};
constexpr BrushStroke kYong[] = {{1.8f, 0.8f, 1.8f, 7}, {1.8f, 7, 0.7f, 9.7f}, {1.8f, 0.8f, 8.8f, 0.8f}, {8.8f, 0.8f, 8.8f, 9.5f}, {8.8f, 9.5f, 7.4f, 9.4f}, {1.8f, 3.7f, 8.8f, 3.7f}, {1.8f, 6.5f, 8.8f, 6.5f}, {5.3f, 0.8f, 5.3f, 9.5f}};
constexpr BrushStroke kChe[] = {{0.9f, 1.5f, 9.1f, 1.5f}, {2, 3.1f, 8, 3.1f}, {2, 3.1f, 2, 6.5f}, {8, 3.1f, 8, 6.5f}, {2, 4.8f, 8, 4.8f}, {2, 6.5f, 8, 6.5f}, {0.5f, 8.1f, 9.5f, 8.1f}, {5, 0.2f, 5, 9.8f}};
constexpr BrushStroke kZhuanOld[] = {{1, 1.2f, 9, 1.2f}, {2.2f, 2.6f, 7.8f, 2.6f}, {2.2f, 2.6f, 2.2f, 5.2f}, {7.8f, 2.6f, 7.8f, 5.2f}, {2.2f, 3.9f, 7.8f, 3.9f}, {2.2f, 5.2f, 7.8f, 5.2f}, {5, 0.2f, 5, 5.2f}, {0.6f, 6.9f, 9.4f, 6.9f}, {7, 5.7f, 7, 9.6f}, {7, 9.6f, 5.6f, 9.4f}, {2.8f, 7.9f, 3.9f, 9.2f}};
constexpr BrushStroke kBa[] = {{3.4f, 2.8f, 0.8f, 8.8f}, {5.4f, 2.6f, 8.8f, 9}, {6.6f, 0.8f, 7.5f, 2.2f}, {8.4f, 0.3f, 9.3f, 1.7f}};
constexpr BrushStroke kSu[] = {{1.6f, 1.6f, 8, 1.6f}, {8, 1.6f, 6.2f, 5.2f}, {6.2f, 5.2f, 1, 9.3f}, {5.8f, 5.8f, 9, 9.3f}};
constexpr BrushStroke kBeo[] = {{1, 1, 1, 6.6f}, {4.8f, 1, 4.8f, 6.6f}, {1, 3.6f, 4.8f, 3.6f}, {1, 6.6f, 4.8f, 6.6f}, {6.2f, 4, 8.4f, 4}, {8.4f, 0.3f, 8.4f, 9.7f}};
constexpr BrushStroke kSeu[] = {{5, 0.8f, 1.4f, 5.6f}, {5, 1.6f, 8.6f, 5.6f}, {0.6f, 8, 9.4f, 8}};
constexpr BrushStroke kJeon[] = {{0.8f, 1, 5.4f, 1}, {3.1f, 1, 0.6f, 5}, {3.1f, 2.4f, 5.6f, 5}, {6.2f, 3, 8.5f, 3}, {8.5f, 0.3f, 8.5f, 6.2f}, {2, 6.6f, 2, 9.4f}, {2, 9.4f, 8.8f, 9.4f}};
constexpr BrushStroke kYongKo[] = {{5, 0.4f, 7, 1.9f}, {7, 1.9f, 5, 3.4f}, {5, 3.4f, 3, 1.9f}, {3, 1.9f, 5, 0.4f}, {3.6f, 4.1f, 3.6f, 5.5f}, {6.4f, 4.1f, 6.4f, 5.5f}, {0.6f, 5.6f, 9.4f, 5.6f}, {5, 6.7f, 7, 8.2f}, {7, 8.2f, 5, 9.7f}, {5, 9.7f, 3, 8.2f}, {3, 8.2f, 5, 6.7f}};
constexpr BrushStroke kTing[] = {{2.5f, 0.4f, 0.5f, 4}, {1.7f, 2.8f, 1.7f, 9.8f}, {6.4f, 0, 6.4f, 1.2f}, {3.4f, 1.4f, 9.5f, 1.4f}, {4.4f, 2.7f, 8.5f, 2.7f}, {4.4f, 2.7f, 4.4f, 4.2f}, {8.5f, 2.7f, 8.5f, 4.2f}, {4.4f, 4.2f, 8.5f, 4.2f}, {3.3f, 5.5f, 9.6f, 5.5f}, {3.3f, 5.5f, 3.3f, 6.5f}, {9.6f, 5.5f, 9.6f, 6.5f}, {4.3f, 7.1f, 8.8f, 7.1f}, {6.6f, 7.1f, 6.6f, 9.6f}, {6.6f, 9.6f, 5.3f, 9.4f}};
constexpr BrushStroke kTo[] = {{5, 0.6f, 5, 9}, {5, 4.2f, 8.6f, 4.2f}, {2.2f, 3.6f, 2.2f, 9}, {0.6f, 9.1f, 9.4f, 9.1f}};
constexpr BrushStroke kMa[] = {{1.2f, 2, 8.8f, 2}, {1.6f, 4.4f, 8.4f, 4.4f}, {5.2f, 0.3f, 5.2f, 7.6f}, {5.2f, 7.6f, 3.6f, 9.3f}, {3.6f, 9.3f, 1.7f, 8.2f}, {1.7f, 8.2f, 3.4f, 6.8f}, {3.4f, 6.8f, 5.8f, 7.2f}, {5.8f, 7.2f, 8.8f, 9.4f}};
constexpr BrushStroke kRe[] = {{2.6f, 0.4f, 2.6f, 9.8f}, {0.7f, 3, 3.8f, 2.6f}, {3.8f, 2.6f, 0.6f, 7.6f}, {2.6f, 5.2f, 5.2f, 2.7f}, {5.2f, 2.7f, 6.7f, 2.8f}, {6.7f, 2.8f, 6.4f, 7.8f}, {6.4f, 7.8f, 7.4f, 8.9f}, {7.4f, 8.9f, 9.4f, 7.4f}};
constexpr BrushStroke kJeong[] = {{0.8f, 0.8f, 5.4f, 0.8f}, {3.1f, 0.8f, 0.6f, 4.8f}, {3.1f, 2.2f, 5.6f, 4.8f}, {6.2f, 2.7f, 8.5f, 2.7f}, {8.5f, 0.2f, 8.5f, 5.6f}, {5.2f, 5.9f, 7.3f, 7.8f}, {7.3f, 7.8f, 5.2f, 9.7f}, {5.2f, 9.7f, 3.1f, 7.8f}, {3.1f, 7.8f, 5.2f, 5.9f}};
constexpr BrushStroke kJi[] = {{0.6f, 1.6f, 6, 1.6f}, {3.3f, 1.6f, 0.4f, 8.2f}, {3.3f, 4, 6.2f, 8.2f}, {8.5f, 0.3f, 8.5f, 9.7f}};
constexpr std::span<const BrushStroke> kBrush[kBrushes] = {{}, kGong, kJiao, kZhuan, kYong, kChe, kZhuanOld, kBa, kSu, kBeo, kSeu, kJeon, kYongKo, kTing, kTo, kMa, kRe, kJeong, kJi};

// ---- the words of a bus lane (RoadPaint keeps pointers to them) ----
constexpr char kGongJiao[] = {bGong, bJiao, 0}, kZhuanYong[] = {bZhuan, bYong, 0}, kGongChe[] = {bGong, bChe, 0}, kZhuanYongOld[] = {bZhuanOld, bYong, 0}, kBasu[] = {bBa, bSu, 0},
               kBeoseu[] = {bBeo, bSeu, 0}, kJeonYong[] = {bJeon, bYongKo, 0};

bool among(const std::string& cc, const char* list) { // "AR BO BR"
    const char* at = cc.size() == 2 ? std::strstr(list, cc.c_str()) : nullptr;
    return at && (at - list) % 3 == 0;
}
constexpr const char* kSpanishAmerica = "AR UY PY CL BO PE EC CO VE GT HN SV NI CR PA CU DO PR MX"; // ("SOLO BUS", between yellow lines)

// Whose paint a country uses, of those paint_of has: who drew its rules, or drew them first
std::string paints_like(const std::string& cc) {
    constexpr const char* kLike[][2] = {
        {"FR", "MC MA DZ TN SN CI ML BF NE TG BJ GN MR TD CF CM GA CG DJ MG KM RE GP MQ GF NC PF YT PM BL MF WF HT CD BI"},
        {"PL", "GE AM AZ KZ KG UZ TJ TM MN XK"},
        {"AU", "KE UG TZ ZM ZW MW NG GH SL GM BW NA LS SZ SS RW MU SC FJ WS TO VU SB KI TV NR CK JM TT BB BS GY LC VC GD AG DM KN BZ KY TC VG AI MS SH FK"},
        {"GB", "IM JE GG"},
        {"NL", "SR AW CW SX BQ"},
        {"US", "GU MP AS PW FM MH VI BM LR"},
        {"DE", "GL IS FO AX SJ"},
        {"ES", "GI GQ EH"},
        {"PT", "CV AO MZ GW ST TL"},
        {"IT", "VA"},
    };
    for (const auto& l : kLike)
        if (among(cc, l[1])) return l[0];
    return cc;
}
void world_paint(const std::string& cc, RoadPaint& p) {
    if (among(cc, kSpanishAmerica)) return;
    // where nothing is known: "BUS", as most of the world writes it, and white lines
    p.bus_near = "BUS", p.bus_far = "", p.bus_yellow = p.bus_red = false;
    p.dash = 3, p.gap = 5, p.mid_dash = 3, p.mid_gap = 5, p.quiet_mid = 0, p.main_mid = 1;
    if (among(cc, "CN KP MO")) {
        p.dash = 2, p.gap = 4, p.mid_dash = 4, p.mid_gap = 4, p.main_mid = 2, p.bus_yellow = true, p.worn = -1;
        if (cc == "CN") p.bus_near = kGongJiao, p.bus_far = kZhuanYong;
    } else if (cc == "TW") {
        p.dash = 4, p.gap = 8, p.mid_dash = 4, p.mid_gap = 8, p.main_mid = 2, p.edge_rank = 1, p.bus_near = kGongChe, p.bus_far = kZhuanYongOld;
    } else if (cc == "JP") { // (a line along the kerb of the smallest street)
        p.dash = 6, p.gap = 6, p.mid_dash = 6, p.mid_gap = 6, p.edge_rank = 0, p.bus_near = kZhuanYongOld, p.bus_far = kBasu, p.worn = -1;
    } else if (cc == "KR") {
        p.bus_near = kJeonYong, p.bus_far = kBeoseu, p.worn = -1;
    } else if (cc == "VN") {
        p.dash = 2, p.gap = 4, p.mid_dash = 2, p.mid_gap = 4, p.main_mid = 2;
    } else if (among(cc, "TH PH KH LA MM PG")) {
        p.dash = 3, p.gap = 9, p.mid_dash = 3, p.mid_gap = 9, p.main_mid = 2, p.edge_rank = cc == "TH" ? 1 : 2, p.worn = cc == "TH" ? 0 : 1;
        if (cc == "TH") p.bus_near = "LANE", p.bus_far = "BUS";
        if (cc == "PH") p.bus_near = "BUS", p.bus_far = "ONLY", p.bus_yellow = true;
    } else if (among(cc, "MY SG BN")) { // (yellow lines at the kerb, as Britain's)
        p.dash = 2, p.gap = 4, p.mid_dash = 2, p.mid_gap = 4, p.main_mid = 2, p.edge_rank = 3, p.kerb_yellow = 1, p.bus_near = "LANE", p.bus_far = "BUS", p.bus_yellow = cc == "SG";
        p.worn = cc == "SG" ? -1 : 0;
    } else if (cc == "ID") {
        p.main_mid = 2, p.bus_near = "BUSWAY", p.bus_yellow = p.bus_red = true, p.worn = 1;
    } else if (among(cc, "IN PK BD LK NP BT MV")) {
        p.main_mid = 2, p.bus_near = "LANE", p.bus_far = "BUS", p.worn = 1;
    } else if (among(cc, "AE SA QA KW BH OM")) {
        p.dash = 3, p.gap = 9, p.mid_dash = 3, p.mid_gap = 9, p.edge_rank = 1, p.bus_near = "ONLY", p.bus_far = "BUS", p.bus_red = cc == "AE", p.worn = -1;
    } else if (cc == "IL") {
        p.dash = 3, p.gap = 9, p.bus_yellow = true;
    } else if (among(cc, "EG SD LY YE SY IQ AF ET ER SO")) {
        p.worn = 1;
    }
}
