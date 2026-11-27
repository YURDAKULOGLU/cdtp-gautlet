# ÇDTP eldiven prototipi

İki Tekerlekli Ev İçi Hasta Destek Robotu için giyilebilir komut prototipi. İlk sürüm, eldivendeki MPU6050 ölçümlerini ESP32 üzerinde beş komuta dönüştürür ve ESP-NOW ile ikinci ESP32’ye aktarır. Yönler ileri, geri, sol, sağ ve dur. Nötr kalibrasyonu ve giriş/çıkış eşikleri yön değişimlerini yönetir.

Alıcı komutu seri monitörde gösterir. DUR ve zaman aşımı, ilerideki robot entegrasyonunda hareket referansını sıfırlamalı. Robotun denge kontrolü bu referanstan bağımsız çalışır.

## Proje kayıtları

- [YTÜ teknik şartnamesi v14](docs/references/YTU_EEF_CDTP_Ev_Ici_Ilac_Tasima_Denge_Robotu_TR_v14.pdf) (§5.1 ve Ö2), robotun eldiven komutlarına en çok 2 saniyede tepki vermesini ve dört yön denemesinin her birinin eldivenden verilen DUR komutuyla tamamlanmasını ister.

## Tek ESP32 ile PC simülasyonu

İlk deneme zinciri MPU6050 → eldivendeki ESP32 → USB veri kablosu → Windows COM portu → sanal robot. Windows uygulaması, eldivenin hesapladığı pitch ve roll açılarını derece cinsinden ve sınıflandırdığı komutu gösterir. İleri ve geri robotu baktığı eksende yürütür. Sağ ve sol yerinde döndürür. DUR konumu ve yönü sabit tutar.

1. MPU6050’yi SuperMini’ye bağla. `VCC` → `3V3`, `GND` ve `AD0` → `GND`, `SDA` → `GPIO5`, `SCL` → `GPIO7`. Eldivendeki normalde açık kalibrasyon butonunu `GPIO6` ve `GND` arasına bağla. Bir kez basıp eli yaklaşık bir saniye nötr konumda sabit tut. Fiziksel bağlantılar [18 × 18 plaka çiziminde](output/pdf/CDTP-Eldiven-18x18.pdf) gösterilmiştir.
2. ESP32’yi **veri taşıyan USB kablosuyla** tak. Windows Aygıt Yöneticisi’ndeki yeni COM portunu bul ve doğru Arduino kart hedefini seç. Arduino Seri Monitörünü kapat.
3. Proje klasöründen PowerShell’de aşağıdaki SuperMini USB test profilini derleyip karta yükle. `$port` değerini kendi COM portuna göre değiştir.
4. Ilk kurulumda `simulator\build.cmd` dosyasini calistir. Ardindan `simulator\CDTP-Simulator.exe` dosyasını çift tıkla. **Yenile** ile port listesini güncelle, ESP32’nin COM portunu seç ve **Bağlan**’a bas. Uygulama **115200 baud, 8N1** kullanır.
5. Eldiveni takıp rahat nötr pozisyonda sabit tut. **Nötrü kalibre et** işlevi karta `c` yollar. Durum **Canlı veri** olduğunda eldiveni hareket ettir.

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

USB profili yaklaşık 40 ms’de bir `CDTP1,sıra,durum,pitch,roll,komut` satırı gönderir. Ölçüm durumu 0 geçersiz, 1 kalibrasyon bekliyor, 2 hazır anlamına gelir. Komutlar sırasıyla 0 DUR, 1 İLERİ, 2 GERİ, 3 SOL, 4 SAĞ. PC geçersiz satırda, bağlantı kesilince veya 350 ms boyunca geçerli satır gelmeyince DUR’a döner. Kabloyu yeniden takınca **Yenile** ve **Bağlan** ile bağlantıyı tekrar aç.

Geçici USB denemesinde, buton `GPIO6` ile `GPIO2` arasındaysa derleme komutunda bayrakları `'compiler.cpp.extra_flags=-DCDTP_USB_SIMULATOR=1 -DCDTP_USB_BUTTON_GPIO2=1'` olarak ver. USB’yi takarken veya kartı sıfırlarken buton bırakılmış olsun. Bu profilde GPIO2 yalnızca firmware başladıktan sonra butonun dönüş ucu olarak kullanılır.

Yönleri kendi el hareketlerine göre eşlemek için simülatörde **Yönleri öğret** düğmesine bas. **DUR**, **İLERİ**, **GERİ**, **SAĞ**, **SOL** pozlarını sırayla ekrandaki düğmeyle kaydet. Her pozda yaklaşık bir saniye sabit dur, yönler arasında nötre dön. Hareketleri belirgin ve birbirinden farklı tut. Dört yön kartın kalıcı belleğine birlikte kaydedilir. Kartı yeniden başlattığında yalnızca nötr duruşu yeniden kalibre etmen yeterli.

