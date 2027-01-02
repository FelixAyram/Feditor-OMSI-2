<div align="center">

<img src="docs/assets/logo.svg" alt="Feditor logosu" width="96">

# Feditor OMSI 2

**OMSI 2 haritasını düzenleyin ve aynı anda harita üzerinde bir otobüs sürün.**

[![release](https://img.shields.io/github/v/release/FelixAyram/Feditor-OMSI-2?style=flat-square&label=release&color=D9A650)](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest) [![downloads](https://img.shields.io/github/downloads/FelixAyram/Feditor-OMSI-2/total?style=flat-square&label=downloads&color=4c9a6a)](https://github.com/FelixAyram/Feditor-OMSI-2/releases) [![license](https://img.shields.io/badge/license-AGPL--3.0-2f6fb5?style=flat-square)](LICENSE) ![Windows](https://img.shields.io/badge/Windows-10%20%7C%2011-555?style=flat-square)

[English](README.md) · [Español](README.es.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Português](README.pt.md) · [Русский](README.ru.md) · [中文](README.zh.md) · [Italiano](README.it.md) · [Polski](README.pl.md) · [Čeština](README.cs.md) · [Magyar](README.hu.md) · [Nederlands](README.nl.md) · [Română](README.ro.md) · **Türkçe** · [Українська](README.uk.md) · [Lëtzebuergesch](README.lb.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

### [Windows için İndir](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)

<a href="https://felixayram.github.io/Feditor-OMSI-2/tr/#video"><img src="docs/assets/video/install-en-play.jpg" alt="Video: Feditor nasıl indirilir ve kurulur" width="640"></a>

**[▶ Video: Feditor nasıl indirilir ve kurulur](https://felixayram.github.io/Feditor-OMSI-2/tr/#video)**

[Web sitesi](https://felixayram.github.io/Feditor-OMSI-2/tr/) · [Discord](https://discord.gg/9TWQfXzUXG) · [WebDisk](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/) · [Kılavuzlar](https://felixayram.github.io/Feditor-OMSI-2/tr/#guides) · [Hata bildir](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [Destek](#support-feditor)

<img src="docs/assets/screens/hero.jpg" alt="Feditor penceresi: OMSI 2 oyunundan bir şehrin 3 boyutlu görünümü ve etrafındaki düzenleme panelleri." width="100%">

</div>

<div align="center">

<a id="help-keep-feditor-getting-better-for-everyone"></a>

### Feditor'nın herkes için daha iyi olmasına yardımcı olun ❤️

[![Ko-fi](https://img.shields.io/badge/Ko--fi-support-FF5E5B?style=for-the-badge&logo=kofi&logoColor=white)](https://ko-fi.com/feditor) [![Cafecito](https://img.shields.io/badge/Cafecito-Argentina-3E95FF?style=for-the-badge&logo=buymeacoffee&logoColor=white)](https://cafecito.app/feditor) [![PayPal](https://img.shields.io/badge/PayPal-donate-0070BA?style=for-the-badge&logo=paypal&logoColor=white)](https://www.paypal.com/paypalme/FeditorOMSI)

Feditor ücretsiz ve açık kaynaklıdır ve öyle kalmaya devam edecektir. Size saatlerce zaman kazandırıyorsa, bir kahve işinize devam etmenizi sağlar. [Yardımcı olmanın diğer yolları](#support-feditor)

<a id="top-supporters"></a>

### En Çok Destekleyenler

Feditor'yı ayakta tuttuğunuz için teşekkür ederiz:

| | Destekçi | Tutar | Proje / web |
|:---:|:---|---:|:---:|
| 🥇 | **Felix'in annesi** ❤️<br><sub>Claude Max için haha, Noel 2026</sub> | **100 USD** | Yok |
| 🥈 | **Hristofor**<br><sub>Ko-fi</sub> | **5 USD** | Yok |

</div>

> **Yeni: OMSI 2 ve Proton Bus arasında harita dönüştürme özelliği eklendi, her iki yönde de kullanılabilir.** OMSI haritanızı sokakları, otobüs hatları, durakları, insanları ve trafiğiyle birlikte Proton Bus Simulator'a aktarın veya bir Proton haritasını OMSI'ye aktarıp arazi yapısını düzenleyin. [Yeni özelliklere göz atın.](README.md#new-in-146)

Feditor, OMSI 2 için ücretsiz, açık kaynaklı bir harita düzenleyicisidir. Haritalarınızı oldukları gibi açar ve orijinal formatlarında kaydeder. Düzenleyici açıkken, kurulumunuzdaki bir otobüsü haritaya yerleştirebilir ve sürebilirsiniz: bir yolu hareket ettirin ve bir saniye sonra üzerinden geçin.

Reklam yok, hesap yok, ücretli sürüm yok. Windows 10 veya 11 ve OMSI 2'nin kendi kopyasına ihtiyacınız var. Tek resmi indirme yeri [Sürümler](https://github.com/FelixAyram/Feditor-OMSI-2/releases) sayfasıdır.

**Bu sayfada:** [1.50'deki Yenilikler](#new-in-150) · [Yapabilecekleriniz](#what-you-can-do) · [Kurulum](#download-and-install) · [Gereksinimler](#system-requirements) · [Kontroller](#controls) · [Performans](#performance-reaching-60-fps) · [SSS](#faq) · [Kaynak koddan derleme](#building-from-source)

---

<a id="new-in-150"></a>

## 1.50 sürümündeki yenilikler

- **Atölye.** Feditor'dan çıkmadan otobüs indir ve ürettiğin hatları paylaş. İlk otobüs bir hediye: doğal gazlı King Long XMQ6127G.
- **Android için Feditor.** Telefonuna kopyaladığın OMSI 2 dosyalarıyla haritaları aç, düzenle, oluştur ve sür.
- **Daha iyi sokaklar ve kavşaklar.** Şeritler birleşiyor, bordürler daha düzgün ve şeritleri kesen duvarlar çok daha az. Hazır bir haritaya hat ekle.
- **Yaşayan sokaklar.** Kuşlar, köpekler, yapraklar ve çöpler; havada duran insanlar da çok daha az.
- **3B Hong Kong.** Üretilen haritalarda Open3Dhk'nin gerçek binaları, KF8311'in katkısı.

<a id="new-in-149"></a>

## 1.49 sürümündeki yenilikler

- **Haritada senin hikâyen.** Yürü, telefondan iş al, araba ya da motosiklet çağır, taksi durdur ya da otobüse bin. Ev satın al, içeri gir, yemek yap, uyu ve odaları boya.
- **Daha iyi üretilen sokaklar.** Her sokak ölçülmüş tek bir genişlikte kalır, keskin virajlar uzun otobüslere yer bırakır ve Feditor durak ceplerini önerir: bir tıkla kabul edersin.
- **Kendi yapay zekânı bağla (MCP).** Harita, ev ya da ayrıntı yapabilir, fotoğraf çekip deneme sürüşü yapabilir. Varsayılan olarak kapalıdır, değişiklikler onayını bekler.
- **Birlikte çevrimiçi oyna (deneysel).** Yeni oturum ekranı ve telefon mesajları. Diğerinin otobüsü sende yoksa şeklini görürsün.
- **Harita ve otobüs dönüştür.** OMSI 2 ile Proton Bus arasında haritalar ve otobüsler, iki yönde.

<a id="new-in-148"></a>

## 1.48'de yeni

**Birkaç tıklamayla koca bir şehir.** Bir yer veya otobüs hattı seçin ve Feditor, OMSI 2 ve Proton Bus Simulator için açık verilerden sokaklarını, binalarını, istasyonlarını, dükkanlarını ve ulaşım araçlarını oluşturur.

- **Metro hatları:** Yeni haritalarda tüneller, istasyonlar, merdivenler ve platformda insanlar, ayrıca içinden geçen trenler yer alıyor.
- **Tren istasyonları:** çatılı ve isim levhalı platformlar, istasyon binası, hemzemin geçitler ve yaya alt geçitleri.
- **Dükkanlar, köşeler ve benzin istasyonları:** dükkan türüne göre vitrinler ve tenteler, masalar, büfeler ve posta kutuları; pompaları, aydınlatmalı tenteleri ve fiyat panoları bulunan, marka adı bulunmayan benzin istasyonları.
- **Sokaklar:** Geniş caddeler artık dar çizilmiyor; trafik ışıkları, duraklar ve sokak lambaları her ülkede kullanılanlara benziyor ve tramvay direkleri artık kavşakların ortasında durmuyor.
- **Arazi yapısı:** Avrupa dışındaki bölgelerde de topoğrafya, istinat duvarları, çitler ve yamaçlar.
- **Daha sonra devam edin:** Harita oluşturma işlemi yarıda kalırsa, Feditor'yı bir sonraki açışınızda devam edebilirsiniz. Haritayı genişletirken, birden fazla alanı seçmek için sürükleyin veya bir düğmeyle hepsini seçin.
- **Yardımcı (Araçlar menüsü):** "Bu sokağın her iki tarafına ağaç dik" veya "Bu şehir bloğunu evlerle doldur" yazın, haritadaki değişikliği görün ve uygulayın. İnternet bağlantısı olmadan, İngilizce, İspanyolca, Portekizce ve Almanca dillerinde çalışır.
- **Yapay Zeka (MCP) Bağlayın:** Kendi yapay zeka programınız haritaya bakabilir ve değişiklikler önerebilir. Siz açana kadar kapalıdır, yalnızca bilgisayarınızda çalışır ve aksi yönde izin vermediğiniz sürece her değişiklik "Uygula" düğmesine basılmasını bekler. Ctrl+Z tuş kombinasyonuyla eski haline geri döner.
- **Proton Bus ve OMSI oyunları arasında dönüştürülmüş otobüs modelleri, her iki yönde de:** Proton Bus penceresinde, "Otobüsler" sekmesinde. Her otobüsün ekranları ve bazı düğmeleri dönüştürülmemiştir. Başkası tarafından yapılmış bir otobüs modelini yayınlamadan önce yazardan izin isteyin.
- **Araç paketi (isteğe bağlı):** Artık 37 adet markasız araç mevcut; çöp kamyonları, ambulanslar, devriye araçları, taksiler ve bir çekici, ayrıca bir metro treni, bir tren, bir troleybüs ve bir otobüs-tramvay. L tuşu farları açar.
- **Camların üzerinde yağmur ve kar:** otobüs camlarında damlalar ve kar, onları temizleyen silecekler, buğulanan camlar ve caddenin yansımasını oluşturan su birikintileri.
- **Sürüş:** Otobüs artık olmayan çukurlara batmıyor veya harita yüklenirken zıplamıyor ve güzergahlar yönlere göre listeleniyor, güzergah varyantları ise ayrı olarak gösteriliyor.
- **Trafik:** Artık arabalar önünüzde kaybolmuyor, körüklü otobüslerin arka kısmına saygı gösteriyorlar ve kalabalık olduğunda editör daha az donup kalıyor.
- **Spline oluşturucu:** WASD kamera ile sonucu incelerken bir cadde veya pist modelleyin, geri alma ve yineleme özelliklerini kullanın. Bir nesnenin dokuları, kaydetmeden önce değiştirilebilir ve görülebilir.
- **Diğer alfabelerdeki işaretler:** Windows'un diline uymayan metinler olduğu gibi kaydedilir.
- **Vulkan'ı daha fazla kartta kullanma:** Feditor, kartınızın desteklediği sürümü otomatik olarak bulur ve kaydeder.

Araç paketi yüklendikten sonra, Feditor araçlarını OMSI 2 klasörlerinize kopyalar. Sizin dosyalarınızın hiçbirini değiştirmez. Önceki sürümlerle oluşturulan haritaların değişikliklerin görünmesi için güncellenmesi veya yeniden oluşturulması gerekir.

Önceki tüm sürümlere ait haberler [İngilizce README](README.md#new-in-147) dosyasında yer almaktadır.

<a id="what-you-can-do"></a>

## Yapabilecekleriniz

<a id="drive-a-bus-inside-the-editor"></a>

### Editörün içine otobüs sürün.

OMSI 2 kurulumunuzdaki herhangi bir otobüsü seçin, haritaya yerleştirin ve sürün — motor, şanzıman, sesler, fizik ve komut dosyaları dahil. Editör asla kapanmaz: otobüs çalışırken bir eğri seçin, bir nesneyi hareket ettirin veya günün saatini değiştirin.

- Otobüsün kendi kamera sisteminden **sürücü kabinine yerleştirilmiş OMSI kameraları**`.bus` (F1 tuşu: sürücü koltuğu; F2 tuşu: yolcu koltuğu; F3 tuşu: dış görünüm; F4 tuşu: haritanın serbest görünümü), fareyle baş çevirme, OMSI gibi hassas yakınlaştırma.
- openOMSI gibi oluşturulmuş, **çalışan aynalar.**
- **Gündüz ve gece**: farlar, iç aydınlatma ve gösterge paneli oyundaki gibi yanar.
- Durun, **F7** tuşuna basın , dışarı çıkın ve yürüyün; otobüsü diğer herhangi bir nesne gibi hareket ettirin; tekrar binmek için **F7 tuşuna tekrar basın.**
- **Otomatik sürücü**: Otobüsünüzü yolculuk boyunca, duraklarda, trafik ışıklarında ve her şeyde yapay zekanın sürmesine izin verin.

![Otobüs şoförünün koltuğundan trafikteki manzara; sol ayna arkadaki sokağı gösteriyor.](docs/assets/screens/cab-mirrors-traffic.jpg)

<p>
<img src="docs/assets/screens/cab-night.jpg" width="49%" alt="Otobüs şoförünün koltuğundan gece manzarası.">
<img src="docs/assets/screens/night-city.jpg" width="49%" alt="Gece vakti, ışıklandırılmış bir benzin istasyonunun yanında duran otobüs.">
</p>

<a id="watch-the-traffic-flow"></a>

### Trafik akışını izleyin.

Yapay zekâ kontrollü arabalar ve zaman çizelgeli otobüsler, editör açıkken haritada hareket eder: bir kavşağın, şeridin veya trafik ışığı programının çalışıp çalışmadığını hemen görürsünüz. Bir yapay zekâ kontrollü arabayı incelemek veya kaldırmak için tıklayın, park halindeki bir arabaya tıklayarak park yerini seçin, zaman çizelgeli herhangi bir otobüsü takip edin veya devralın.**Tools → AI buses (timetable)** Motosikletler, bisikletler ve elektrikli scooterlar aralarında dolaşıyor, arabalar ise sollama yaparak kaldırım kenarına park ediyor.

<a id="edit-roads-objects-and-paths"></a>

### Yolları, nesneleri ve patikaları düzenleyin.

- **Spline'lar (`.sli`)**: Yolları aletlerle hareket ettirin, döndürün, zincirleyin ve yeniden düzenleyin; her iki ucuna da eğim, yalpa ve çarpıklık verin; yukarıda çizilen araç ve yaya şeritlerine bakın.
- **Nesneler (`.sco`)**: Herhangi bir nesneyi seçerek ağlarını, dokularını ve LOD'larını görün; taşıyın, döndürün, kopyalayın, tüm kopyaları aynı anda değiştirin, önceden hazırlanmış nesneleri yerleştirin.
- **Yol düzenleyici**: Bir nesnenin yapay zeka yollarını canlı bir tel kafes görünümüyle yerinde düzenleyin; *AA,* şeritler arasındaki boşlukları otomatik olarak doldurur.
- **Rota okları** (**Araçlar → Güzergâh okları**): Oyunun oklarını bir rota boyunca yerleştirin, değiştirin veya kaldırın.
- Karolar, arazi, giriş noktaları, raylar ve zaman çizelgeleri, istasyonlar, sinyaller, otoparklar; orijinal OMSI 2 formatlarında geri alın (**Ctrl+Z**) ve kaydedin (**Ctrl+S ).**

![Yol eğrisini düzenleme: yan panelde gizmo, şerit okları ve eğrinin geometrisi](docs/assets/screens/spline-edit.jpg)

<p>
<img src="docs/assets/screens/object-selection.jpg" width="49%" alt="Editörde seçilen bir bina">
<img src="docs/assets/screens/timetable-tracks.jpg" width="49%" alt="Hatlar ve zaman çizelgesi paneli">
</p>

<a id="edit-a-bus-live-tools--edit-bus"></a>

### Otobüsü canlı olarak düzenleyin (Araçlar → Otobüsü düzenle)

Haritada bir otobüs simgesi varsa, açın...**Otobüs** Çalışırken sekmeyi açıp ayarlamalar yapın:

- **Kameralar**: Sürücü, yolcu ve dikiz aynası kameralarının her biri; konum, dönüş, görüş alanı, sapma, eğim. Birini seçin ve değiştirirken o kameradan bakın.
- **Çarpışma kutusu** ve **süspansiyon**: boyut ve merkez, kütle, ağırlık merkezi, her bir aks (yaylar, amortisörler, tekerlek boyutu, tahrikli aks). Kutu, kameralar ve tekerlekler otobüs üzerinde 3 boyutlu olarak çizilmiştir.
- **Araçlar**: 3D'de (veya listede) bir kamerayı veya ışığı tıklayın ve hareket ettirmek için X/Y/Z oklarını sürükleyin.
- **Sürücü, yolcu ve dikiz aynası kameraları ekleyin** ve ışıkları **yedekleyin** (kopya diğer tarafa gider).
- **Işıklar**: Modelin tüm ışıkları, 3 boyutlu olarak işaretlenmiş ve test etmek için açılıp kapatılabilir; taşınan ve yeni ışıklar `model.cfg` (bir nokta ile `.bak`) yazılır ve otobüs, bunları göstermek için eski yerine geri yerleştirilir.
- **Boyama yenileme**: Otobüsün dış kaplamasını listeden değiştirin; yeni boya ile tekrar yerine yerleştirilir.
- Çıkış yaptığınızda, güncelleme yapılıp yapılmayacağı sorulur `.bus`: önce bir `.bak` güncelleme yapılır, dosya kodlamasını ve satır sonlarını korur ve yalnızca değişen sayılar yeniden yazılır.

![Harita üzerinde otobüs düzenleme modu: çarpışma kutusu, akslar, kameralar ve modelin her bir ışığı 3 boyutlu olarak işaretlenmiştir.](docs/assets/screens/bus-editor-gizmos.jpg)

<p>
<img src="docs/assets/screens/bus-edit-mode.jpg" width="49%" alt="Otobüs düzenleme modu: kamera listesi, çarpışma kutusu ve süspansiyon">
<img src="docs/assets/screens/bus-camera-edit.jpg" width="49%" alt="Sürücü kamerasından bakarak düzenleme yaparken">
</p>

<a id="bus-picker-with-live-preview"></a>

### Canlı önizlemeli otobüs seçme aracı

openOMSI tarafından oluşturulan 3D önizleme ile tüm otobüslerinizi inceleyin, oyundaki gibi gruplandırılmış boyamalar ve her iki yarısı da bulunan mafsallı otobüsler.

![3D önizleme ve yeniden boyama listesi içeren otobüs seçici.](docs/assets/screens/bus-picker.jpg)

<a id="build-maps-together-co-op"></a>

### Birlikte haritalar oluşturun (iş birliği)

Birkaç kişi **aynı haritayı aynı anda**, her biri kendi bilgisayarında, LAN veya internet üzerinden (otomatik Cloudflare tüneli, port yönlendirmesi yok) düzenliyor. Yan panel → **Oturum** → **Oda oluştur** → **Davet et** → Kodu kopyalayın; arkadaşlar yapıştırın **Kodla katıl**.

<a id="spline-creator-build-your-own-roads"></a>

### Spline oluşturucu (kendi yollarınızı oluşturun)

Ayrı bir araç (**Araçlar → Spline oluşturucu** Yeni yol şeritlerini sıfırdan veya mevcut bir şeritten oluşturmak için `.sli`: kesiti 2 boyutlu olarak çizin, yolu oluştururken 3 boyutlu olarak görün, dokuları, şeritleri ve yolları atayın ve profilin OMSI ile eşleşmesi için yükseklik kılavuzlarını (kaldırım, yol yüzeyi) kullanın. Yüzlerce profil ve ağır 4K dokularla (arka planda yüklenirler) sorunsuz çalışır ve koyu, açık ve kahve temaları mevcuttur.

![Spline oluşturucu: 2B kesit, 3B önizleme ve profil listesi](docs/assets/screens/spline-creator.jpg)

<a id="google-3d-as-a-reference"></a>

### Google 3D referans olarak

Gerçek yerin 3 boyutlu binalarını, ağaçlarını ve arazisini (Google Earth gibi) indirin ve bunları karo ile hizalayarak gösterin, böylece haritalama yaparken gerçek sokakları ve binaları takip edebilirsiniz. Şeffaflık ve yükseklik ayarlanabilir, tek tıklamayla kaldırılabilir; haritaya hiçbir şey yazılmaz.

![Berlin-Spandau üzerindeki Google 3D binalar, haritanın eğri çizgileriyle hizalanmış halde.](docs/assets/screens/google-3d.jpg)

<a id="map-browser-and-merging-maps"></a>

### Harita tarayıcısı ve haritaları birleştirme

Editör doğrudan **harita tarayıcısına** açılır : resmi, karo sayısı ve Dünya Koordinatlarını kullanıp kullanmadığıyla birlikte kurulu her harita. Buradan OMSI'nin şablonundan yeni bir harita oluşturabilir veya **iki haritayı birleştirerek yeni bir harita oluşturabilirsiniz**.**Haritalar → Haritaları birleştir…** İkinci haritayı, yolları ve rayları olan bir karo önizlemesi üzerinde sürükleyip döndürün, mesafeyi ve üst üste binen karoları görün, köprü karolarını seçin (otomatik veya tıklayarak) ve yükseklikleri eşleştirin. Nesneler, eğriler, arazi, giriş noktaları, hatlar, turlar, geziler ve duraklar birleştirilir; orijinal haritalara dokunulmaz.

![Harita tarayıcısı: yüklü tüm haritalar, ayrıca Harita oluştur ve Haritaları birleştir seçenekleri.](docs/assets/screens/map-browser.jpg)

![Haritaları birleştirme: İkinci harita birinci haritanın yanına sürüklenip döndürülür, döşemeler ve yükseklik kontrolleri köprülenir.](docs/assets/screens/merge-maps.jpg)

<a id="and-more"></a>

### Ve daha fazlası

- **Yürüme modu** (**F7**): Haritada yürüyün. **Ctrl+F7,** nişangahla yaya olarak düzenleme yapar.
- **Hareket halindeyken Ctrl+Alt tuşlarına basarak hizala** (G): Nesne veya eğri, en yakın 3B köşe noktasına, kenara veya yüze hizalanır.
- Köprüler veya diğer yollar üzerine döşenen spline'lar için, **aşağıdaki spline'a hizalayın** ve **aşağıdaki yüzeye uydurun.**
- **Klasik haritalar için de havadan** fotoğraf ve Google 3D özelliği: editör, haritanın ilk kez nerede olduğunu soruyor.
- **Harita sıkıştırıcı**: Kullandığı her şeyle birlikte bir haritayı sıkıştırır; isteğe bağlı olarak temel oyunu ve Steam DLC'lerini dışarıda bırakır.
- 3D önizlemeli, `.o3d` ağ düzenleyicili, SLI → `.sco` pişirme özellikli **spline oluşturucu.**
- **DirectX 12, Vulkan veya OpenGL** ve 2 çekirdekli / 4 GB bilgisayarlar için **dizüstü bilgisayar modu.**
- **Islak yollar**: Yağmur yağdığında asfalt, kaldırım taşları ve kaldırımlar koyulaşır ve gökyüzünü, güneşi ve sokak lambalarını yansıtır; yağmur durduğunda ise yavaşça kururlar.
- Editörün içinde **Street View.**
- Gökyüzü, hava durumu, mevsimler, sis ve kademeli gölgeler; **otomatik güncelleme**.

![Araçlar menüsü](docs/assets/screens/tools-menu.jpg)

<a id="why-feditor"></a>

## Feditor Neden?

| | Feditor OMSI 2 | Orijinal OMSI 2 editörü |
|---|---|---|
| Fiyat | **Ücretsiz** | Oyunla birlikte geliyor. |
| Otobüs sürerken aynı anda video düzenleyin. | **Evet**, openOMSI simülasyonu, sürücü koltuğu kameraları, aynalar. | Hayır (sadece oyunda) |
| Yapay zeka trafiği düzenleme sırasında | **Evet**: arabalar, park halindeki arabalar, tarifeli otobüsler | Hayır |
| Grafikler | DirectX 12, Vulkan veya OpenGL; kademeli gölgeler, MSAA, SMAA, sis, gökyüzü ve günün saati. | DirectX 9 |
| Düşük özellikli dizüstü bilgisayarlar | **Dizüstü bilgisayar modu**: 2 çekirdekli / 4 GB'lık bir bilgisayarda 60 fps hedefi. | — |
| Performans | Çoklu iş parçacıklı akış, 60 fps hedefi ve görünümde birden fazla kare. | Tek iş parçacığı |
| Ortak düzenleme | **Evet** (Yerel ağ veya internet) | Hayır |
| Haritayı yürüyerek inceleyin / yürüyerek düzenleyin | Evet | Hayır |
| Haritayı bağımlılıklarıyla birlikte paketleyin. | Evet, temel oyun/DLC içeriği olmadan. | Hayır |
| Açık kaynak | Evet (AGPL-3.0) | Hayır |

<a id="download-and-install"></a>

## İndir ve yükle

1. `Feditor-<version>.zip` Sürümlerden alın (kaynak kodundan değil) **[.](https://github.com/FelixAyram/Feditor-OMSI-2/releases/latest)**
2. Dosyayı yazma izniniz olan bir klasöre açın, örneğin `C:\Games\Feditor` (şundan kaçının `Program Files`).
3. Koşmak **`omsi_f4_viewer.exe`**.

Başka hiçbir şey yüklemenize gerek yok: zip dosyası Visual C++ çalışma ortamını, gölgelendiricileri, yazı tiplerini, spline oluşturucuyu ve kendi Python kodlarıyla birlikte harita paketleyicisini içerir. Bir haritayı kaydetmediğiniz sürece OMSI 2 kurulumunuza dokunulmaz.

Windows SmartScreen "Windows bilgisayarınızı korudu" diyorsa, **Daha fazla bilgi → Yine de çalıştır seçeneğine** tıklayın (ücretli sertifika ile imzalanmamış herhangi bir yeni programda bu durum yaşanır).

<a id="first-start"></a>

### İlk başlangıç

1. **OMSI 2 klasörünüzü** seçin (üzerinde `<script>` işareti bulunan klasör `Omsi.exe`). Bu klasör hafızada kalacak.
2. **Bir harita** ve bir **giriş noktası** seçin.
3. **Düzenle** veya **yalnızca görüntüle** seçeneklerinden birini seçin . **Ctrl+S** ile kaydedin.

İpucu: Düzenlemek istediğiniz haritayı düzenlemeden önce, haritanın klasörünü . dizinine kopyalayın `OMSI 2\maps`.

<a id="system-requirements"></a>

## Sistem gereksinimleri

> [!IMPORTANT]
> **Feditor, mütevazı bilgisayarlarda çalışır.** 4 GB RAM ve entegre grafik kartına (AMD A6-9220C / Radeon R5) sahip 2 çekirdekli bir dizüstü bilgisayar için tasarlanmış ve simüle edilmiştir. Bu tür bilgisayarlarda otomatik olarak **dizüstü bilgisayar moduna geçer.**

| | **Minimum** (dizüstü bilgisayar modu) | **Önerilen** | **İdeal** (büyük haritalar, sürüş, iş birliği modu) |
|---|---|---|---|
| **İşletim Sistemi** | Windows 10 64 bit | Windows 10 / 11 64-bit | Windows 11 64 bit |
| **CPU** | 2 çekirdek, 1.6 GHz (AMD A6 / Intel Celeron / Pentium) | 4 çekirdek (Ryzen 3 / Core i3 8. nesil) | 6+ çekirdek (Ryzen 5 / Core i5) |
| **RAM** | 4 GB | 8 GB | 16 GB |
| **GPU** | DirectX 11 sınıfı sürücü veya OpenGL 3.3 ile entegre (Radeon R5, Intel HD 4400+) | Vega 8–11 / Intel Iris Xe / GTX 750 Ti | GTX 1060 / RX 570 veya daha iyisi |
| **VRAM** | Paylaşıldı | 1 GB | 4 GB |
| **Disk** | 350 MB ücretsiz alan + OMSI 2'niz | SSD | SSD |
| **Ekran** | 1366×768 | 1920×1080 | 1920×1080 veya daha fazlası |
| **Beklenen performans** | ~60 fps, 300 m görüş açısı, gölge yok | Gölgeler dahil 60 fps, 1-2 km görüş mesafesi | Her şey açıkken 60+ fps |

- **OMSI 2'nin** (Steam veya başka bir sürüm) kurulu olması her zaman gereklidir: OMSI 2 dosyaları dahil değildir.
- **Grafik arka uçları** — Feditor otomatik olarak birini seçer ve başarısız olursa bir sonrakini dener: **DirectX 12** (herhangi bir DirectX 11 sınıfı GPU: NVIDIA GTX 400+, AMD HD 7000 / RX, Intel HD 4400+) → **Vulkan** (vkd3d-proton, Vulkan 1.1 sürücüleri veya daha yenisi) → **OpenGL 3.3+** → **WARP** (yazılım, GPU gerekmez). Birini zorlamak için şunu kullanın:**Grafikler** Başlatıcıdaki listeye veya şu seçeneğe bakın: `--gfx d3d12|vulkan|opengl|warp`.
- **Dizüstü bilgisayar modu,** ≤ 2 çekirdek veya ≤ 4,5 GB RAM (veya) ile açılır `FEDITOR_PERF=laptop`: gölge yok, 256 piksel dokular, 300 m'ye kadar görüş yarıçapı, keskin bir kullanıcı arayüzü ile %75 çözünürlükte çizilen 3B. Daha sonra herhangi bir değişiklik yaparsanız, ayarladığınız gibi kalır. Minimum özellik değerleri, gerçek bir A6'dan değil, bir simülasyondan (Vega 11 2 çekirdekle sınırlı) alınmıştır: [docs/GFX_BACKENDS.md](docs/GFX_BACKENDS.md) dosyasına bakın.
- İnternet bağlantısı yalnızca internet üzerinden iş birliği, Google 3D ve güncelleme kontrolü için gereklidir.

<a id="controls"></a>

## Kontroller

| Eylem | Klavye / fare |
|---|---|
| Kamerayı döndür | Orta düğme (tekerleğe basın) + sürükleyin |
| Yakınlaştırma | Sağ tuş + yukarı/aşağı sürükleme |
| Bir noktaya gidin | Yere sağ tıklayın. |
| Seç | Sol tıklama |
| Bir düğümü/nesneyi taşı | **G** veya alet okları |
| Geri Al / Kaydet | **Ctrl+Z** / **Ctrl+S** |
| Otobüs manzaraları | **F1** Sürücünün görünümü · **F2** Yolcunun görünümü · **F3** Dış görünüm · **F4** Harita görünümü · **Boşluk tuşu** Standart kamera |
| Sürüş sırasında yolları gizle | **Shift+F3** |
| Yürüme modu | **F7** |
| Yaya olarak düzenle | **Ctrl+F7** |
| Hikaye modunun telefonu | **Ctrl+T** |
| Tüm kısayollar | **Araçlar → Kısayollar…** |

<a id="performance-reaching-60-fps"></a>

## Performans: 60 fps'ye ulaşma

Daha düşük kaliteyi seçin **Ayarlar → Grafikler**: Her şeyi birden değiştirir ([tablo](README.md#one-settings-window)). İnce ayar yapmak için,**Ayarlar → Mesafe ve yükleme****Döşeme yarıçapını** azaltın (düzenleme için 1-2, sürüş için 3-4) ve **minimum ekran boyutunu** artırın ;**Ayarlar → Grafikler****Görüntü işleme ölçeğini** ve **gölge mesafesini** düşürün ve az video belleğine sahip kartlarda **256 piksel doku sınırını kullanın. Daha az yapay zeka aracı kullanmak da yardımcı olur.****Ayarlar → Trafik ve otobüs**).

<a id="auto-update"></a>

## Otomatik güncelleme

Feditor başlatıldığında GitHub'da yeni bir sürüm olup olmadığını kontrol eder ve varsa, devam etmeden önce yüklemenizi ister (internet bağlantısı yoksa veya kurulum başarısız olursa, yine de açılır): indirir, dosyalarını değiştirir ve yeniden başlatır. Ayarlarınız ve haritalarınız etkilenmez. Kontrolü devre dışı bırakmak için . ayarını yapın `FEDITOR_NO_UPDATE_CHECK=1`.

<a id="user-counter"></a>

### Kullanıcı sayacı

1.41 sürümünden itibaren, Feditor'yı internet bağlantısıyla ilk kez açtığınızda, her Windows kullanıcısı için bir kez olmak üzere bu depodan küçük bir metin dosyası indirilir. GitHub, dosyanın kaç kez indirildiğini gösterir; bu da bana kaç kişinin kullandığını gösterir. Herhangi bir tanımlayıcı oluşturulmaz ve sizin, bilgisayarınız veya haritalarınız hakkında hiçbir bilgi gönderilmez; GitHub, güncellemeleri kontrol ederken olduğu gibi IP adresinizi görür. Sayıma dahil olmamak için, `FEDITOR_NO_COUNT=1` ilk kez açmadan önce ortam değişkenini ayarlayın.

<a id="faq"></a>

## SSS

**Ücretsiz mi?** Evet, ücretsiz, reklamsız, hesap gerektirmiyor, açık kaynak kodlu (AGPL-3.0). Ücretli sürümü yok.

**OMSI 2'ye ihtiyacım var mı?** Evet, Feditor OMSI 2 kurulumunuzu okur. OMSI içeriğini içermez veya indirmez.

**Düzenlenmiş haritalar OMSI 2'de hala çalışıyor mu?** Evet, Feditor orijinal formatları (`.map`, `.sli`, `.sco`, `global.cfg`…) kaydediyor.

**OMSI 2 editörünün yerini mi alıyor?** Tamamlayıcı nitelikte: ikisini de aynı haritada kullanabilirsiniz.

**Eski dizüstü bilgisayarımda çalışır mı?** Muhtemelen: [Sistem gereksinimlerine](#system-requirements) bakın . Dizüstü bilgisayar modu, 2 çekirdekli / 4 GB'lık bilgisayarlarda otomatik olarak açılır.

**Linux/Mac?** Resmi olarak değil (sadece Windows). Linux'ta Proton/Wine + VKD3D ile çalışabilir, ancak garanti verilmiyor.

**Ekran kartımda DirectX 12 yok.** DirectX 11 sınıfı kartlar çalışıyor. DirectX 12 başarısız olursa, Feditor önce Vulkan, sonra OpenGL, sonra da WARP ile yeniden başlatılıyor. Çalıştırılabilir dosyanın yanına `omsi_f4_viewer.exe --gfx d3d12|vulkan|opengl|warp`, `FEDITOR_GFX`, veya bir ekleyerek birini zorla etkinleştirebilirsiniz.`gfx_backend.txt`

**Virüs içeriyor mu? Hayır. Tüm kaynak kod burada ve zip dosyası da ondan oluşturuldu. Bazı antivirüs programları yeni, imzalanmamış programlara güvenmiyor; zip dosyasını** [VirusTotal'da](https://www.virustotal.com/) kontrol edebilirsiniz.

<a id="common-problems"></a>

## Sık karşılaşılan sorunlar

| Sorun | Düzelt |
|---|---|
| Başlamıyor / Hemen kapanıyor | **Her şeyi** (zip dosyasının içinden çalıştırmayın) yazma izniniz olan bir klasöre açın . exe dosyasının yanındaki `logfile.log` kutucuğu işaretleyin.`crash_report.txt` |
| Her seferinde OMSI 2 klasörünü istiyor. | Editörün klasörü yazılabilir olmalıdır (içinde olmamalıdır `Program Files`). |
| Gri nesneler | Doku yüklemesi hala devam ediyor: birkaç saniye bekleyin. |
| Düşük kare hızı | [Performans ayarlarına](#performance-reaching-60-fps) bakın ve GPU sürücülerinizi güncelleyin. |
| Bir arkadaşım katılamıyor. | Kullanım **Online (internet)** Aynı ağda değilseniz, her ikinizin de ağ erişimine izin vermesi gerekir. |

Bir hata mı buldunuz? ile bir [sorun](https://github.com/FelixAyram/Feditor-OMSI-2/issues)`logfile.log` bildirin ve varsa `crash_report.txt`.

<a id="building-from-source"></a>

## Kaynak koddan derleme

[Visual Studio 2022 (veya Derleme Araçları) "C++ ile masaüstü geliştirme" eklentisi, CMake](https://cmake.org/) 3.24+, [vcpkg](https://github.com/microsoft/vcpkg) (x64-windows) ve şu paketler gereklidir : `glfw3` ve . Ayrıca openOMSI'yi derlemek için [Rust'a](https://rustup.rs/)`imgui[glfw-binding,dx12-binding,win32-binding]` ihtiyacınız var . Yayınlanmış zip dosyası için: Python 3 gereklidir .`pip install pyinstaller pygame moderngl Pillow`

```bat
git clone --recursive https://github.com/FelixAyram/Feditor-OMSI-2.git
cd Feditor-OMSI-2
set VCPKG_ROOT=C:\path\to\vcpkg
build.bat
```

`build.bat` Feditor'nın openOMSI'ye yaptığı değişiklikleri uygular (`patches/openOMSI-feditor.patch` bkz. [patches/README.md](patches/README.md)); bu değişiklikler olmadan oluşturulan DLL, yapay zeka trafiğini farklı şekilde yönlendirir. Program şu konumda yer alır `build\Release\omsi_f4_viewer.exe`: . Yayın sürümü için şunu çalıştırın `build_tools.ps1`, ardından `package_release.ps1` (oluşturur `dist\Feditor-<version>.zip`).

<a id="the-story-behind-feditor"></a>

## Feditor'nın hikayesi

Ben **Felix**, **Arjantinliyim**.

OMSI hayatımın büyük bir bölümünde benimleydi. Zor anlarda, sürücü kabinine binmek, geceleyin ön camda yağmurla bir rotada araç sürmek, her durakta durmak, kafamı toplamama ve nefes almama olanak sağlayan şeydi. Benim için asla "sadece bir oyun" olmadı: geri dönebileceğim bir yerdi.

Ve araba sürerken hep aynı şeyi istedim: **kendi haritalarımı oluşturmak**. Şehrimin sokakları, ezbere bildiğim çizgiler. Ama OMSI için harita yapmak zor; resmi editör eski, yavaş ve yaptığınız şeyi kapatıp oyunu açmadan test edemiyorsunuz. Harika fikirleri olan birçok insan ilk sokağı bitirmeden pes ediyor.

**Feditor, OMSI'nin bana verdiklerini geri verme yöntemim**: harita oluşturmayı herkes için daha kolay, daha hızlı ve daha eğlenceli hale getiren bir araç; editörü ilk kez açanlardan, bize çok şey vermiş deneyimli harita yapımcılarına kadar. Eğer bir kişinin daha hayalini kurduğu haritayı tamamlamasına yardımcı olursa, buna değmiş demektir.

<a id="thanks-and-inspiration"></a>

## Teşekkürler ve ilham

- **mmiki26** tarafından geliştirilen **[nEditor](https://neditor.eu/en)**, OMSI 2 için modern bir harita editörü ve **benim en büyük ilham kaynağım**. Arkasındaki emeğe tamamen hayranım: OMSI haritalamanın tekrar modern bir his verebileceğini gösterdi. OMSI 2 harita editörleri arıyorsanız, nEditor'ye de göz atın. Feditor bağımsız bir projedir, onunla ilişkili değildir.
- **[MR Software](https://www.omnibussimulator.de/)** (Marcel Kuhnt ve Rüdiger Hülsmann) - OMSI'yi yarattıkları ve bunca yıldır modifikasyona açık tuttukları için.
- **[openOMSI](https://github.com/openOMSI-org/openOMSI)** — OMSI 2 veri yolları ve haritaları için ücretsiz ve açık kaynaklı bir simülatör.
- **[openMapper](https://github.com/turbo-devv/openMapper)** — openOMSI için basit, açık kaynaklı bir harita düzenleyici.
- **[OpenAgus](https://github.com/agustinrichettajuan-collab/OpenAgus)**, Buenos Aires sokakları için birçok fikre sahip, openMapper tabanlı bir editör.
- Binlerce insanın içerik oluşturmasını mümkün kılan **Blender ve araçlar topluluğu :** **[Blender-O3D-IO](https://github.com/space928/Blender-O3D-IO-Public)**`.o3d` (space928, içe/ dışa aktarma `.sco` ve `.cfg`), **[Blender-OMSI-Exporter](https://github.com/Road-hog123/Blender-OMSI-Exporter)** (Road-hog123), **MichauSto** tarafından **geliştirilen O3D Model Dışa Aktarıcı** ve **[OMSI-Tools](https://github.com/pietr26/OMSI-Tools)** (pietr26).
- OMSI topluluğunun (OMSI WebDisk, strefa-omsi, Steam Workshop, İspanyolca konuşan topluluk ve daha birçokları) **her harita yapımcısı, modcusu, yeniden boyacısı ve testçisi : OMSI'nin hala hayatta olmasının sebebi sizsiniz.**

<a id="support-feditor"></a>

## Feditor'yı Destekleyin

Feditor ücretsizdir ve ücretsiz kalacaktır. Eğer size saatlerce süren çalışmadan tasarruf sağlıyorsa ve onu geliştirmeye devam etmeme yardımcı olmak istiyorsanız:

- **Cafecito (Arjantin, peso cinsinden):** [cafecito.app/feditor](https://cafecito.app/feditor)
- **Ko-fi (diğer ülkelerden):** [ko-fi.com/feditor](https://ko-fi.com/feditor)
- **PayPal:** [paypal.me/Feditor OMSI](https://www.paypal.com/paypalme/FeditorOMSI)
- **Binance:** [Binance uygulamasında açın](https://app.binance.com/uni-qr/Um8uXgfH) veya ilk kodu tarayın.
- **USDT, yalnızca BNB Smart Chain (BEP20) ağında:** `0xad7f264961124e760a873b073956458adb279020` (ikinci kod). Başka bir ağ üzerinden gönderilen coinler kaybolabilir.

<img src="docs/assets/donate-binance.png" width="160" alt="Binance QR kodu"> <img src="docs/assets/donate-usdt-bep20.png" width="160" alt="USDT BEP20 adres QR kodu">

Bağış yapmak isteğe bağlıdır ve hiçbir şeyin kilidini açmaz: herkes aynı düzenleyiciye sahip olur. Teşekkürler!

<a id="contact-and-suggestions"></a>

## İletişim ve öneriler

Fikirler, öneriler, eksikliğini hissettiğiniz bir özellik veya sadece merhaba demek için her şeyi okuyorum:

- **Discord:** [Feditor sunucusuna katılın](https://discord.gg/9TWQfXzUXG) — duyurular, yardım, öneriler ve haritalarınız.
- **OMSI WebDisk:** [Feditor'nın sayfası](https://reboot.omsi-webdisk.de/file/15875-feditor-omsi-2-free-open-source-map-editor/)
- **E-posta:** [felixayram33@gmail.com](mailto:felixayram33@gmail.com) (editörde de mevcut:**Yardım → Öneriler ve iletişim**)
- **Instagram:** [@feeliix.exe](https://www.instagram.com/feeliix.exe/)
- **LinkedIn:** [Felix Ayram](https://www.linkedin.com/in/felix-ayram-597a9642b/)
- **Hatalar:** Ekli dosyayla birlikte bir [sorun bildirimi](https://github.com/FelixAyram/Feditor-OMSI-2/issues)`logfile.log` oluşturun.

Feditor sizin için faydalıysa, GitHub'da bir yıldız vermeniz OMSI topluluğunun daha fazla üyesinin onu bulmasına yardımcı olur.

Trafikteki araçlar, [Daniel Zhabotinsky'nin](https://sketchfab.com/DanielZhabotinsky) ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)) Feditor için değiştirilmiş modellerine dayanmaktadır; tam liste şurada bulunmaktadır `assets/own_cars/creditos.txt`:.

<a id="license"></a>

## Lisans

**İsim, logo ve telif hakkı** yazara aittir ve yazar, kodu veya mantığını yeniden kullanmadan önce iletişime geçmenizi rica eder: bkz. `NOTICE.md` ve `AGENTS.md`.

Feditor, **GNU Affero Genel Kamu Lisansı v3.0** (bkz . ) kapsamında **ücretsiz bir yazılımdır**. Alt modül olarak openOMSI (AGPL-3.0) kullanır; üçüncü taraf bileşenler ve lisansları dosyasında listelenmiştir .`LICENSE``NOTICE.md`

OMSI ve OMSI 2, MR Software / Aerosoft'un ticari markalarıdır. Feditor, onlarla bağlantılı olmayan veya onlar tarafından desteklenmeyen bağımsız bir topluluk projesidir.

<div align="center">

Arjantin'de **Felix Ayram** ([@FelixAyram](https://github.com/FelixAyram)) tarafından yapılmıştır.

[Web sitesi](https://felixayram.github.io/Feditor-OMSI-2/) · [İndirmeler](https://github.com/FelixAyram/Feditor-OMSI-2/releases) · [Sorunlar](https://github.com/FelixAyram/Feditor-OMSI-2/issues) · [Discord](https://discord.gg/9TWQfXzUXG) · [Instagram](https://www.instagram.com/feeliix.exe/) · [LinkedIn](https://www.linkedin.com/in/felix-ayram-597a9642b/)

</div>
