# ÇDTP eldiven prototipi

İki Tekerlekli Ev İçi Hasta Destek Robotu için giyilebilir komut prototipi. Eldivendeki IMU ölçümleri ESP32-C3 üzerinde işlenir ve ESP-NOW ile ikinci ESP32’ye aktarılır. Kumanda orantılıdır: eldiven `hız` ve `dönüş` değerlerini gönderir, ikisi de -100 ile 100 arasındadır. Hız pozitifse ileri, dönüş pozitifse sağa gidilir. Çapraz eğimde ikisi birlikte çıkar ve robot yay çizer. Paket ayrıca baskın yönü (DUR, İLERİ, GERİ, SOL, SAĞ) taşır.

Eğim, nötr duruştan ölçülen açıdan hesaplanır. 8° yarıçaplı dairesel ölü bölge içinde komut DUR’dur. Tam hız ileride 30°, geride 20°, tam dönüş 25° eğimde olur (`firmware/transmitter/config.h`). Nötr kalibrasyonu ve ölü bölge yön değişimlerini yönetir.

Alıcı komutu seri monitörde gösterir. DUR ve zaman aşımı, ilerideki robot entegrasyonunda hareket referansını sıfırlamalı. Robotun denge kontrolü bu referanstan bağımsız çalışır.

## Proje kayıtları

- [YTÜ teknik şartnamesi v14](docs/references/YTU_EEF_CDTP_Ev_Ici_Ilac_Tasima_Denge_Robotu_TR_v14.pdf) (§5.1 ve Ö2), robotun eldiven komutlarına en çok 2 saniyede tepki vermesini ve dört yön denemesinin her birinin eldivenden verilen DUR komutuyla tamamlanmasını ister.

## Tek ESP32 ile PC simülasyonu

İlk deneme zinciri IMU → eldivendeki ESP32 → USB veri kablosu → Windows COM portu → sanal robot. Windows uygulaması, eldivenin hesapladığı pitch ve roll açılarını derece cinsinden, hız ve dönüş yüzdesini ve baskın komutu gösterir. Sanal robot hıza göre ilerler, dönüşe göre yön değiştirir. İkisi birlikte gelirse yay çizer. DUR konumu ve yönü sabit tutar.

1. IMU modülünü SuperMini’ye bağla. `VCC` → `3V3`, `GND` ve `AD0` → `GND`, `SDA` → `GPIO5`, `SCL` → `GPIO7`. Eldivendeki normalde açık düğmeyi `GPIO6` ve `GND` arasına bağla. RGB LED ortak katotludur ve her bacağı 330 Ω dirençle bağlıdır: yeşil `GPIO3`, kırmızı `GPIO4`, mavi bağlı değil. Fiziksel bağlantılar [18 × 18 plaka çiziminde](output/pdf/CDTP-Eldiven-18x18.pdf) gösterilmiştir. Bu PDF’ler RGB LED’den önce çizildi ve iki ayrı LED gösteriyor, güncel bağlantı için yukarıdaki pin listesine bak.
2. ESP32’yi **veri taşıyan USB kablosuyla** tak. Windows Aygıt Yöneticisi’ndeki yeni COM portunu bul. Arduino Seri Monitörünü kapat.
3. Proje klasöründen PowerShell’de aşağıdaki SuperMini USB test profilini derleyip karta yükle. Kart hedefi `esp32:esp32:esp32c3:CDCOnBoot=cdc`. `$port` değerini kendi COM portuna göre değiştir.
4. İlk kurulumda `simulator\build.cmd` dosyasını çalıştır. Betik `simulator.cpp` ile birlikte `src\gesture.cpp` dosyasını da derler. Ardından `simulator\CDTP-Simulator.exe` dosyasını çift tıkla. **Yenile** ile port listesini güncelle, ESP32’nin COM portunu seç ve **Bağlan**’a bas. Uygulama **115200 baud, 8N1** kullanır. Komut satırından `simulator\CDTP-Simulator.exe --port COM7` verirsen uygulama o porta kendisi bağlanır ve başlar başlamaz nötrü kalibre eder. Pencere açılırken eldiveni nötr konumda tut.
5. Eldiveni takıp rahat nötr pozisyonda sabit tut. **Nötrü kalibre et** işlevi karta `c` yollar, eldivendeki düğmeye kısa basmakla aynı şeydir. Durum **Canlı veri** olduğunda eldiveni hareket ettir.

