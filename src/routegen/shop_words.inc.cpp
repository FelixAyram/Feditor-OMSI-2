// Part of shop_fronts.cpp: what is written over a shop, by language: only its trade, as it is said there. In the order of Trade, without
// `plain` (nothing is written over it). A language followed by a country has only what is different there.

namespace omsi::routegen {
namespace {

struct Words {
    const char* lang;
    const char* all; // "|" between them
};
constexpr Words kWords[] = {
    {"es", "Farmacia|Panadería|Café|Restaurante|Bar|Almacén|Supermercado|Ropa|Calzados|Peluquería|Ferretería|Banco|Kiosco|Celulares|Librería|Muebles|Óptica|Florería|Taller mecánico|Comidas|Carnicería|Heladería|Lavandería|Regalos"},
    {"es-ES", "||||| Alimentación||Moda|||||Estanco|Móviles||||Floristería||Bocadillos||||"},
    {"es-MX", "|||| Cantina|Abarrotes||||Estética|Tlapalería||||Papelería|||||||||"},
    {"pt", "Farmácia|Pastelaria|Café|Restaurante|Bar|Mercearia|Supermercado|Roupa|Sapataria|Cabeleireiro|Ferragens|Banco|Tabacaria|Telemóveis|Livraria|Móveis|Óptica|Florista|Oficina auto|Snack-bar|Talho|Gelataria|Lavandaria|Presentes"},
    {"pt-BR", "|Padaria||||||Moda|Calçados||||Banca|Celulares|||Ótica|Floricultura|Auto center|Lanchonete|Açougue|Sorveteria|Lavanderia|"},
    {"en", "Pharmacy|Bakery|Café|Restaurant|Bar|Food & Wine|Supermarket|Fashion|Shoes|Hair Salon|Hardware|Bank|Newsagent|Phones|Bookshop|Furniture|Optician|Florist|Garage|Takeaway|Butcher|Ice Cream|Launderette|Gifts"},
    {"en-US", "|||||Grocery||Clothing|||||News|Cell Phones|Books||Optical|Flowers|Auto Repair|Burgers|Meats||Laundromat|"},
    {"en-IN", "Medical Store||||Juice Centre|General Store||Garments|Footwear||||Pan Shop|Mobile Shop|Book Stall||Opticals|Flowers|Auto Works|Fast Food|Meat Shop||Laundry|Gift Centre"},
    {"fr", "Pharmacie|Boulangerie|Café|Restaurant|Bar|Alimentation|Supermarché|Prêt-à-porter|Chaussures|Coiffure|Quincaillerie|Banque|Tabac|Téléphonie|Librairie|Meubles|Opticien|Fleurs|Garage|Sandwicherie|Boucherie|Glacier|Laverie|Cadeaux"},
    {"it", "Farmacia|Panificio|Caffè|Ristorante|Bar|Alimentari|Supermercato|Abbigliamento|Calzature|Parrucchiere|Ferramenta|Banca|Tabacchi|Telefonia|Libreria|Arredamenti|Ottica|Fiori|Autofficina|Pizza al taglio|Macelleria|Gelateria|Lavanderia|Regali"},
    {"de", "Apotheke|Bäckerei|Café|Restaurant|Bar|Lebensmittel|Supermarkt|Mode|Schuhe|Friseur|Eisenwaren|Bank|Kiosk|Handy-Shop|Buchhandlung|Möbel|Optiker|Blumen|Autowerkstatt|Imbiss|Metzgerei|Eiscafé|Reinigung|Geschenke"},
    {"nl", "Apotheek|Bakkerij|Café|Restaurant|Bar|Buurtwinkel|Supermarkt|Kleding|Schoenen|Kapper|IJzerwaren|Bank|Tabak|Telefoons|Boekhandel|Meubelen|Opticien|Bloemen|Garage|Snackbar|Slagerij|IJssalon|Wasserette|Cadeaus"},
    {"da", "Apotek|Bageri|Café|Restaurant|Bar|Købmand|Supermarked|Tøj|Sko|Frisør|Isenkram|Bank|Kiosk|Mobil|Boghandel|Møbler|Optiker|Blomster|Autoværksted|Grill|Slagter|Is|Vaskeri|Gaver"},
    {"sv", "Apotek|Bageri|Kafé|Restaurang|Bar|Livs|Matbutik|Kläder|Skor|Frisör|Järnhandel|Bank|Kiosk|Mobil|Bokhandel|Möbler|Optiker|Blommor|Bilverkstad|Grill|Kött|Glass|Kemtvätt|Presenter"},
    {"no", "Apotek|Bakeri|Kafé|Restaurant|Bar|Dagligvarer|Supermarked|Klær|Sko|Frisør|Jernvare|Bank|Kiosk|Mobil|Bokhandel|Møbler|Optiker|Blomster|Bilverksted|Gatekjøkken|Slakter|Is|Renseri|Gaver"},
    {"fi", "Apteekki|Leipomo|Kahvila|Ravintola|Baari|Ruokakauppa|Supermarket|Vaatteet|Kengät|Kampaamo|Rautakauppa|Pankki|Kioski|Puhelimet|Kirjakauppa|Huonekalut|Optikko|Kukkia|Autokorjaamo|Grilli|Lihakauppa|Jäätelö|Pesula|Lahjat"},
    {"pl", "Apteka|Piekarnia|Kawiarnia|Restauracja|Bar|Sklep spożywczy|Supermarket|Odzież|Obuwie|Fryzjer|Narzędzia|Bank|Kiosk|Telefony|Księgarnia|Meble|Optyk|Kwiaty|Auto serwis|Fast food|Mięso i wędliny|Lody|Pralnia|Upominki"},
    {"cs", "Lékárna|Pekařství|Kavárna|Restaurace|Bar|Potraviny|Supermarket|Oděvy|Obuv|Kadeřnictví|Železářství|Banka|Trafika|Mobily|Knihkupectví|Nábytek|Optika|Květiny|Autoservis|Občerstvení|Řeznictví|Zmrzlina|Prádelna|Dárky"},
    {"sk", "Lekáreň|Pekáreň|Kaviareň|Reštaurácia|Bar|Potraviny|Supermarket|Odevy|Obuv|Kaderníctvo|Železiarstvo|Banka|Trafika|Mobily|Kníhkupectvo|Nábytok|Optika|Kvety|Autoservis|Občerstvenie|Mäso|Zmrzlina|Práčovňa|Darčeky"},
    {"hu", "Gyógyszertár|Pékség|Kávézó|Étterem|Bár|Élelmiszer|Szupermarket|Ruházat|Cipő|Fodrászat|Vasbolt|Bank|Trafik|Mobiltelefon|Könyvesbolt|Bútor|Optika|Virág|Autószerviz|Büfé|Hentes|Fagylalt|Mosoda|Ajándék"},
    {"ro", "Farmacie|Brutărie|Cafenea|Restaurant|Bar|Alimentară|Supermarket|Îmbrăcăminte|Încălțăminte|Frizerie|Feronerie|Bancă|Chioșc|Telefoane|Librărie|Mobilă|Optică|Florărie|Service auto|Fast food|Carne|Înghețată|Spălătorie|Cadouri"},
    {"bg", "Аптека|Пекарна|Кафе|Ресторант|Бар|Храни|Супермаркет|Дрехи|Обувки|Фризьор|Железария|Банка|Вестници|Телефони|Книжарница|Мебели|Оптика|Цветя|Автосервиз|Закуски|Месо|Сладолед|Пералня|Подаръци"},
    {"ru", "Аптека|Булочная|Кафе|Ресторан|Бар|Продукты|Супермаркет|Одежда|Обувь|Парикмахерская|Хозтовары|Банк|Табак|Телефоны|Книги|Мебель|Оптика|Цветы|Автосервис|Закусочная|Мясо|Мороженое|Прачечная|Подарки"},
    {"uk", "Аптека|Пекарня|Кафе|Ресторан|Бар|Продукти|Супермаркет|Одяг|Взуття|Перукарня|Господарчі товари|Банк|Преса|Телефони|Книги|Меблі|Оптика|Квіти|Автосервіс|Закусочна|М'ясо|Морозиво|Пральня|Подарунки"},
    {"sr", "Apoteka|Pekara|Kafe|Restoran|Bar|Prodavnica|Supermarket|Odeća|Obuća|Frizer|Gvožđara|Banka|Trafika|Mobilni|Knjižara|Nameštaj|Optika|Cvećara|Auto servis|Brza hrana|Mesara|Sladoled|Perionica|Pokloni"},
    {"hr", "Ljekarna|Pekara|Caffe bar|Restoran|Bar|Mješovita roba|Supermarket|Odjeća|Obuća|Frizer|Željezarija|Banka|Kiosk|Mobiteli|Knjižara|Namještaj|Optika|Cvjećarna|Autoservis|Fast food|Mesnica|Sladoled|Praonica|Pokloni"},
    {"sl", "Lekarna|Pekarna|Kavarna|Restavracija|Bar|Živila|Supermarket|Oblačila|Obutev|Frizer|Železnina|Banka|Trafika|Telefoni|Knjigarna|Pohištvo|Optika|Cvetličarna|Avtoservis|Hitra hrana|Mesnica|Sladoled|Pralnica|Darila"},
    {"sq", "Farmaci|Furrë buke|Kafe|Restorant|Bar|Ushqimore|Supermarket|Veshje|Këpucë|Parukeri|Hidrosanitare|Bankë|Kioskë|Celularë|Librari|Mobilje|Optikë|Lule|Auto servis|Fast food|Mish|Akullore|Lavanteri|Dhurata"},
    {"lt", "Vaistinė|Kepykla|Kavinė|Restoranas|Baras|Maisto prekės|Prekybos centras|Drabužiai|Avalynė|Kirpykla|Ūkinės prekės|Bankas|Spauda|Telefonai|Knygynas|Baldai|Optika|Gėlės|Autoservisas|Užkandinė|Mėsa|Ledai|Skalbykla|Dovanos"},
    {"lv", "Aptieka|Maiznīca|Kafejnīca|Restorāns|Bārs|Pārtika|Lielveikals|Apģērbi|Apavi|Frizētava|Saimniecība|Banka|Prese|Telefoni|Grāmatas|Mēbeles|Optika|Ziedi|Autoserviss|Uzkodas|Gaļa|Saldējums|Veļas mazgātava|Dāvanas"},
    {"et", "Apteek|Pagariäri|Kohvik|Restoran|Baar|Toidupood|Supermarket|Riided|Jalatsid|Juuksur|Rauakaubad|Pank|Kiosk|Telefonid|Raamatud|Mööbel|Optika|Lilled|Autoteenindus|Kiirtoit|Lihapood|Jäätis|Pesumaja|Kingitused"},
    {"el", "Φαρμακείο|Φούρνος|Καφέ|Εστιατόριο|Μπαρ|Παντοπωλείο|Σούπερ μάρκετ|Ενδύματα|Υποδήματα|Κομμωτήριο|Σιδηρικά|Τράπεζα|Ψιλικά|Κινητά|Βιβλιοπωλείο|Έπιπλα|Οπτικά|Άνθη|Συνεργείο|Σουβλάκι|Κρεοπωλείο|Παγωτό|Καθαριστήριο|Δώρα"},
    {"tr", "Eczane|Fırın|Kafe|Lokanta|Bar|Market|Süpermarket|Giyim|Ayakkabı|Kuaför|Hırdavat|Banka|Büfe|Telefon|Kitabevi|Mobilya|Optik|Çiçekçi|Oto servis|Döner|Kasap|Dondurma|Kuru temizleme|Hediyelik"},
    {"az", "Aptek|Çörək|Kafe|Restoran|Bar|Market|Supermarket|Geyim|Ayaqqabı|Bərbər|Təsərrüfat|Bank|Köşk|Telefon|Kitab|Mebel|Optika|Güllər|Avto servis|Fast food|Ət|Dondurma|Camaşırxana|Hədiyyə"},
    {"ka", "აფთიაქი|საცხობი|კაფე|რესტორანი|ბარი|მარკეტი|სუპერმარკეტი|ტანსაცმელი|ფეხსაცმელი|სალონი|სამეურნეო|ბანკი|ჯიხური|ტელეფონები|წიგნები|ავეჯი|ოპტიკა|ყვავილები|ავტოსერვისი|სწრაფი კვება|ხორცი|ნაყინი|სამრეცხაო|საჩუქრები"},
    {"hy", "Դեղատուն|Հացատուն|Սրճարան|Ռեստորան|Բար|Մթերք|Սուպերմարկետ|Հագուստ|Կոշիկ|Վարսավիրանոց|Շինանյութ|Բանկ|Կրպակ|Հեռախոսներ|Գրքեր|Կահույք|Օպտիկա|Ծաղիկներ|Ավտոսերվիս|Արագ սնունդ|Միս|Պաղպաղակ|Լվացքատուն|Նվերներ"},
    {"ar", "صيدلية|مخبز|مقهى|مطعم|عصائر|بقالة|سوبرماركت|ملابس|أحذية|صالون حلاقة|عدد وأدوات|بنك|صحف|هواتف|مكتبة|مفروشات|بصريات|زهور|ورشة سيارات|وجبات سريعة|ملحمة|مثلجات|مغسلة|هدايا"},
    {"fa", "داروخانه|نانوایی|کافه|رستوران|آبمیوه|خواربار|سوپرمارکت|پوشاک|کفش|آرایشگاه|ابزارفروشی|بانک|روزنامه|موبایل|کتابفروشی|مبلمان|عینک|گل فروشی|تعمیرگاه|فست فود|قصابی|بستنی|خشکشویی|هدیه"},
    {"he", "בית מרקחת|מאפייה|בית קפה|מסעדה|בר|מכולת|סופרמרקט|אופנה|נעליים|מספרה|כלי עבודה|בנק|קיוסק|סלולר|ספרים|רהיטים|אופטיקה|פרחים|מוסך|פלאפל|אטליז|גלידה|מכבסה|מתנות"},
    {"th", "ร้านขายยา|เบเกอรี่|กาแฟ|ร้านอาหาร|บาร์|ร้านชำ|ซูเปอร์มาร์เก็ต|เสื้อผ้า|รองเท้า|ร้านตัดผม|วัสดุก่อสร้าง|ธนาคาร|หนังสือพิมพ์|มือถือ|ร้านหนังสือ|เฟอร์นิเจอร์|แว่นตา|ดอกไม้|อู่ซ่อมรถ|อาหารตามสั่ง|เนื้อสด|ไอศกรีม|ซักรีด|ของขวัญ"},
    {"vi", "Nhà thuốc|Bánh mì|Cà phê|Nhà hàng|Bia hơi|Tạp hóa|Siêu thị|Thời trang|Giày dép|Cắt tóc|Kim khí|Ngân hàng|Giải khát|Điện thoại|Nhà sách|Nội thất|Kính mắt|Hoa tươi|Sửa xe|Cơm - Phở|Thịt tươi|Kem|Giặt ủi|Quà tặng"},
    {"id", "Apotek|Toko Roti|Kopi|Rumah Makan|Kafe|Toko Kelontong|Swalayan|Busana|Sepatu|Salon|Toko Besi|Bank|Kios|Ponsel|Toko Buku|Mebel|Optik|Bunga|Bengkel|Warung Makan|Daging|Es Krim|Binatu|Kado"},
    {"ms", "Farmasi|Kedai Roti|Kopitiam|Restoran|Bar|Kedai Runcit|Pasar Raya|Pakaian|Kasut|Salon Rambut|Perkakasan|Bank|Kiosk|Telefon|Kedai Buku|Perabot|Cermin Mata|Bunga|Bengkel|Makanan Segera|Daging|Ais Krim|Dobi|Hadiah"},
    {"zh", "药店|面包房|咖啡|酒楼|酒吧|副食水果|超市|服装|鞋店|理发店|五金|银行|烟酒|手机|书店|家具|眼镜店|鲜花|汽车维修|面馆|鲜肉|冷饮|洗衣店|礼品"},
    {"zh-TW", "藥局|麵包店|咖啡|餐廳|酒吧|雜貨店|超市|服飾|鞋店|理髮|五金行|銀行|便利店|手機|書店|家具|眼鏡|花店|汽車修護|小吃|鮮肉|冰品|洗衣|禮品"},
    {"zh-HK", "藥房|||酒家||士多|超級市場|時裝|||五金||報紙|||傢俬|||汽車維修|茶餐廳|肉食|雪糕|洗衣|"},
    {"ja", "薬局|パン|喫茶|食堂|居酒屋|八百屋|スーパー|洋服|靴|美容室|金物|銀行|たばこ|携帯電話|書店|家具|メガネ|花|自動車整備|ラーメン|精肉|アイス|クリーニング|雑貨"},
    {"ko", "약국|베이커리|커피|식당|호프|식품|슈퍼마켓|의류|신발|미용실|철물|은행|편의점|휴대폰|서점|가구|안경|꽃집|카센터|분식|정육점|아이스크림|세탁|선물"},
};
// The languages on the signs, where it is not English
constexpr std::pair<const char*, const char*> kSpoken[] = {
    {"AR", "es"}, {"UY", "es"}, {"PY", "es"}, {"CL", "es"}, {"BO", "es"}, {"PE", "es"}, {"EC", "es"}, {"CO", "es"}, {"VE", "es"}, {"CR", "es"}, {"PA", "es"}, {"CU", "es"}, {"DO", "es"}, {"PR", "es"}, {"GQ", "es-ES"},
    {"MX", "es-MX"}, {"GT", "es-MX"}, {"HN", "es-MX"}, {"SV", "es-MX"}, {"NI", "es-MX"}, {"ES", "es-ES"}, {"AD", "es-ES"}, {"PT", "pt"}, {"BR", "pt-BR"}, {"AO", "pt"}, {"MZ", "pt"}, {"CV", "pt"}, {"GW", "pt"}, {"ST", "pt"},
    {"US", "en-US"}, {"CA", "en-US"}, {"IN", "en-IN"}, {"PK", "en-IN"}, {"BD", "en-IN"}, {"LK", "en-IN"}, {"NP", "en-IN"}, {"PH", "en-US"},
    {"FR", "fr"}, {"LU", "fr"}, {"MC", "fr"}, {"SN", "fr"}, {"CI", "fr"}, {"ML", "fr"}, {"BF", "fr"}, {"NE", "fr"}, {"TG", "fr"}, {"BJ", "fr"}, {"CM", "fr"}, {"GA", "fr"}, {"CG", "fr"}, {"CD", "fr"}, {"CF", "fr"}, {"TD", "fr"}, {"GN", "fr"}, {"MG", "fr"}, {"HT", "fr"}, {"DJ", "fr"}, {"BI", "fr"}, {"NC", "fr"}, {"PF", "fr"}, {"RE", "fr"}, {"GP", "fr"}, {"MQ", "fr"},
    {"IT", "it"}, {"SM", "it"}, {"VA", "it"}, {"DE", "de"}, {"AT", "de"}, {"CH", "de"}, {"LI", "de"}, {"NL", "nl"}, {"BE", "nl"}, {"SR", "nl"}, {"CW", "nl"}, {"AW", "nl"}, {"DK", "da"}, {"FO", "da"}, {"GL", "da"}, {"SE", "sv"}, {"NO", "no"}, {"IS", "no"}, {"FI", "fi"},
    {"PL", "pl"}, {"CZ", "cs"}, {"SK", "sk"}, {"HU", "hu"}, {"RO", "ro"}, {"MD", "ro"}, {"BG", "bg"}, {"MK", "bg"}, {"RU", "ru"}, {"BY", "ru"}, {"KZ", "ru"}, {"KG", "ru"}, {"UZ", "ru"}, {"TJ", "ru"}, {"TM", "ru"}, {"MN", "ru"}, {"UA", "uk"}, {"RS", "sr"}, {"BA", "sr"}, {"ME", "sr"}, {"HR", "hr"}, {"SI", "sl"}, {"AL", "sq"}, {"XK", "sq"},
    {"LT", "lt"}, {"LV", "lv"}, {"EE", "et"}, {"GR", "el"}, {"CY", "el"}, {"TR", "tr"}, {"AZ", "az"}, {"GE", "ka"}, {"AM", "hy"}, {"IL", "he"}, {"IR", "fa"}, {"AF", "fa"},
    {"EG", "ar"}, {"LY", "ar"}, {"TN", "ar"}, {"DZ", "ar"}, {"MA", "ar"}, {"MR", "ar"}, {"SD", "ar"}, {"SA", "ar"}, {"AE", "ar"}, {"QA", "ar"}, {"KW", "ar"}, {"BH", "ar"}, {"OM", "ar"}, {"YE", "ar"}, {"JO", "ar"}, {"LB", "ar"}, {"SY", "ar"}, {"IQ", "ar"}, {"PS", "ar"},
    {"TH", "th"}, {"LA", "th"}, {"VN", "vi"}, {"ID", "id"}, {"MY", "ms"}, {"BN", "ms"}, {"CN", "zh"}, {"TW", "zh-TW"}, {"HK", "zh-HK"}, {"MO", "zh-HK"}, {"JP", "ja"}, {"KR", "ko"}, {"KP", "ko"}};

std::string word_in(const char* all, int i) {
    const char* p = all;
    for (; i > 0 && *p; ++p) i -= *p == '|';
    while (*p == ' ') ++p;
    const char* e = p;
    while (*e && *e != '|') ++e;
    return i > 0 ? std::string() : std::string(p, e);
}

} // namespace

std::string shop_language(const std::string& cc, double lat, double lon) {
    // (where two are spoken, by the part of the country)
    if (cc == "BE" && lat < 50.72) return "fr";
    if (cc == "CH") return lon < 7.1 ? "fr" : lat < 46.4 && lon > 8.3 && lon < 9.3 ? "it" : "de";
    if (cc == "CA" && lat > 45 && lon > -79.5 && lon < -64.5 && !(lon < -74.6 && lat < 45.46)) return "fr"; // (not Ottawa)
    if (cc == "IT" && lat > 46.3 && lon > 10.5 && lon < 12.3) return "de";
    for (const auto& [c, l] : kSpoken)
        if (cc == c) return l;
    return "en";
}

std::string shop_word(Trade t, const std::string& lang) {
    if (t <= Trade::plain || t >= Trade::count) return {};
    const auto look = [&](const std::string& l) {
        for (const Words& w : kWords)
            if (l == w.lang) return word_in(w.all, static_cast<int>(t) - 1);
        return std::string();
    };
    std::string s = look(lang);
    if (s.empty() && lang == "zh-HK") s = look("zh-TW");
    if (const auto dash = lang.find('-'); s.empty() && dash != std::string::npos) s = look(lang.substr(0, dash));
    return s.empty() ? look("en") : s;
}

} // namespace omsi::routegen
