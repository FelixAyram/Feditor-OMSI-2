// ---- What mod_coop and mod_phone ask of the modules of playing together (set in mod_online_play, mod_online_lobby and
// mod_online_phone, which come later). Without those three all is as it was.
    std::function<int(int, float&, float&, float&, float&)> online_stand = [](int, float&, float&, float&, float&) { return 0; }; // an avatar: 0 as it says, 1 here, 2 none (it drives)
    std::function<bool()> online_lobby = [] { return false; };  // drew the session's tab
    struct OnlinePage { // the phone's looks, for a page drawn by another module
        float fs = 16.f;
        ImU32 ink = 0, faint = 0, card = 0, soft = 0, accent = 0, bad = 0;
        ImFont *plain = nullptr, *strong = nullptr;
    };
    std::function<void(const OnlinePage&)> online_page = [](const OnlinePage&) {}; // the phone's Mensajes
    std::function<int()> online_unread = [] { return 0; };      // its counter; -1: there is no room nor talk
