# Katalog Rekayasa Firmware ESP32 & Sistem Real-Time FreeRTOS

Dokumen ini merangkum 26 modul firmware sistem tertanam untuk mikrokontroler ESP32 DOIT DevKit V1 yang dibangun di atas kerangka Arduino dan kernel real-time FreeRTOS melalui PlatformIO. Cakupan rekayasa disusun secara progresif mulai dari inisialisasi serial dasar dan sinkronisasi lock-free RCU dual-core, multitasking periodik, komunikasi antrean, proteksi mutex dan semaphore, pengendalian software serta hardware timer berbasis ISR, eksperimen reproduksi hingga mitigasi deadlock dan priority inversion, pemrosesan pipeline audio serta radar dual-core, hingga konektivitas Bluetooth Low Energy (BLE) GATT Server dan jaringan Wi-Fi mesh berbasis `painlessMesh`. Setiap berkas kode sumber dipisahkan secara mandiri sesuai urutan katalog pada direktori [`src/esp32_freertos/`](src/esp32_freertos/) dan firmware aktif [`src/main.cpp`](src/main.cpp) sehingga dokumen ini tetap ringkas; peninjau dapat membuka setiap berkas C++ langsung melalui tautan pada masing-masing entri, serta mengompilasi modul mana pun melalui direktif `build_src_filter` pada [`platformio.ini`](platformio.ini).

## Daftar Isi