```powershell
$arduino = "$env:LOCALAPPDATA\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
$project = (Get-Location).Path
$board = 'esp32:esp32:esp32c3:CDCOnBoot=cdc'
$port = 'COM5'
$build = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("cdtp-usb-" + [guid]::NewGuid()))
$sketchbook = New-Item -ItemType Directory -Path (Join-Path $build.FullName 'sketchbook')
$previousData = $env:ARDUINO_DIRECTORIES_DATA
$previousUser = $env:ARDUINO_DIRECTORIES_USER
try {
    $env:ARDUINO_DIRECTORIES_DATA = "$env:LOCALAPPDATA\Arduino15"
    $env:ARDUINO_DIRECTORIES_USER = $sketchbook.FullName
    $output = Join-Path $build.FullName 'firmware'
    & $arduino compile --fqbn $board --library $project --build-property compiler.cpp.extra_flags=-DCDTP_USB_SIMULATOR=1 --output-dir $output firmware/transmitter
    if ($LASTEXITCODE -ne 0) { throw "USB profili derlenemedi" }
    & $arduino upload --fqbn $board --port $port --input-dir $output firmware/transmitter
    if ($LASTEXITCODE -ne 0) { throw "USB profili yüklenemedi" }
} finally {
    $env:ARDUINO_DIRECTORIES_DATA = $previousData
    $env:ARDUINO_DIRECTORIES_USER = $previousUser
}
```

USB profili yaklaşık 40 ms’de bir `CDTP2,sıra,durum,pitch,roll,komut,hız,dönüş` satırı gönderir. Ölçüm durumu 0 geçersiz, 1 kalibrasyon bekliyor, 2 hazır, 3 reddedilen ölçümde son geçerli sürüş tutuluyor anlamına gelir. Komutlar sırasıyla 0 DUR, 1 İLERİ, 2 GERİ, 3 SOL, 4 SAĞ. Hız ve dönüş -100..100 arasındadır ve komut bunların baskın yönüyle uyuşmalıdır. Uyuşmayan satır geçersiz sayılır. Öğretme sırasında ayrıca `CDTPCAL,adım,durum` satırları gelir. PC geçersiz satırda, bağlantı kesilince veya 350 ms boyunca geçerli satır gelmeyince DUR’a döner. Kabloyu yeniden takınca **Yenile** ve **Bağlan** ile bağlantıyı tekrar aç. Eski `CDTP1` satırları artık kabul edilmez.