`simulator\build.cmd` Windows uygulamasını Visual Studio C++ Build Tools ile yeniden derler. Ardından PowerShell’de donanımsız seri akış ve hareket testini çalıştırabilirsin:

```powershell
$test = Start-Process .\simulator\CDTP-Simulator.exe -ArgumentList '--self-test' -Wait -PassThru
if ($test.ExitCode -ne 0) { throw "Simülasyon testi başarısız: $($test.ExitCode)" }
```

ESP-NOW’lu iki kart denemesi için aşağıdaki varsayılan profili kullan.

## Derleme ve ilk kurulum

Arduino IDE ile gelen Arduino CLI ve ESP32 Arduino çekirdeğiyle, PowerShell'de proje klasöründen derle:

```powershell
$arduino = "$env:LOCALAPPDATA\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
$project = (Get-Location).Path
$sketchbook = New-Item -ItemType Directory -Path (Join-Path $env:TEMP ("cdtp-arduino-" + [guid]::NewGuid()))
$previousData = $env:ARDUINO_DIRECTORIES_DATA
$previousUser = $env:ARDUINO_DIRECTORIES_USER
try {
    $env:ARDUINO_DIRECTORIES_DATA = "$env:LOCALAPPDATA\Arduino15"
    $env:ARDUINO_DIRECTORIES_USER = $sketchbook.FullName
    & $arduino compile --fqbn esp32:esp32:esp32 --library $project firmware/receiver
    if ($LASTEXITCODE -ne 0) { throw "Alıcı derlenemedi" }
    & $arduino compile --fqbn esp32:esp32:esp32c3:CDCOnBoot=cdc --library $project firmware/transmitter
    if ($LASTEXITCODE -ne 0) { throw "Verici derlenemedi" }
} finally {
    $env:ARDUINO_DIRECTORIES_DATA = $previousData
    $env:ARDUINO_DIRECTORIES_USER = $previousUser
}
```

Alıcı için verilen FQBN genel ESP32 profilidir. Yüklemeden önce alıcının kendi kart profilini seç. Verici ve alıcıdaki `config.h` dosyasında `kPeerMac` değerine diğer kartın seri monitörde yazdığı STA MAC adresini gir ve `kChannel` değerlerini eşitle. Seri monitörü 115200 baud aç. Vericiyi nötr konumda tutup kalibrasyon butonuna bas veya seri monitörden `c` gönder.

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

    cl /nologo /EHsc /W4 /WX /std:c++14 "/I$project\src" "$project\tests\protocol_test.cpp" /Fe:protocol_test.exe
    if ($LASTEXITCODE -ne 0) { throw "Paket testi derlenemedi" }
    .\protocol_test.exe
    if ($LASTEXITCODE -ne 0) { throw "Paket testi başarısız" }
} finally {
    Pop-Location
}
```

Kartlar hazır olduğunda eldiveni beş konuma getir. Alıcının seri çıktısındaki yönü ve tepki süresini kaydet. Yön işaretleri montaja göre ters çıkarsa vericide `kSwapPitchRoll`, `kPitchSign` ve `kRollSign` ile düzeltip tekrar nötr kalibrasyonu yap. Masaüstü prototipi açıları MPU6050’nin ivme verisinden hesaplar. Kart ve montaj seçimi netleşince hareket sırasında sapmayı ayrıca ölç.

Alıcı hareket komutu gösterirken vericiyi kapat. Alıcının 300 ms yazılım zaman aşımıyla `movement=STOP reason=timeout` çıktısına döndüğünü doğrula. Yeniden bağlantıda önce nötr konuma dön, ardından yeni komut ver. Bu deneme seri çıktı üzerinden yapılır.



## Belgeler ve ek araclar

- [Yonetim plani taslagi ve 13 haftalik duzenleme](docs/planning/)
- [Ders belgeleri, proje tanimi ve takvim](docs/references/)
- [Devre semalari](output/pdf/) ve [lehim gorselleri](output/png/)
- [Gelistirme notlari](docs/dev-notes/) ve [I2C tani kodu](tools/diagnostics/)
- [Yonetim plani olusturma betigi](tools/plan-generator/): python-docx ile bu klasorden calistirilir.

GitHub kopyalarinda ogrenci numaralari ve imzalar cikartilmistir. Derleme ciktilari kaynaklardan yeniden olusturulur.