1. [Template Dasar Inisialisasi UART dan Verifikasi Identitas ESP32](#1-template-dasar-inisialisasi-uart-dan-verifikasi-identitas-esp32) ([`src/esp32_freertos/SerialIdentityTemplate.cpp`](src/esp32_freertos/SerialIdentityTemplate.cpp))
2. [Sistem Multitasking Dual-Core dengan Lock-Free RCU, Validasi CRC-16, dan Heap Watchdog](#2-sistem-multitasking-dual-core-dengan-lock-free-rcu-validasi-crc-16-dan-heap-watchdog) ([`src/esp32_freertos/DualCoreRcuWatchdog.cpp`](src/esp32_freertos/DualCoreRcuWatchdog.cpp))
3. [Multitasking FreeRTOS untuk Kendali LED Periodik dan Parser Validasi Suhu Serial](#3-multitasking-freertos-untuk-kendali-led-periodik-dan-parser-validasi-suhu-serial) ([`src/esp32_freertos/LedTempSerialParser.cpp`](src/esp32_freertos/LedTempSerialParser.cpp))
4. [Kendali Suhu Adaptif dan Indikator Status LED Dinamis Berbasis Inter-Task State](#4-kendali-suhu-adaptif-dan-indikator-status-led-dinamis-berbasis-inter-task-state) ([`src/esp32_freertos/AdaptiveTempLedController.cpp`](src/esp32_freertos/AdaptiveTempLedController.cpp))
5. [Simulasi Konveyor Multi-Stasiun dengan Pipeline Queue dan Mekanisme Emergency Stop](#5-simulasi-konveyor-multi-stasiun-dengan-pipeline-queue-dan-mekanisme-emergency-stop) ([`src/esp32_freertos/MultiStationConveyor.cpp`](src/esp32_freertos/MultiStationConveyor.cpp))
6. [Sistem Pemilah Paket Multi-Lengan Robotik dengan Pipeline Job-Result dan Mode Pause](#6-sistem-pemilah-paket-multi-lengan-robotik-dengan-pipeline-job-result-dan-mode-pause) ([`src/esp32_freertos/RoboticSortingPipeline.cpp`](src/esp32_freertos/RoboticSortingPipeline.cpp))
7. [Sistem Fusi Multi-Sensor Real-Time Berbasis FreeRTOS Mutex dan Deteksi Kestabilan](#7-sistem-fusi-multi-sensor-real-time-berbasis-freertos-mutex-dan-deteksi-kestabilan) ([`src/esp32_freertos/RealtimeSensorFusion.cpp`](src/esp32_freertos/RealtimeSensorFusion.cpp))
8. [Manajemen Alokasi Resource Pool Multi-Zona dengan Validasi Ownership dan Audit Ledger](#8-manajemen-alokasi-resource-pool-multi-zona-dengan-validasi-ownership-dan-audit-ledger) ([`src/esp32_freertos/MultiZoneResourcePool.cpp`](src/esp32_freertos/MultiZoneResourcePool.cpp))
9. [Sistem Kendali Gerbang Otomatis Cerdas dengan Handshake Binary Semaphore](#9-sistem-kendali-gerbang-otomatis-cerdas-dengan-handshake-binary-semaphore) ([`src/esp32_freertos/SmartGateHandshake.cpp`](src/esp32_freertos/SmartGateHandshake.cpp))
10. [Manajemen Stasiun Pengisian Daya Sepeda Listrik Berbasis Counting Semaphore](#10-manajemen-stasiun-pengisian-daya-sepeda-listrik-berbasis-counting-semaphore) ([`src/esp32_freertos/EvBikeChargingStation.cpp`](src/esp32_freertos/EvBikeChargingStation.cpp))
11. [Pengendali Slot Parkir Cerdas Berbasis FreeRTOS Software Timer dan FSM](#11-pengendali-slot-parkir-cerdas-berbasis-freertos-software-timer-dan-fsm) ([`src/esp32_freertos/SmartParkingTimerFsm.cpp`](src/esp32_freertos/SmartParkingTimerFsm.cpp))
12. [Sistem Kontrol Irigasi Otomatis Multi-Zona Berbasis Software Timer Non-Blocking](#12-sistem-kontrol-irigasi-otomatis-multi-zona-berbasis-software-timer-non-blocking) ([`src/esp32_freertos/MultiZoneIrrigationTimer.cpp`](src/esp32_freertos/MultiZoneIrrigationTimer.cpp))
13. [Komunikasi Inter-Task Pesan Teks dengan Kebijakan Drop-Oldest dan Bukti Pass-by-Value](#13-komunikasi-inter-task-pesan-teks-dengan-kebijakan-drop-oldest-dan-bukti-pass-by-value) ([`src/esp32_freertos/InterTaskMessageQueue.cpp`](src/esp32_freertos/InterTaskMessageQueue.cpp))
14. [Sistem Alarm Prioritas Gudang B3 dengan Queue Set, Hardware ISR MPSC, dan Static Memory Pool](#14-sistem-alarm-prioritas-gudang-b3-dengan-queue-set-hardware-isr-mpsc-dan-static-memory-pool) ([`src/esp32_freertos/HazmatAlarmQueueSetPool.cpp`](src/esp32_freertos/HazmatAlarmQueueSetPool.cpp))
15. [Pipeline Pemrosesan Data Sensor Tiga Tahap Berbasis Queue Pointer dan Manajemen Heap Aman](#15-pipeline-pemrosesan-data-sensor-tiga-tahap-berbasis-queue-pointer-dan-manajemen-heap-aman) ([`src/esp32_freertos/ThreeStageSensorPipeline.cpp`](src/esp32_freertos/ThreeStageSensorPipeline.cpp))
16. [Monitoring Reaktor Industri Terdistribusi Berbasis Dual Hardware Timer ISR dan Multi-Core](#16-monitoring-reaktor-industri-terdistribusi-berbasis-dual-hardware-timer-isr-dan-multi-core) ([`src/esp32_freertos/ReactorMonitorHwTimer.cpp`](src/esp32_freertos/ReactorMonitorHwTimer.cpp))
17. [Sistem Deteksi Pola Ketukan Rahasia Berbasis Hardware Timer, Debouncing ISR, dan FSM](#17-sistem-deteksi-pola-ketukan-rahasia-berbasis-hardware-timer-debouncing-isr-dan-fsm) ([`src/esp32_freertos/SecretKnockPatternFsm.cpp`](src/esp32_freertos/SecretKnockPatternFsm.cpp))
18. [Simulasi Reproduksi Deadlock Operator Stasiun Luar Angkasa dengan Watchdog Detector](#18-simulasi-reproduksi-deadlock-operator-stasiun-luar-angkasa-dengan-watchdog-detector) ([`src/esp32_freertos/SpacePhilosophersDeadlock.cpp`](src/esp32_freertos/SpacePhilosophersDeadlock.cpp))
19. [Solusi Pencegahan Deadlock Menggunakan Pengurutan Hirarki Resource Global](#19-solusi-pencegahan-deadlock-menggunakan-pengurutan-hirarki-resource-global) ([`src/esp32_freertos/ResourceHierarchyPrevention.cpp`](src/esp32_freertos/ResourceHierarchyPrevention.cpp))
20. [Sistem Transfer Perbankan Multi-Agent dengan Lock Ordering dan Verifikasi Invarian Saldo](#20-sistem-transfer-perbankan-multi-agent-dengan-lock-ordering-dan-verifikasi-invarian-saldo) ([`src/esp32_freertos/MultiAgentBankTransfer.cpp`](src/esp32_freertos/MultiAgentBankTransfer.cpp))
21. [Eksperimen Perbandingan Priority Inversion dan Priority Inheritance pada Sistem Avionik](#21-eksperimen-perbandingan-priority-inversion-dan-priority-inheritance-pada-sistem-avionik) ([`src/esp32_freertos/PriorityInversionExperiment.cpp`](src/esp32_freertos/PriorityInversionExperiment.cpp))
22. [Optimasi Mutex Hold-Time dan Analisis Budget Blocking Time pada Orkestrasi Real-Time](#22-optimasi-mutex-hold-time-dan-analisis-budget-blocking-time-pada-orkestrasi-real-time) ([`src/esp32_freertos/MutexHoldTimeOptimization.cpp`](src/esp32_freertos/MutexHoldTimeOptimization.cpp))
23. [Pipeline Audio Studio Podcast Live Dual-Core dengan Deteksi Clipping dan Statistik Jitter](#23-pipeline-audio-studio-podcast-live-dual-core-dengan-deteksi-clipping-dan-statistik-jitter) ([`src/esp32_freertos/DualCorePodcastAudioPipeline.cpp`](src/esp32_freertos/DualCorePodcastAudioPipeline.cpp))
24. [Sistem Radar Cuaca Dual-Core untuk Evaluasi Paralelisme Akuisisi dan Analisis Badai](#24-sistem-radar-cuaca-dual-core-untuk-evaluasi-paralelisme-akuisisi-dan-analisis-badai) ([`src/esp32_freertos/DualCoreWeatherRadar.cpp`](src/esp32_freertos/DualCoreWeatherRadar.cpp))
25. [Server Bluetooth Low Energy (BLE) GATT Dual-Characteristic dengan Command Parser dan Streaming Telemetri](#25-server-bluetooth-low-energy-ble-gatt-dual-characteristic-dengan-command-parser-dan-streaming-telemetri) ([`src/esp32_freertos/BleGattDualCharServer.cpp`](src/esp32_freertos/BleGattDualCharServer.cpp))
26. [Node Perantara Jaringan Mesh Wi-Fi (painlessMesh) Berbasis FreeRTOS Queue dan Mutex](#26-node-perantara-jaringan-mesh-wi-fi-painlessmesh-berbasis-freertos-queue-dan-mutex) ([`src/main.cpp`](src/main.cpp))

---

## 1. Template Dasar Inisialisasi UART dan Verifikasi Identitas ESP32

**Kode Sumber:** [`src/esp32_freertos/SerialIdentityTemplate.cpp`](src/esp32_freertos/SerialIdentityTemplate.cpp)

### Deskripsi Sistem

Modul ini berfungsi sebagai firmware baseline minimal pada platform ESP32 DOIT DevKit V1 untuk memverifikasi toolchain kompilasi PlatformIO, jalur unggah serial, serta sinkronisasi baud rate konsol UART sebelum kompleksitas penjadwalan FreeRTOS diperkenalkan. Pada fase `setup()`, periferal komunikasi serial diinisialisasi pada kecepatan 115200 bps dan langsung memancarkan string identitas pengembang ke monitor serial sebagai bukti bahwa mikrokontroler berhasil boot dengan konfigurasi clock yang benar.

Fungsi `loop()` dibiarkan kosong sehingga tidak ada beban siklus CPU tambahan maupun polling berulang setelah verifikasi boot selesai. Struktur ringkas ini menjadi fondasi dasar pengujian konektivitas hardware sebelum seluruh modul real-time multitasking dibangun di atas kernel FreeRTOS ESP-IDF.

---

## 2. Sistem Multitasking Dual-Core dengan Lock-Free RCU, Validasi CRC-16, dan Heap Watchdog

**Kode Sumber:** [`src/esp32_freertos/DualCoreRcuWatchdog.cpp`](src/esp32_freertos/DualCoreRcuWatchdog.cpp)

### Deskripsi Sistem

Modul ini merancang arsitektur pertukaran konfigurasi lintas inti pada ESP32 dual-core menggunakan mekanisme Read-Copy-Update (RCU) tanpa penguncian mutex untuk skenario Single-Producer Single-Consumer. Keberadaan dua inti CPU ditegakkan langsung pada waktu kompilasi melalui `static_assert(configNUM_CORES == CORE_NEEDED)`. Setiap paket konfigurasi direpresentasikan oleh struct `Buffer` yang memuat nomor urut `seqBuf`, nilai payload, serta checksum `crcBuf` hasil kalkulasi fungsi ROM perangkat keras `esp_rom_crc16_le`. Pointer menuju blok konfigurasi aktif dibagikan secara lock-free melalui `std::atomic<Buffer*> g_ActiveConfig` dengan pengurutan memori eksplisit `memory_order_release` saat publikasi dan `memory_order_acquire` saat pembacaan.

Empat task FreeRTOS dipetakan secara deterministik ke kedua inti prosesor melalui `xTaskCreatePinnedToCore`. `BuilderTask` pada Core 0 berjalan periodik setiap 2000 ms menggunakan `vTaskDelayUntil`, memeriksa ketersediaan blok memori internal 8-bit melalui `heap_caps_get_largest_free_block`, mengalokasikan `Buffer` baru lewat `heap_caps_malloc`, lalu menukar pointer aktif melalui `exchange()`. Pointer konfigurasi lama tidak langsung dibebaskan melainkan ditampung di antrean pensiun `g_retiredList` selama masa tenggang (grace period) agar `ConsumerTask` pada Core 1 yang membaca setiap 500 ms tidak pernah mengakses memori yang sudah didealokasi. Setiap pembacaan memvalidasi ulang CRC-16 dan menaikkan counter atomik `g_consumedCount` atau `g_corruptionDetected`.

Untuk memantau stabilitas memori jangka panjang dan mendeteksi potensi fragmentasi atau kebocoran heap, `HeapWatchdogTask` pada Core 0 (prioritas 2, periode 3000 ms) mencatat riwayat sisa heap internal ke dalam array `historyHeap` berkapasitas `MAX_HISTORY` dan menganalisis tren penyusutan memori secara otomatis. Di sisi lain, `MainMonitorTask` pada Core 1 (prioritas 2, periode 1000 ms) menyajikan laporan berkala mengenai jumlah konsumsi valid, deteksi korupsi CRC, status antrean retired, dan kesehatan sistem secara keseluruhan.

---

## 3. Multitasking FreeRTOS untuk Kendali LED Periodik dan Parser Validasi Suhu Serial

**Kode Sumber:** [`src/esp32_freertos/LedTempSerialParser.cpp`](src/esp32_freertos/LedTempSerialParser.cpp)

### Deskripsi Sistem

Modul ini mendemonstrasikan orkestrasi dua task independen di atas FreeRTOS dengan penjadwalan periodik deterministik, pembacaan input UART non-blocking, serta pemulihan penuh apabila inisialisasi sistem gagal di tengah jalan. Metadata seluruh task dideklarasikan secara terpusat di dalam array struct `CsTask` sehingga nama task, periode eksekusi, prioritas, ukuran stack, dan target inti prosesor dapat dikelola seragam. Task pertama bertanggung jawab mengendalikan indikator `LED_BUILTIN` secara berkala menggunakan `vTaskDelayUntil` guna menghindari akumulasi drift waktu, sedangkan task kedua memantau aliran karakter UART tanpa memblokir eksekusi task lain.

Lapisan parsing serial mengumpulkan karakter masuk ke buffer lokal berbatas tetap hingga karakter baris baru diterima, lalu memvalidasi string suhu melalui fungsi `strtof` secara defensif. Validasi memeriksa bahwa masukan tidak kosong, tidak mengandung karakter sampah setelah angka (`endptr`), tidak menghasilkan nilai `NaN` atau `Inf`, dan berada dalam rentang operasional yang sah sebelum status kondisi termal dicetak ke konsol. Apabila pembentukan salah satu task pada `setup()` gagal mengembalikan `pdPASS`, rutin pembersihan segera menghapus seluruh task yang terlanjur aktif dengan `vTaskDelete` agar firmware tidak berjalan dalam kondisi parsial.

---

## 4. Kendali Suhu Adaptif dan Indikator Status LED Dinamis Berbasis Inter-Task State

**Kode Sumber:** [`src/esp32_freertos/AdaptiveTempLedController.cpp`](src/esp32_freertos/AdaptiveTempLedController.cpp)

### Deskripsi Sistem

Modul ini memperluas pola multitasking dua task dengan menambahkan komunikasi status terstruktur antara parser suhu serial dan pengendali pola kedip LED adaptif. Data suhu yang masuk melalui antarmuka UART diproses oleh `Task_Serial` melalui sanitasi panjang baris maksimal `MAX_LINE_LEN` (25 byte) serta validasi numerik ketat menggunakan `strtof` sebelum diklasifikasikan ke dalam zona operasi termal yang ditentukan oleh enum `ledStatus`. Setiap perubahan zona termal langsung diperbarui ke struktur konfigurasi `ledCS` sehingga pengendali aktuator dapat menyesuaikan frekuensi dan pola kedipan secara real-time.

Pada sisi aktuasi, task pengendali LED membaca status aktif dari `ledCS` untuk mengatur transisi keluaran `LED_BUILTIN` sesuai tingkat keparahan suhu, mulai dari kondisi normal hingga peringatan suhu tinggi. Pendekatan ini memisahkan tanggung jawab parsing input yang bersifat asinkron dari loop pewaktuan aktuator yang harus tetap responsif, sambil mempertahankan mekanisme rollback startup jika ada task yang gagal dibuat oleh kernel FreeRTOS.

---

## 5. Simulasi Konveyor Multi-Stasiun dengan Pipeline Queue dan Mekanisme Emergency Stop

**Kode Sumber:** [`src/esp32_freertos/MultiStationConveyor.cpp`](src/esp32_freertos/MultiStationConveyor.cpp)

### Deskripsi Sistem

Modul ini mensimulasikan lini konveyor industri multi-stasiun yang menghubungkan task pemindai paket dengan task pemroses stasiun hilir melalui dua antrean FreeRTOS terpisah. Aliran paket yang terdeteksi dikemas ke dalam struct `PackageEvent` (berisi pengenal paket, berat, dan stempel waktu) lalu dikirimkan ke antrean FIFO berkapasitas 5 elemen, sementara informasi telemetri terbaru atau parameter berat ringkas disalurkan melalui mailbox berkapasitas 1 elemen menggunakan `xQueueOverwrite` agar pembaca selalu memperoleh nilai termutakhir tanpa antrean menumpuk.

Aspek keselamatan operasional diimplementasikan melalui perintah darurat `STOP` dan `RESUME` yang dipantau secara real-time lewat antarmuka serial. Ketika kondisi emergency stop diaktifkan, pergerakan konveyor dan penerimaan paket baru langsung dihentikan secara aman sementara status sistem tetap dilaporkan ke konsol; ketika perintah pemulihan diterima, lini konveyor melanjutkan pemrosesan secara terkendali. Pada akhir proses inisialisasi di `setup()`, pembuatan kedua antrean dan seluruh task diverifikasi secara menyeluruh dengan prosedur pembersihan `vTaskDelete` dan `vQueueDelete` jika terjadi kegagalan alokasi sumber daya.

---

## 6. Sistem Pemilah Paket Multi-Lengan Robotik dengan Pipeline Job-Result dan Mode Pause

**Kode Sumber:** [`src/esp32_freertos/RoboticSortingPipeline.cpp`](src/esp32_freertos/RoboticSortingPipeline.cpp)

### Deskripsi Sistem

Modul ini memodelkan sistem pemilahan logistik otomatis dengan pola producer-worker-reporter menggunakan tiga antrean FreeRTOS terisolasi. Task pemindai membaca spesifikasi paket dari input serial, membangun pekerjaan bertipe `PackageJob`, dan mendistribusikannya ke antrean pekerjaan berkapasitas 4 elemen. Beberapa task lengan robotik mengambil `PackageJob` secara kompetitif dari antrean tersebut, menentukan jalur sortir berdasarkan atribut paket, lalu mengirimkan hasil eksekusi bertipe `SortReport` ke antrean laporan berkapasitas 6 elemen untuk dirangkum oleh task pencatat telemetri.

Transisi status operasional sistem (seperti mode aktif, jeda sementara, atau berhenti darurat) direpresentasikan oleh enum `State` dan disebarkan melalui antrean status berkapasitas 1 elemen dengan semantik `xQueueOverwrite`. Pola pemisahan antara antrean perintah kerja, antrean status kendali, dan antrean hasil audit memastikan setiap tahap pemrosesan tetap terdekoupel dan tidak saling memblokir saat beban paket meningkat, disertai pengecekan rollback penuh apabila pembuatan handle queue atau task gagal.

---

## 7. Sistem Fusi Multi-Sensor Real-Time Berbasis FreeRTOS Mutex dan Deteksi Kestabilan

**Kode Sumber:** [`src/esp32_freertos/RealtimeSensorFusion.cpp`](src/esp32_freertos/RealtimeSensorFusion.cpp)

### Deskripsi Sistem

Modul ini mengimplementasikan sistem fusi tiga kanal sensor real-time (suhu, kelembapan, dan gas) yang berbagi satu struktur data terpadu `SensorFusion` di bawah proteksi FreeRTOS Mutex. Masing-masing task akuisisi sensor memperbarui bidang miliknya sendiri pada `SensorFusion` secara atomik dengan mengambil mutex berbatas timeout sebelum menulis nilai serta stempel waktu pembaruan terakhir, sehingga pembaca tidak pernah mengamati kombinasi data parsial lintas siklus.

Task fusi dan kalkulasi indeks komposit secara periodik menyalin snapshot data dari `SensorFusion` di dalam bagian kritis yang singkat, kemudian melakukan evaluasi kesehatan sensor, deteksi data usang (staleness check) berdasarkan selisih tick terakhir, serta perhitungan skor bahaya lingkungan di luar penguncian mutex. Strategi copy-out ini menjaga waktu tahan mutex tetap minimal dan mempertahankan mekanisme priority inheritance bawaan FreeRTOS Mutex saat terjadi perebutan akses antar-task.

---

## 8. Manajemen Alokasi Resource Pool Multi-Zona dengan Validasi Ownership dan Audit Ledger

**Kode Sumber:** [`src/esp32_freertos/MultiZoneResourcePool.cpp`](src/esp32_freertos/MultiZoneResourcePool.cpp)

### Deskripsi Sistem

Modul ini mengatur peminjaman dan pengembalian kumpulan perangkat bersama (`kPoolSize = 4` slot bertipe `EquipmentSlot`) yang diperebutkan oleh tiga zona kerja konkuren (`kZoneCount = 3`) melalui buku besar terpusat `PoolLedger` yang dilindungi mutex. Setiap slot melacak status kepemilikan eksplisit dengan konstanta sentinel `kNoOwner = 0xFF` ketika bebas, sehingga setiap operasi peminjaman dan pengembalian dapat memverifikasi integritas pemiliknya dan menolak pelepasan ilegal oleh zona yang tidak berhak.

Seluruh task zona dikonfigurasi lewat tabel `ZTaskConfig` dan dipantau oleh task audit berkala yang memeriksa konsistensi jumlah slot terpakai terhadap total kapasitas pool, statistik gagal pinjam, serta kondisi darurat atau pemulihan melalui enum `State`. Pemisahan antara logika transaksi pool yang berada di dalam critical section singkat dan simulasi durasi penggunaan peralatan di luar mutex memastikan seluruh zona dapat berbagi sumber daya secara adil tanpa menyebabkan kelaparan task.

---

## 9. Sistem Kendali Gerbang Otomatis Cerdas dengan Handshake Binary Semaphore

**Kode Sumber:** [`src/esp32_freertos/SmartGateHandshake.cpp`](src/esp32_freertos/SmartGateHandshake.cpp)

### Deskripsi Sistem

Modul ini memodelkan kendali gerbang akses kendaraan otomatis berbasis sinyal sinkronisasi handshake menggunakan FreeRTOS Binary Semaphore antara task pemicu kedatangan serial dan task pengendali aktuator gerbang. Ketika perintah akses kendaraan diterima dan lolos validasi dari monitor serial, task penerima memeriksa ketersediaan kapasitas melalui struktur penghitung `SlotCounter` yang dilindungi mutex sebelum memicu sinyal `xSemaphoreGive` kepada task gerbang.

Task pengendali gerbang tertidur sepenuhnya pada `xSemaphoreTake(..., portMAX_DELAY)` tanpa mengonsumsi siklus CPU hingga sinyal handshake tiba, lalu mengaktifkan indikator `LED_PIN` selama durasi pembukaan gerbang, memperbarui jumlah slot tersisa, dan menandakan selesainya siklus keluar-masuk kendaraan. Pemisahan antara sinkronisasi kejadian berbasis binary semaphore dan proteksi data penghitung berbasis mutex menjaga respons gerbang tetap deterministik dan bebas kondisi balapan.

---

## 10. Manajemen Stasiun Pengisian Daya Sepeda Listrik Berbasis Counting Semaphore

**Kode Sumber:** [`src/esp32_freertos/EvBikeChargingStation.cpp`](src/esp32_freertos/EvBikeChargingStation.cpp)

### Deskripsi Sistem

Modul ini mengelola alokasi 3 dermaga pengisian daya sepeda listrik (`dockCount = 3`) yang dilayani secara konkuren menggunakan dua FreeRTOS Counting Semaphore yang saling melengkapi. Semaphore pertama (`xSemaphoreCreateCounting(3, 3)`) merepresentasikan jumlah slot dermaga kosong yang tersedia untuk langsung ditempati, sedangkan semaphore kedua (`xSemaphoreCreateCounting(6, 0)`) bertindak sebagai sinyal kedatangan antrean permintaan pengisian hingga 6 sepeda sehingga task pengelola hanya terbangun ketika ada unit masuk.

Status fisik tiap dermaga dicatat pada array `DockConf` dengan sentinel `notOwnDock = 0xFF` saat kosong dan diproteksi oleh mutex ketika terjadi pencarian dermaga bebas maupun pembebasan dermaga setelah sesi pengisian selesai. Dengan kombinasi counting semaphore dan mutex kepemilikan dermaga, sistem menjamin tidak lebih dari tiga sepeda mengisi daya secara bersamaan sambil tetap melayani lonjakan kedatangan secara tertib tanpa polling.

---

## 11. Pengendali Slot Parkir Cerdas Berbasis FreeRTOS Software Timer dan FSM

**Kode Sumber:** [`src/esp32_freertos/SmartParkingTimerFsm.cpp`](src/esp32_freertos/SmartParkingTimerFsm.cpp)

### Deskripsi Sistem

Modul ini membangun pengendali gerbang dan slot parkir cerdas berbasis mesin status (`ParkState`) yang mengorkestrasi beberapa FreeRTOS Software Timer untuk penutupan otomatis gerbang, peringatan batas waktu tunggu, dan indikasi empat LED status (`LED_INPUT`, `LED_OUTPUT_SUCCESS`, `LED_OUTPUT_FAIL`, `LED_WARNING`). Seluruh parameter timer diorganisasikan melalui struct `TimerConf`, sedangkan penghitung kendaraan global `GlobalCountPark` diproteksi untuk melacak jumlah slot terisi dan status penuh secara akurat.

Agar callback software timer yang berjalan di dalam konteks FreeRTOS Timer Service Task (`Tmr Svc`) tetap singkat dan tidak pernah memblokir antrean perintah timer, setiap callback tidak melakukan operasi I/O berat secara langsung melainkan membungkus jenis kejadian ke dalam struct `TimerNotice` dan mengirimkannya secara non-blocking ke antrean notifikasi berkapasitas 1 elemen. Task pengendali utama menerima `TimerNotice` tersebut untuk mengeksekusi transisi FSM, menyalakan pola LED yang sesuai, dan mereset timer secara aman.

---

## 12. Sistem Kontrol Irigasi Otomatis Multi-Zona Berbasis Software Timer Non-Blocking

**Kode Sumber:** [`src/esp32_freertos/MultiZoneIrrigationTimer.cpp`](src/esp32_freertos/MultiZoneIrrigationTimer.cpp)

### Deskripsi Sistem

Modul ini mengendalikan sistem penyiraman otomatis untuk tiga zona pertanian independen (`kZoneSize = 3`, masing-masing terhubung ke LED aktuator katup pada pin 18, 19, dan 20) dengan kombinasi software timer one-shot dan auto-reload. Setiap zona membawa konfigurasi durasi, jadwal, dan status operasional bertipe `irrigationState` di dalam struktur `ZoneConfig`, memungkinkan penyiraman manual, penjadwalan berkala, maupun penundaan akibat kondisi hujan berlangsung secara paralel tanpa saling mengganggu antar-zona.

Sama seperti pola arsitektur timer deterministik, seluruh callback timer pada `Tmr Svc` hanya meneruskan event `ZoneNotice` dengan tipe `ZoneNoticeType` melalui antrean notifikasi non-blocking menuju task pengatur irigasi. Pendekatan ini menjaga daemon timer FreeRTOS tetap responsif saat ketiga zona berganti status hampir bersamaan, sekaligus menyediakan validasi ketat saat startup dan pelepasan seluruh timer serta queue jika terjadi error.

---

## 13. Komunikasi Inter-Task Pesan Teks dengan Kebijakan Drop-Oldest dan Bukti Pass-by-Value

**Kode Sumber:** [`src/esp32_freertos/InterTaskMessageQueue.cpp`](src/esp32_freertos/InterTaskMessageQueue.cpp)

### Deskripsi Sistem

Modul ini mendemonstrasikan pertukaran pesan teks terstruktur antar-task FreeRTOS menggunakan semantik pass-by-value yang divalidasi secara statis melalui `static_assert(std::is_trivially_copyable<messageInput>::value)`. Struct `messageInput` menyimpan buffer karakter statis berukuran tetap `MAX_LINE_LEN` (128 byte) serta flag boolean `ada_angka` tanpa menggunakan kontainer heap seperti `std::string`, sehingga penyalinan bitwise oleh kernel FreeRTOS ke dalam antrean berkapasitas `digitNPM = 5` sepenuhnya aman dari dangling pointer dan fragmentasi memori.

Task produsen `Task_Input` membaca baris teks dari UART setiap 150 ms, menyaring masukan kosong dan mencegah buffer overflow pada fungsi `cekInput` dengan memindai digit menggunakan `isdigit((unsigned char)...)`, lalu mengirim pesan ke antrean dengan batas timeout 100 ms. Jika antrean penuh, sistem menerapkan kebijakan Drop-Oldest dengan mengeluarkan satu elemen paling lama secara non-blocking sebelum menyisipkan pesan terbaru demi menjaga kesegaran data. Di sisi konsumen, `Task_Receiver` menunggu secara penuh via `portMAX_DELAY` dan mencetak alamat pointer struct global versus lokal untuk membuktikan bahwa FreeRTOS menyalin data secara terisolasi ke stack penerima.

---

## 14. Sistem Alarm Prioritas Gudang B3 dengan Queue Set, Hardware ISR MPSC, dan Static Memory Pool

**Kode Sumber:** [`src/esp32_freertos/HazmatAlarmQueueSetPool.cpp`](src/esp32_freertos/HazmatAlarmQueueSetPool.cpp)

### Deskripsi Sistem

Modul ini mengimplementasikan sistem alarm keselamatan gudang Bahan Berbahaya dan Beracun (B3) dengan pola Multi-Producer Single-Consumer (MPSC) yang menggabungkan tiga sumber event independen ke dalam satu FreeRTOS Queue Set (`gSetQueue`). Dua task sensor periodik (`GasSensorTask` dan `TempSensorTask`) memproduksi telemetri `SensorEvent` ke `gSensorQueue` (kapasitas 5) sekaligus melakukan eskalasi darurat `EmergencyEvent` ke `gEmerQueue` (kapasitas 4) apabila kadar gas atau suhu melampaui batas kritis, sementara tombol darurat fisik pada pin 18 memicu interrupt service routine `EmergencyISR` yang menyuntikkan event POD murni melalui `xQueueSendFromISR` dan `portYIELD_FROM_ISR`.

Untuk membawa pesan diagnostik teks tanpa sekali pun memanggil `malloc` atau `free` di runtime, sistem membangun alokator memori blok statis kustom berkapasitas 6 blok kali 64 byte (`POOL_BLOCK_COUNT`, `POOL_BLOCK_SIZE`) yang dikelola sebagai stack indeks LIFO di bawah proteksi spinlock `taskENTER_CRITICAL` untuk keamanan dual-core. Fungsi `FreePool` menerapkan validasi batas alamat dan keselarasan kelipatan blok agar pointer liar maupun double-free ditolak secara aman. Ketika antrean sensor penuh, mekanisme Drop-Oldest membebaskan blok pool milik item tergusur sebelum memasukkan data baru, sementara kehabisan pool memicu degradasi anggun (`diagTruncate = true`) agar data numerik tetap terkirim tanpa kehilangan satu sampel pun, diiringi pemantauan sisa heap dan stack high water mark secara berkala.

---

## 15. Pipeline Pemrosesan Data Sensor Tiga Tahap Berbasis Queue Pointer dan Manajemen Heap Aman

**Kode Sumber:** [`src/esp32_freertos/ThreeStageSensorPipeline.cpp`](src/esp32_freertos/ThreeStageSensorPipeline.cpp)

### Deskripsi Sistem

Modul ini membangun rantai pemrosesan data tiga tahap lintas inti CPU yang meneruskan kepemilikan pointer memori dinamis (`pvPortMalloc` dan `vPortFree`) melalui dua antrean FreeRTOS terpisah (`dataQueue` dan `processedQueue`, masing-masing berkapasitas `MAX_SENSOR = 25` pointer `int*`). `TaskA` yang disematkan pada Core 0 mengalokasikan bilangan acak sensor 1 hingga 100 setiap 200 ms, lalu meneruskan alamatnya ke `TaskB` pada Core 1 yang mengklasifikasikan nilai menjadi kategori tinggi (100), rendah (0), atau netral (50) sebelum meneruskan pointer yang sama ke `TaskC` pada Core 1.

Kepemilikan tunggal memori ditegakkan secara disiplin agar tidak terjadi kebocoran maupun race condition: pada kondisi normal hanya konsumen akhir (`TaskC`) yang memanggil `vPortFree` tepat setelah nilai dicetak ke serial. Apabila salah satu antrean mencapai kapasitas penuh akibat perbedaan laju produksi dan konsumsi, fungsi pembantu `DropOldest(int **queueSen, QueueHandle_t targetQueue)` menyingkirkan pointer tertua dan segera membebaskan blok heap-nya sebelum mencoba menyisipkan pointer baru, serta ikut membebaskan blok baru jika percobaan ulang tetap gagal.

---

## 16. Monitoring Reaktor Industri Terdistribusi Berbasis Dual Hardware Timer ISR dan Multi-Core

**Kode Sumber:** [`src/esp32_freertos/ReactorMonitorHwTimer.cpp`](src/esp32_freertos/ReactorMonitorHwTimer.cpp)

### Deskripsi Sistem

Modul ini memodelkan sistem akuisisi dan analisis keselamatan reaktor industri dua kanal (GPIO 34 dan GPIO 35) yang digerakkan secara presisi oleh dua Hardware Timer ESP32 (`timerBegin(0, 80, true)` dan `timerBegin(1, 80, true)`) dengan basis waktu 1 mikrodetik per tick. Kedua ISR perangkat keras ditempatkan di IRAM (`IRAM_ATTR`) dan hanya mengirimkan paket pemicu ringan `ChannelTrigger` ke antrean berkapasitas 12 elemen menggunakan `xQueueSendFromISR`, disertai tombol reset perangkat keras pada pin 25 untuk memulihkan status penguncian darurat reaktor.

Tahap pemrosesan dipecah ke beberapa task lintas inti: task akuisisi mengonsumsi pemicu kanal, mengumpulkan batch pengukuran ke dalam `ReactorBatch`, lalu meneruskannya ke antrean analisis berkapasitas 2 elemen. Task analisis mengevaluasi anomali, menghitung statistik per kanal (`ChannelStats`), menentukan status operasional `ReactorState`, dan memublikasikan `ReactorStatus` terbaru ke mailbox berkapasitas 1 elemen untuk ditampilkan serta diaudit oleh konsol serial tanpa mengganggu determinisme interupsi timer perangkat keras.

---

## 17. Sistem Deteksi Pola Ketukan Rahasia Berbasis Hardware Timer, Debouncing ISR, dan FSM

**Kode Sumber:** [`src/esp32_freertos/SecretKnockPatternFsm.cpp`](src/esp32_freertos/SecretKnockPatternFsm.cpp)

### Deskripsi Sistem

Modul ini merealisasikan sistem autentikasi pola ketukan rahasia (secret knock pattern recognition) dengan pengukuran interval waktu berpresisi tinggi melalui Hardware Timer ESP32 serta pemrosesan interupsi tombol pada pin `GPIO_27`. Setiap ketukan yang memicu ISR disaring terlebih dahulu oleh mekanisme debouncing `DEBOUNCE_MS = 30` ms sebelum dikirimkan sebagai `KnockEvent` ke antrean berkapasitas 9 elemen, sementara batas jeda pengakhiran urutan ketukan dikendalikan oleh timeout pola `PATTERN_TIMEOUT_MS = 2000` ms.

Task pencocokan pola menghimpun hingga `MAX_KNOCKS = 8` interval ketukan, menormalisasi rasio waktu antar-ketukan agar kebal terhadap perubahan tempo pengguna, lalu membandingkannya terhadap `MAX_PATTERN = 8` pola tersimpan (`KnockPattern`) dengan ambang toleransi relatif `TOLERANCE = 0.25f`. Hasil pencocokan (`MatchResult`) dan perintah kendali lampu (`TurnMyLamp`) diteruskan via antrean terpisah untuk menyalakan indikator `LED_KNOCK` (pin 18), `LED_MATCHED` (pin 19), atau `LED_FAILED` (pin 21), sekaligus mencatat statistik keberhasilan dan mendukung mode perekaman pola baru melalui perintah serial.

---

## 18. Simulasi Reproduksi Deadlock Operator Stasiun Luar Angkasa dengan Watchdog Detector

**Kode Sumber:** [`src/esp32_freertos/SpacePhilosophersDeadlock.cpp`](src/esp32_freertos/SpacePhilosophersDeadlock.cpp)

### Deskripsi Sistem

Modul ini merupakan eksperimen terkontrol untuk mereproduksi kondisi circular wait deadlock (adaptasi masalah Dining Philosophers) pada 3 task operator stasiun luar angkasa (`OP_TOTAL = 3`) yang masing-masing membutuhkan 2 konsol kendali (`CONSOLE_PER_TASK = 2`) yang diproteksi mutex secara bersamaan. Karena setiap operator mengakuisisi konsol kiri lalu menunggu konsol kanan dalam urutan melingkar tanpa tata tertib global, sistem secara deterministik memasuki kebuntuan total ketika ketiga task memegang kunci pertama mereka secara simultan.

Untuk mengamati dan mendiagnosis kebuntuan secara objektif tanpa membuat ESP32 hang permanen, sistem dilengkapi task pemantau watchdog yang menerima detak jantung (`IndividualWatch`) dari tiap operator melalui dua antrean pemantauan berkapasitas `OP_TOTAL`. Ketika tidak ada satu pun operator yang mencatat kemajuan melampaui batas waktu observasi, pemantau mengonfirmasi terjadinya deadlock, mencetak status penguncian masing-masing konsol, dan membuktikan keempat syarat Coffman secara langsung di perangkat keras.

---

## 19. Solusi Pencegahan Deadlock Menggunakan Pengurutan Hirarki Resource Global

**Kode Sumber:** [`src/esp32_freertos/ResourceHierarchyPrevention.cpp`](src/esp32_freertos/ResourceHierarchyPrevention.cpp)

### Deskripsi Sistem

Modul ini memecahkan kebuntuan melingkar dari skenario operator stasiun luar angkasa dengan menegakkan aturan pengurutan hirarki sumber daya global (Resource Hierarchy / Lock Ordering) di atas `ConsoleId`. Setiap dari tiga operator (`OP_TOTAL = 3`, prioritas `OPERATOR_PRIORITY = 2`) yang membutuhkan pasangan konsol apa pun diwajibkan selalu mengakuisisi mutex dengan indeks numerik terkecil terlebih dahulu sebelum mengambil mutex dengan indeks lebih besar, dengan batas tunggu `CONSOLE_WAIT_TICKS = 120` tick dan pelepasan mundur otomatis apabila kunci kedua gagal diperoleh.

Konfigurasi masing-masing task diteruskan melalui `OperatorContext`, sedangkan capaian eksekusi menuju `MISSION_TARGET = 15` misi (dengan batas percobaan `ATTEMPT_LIMIT = 100`) dilaporkan melalui antrean `OperatorReport` menuju task pengendali sebelum tenggat `REPORT_DEADLINE_TICKS = 30000` tick. Hasil pengujian membuktikan bahwa pemutusan syarat circular wait memungkinkan seluruh operator menuntaskan seluruh misi secara konkuren dengan nol deadlock.

---

## 20. Sistem Transfer Perbankan Multi-Agent dengan Lock Ordering dan Verifikasi Invarian Saldo

**Kode Sumber:** [`src/esp32_freertos/MultiAgentBankTransfer.cpp`](src/esp32_freertos/MultiAgentBankTransfer.cpp)

### Deskripsi Sistem

Modul ini menerapkan pencegahan deadlock berbasis pengurutan mutex pada simulasi transaksi transfer dana konkuren yang melibatkan 4 rekening (`ACCOUNT_COUNT = 4`, saldo awal masing-masing 1000) dan 3 agen transfer independen (`AGENT_COUNT = 3`). Setiap transaksi pemindahan dana sebesar `TRANSFER_AMOUNT = 10` antara rekening asal dan tujuan mengurutkan indeks kedua mutex rekening (`min(src, dst)` diikuti `max(src, dst)`) dengan batas tunggu `ACCOUNT_WAIT_TICKS = 80` tick, sehingga dua agen yang melakukan transfer berlawanan arah secara bersamaan tidak pernah saling mengunci.

Setiap agen mengeksekusi target `TRANSFER_TARGET = 20` transaksi sukses dalam batas `ATTEMPT_LIMIT = 100` percobaan lalu melaporkan metrik `AgentReport` ke task koordinator. Pada akhir siklus pengujian, sistem melakukan audit konservasi nilai global di seluruh `AccountSystem` untuk memastikan total saldo gabungan seluruh rekening tetap tepat sebesar 4000, memverifikasi sekaligus sifat atomisitas transaksi, bebas race condition, dan bebas deadlock.

---

## 21. Eksperimen Perbandingan Priority Inversion dan Priority Inheritance pada Sistem Avionik

**Kode Sumber:** [`src/esp32_freertos/PriorityInversionExperiment.cpp`](src/esp32_freertos/PriorityInversionExperiment.cpp)

### Deskripsi Sistem

Modul ini menguji secara empiris fenomena unbounded priority inversion beserta mitigasinya melalui mekanisme priority inheritance dalam skenario berbagi saluran radio avionik di satu inti CPU (Core 0). Empat task dikonfigurasi dengan hierarki prioritas ketat: `ControllerTask` (prioritas 1), `WeatherUploadTask` (prioritas 2, beban radio `WEATHER_RADIO_MS = 120` ms), `FlightDataTask` (prioritas 3, beban komputasi CPU-bound `FLIGHT_PROCESSING_MS = 700` ms tanpa menyentuh radio), dan `EmergencyBeaconTask` (prioritas 4, pemancar sinyal darurat berprioritas tertinggi).

Eksperimen dijalankan dalam dua putaran berurutan (`ModeState::FIRST_RUN` dan `SECOND_RUN`) yang disinkronisasi secara deterministik melalui lima semaphore koordinasi (`OperationalSemaphore`). Pada putaran pertama yang menggunakan Binary Semaphore (`radioLockBin`), `FlightDataTask` memotong `WeatherUploadTask` saat memegang kunci radio sehingga `EmergencyBeaconTask` terblokir jauh melampaui durasi penggunaan radio; pada putaran kedua yang menggunakan FreeRTOS Mutex (`radioLockMux`), kernel secara otomatis mendongkrak prioritas `WeatherUploadTask` setara prioritas 4 selama blokade lalu mengembalikannya ke prioritas 2 saat dilepas, sebagaimana direkam secara kuantitatif dalam `WorkerReport` dan `TrialSummary`.

---

## 22. Optimasi Mutex Hold-Time dan Analisis Budget Blocking Time pada Orkestrasi Real-Time

**Kode Sumber:** [`src/esp32_freertos/MutexHoldTimeOptimization.cpp`](src/esp32_freertos/MutexHoldTimeOptimization.cpp)

### Deskripsi Sistem

Modul ini membuktikan bahwa priority inheritance saja tidak cukup menjamin keterpenuhan tenggat real-time apabila durasi penguasaan mutex (critical section hold time) dibiarkan terlalu panjang. Skenario orkestra pada Core 0 menempatkan `ArrangerTask` (prioritas 2) yang memproses 6 birama (`MEASURES_PER_ARRANGEMENT = 6`, masing-masing 40 ms penulisan skor dan 20 ms parsing luar mutex), `VisualizerTask` (prioritas 3, render CPU 500 ms), serta `Conductor` (prioritas 4) yang wajib menyelesaikan ketukan 10 ms sebelum tenggat keras `BEAT_DEADLINE_MS = 80` ms.

`OrchestraControllerTask` membandingkan dua strategi cakupan penguncian `scoreMutex`: mode `LongScope` yang mengunci mutex sepanjang seluruh 6 birama sehingga memaksa `Conductor` menunggu jauh melampaui budget 80 ms dan melanggar deadline, melawan mode `Chunked` yang memecah penguncian per birama dan mengeluarkan fase parsing `MEASURE_PARSE_MS` ke luar critical section. Seluruh metrik `conductorBlockedTicks`, `conductorResponseTicks`, `maxMutexHoldTicks`, perubahan prioritas warisan, dan status `deadlineMet` dikumpulkan melalui `OrchestraReport` dan diringkas dalam `OrchestralSummary`.

---

## 23. Pipeline Audio Studio Podcast Live Dual-Core dengan Deteksi Clipping dan Statistik Jitter

**Kode Sumber:** [`src/esp32_freertos/DualCorePodcastAudioPipeline.cpp`](src/esp32_freertos/DualCorePodcastAudioPipeline.cpp)

### Deskripsi Sistem

Modul ini memetakan pipeline pemrosesan sinyal audio real-time lintas kedua inti ESP32 untuk memisahkan akuisisi sampel mikrofon dari tahap pencampuran (mixing) dan pengiriman stream. `MicTask` disematkan pada Core 0 dengan prioritas `PRIORITY_MIC = 3` untuk memproduksi frame mentah `AudioFrame` berisi `SAMPLE_PER_FRAME = 32` sampel dan mengalirkannya ke `rawQueue` berkapasitas `RAW_QUEUE_DEPTH = 8`. Pada Core 1, `MixTask` (prioritas `PRIORITY_MIX = 3`) menerapkan penguatan sinyal, mendeteksi serta membatasi kejadian clipping terhadap ambang `CLIPPING_THRESHOLD = 380`, lalu mengirimkan hasil `MixedFrame` ke `mixedQueue` berkapasitas `MIXED_QUEUE_DEPTH = 20`.

Tahap akhir ditangani oleh task streaming pada Core 1 (prioritas `PRIORITY_STREAM = 2`) yang mengonsumsi frame tercampur secara kontinu, sementara task monitor pada Core 0 (prioritas `PRIORITY_MONITOR = 1`) mengagregasi metrik throughput, jumlah frame terbuang, jumlah insiden clipping, serta statistik latency di dalam struktur `PipelineStat`. Pemisahan inti antara sumber akuisisi dan pemrosesan DSP mencegah gangguan jadwal yang lazim memicu audio underrun pada arsitektur single-core.

---

## 24. Sistem Radar Cuaca Dual-Core untuk Evaluasi Paralelisme Akuisisi dan Analisis Badai

**Kode Sumber:** [`src/esp32_freertos/DualCoreWeatherRadar.cpp`](src/esp32_freertos/DualCoreWeatherRadar.cpp)

### Deskripsi Sistem

Modul ini menguji dampak pemetaan inti CPU secara kuantitatif dengan membandingkan eksekusi single-core versus dual-core (`ExpMode`) pada sistem radar cuaca real-time berdurasi pengujian `EXPERIMENT_DURATION_MS = 15000` ms. Task pemindai (`SCANNER_PRIORITY = 3`) membangkitkan matriks reflektivitas `RadarScanData` secara periodik setiap `SCAN_PERIOD_MS = 30` ms ke antrean berkapasitas `SCAN_QUEUE_DEPTH = 10`, sementara task penganalisis (`ANALYZER_PRIORITY = 2`) mengeksekusi beban komputasi `ANALYSIS_BUSY_MS = 15` ms untuk mengidentifikasi klaster badai yang melampaui ambang `STORM_THRESHOLD = 70` dengan minimal `STORM_CELL_MIN = 3` sel aktif dan menuliskannya ke `RadarAnalysisResult`.

Task penampil (`DISPLAY_PRIORITY = 1`) memperbarui ringkasan `SystemStats` setiap `DISPLAY_PERIOD_MS = 3000` ms untuk melaporkan laju frame yang dipindai, laju frame yang selesai dianalisis, jumlah paket jatuh (drop), kedalaman antrean puncak, dan jumlah deteksi badai. Eksperimen ini menunjukkan secara langsung bagaimana pemisahan tugas akuisisi ke Core 0 dan analisis komputasional ke Core 1 menekan saturasi antrean dan meningkatkan determinisme pelacakan radar.

---

## 25. Server Bluetooth Low Energy (BLE) GATT Dual-Characteristic dengan Command Parser dan Streaming Telemetri

**Kode Sumber:** [`src/esp32_freertos/BleGattDualCharServer.cpp`](src/esp32_freertos/BleGattDualCharServer.cpp)

### Deskripsi Sistem

Modul ini mengimplementasikan perangkat periferal Bluetooth Low Energy (BLE) GATT Server pada ESP32 dengan nama iklan `ESP32_BLE_2406397675` dan pemisahan kanal komunikasi dua arah berbasis dua karakteristik di dalam satu layanan GATT (`SERVICE_UUID`). Karakteristik pertama (`CHARACTERISTIC_UUID`) dikonfigurasi khusus dengan properti `PROPERTY_WRITE` untuk menerima perintah teks dari perangkat klien, sedangkan karakteristik kedua (`CHARACTERISTIC_UUID2`) dikonfigurasi khusus dengan properti `PROPERTY_NOTIFY` lengkap dengan deskriptor `BLE2902` (Client Characteristic Configuration Descriptor) agar klien dapat mengaktifkan langganan notifikasi balasan maupun aliran telemetri asinkron.

Penanganan seluruh kejadian stack BLE dirancang menggunakan pola OOP berbasis pewarisan tiga kelas callback konkret dari pustaka ESP32 BLE. `MyServerCallbacks` mewarisi `BLEServerCallbacks` untuk melacak status koneksi `deviceConnected` pada `onConnect()`, serta melakukan pembersihan defensif pada `onDisconnect()` dengan menghentikan status streaming aktif, mereset penghitung `streamCount`, mematikan `LED_BUILTIN`, dan langsung memulai kembali iklan radio (`startAdvertising()`) agar perangkat siap menerima koneksi berikutnya. `FirstCharacteristicCallbacks` mewarisi `BLECharacteristicCallbacks` untuk membedah perintah `LED_ON`, `LED_OFF`, `GET_UPTIME`, `STREAM_ON`, dan `STREAM_OFF` melalui `strncmp()`, mengendalikan pin GPIO serta variabel streaming, lalu mengirim respons ACK atau `ERR: UNKNOWN_CMD` lewat `pTxCharacteristic->notify()`, sedangkan `SecondCharacteristicCallbacks` menjaga karakteristik TX agar mengabaikan penulisan balik.

Ketika mode streaming diaktifkan (`deviceConnected && isStreaming`), fungsi `loop()` memancarkan paket `TELEMETRY: <streamCount>` secara non-blocking setiap `STREAM_INTERVAL = 2000` ms menggunakan perbandingan `millis()` tanpa menahan eksekusi stack BLE, disertai jeda singkat `delay(10)` untuk memberi kesempatan task sistem latar belakang berjalan lancar. Konfigurasi advertising turut menyertakan parameter `setScanResponse(true)` serta interval koneksi `0x06` dan `0x12` guna menjaga kompatibilitas pairing dengan perangkat iOS maupun Android.

### Diagram Kelas (UML)

```mermaid
classDiagram
    direction TB

    class BLEServerCallbacks {
        <<external library>>
        +onConnect(BLEServer* pServer)* void
        +onDisconnect(BLEServer* pServer)* void
    }

    class BLECharacteristicCallbacks {
        <<external library>>
        +onWrite(BLECharacteristic* pCharacteristic)* void
    }

    class MyServerCallbacks {
        +onConnect(BLEServer* pServer) void
        +onDisconnect(BLEServer* pServer) void
    }

    class FirstCharacteristicCallbacks {
        +onWrite(BLECharacteristic* pCharacteristic) void
    }

    class SecondCharacteristicCallbacks {
        +onWrite(BLECharacteristic* pCharacteristic) void
    }

    class BLEServer {
        <<external library>>
        +setCallbacks(BLEServerCallbacks* pCallbacks) void
        +createService(const char* uuid) BLEService*
        +startAdvertising() void
    }

    class BLEService {
        <<external library>>
        +createCharacteristic(const char* uuid, uint32_t properties) BLECharacteristic*
        +start() void
    }

    class BLECharacteristic {
        <<external library>>
        +setCallbacks(BLECharacteristicCallbacks* pCallbacks) void
        +addDescriptor(BLEDescriptor* pDescriptor) void
        +getValue() string
        +setValue(const char* value) void
        +notify() void
    }

    class BLE2902 {
        <<external descriptor>>
    }

    BLEServerCallbacks <|-- MyServerCallbacks
    BLECharacteristicCallbacks <|-- FirstCharacteristicCallbacks
    BLECharacteristicCallbacks <|-- SecondCharacteristicCallbacks

    BLEServer o-- MyServerCallbacks : dispatches connection events
    BLEServer *-- BLEService : hosts SERVICE_UUID
    BLEService *-- BLECharacteristic : RX Write and TX Notify
    BLECharacteristic o-- FirstCharacteristicCallbacks : handles RX commands
    BLECharacteristic o-- SecondCharacteristicCallbacks : guards TX write
    BLECharacteristic *-- BLE2902 : CCCD notification toggle
    FirstCharacteristicCallbacks ..> BLECharacteristic : pushes ACK via pTxCharacteristic
```

---

## 26. Node Perantara Jaringan Mesh Wi-Fi (painlessMesh) Berbasis FreeRTOS Queue dan Mutex

**Kode Sumber:** [`src/main.cpp`](src/main.cpp)

### Deskripsi Sistem

Modul ini merupakan firmware aktif PlatformIO (`src/main.cpp`) yang mengimplementasikan node perantara (`NODE_ID = "Intermediate1"`) dalam jaringan mesh Wi-Fi terdistribusi menggunakan pustaka `painlessMesh` pada jaringan `MESH_A17` port 5555. Arsitektur ini memisahkan callback penerimaan paket jaringan dari proses parsing, konversi satuan, siaran ulang mesh, serta indikasi LED visual menggunakan dua antrean FreeRTOS (`processingQueue` dan `LEDTrigger`, masing-masing berkapasitas 10 elemen) dan satu mutex (`meshMutex`) yang menjaga akses eksklusif terhadap objek `painlessMesh mesh`.

Setiap pesan masuk pada `receivedCallback()` difilter berdasarkan awalan `"Leaf"` agar node hanya memproses paket dari node daun; payload yang lolos filter disalin ke `std::string` di heap lalu pointernya dikirimkan secara non-blocking ke `processingQueue` dengan pelepasan segera (`delete sendMsg`) apabila antrean penuh guna mencegah kebocoran memori. `ProcessingTask` (prioritas 2, stack 4096 byte) menerima pointer tersebut, membedah format CSV `nodeName,temp,hum` menggunakan `sscanf`, langsung membebaskan memori `receivedMessage`, mengonversi suhu dari Celsius ke Fahrenheit, lalu mengambil `meshMutex` sebelum memanggil `mesh.sendBroadcast()`. Keberhasilan siaran ulang memicu `LEDTrigger` agar `BlinkTask` (prioritas 1, stack 2048 byte) mengedipkan `LED_BUILTIN` sebanyak dua kali secara asinkron, sementara `loop()` menjaga siklus `mesh.update()` tetap terproteksi di bawah `meshMutex` yang sama.