Simülatör her bağlantıda `simulator\logs\` klasörüne `cdtp-YYYYMMDD-SSDDSS.csv` adlı bir oturum kaydı yazar. Kayıtta gelen her seri satır, gönderilen her komut ve PC milisaniyesi vardır. Bu klasör git’e girmez.

Geçici USB denemesinde, düğme `GPIO6` ile `GPIO2` arasındaysa derleme komutunda bayrakları `'compiler.cpp.extra_flags=-DCDTP_USB_SIMULATOR=1 -DCDTP_USB_BUTTON_GPIO2=1'` olarak ver. USB’yi takarken veya kartı sıfırlarken düğme bırakılmış olsun. Bu profilde GPIO2 yalnızca firmware başladıktan sonra düğmenin dönüş ucu olarak kullanılır.

Yönleri kendi el hareketlerine göre eşlemek için üç duruş öğretilir: **DUR** (nötr), **İLERİ** ve **SAĞ**. GERİ ve SOL bunların tersidir, ayrıca kaydedilmez. Simülatörde **Yönleri öğret** düğmesine bas, sonra ekrandaki düğmeyle sırayla üç duruşu kaydet. Her pozda yaklaşık bir saniye sabit dur, yönler arasında nötre dön. İLERİ ve SAĞ duruşları nötrden en az 12° uzak olmalı ve birbirinden en az 45° farklı yönde olmalı. Olmazsa kart duruşu reddeder ve tekrar kaydetmeni ister. Öğretilen iki eksen kartın kalıcı belleğine kaydedilir. Kartı yeniden başlattığında yalnızca nötr duruşu yeniden kalibre etmen yeterli. Eski sürümün dört yönlü kaydı (`directions-v1`) okunmaz, üç duruşu bir kez yeniden öğretmen gerekir. Aynı öğretme PC’siz de yapılabilir, bkz. “Düğme ve LED”.

`simulator\build.cmd` Windows uygulamasını Visual Studio C++ Build Tools ile yeniden derler. Ardından PowerShell’de donanımsız seri akış ve hareket testini çalıştırabilirsin:

```powershell
$test = Start-Process .\simulator\CDTP-Simulator.exe -ArgumentList '--self-test' -Wait -PassThru
if ($test.ExitCode -ne 0) { throw "Simülasyon testi başarısız: $($test.ExitCode)" }
```

ESP-NOW’lu iki kart denemesi için aşağıdaki varsayılan profili ve “İki kartla kablosuz deneme” bölümünü kullan.

## Düğme ve LED

Eldivende tek düğme (`GPIO6` ile `GND` arası) vardır ve PC olmadan her şey bununla yapılır.

- Kısa basış: nötrü kalibre eder. Öğretme sırasındaysa o anki duruşu kaydeder.
- 2 saniye basılı tutmak: DUR, İLERİ, SAĞ öğretmeyi başlatır. Öğretme sırasında yine 2 saniye basılı tutmak öğretmeyi iptal eder.

RGB LED’in anlamları (`transmitter.ino` içindeki `updateLeds` açıklamasıyla aynıdır):

| Durum | LED |
| --- | --- |
| Sensör hatası | Kırmızı, saniyede 4 yanıp söner |
| Nötr ölçülüyor, elini sabit tut | Kırmızı sabit |
| Nötr kalibrasyonu bekleniyor | Kırmızı, saniyede 1 yanıp söner |
| Hazır, DUR | Yeşil |
| Eldiven hareket komutu veriyor | Sarı (kırmızı ve yeşil birlikte) |

Öğretme sırasında renk sıradaki duruşu söyler: kırmızı DUR, yeşil İLERİ, sarı SAĞ. Saniyede 2 yanıp sönme düğmeye basmanı bekler, sabit yanma ölçüm alındığını (elini sabit tut) gösterir. Kırmızı ve yeşil dönüşümlü yanıyorsa duruş reddedilmiştir, aynı duruşu tekrar kaydetmek için düğmeye bas.

Düğmeyle kalibrasyon ve öğretme radyo profilinde de çalışır.

## IMU kalibrasyon sabitleri

Açılar 100 Hz’de jiroskop ve ivmeölçer birleştirilerek hesaplanır. Jiroskop açıyı el hareketi boyunca taşır, ivmeölçer yerçekimine doğru yavaşça düzeltir (`kFusionSeconds`, 0,5 s). İvme büyüklüğü 0,85 ile 1,15 g dışındaysa el hızlanıyordur ve ivmeölçere o anda güvenilmez.

Bu eldivendeki IMU modülü `WHO_AM_I` olarak `0x70` döndürüyor ve ivmeölçer sıfır noktası çok kaymış durumda, Z ekseninde yaklaşık -0,72 g. Düzeltme `firmware/transmitter/config.h` içinde sabit olarak durur:

- `kAccelOffsetCounts`: ivmeölçer sıfır kayması, ham sayım cinsinden (x, y, z), ±2 g aralığında 16384 sayım/g. Şu anki değer `{425, 3093, -11796}`.
- `kGyroBiasDps`: jiroskopun durağan değeri, derece/saniye (x, y, z). Şu anki değer `{4.29, -1.75, -1.81}`.

Değerler 2026-12-14’te alınan bir kayıttan uydurulmuştur. Kayıtta her yöne 90° eğim vardı. Bu sabitlerle durağan her örnek 0,99 ile 1,01 g okur. Sağlıklı bir modülde ivme değerleri `{0, 0, 0}` civarında olur.

Modülü değiştirirsen sabitleri yeniden uydur:

1. Kartta `r` komutuyla ham tanı çıktısını aç (seri monitörden, 115200 baud). Tekrar `r` kapatır. Satırlar `CDTPRAW,ax,ay,az,|g|,gx,gy,gz,pitch,roll` biçimindedir: ham ivme sayımları, düzeltilmiş ivme büyüklüğü, jiroskop hızı (deg/s, mevcut bias çıkarılmış) ve birleştirilmiş açılar. Simülatör bu satırları geçersiz kare sayar, bu yüzden bu iş için simülatörü değil seri monitörü kullan.
2. Eldiveni her eksen yukarı ve aşağı bakacak biçimde sabit tutarak çevir ve bir süre nötrde hareketsiz bırak.
3. Her ivme ekseninde ham değerin iki ucunun orta noktası yeni kaymadır. Yeni jiroskop bias değeri, hareketsizken görülen `gx, gy, gz` ortalaması ile mevcut bias değerinin toplamıdır, çünkü yazdırılan hız bias çıkarılmış hâldedir.
4. Değerleri `config.h`’ye yaz, vericiyi yeniden yükle ve durağan örneklerin yaklaşık 1,00 g okuduğunu `|g|` sütunundan doğrula.

## Derleme ve ilk kurulum

Arduino IDE ile gelen Arduino CLI ve ESP32 Arduino çekirdeğiyle, PowerShell'de proje klasöründen derle. İki kart da ESP32-C3 SuperMini’dir ve kart hedefi ikisi için de `esp32:esp32:esp32c3:CDCOnBoot=cdc`:

```powershell
$arduino = "$env:LOCALAPPDATA\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
$project = (Get-Location).Path
$board = 'esp32:esp32:esp32c3:CDCOnBoot=cdc'
$sketchbook = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("cdtp-arduino-" + [guid]::NewGuid()))
$previousData = $env:ARDUINO_DIRECTORIES_DATA
$previousUser = $env:ARDUINO_DIRECTORIES_USER
try {
    $env:ARDUINO_DIRECTORIES_DATA = "$env:LOCALAPPDATA\Arduino15"
    $env:ARDUINO_DIRECTORIES_USER = $sketchbook.FullName
    & $arduino compile --fqbn $board --library $project firmware/receiver
    if ($LASTEXITCODE -ne 0) { throw "Alıcı derlenemedi" }
    & $arduino compile --fqbn $board --library $project firmware/transmitter
    if ($LASTEXITCODE -ne 0) { throw "Verici derlenemedi" }
} finally {
    $env:ARDUINO_DIRECTORIES_DATA = $previousData
    $env:ARDUINO_DIRECTORIES_USER = $previousUser
}
```

Verici ve alıcıdaki `config.h` dosyasında `kPeerMac` değeri diğer kartın STA MAC adresidir, `kChannel` ikisinde de aynı olmalı. Şu an doldurulu değerler: eldiven `AC:EB:E6:6E:54:08`, alıcı `1C:DB:D4:D3:2B:F0`, kanal 6. Kartı değiştirirsen yeni MAC’i seri monitörde başlangıçta yazan `Transmitter STA MAC` ve `Receiver STA MAC` satırından oku. İki kart da Wi-Fi gönderim gücünü 8,5 dBm’e ayarlar. Seri monitörü 115200 baud aç. Vericiyi nötr konumda tutup düğmeye kısa bas veya seri monitörden `c` gönder.

Vericinin radyo profili, 2 saniyede bir `link delivered=.. failed=.. not_queued=.. channel=..` satırı yazar. `delivered` alıcı tarafından onaylanan, `failed` onaylanmayan kare sayısıdır.

## İki kartla kablosuz deneme

Eldivendeki verici ile ikinci bir ESP32-C3 alıcıyı kullanarak simülatörü kablosuz sürmek için alıcıyı panel bayrağıyla derle ve bilgisayara USB ile tak. Bu profilde alıcı kabul ettiği her kareyi `CDTP2` satırı olarak yazar ve okunabilir günlük satırlarını kapatır, çünkü simülatör başka her satırı geçersiz sayar. Radyo paketi pitch ve roll taşımadığı için bu satırlarda ikisi de 0’dır.

1. Vericiyi normal (radyo) profille, alıcıyı panel bayrağıyla yükle. `$port` değerlerini kendi COM portlarına göre değiştir.
2. Alıcıyı bilgisayara tak. Eldivene güç ver ve düğmeye kısa basarak nötrü kalibre et. Alıcı, vericiden gelen ilk DUR karesini görmeden hareket komutlarını kabul etmez.
3. `simulator\CDTP-Simulator.exe --port COM7` komutuyla simülatörü alıcının portuna bağla (port numarasını kendininkiyle değiştir). Bu profilde nötr kalibrasyonu ve öğretme eldivendeki düğmeyle yapılır. Alıcı seri komut okumaz: simülatördeki **Nötrü kalibre et** etkisizdir, **Yönleri öğret** kapalı kalır.

```powershell
$arduino = "$env:LOCALAPPDATA\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
$project = (Get-Location).Path
$board = 'esp32:esp32:esp32c3:CDCOnBoot=cdc'
$transmitterPort = 'COM5'
$receiverPort = 'COM7'
$sketchbook = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("cdtp-arduino-" + [guid]::NewGuid()))
$previousData = $env:ARDUINO_DIRECTORIES_DATA
$previousUser = $env:ARDUINO_DIRECTORIES_USER
try {
    $env:ARDUINO_DIRECTORIES_DATA = "$env:LOCALAPPDATA\Arduino15"
    $env:ARDUINO_DIRECTORIES_USER = $sketchbook.FullName
    & $arduino compile --fqbn $board --library $project --upload --port $transmitterPort firmware/transmitter
    if ($LASTEXITCODE -ne 0) { throw "Verici yüklenemedi" }
    & $arduino compile --fqbn $board --library $project --build-property compiler.cpp.extra_flags=-DCDTP_PANEL=1 --upload --port $receiverPort firmware/receiver
    if ($LASTEXITCODE -ne 0) { throw "Panel alıcısı yüklenemedi" }
} finally {
    $env:ARDUINO_DIRECTORIES_DATA = $previousData
    $env:ARDUINO_DIRECTORIES_USER = $previousUser
}
```

Panel bayrağı olmadan derlenen alıcı seri monitöre okunabilir satırlar yazar: hız veya dönüş en az 10 değiştiğinde, ya da komut değiştiğinde veya sıfıra gidip gelindiğinde `movement=FORWARD speed=.. turn=.. seq=.. sender_ms=.. rx_ms=..` biçiminde (komut adları STOP, FORWARD, BACKWARD, LEFT, RIGHT).

Menzil ve pille çalışma henüz denenmedi.
## Testler

Visual Studio x64 Native Tools komut ortamında proje klasöründen PowerShell aç. Derleme çıktıları geçici klasöre yazılır.

```powershell
$project = (Get-Location).Path
$build = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("cdtp-host-" + [guid]::NewGuid()))
Push-Location $build.FullName
try {
    cl /nologo /EHsc /W4 /WX /std:c++14 "/I$project\src" "$project\src\gesture.cpp" "$project\tests\gesture_test.cpp" /Fe:gesture_test.exe
    if ($LASTEXITCODE -ne 0) { throw "Yön testi derlenemedi" }
    .\gesture_test.exe
    if ($LASTEXITCODE -ne 0) { throw "Yön testi başarısız" }

    cl /nologo /EHsc /W4 /WX /std:c++14 "/I$project\src" "$project\src\gesture.cpp" "$project\tests\protocol_test.cpp" /Fe:protocol_test.exe
    if ($LASTEXITCODE -ne 0) { throw "Paket testi derlenemedi" }
    .\protocol_test.exe
    if ($LASTEXITCODE -ne 0) { throw "Paket testi başarısız" }
} finally {
    Pop-Location
}
```

Paket testi artık `src\gesture.cpp` dosyasını da ister, çünkü paket doğrulaması baskın yönü `TiltDriver::dominant` ile kontrol eder.

Kartlar hazır olduğunda eldiveni ileri, geri, sağ, sol ve çapraz eğimlerde dene. Alıcının veya simülatörün gösterdiği hızı, dönüşü ve tepki süresini kaydet. Yön işaretleri montaja göre ters çıkarsa vericide `kSwapPitchRoll`, `kPitchSign` ve `kRollSign` ile düzeltip tekrar nötr kalibrasyonu yap, ya da eldiveni öğretme ile yeniden eşle. Açılar jiroskop ve ivmeölçer birleştirmesiyle hesaplanır. Hareket sırasında sapmayı ayrıca ölçmek gerekiyor, bu henüz yapılmadı.

Alıcı hareket komutu gösterirken vericiyi kapat. Alıcının 300 ms yazılım zaman aşımıyla `movement=STOP speed=0 turn=0 reason=timeout` çıktısına döndüğünü doğrula. Yeniden bağlantıda önce nötr konuma dön, ardından yeni komut ver. Bu deneme seri çıktı üzerinden yapılır. Panel profilinde zaman aşımı satırı yazılmaz, simülatör 350 ms içinde veri gelmezse kendisi DUR’a döner.

Vericide bir I²C okuması kaybolursa son geçerli sürüş en çok 240 ms tutulur (`kHoldRejectedMs`), sonra DUR’a düşer. Bu süre alıcının 300 ms zaman aşımından kısadır.

## Belgeler ve ek araclar

- [Yonetim plani taslagi ve 13 haftalik duzenleme](docs/planning/)
- [Ders belgeleri, proje tanimi ve takvim](docs/references/)
- [Devre semalari](output/pdf/) ve [lehim gorselleri](output/png/). PDF semalar RGB LED'den once cizildi, iki ayri LED gosteriyor.
- [Gelistirme notlari](docs/dev-notes/) ve [tani kodlari](tools/diagnostics/): I2C tarama, ve `cdtp-pin-probe` ile hangi parcanin hangi GPIO'ya bagli oldugunu bulma (seri komutlar sketch'in basinda yazili).
- [Yonetim plani olusturma betigi](tools/plan-generator/): python-docx ile bu klasorden calistirilir.

GitHub kopyalarinda ogrenci numaralari ve imzalar cikartilmistir. Derleme ciktilari kaynaklardan yeniden olusturulur.
