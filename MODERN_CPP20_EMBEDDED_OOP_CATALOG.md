# Katalog Arsitektur Modern C++20 OOP untuk Sistem Tertanam

Dokumen ini merangkum lima arsitektur perangkat lunak sistem tertanam berbasis Modern C++20 yang dirancang untuk keandalan deterministik, keamanan tipe pada waktu kompilasi, kepemilikan sumber daya periferal yang ketat, serta efisiensi memori tanpa overhead runtime yang tidak perlu. Seluruh berkas kode sumber dipisahkan secara mandiri sesuai urutan katalog pada direktori [`src/embedded_cpp20_oop/`](src/embedded_cpp20_oop/) dan dapat dibuka langsung melalui tautan pada masing-masing entri, serta dibangun, dijalankan, dan diverifikasi melalui target `make run` dan `make sanitize` pada [`Makefile`](Makefile) dengan kompilator `g++ -std=c++20 -Wall -Wextra -Wpedantic` beserta AddressSanitizer dan UndefinedBehaviorSanitizer.

## Daftar Isi

1. [Sistem Manajemen Battery Energy Storage System (BESS) dengan Segregasi Interface dan Discovery Tanpa RTTI](#1-sistem-manajemen-battery-energy-storage-system-bess-dengan-segregasi-interface-dan-discovery-tanpa-rtti) ([`src/embedded_cpp20_oop/BessManager.cpp`](src/embedded_cpp20_oop/BessManager.cpp))
2. [Abstraksi Driver Perangkat Keras Zero-Cost dengan CRTP dan C++20 Concepts](#2-abstraksi-driver-perangkat-keras-zero-cost-dengan-crtp-dan-c20-concepts) ([`src/embedded_cpp20_oop/HardwareDriverCrtp.cpp`](src/embedded_cpp20_oop/HardwareDriverCrtp.cpp))
3. [Kendali Periferal Robot Kuadruped Berbasis RAII, Move Semantics, dan Komposisi Polimorfik](#3-kendali-periferal-robot-kuadruped-berbasis-raii-move-semantics-dan-komposisi-polimorfik) ([`src/embedded_cpp20_oop/QuadrupedRaiiController.cpp`](src/embedded_cpp20_oop/QuadrupedRaiiController.cpp))
4. [Akuisisi Sensor Attitude Satelit CubeSat dengan Compile-Time LUT, NTTP, dan CRTP](#4-akuisisi-sensor-attitude-satelit-cubesat-dengan-compile-time-lut-nttp-dan-crtp) ([`src/embedded_cpp20_oop/CubeSatAdcsSensor.cpp`](src/embedded_cpp20_oop/CubeSatAdcsSensor.cpp))
5. [Parser Frame Radio Biner Zero-Copy dan Flight Mode State Machine Drone Otonom](#5-parser-frame-radio-biner-zero-copy-dan-flight-mode-state-machine-drone-otonom) ([`src/embedded_cpp20_oop/DroneRadioFrameParser.cpp`](src/embedded_cpp20_oop/DroneRadioFrameParser.cpp))

---

## 1. Sistem Manajemen Battery Energy Storage System (BESS) dengan Segregasi Interface dan Discovery Tanpa RTTI

**Kode Sumber:** [`src/embedded_cpp20_oop/BessManager.cpp`](src/embedded_cpp20_oop/BessManager.cpp)

### Deskripsi Sistem

Modul ini mengimplementasikan arsitektur kendali supervisi untuk sistem Battery Energy Storage System (BESS) yang mengelola empat perangkat heterogen dalam satu siklus pembaruan deterministik, yaitu sensor tegangan sel (`CellVoltageSensor`), sensor suhu zona termal (`ThermalZoneSensor`), pompa pendingin cair (`CoolantPumpActuator`), dan sekring piroteknik pemutus bus DC (`PyroSwitchCutoff`). Identitas perangkat dienkapsulasi di dalam kelas dasar `Device` yang melarang operasi penyalinan melalui penghapusan copy constructor dan copy assignment agar setiap handle perangkat fisik memiliki identitas tunggal di memori. Di atasnya, kontrak perilaku dipecah secara ketat ke dalam tiga antarmuka murni yang saling terpisah, yakni `IPowerDevice` untuk siklus hidup telemetri dan kesehatan umum, `ICalibratable` khusus perangkat sensor yang mendukung offset kalibrasi dan uji mandiri, serta `IActuator` khusus perangkat aktuator yang mendukung pengaturan throttle dan pemutusan darurat.

Untuk memisahkan kemampuan opsional tanpa bergantung pada `dynamic_cast` maupun overhead tabel tipe RTTI yang lazim dinonaktifkan pada firmware sistem tertanam (`-fno-rtti`), antarmuka `IPowerDevice` menyediakan dua hook virtual `asCalibratable()` dan `asActuator()` yang secara default mengembalikan `nullptr`. Hanya kelas turunan yang benar-benar mengimplementasikan kapabilitas terkait yang menimpa hook tersebut untuk mengembalikan pointer `this`, sehingga `BessManager` dapat menjalankan kalibrasi massal (`calibrateAllSensors`) maupun registrasi aktuator (`registerAct`) secara polimorfik dan aman terhadap tipe. Seluruh kepemilikan objek perangkat yang dialokasikan secara dinamis dipusatkan di dalam `BessManager`, sehingga destruktor `~BessManager()` membebaskan setiap elemen `Devices` secara deterministik melalui destruktor virtual dan mencegah kebocoran memori saat sistem berhenti.

Mekanisme proteksi keselamatan dijalankan pada metode `runSafetyInterlock()` dengan mengevaluasi agregasi `HealthStatus` (`HEALTHY`, `WARNING`, `CRITICAL`) dari seluruh perangkat terdaftar pada setiap interval waktu `tickSystem(deltaMs)`. Sensor tegangan memantau penjumlahan tegangan terukur dan offset terhadap ambang peringatan di luar rentang 3100 hingga 4150 mV serta ambang kritis di bawah 2800 mV atau di atas 4350 mV, sementara sensor suhu mengintegrasikan laju kenaikan termal `rateOfRise` terhadap `deltaMs` dengan ambang peringatan mulai 45 C dan ambang kritis mulai 65 C. Ketika kondisi peringatan terdeteksi, manajer menaikkan kecepatan pompa ke 75 persen; ketika eskalasi thermal runaway mencapai status kritis, sistem memacu pompa ke 100 persen dan mengeksekusi `emergencyCutOff()` pada seluruh aktuator yang mengunci kondisi `tripped` pada pompa serta memutus bus daya secara permanen melalui status `blown` pada sekring piroteknik.

### Diagram Kelas (UML)

```mermaid
classDiagram
    direction TB

    class HealthStatus {
        <<enumeration>>
        HEALTHY
        WARNING
        CRITICAL
    }

    class Device {
        -int myId
        +Device(int Id)
        +~Device()*
        +Device(const Device&) = delete
        +operator=(const Device&) = delete
        +getId() int
    }

    class IPowerDevice {
        <<interface>>
        +~IPowerDevice()*
        +update(uint32_t deltaMs)* void
        +getTelemetry()* string
        +getName()* const char*
        +getHealth()* HealthStatus
        +asCalibratable() ICalibratable*
        +asActuator() IActuator*
    }

    class ICalibratable {
        <<interface>>
        +~ICalibratable()*
        +setCalibrationOffset(float offset)* void
        +runSelfCheck()* bool
    }

    class IActuator {
        <<interface>>
        +~IActuator()*
        +setThrottle(float percent)* void
        +emergencyCutOff()* void
        +getThrottle()* float
        +isTripped()* bool
    }

    class CellVoltageSensor {
        -float currentMv
        -float calOffsetMv
        +CellVoltageSensor(int Id, float initialMv, float initialOffset)
        +~CellVoltageSensor()
        +update(uint32_t deltaMs) void
        +getName() const char*
        +getTelemetry() string
        +getHealth() HealthStatus
        +setCalibrationOffset(float offset) void
        +runSelfCheck() bool
        +asCalibratable() ICalibratable*
    }

    class ThermalZoneSensor {
        -float tempCelcius
        -float rateOfRise
        +ThermalZoneSensor(int Id, float initialTemp, float initialRate)
        +~ThermalZoneSensor()
        +update(uint32_t deltaMs) void
        +getName() const char*
        +getTelemetry() string
        +getHealth() HealthStatus
        +setCalibrationOffset(float offset) void
        +runSelfCheck() bool
        +injectThermalSpike(float newRate) void
        +asCalibratable() ICalibratable*
    }

    class CoolantPumpActuator {
        -float pumpSpeedPct
        -bool tripped
        +CoolantPumpActuator(int Id, float initialSpeed, bool initialTripped)
        +~CoolantPumpActuator()
        +update(uint32_t deltaMs) void
        +getName() const char*
        +getTelemetry() string
        +setThrottle(float pct) void
        +emergencyCutOff() void
        +getThrottle() float
        +isTripped() bool
        +getHealth() HealthStatus
        +asActuator() IActuator*
    }

    class PyroSwitchCutoff {
        -bool blown
        +PyroSwitchCutoff(int Id, bool initialBlown)
        +~PyroSwitchCutoff()
        +update(uint32_t deltaMs) void
        +getName() const char*
        +getTelemetry() string
        +getHealth() HealthStatus
        +setThrottle(float pct) void
        +emergencyCutOff() void
        +getThrottle() float
        +isTripped() bool
        +asActuator() IActuator*
    }

    class BessManager {
        -vector~IPowerDevice*~ Devices
        -vector~IActuator*~ ActDevs
        +~BessManager()
        +registerAct() void
        +ActSet(float pct) void
        +registerDevice(IPowerDevice* Dev) void
        +tickSystem(uint32_t deltaMs) void
        +calibrateAllSensors(float offset) void
        +printDashboard() void
        +runSafetyInterlock() void
    }

    Device <|-- CellVoltageSensor
    Device <|-- ThermalZoneSensor
    Device <|-- CoolantPumpActuator
    Device <|-- PyroSwitchCutoff

    IPowerDevice <|.. CellVoltageSensor
    IPowerDevice <|.. ThermalZoneSensor
    IPowerDevice <|.. CoolantPumpActuator
    IPowerDevice <|.. PyroSwitchCutoff

    ICalibratable <|.. CellVoltageSensor
    ICalibratable <|.. ThermalZoneSensor
    IActuator <|.. CoolantPumpActuator
    IActuator <|.. PyroSwitchCutoff

    BessManager *-- IPowerDevice : owns
    BessManager o-- IActuator : caches
    IPowerDevice ..> HealthStatus : reports
```

---

## 2. Abstraksi Driver Perangkat Keras Zero-Cost dengan CRTP dan C++20 Concepts

**Kode Sumber:** [`src/embedded_cpp20_oop/HardwareDriverCrtp.cpp`](src/embedded_cpp20_oop/HardwareDriverCrtp.cpp)

### Deskripsi Sistem

Modul ini membangun lapisan abstraksi driver perangkat keras tanpa biaya runtime untuk kanal pembacaan tegangan ADC (`AdcVoltageDriver`) dan sensor tekanan manifold berbasis bus I2C (`I2cPressureDriver`). Seluruh antarmuka publik `init()`, `readRaw()`, `getChannelName()`, serta metode template `sampleAverage<N>()` didefinisikan sekali di kelas dasar `HardwareDriver<Derived>` lalu didelegasikan secara statis melalui `static_cast<Derived*>(this)` ke implementasi konkrit kelas anak. Karena tidak ada satu pun fungsi virtual pada hierarki ini, kompiler dapat melakukan inlining penuh terhadap seluruh panggilan driver dan menghilangkan pointer tabel virtual (`vptr`) dari tata letak memori objek, sebagaimana diverifikasi pada waktu kompilasi lewat `static_assert(!std::is_polymorphic_v<...>)` dan batas ukuran objek tidak lebih dari 8 byte.

Kontrak metode yang wajib dipenuhi setiap driver ditegakkan pada waktu kompilasi melalui C++20 concept `ValidDriver`, yang memverifikasi bahwa tipe target menyediakan `initImpl()` bertipe balik tepat `void`, `readRawImpl()` yang dapat dikonversi ke `float`, serta `getChannelNameImpl()` yang dapat dikonversi ke `const char*`. Penempatan `static_assert(ValidDriver<Derived>)` di dalam konstruktor `HardwareDriver` sengaja menunda evaluasi concept hingga definisi kelas turunan tuntas agar tidak gagal akibat status incomplete type saat deklarasi warisan CRTP. Kelas `MalformedDriver` disertakan sebagai kontrak negatif untuk menunjukkan bahwa driver yang tidak lengkap langsung ditolak oleh kompiler begitu diinstansiasi, sementara `sampleAverage<N>()` memproteksi jumlah sampel agar selalu bernilai positif melalui `static_assert(N > 0)`.

Untuk memproses beberapa driver dengan tipe berbeda dalam satu lintasan eksekusi tanpa kontainer polimorfik maupun alokasi heap, fungsi bebas `pollAllBatch(Drivers&...)` memanfaatkan variadic template yang dibatasi langsung oleh concept `ValidDriver`. Di dalamnya, dua ekspresi fold koma mengeksekusi inisialisasi seluruh periferal secara berurutan dan memancarkan laporan telemetri mentah beserta rata-rata 4 sampel (`drivers.template sampleAverage<4>()`) untuk setiap objek di stack. Pola ini memungkinkan pipeline akuisisi heterogen tetap bersifat statis, deterministik, dan sepenuhnya bebas alokasi dinamis pada sistem tertanam.

### Diagram Kelas (UML)

```mermaid
classDiagram
    direction TB

    class ValidDriver {
        <<concept>>
        +initImpl() void
        +readRawImpl() float
        +getChannelNameImpl() const char*
    }

    class HardwareDriver~Derived~ {
        +HardwareDriver()
        +~HardwareDriver()
        +init() void
        +readRaw() float
        +getChannelName() const char*
        +sampleAverage~N~() float
    }

    class AdcVoltageDriver {
        -uint8_t pinNumber
        -float simulatedMv
        +AdcVoltageDriver(uint8_t initialPin, float initialMv)
        +initImpl() void
        +readRawImpl() float
        +getChannelNameImpl() const char*
    }

    class I2cPressureDriver {
        -uint8_t i2cAddress
        -float simulatedBar
        +I2cPressureDriver(uint8_t initialAddress, float initialBar)
        +initImpl() void
        +readRawImpl() float
        +getChannelNameImpl() const char*
    }

    class MalformedDriver {
        +initImpl() void
    }

    class BatchPipeline {
        <<free functions>>
        +pollAllBatch~ValidDriver... Drivers~(Drivers&... drivers) void
    }

    HardwareDriver~Derived~ <|-- AdcVoltageDriver : CRTP
    HardwareDriver~Derived~ <|-- I2cPressureDriver : CRTP
    HardwareDriver~Derived~ <|-- MalformedDriver : incomplete CRTP
    HardwareDriver~Derived~ ..> ValidDriver : static_assert in ctor
    ValidDriver <|.. AdcVoltageDriver : satisfies
    ValidDriver <|.. I2cPressureDriver : satisfies
    BatchPipeline ..> ValidDriver : constrains
```

---

## 3. Kendali Periferal Robot Kuadruped Berbasis RAII, Move Semantics, dan Komposisi Polimorfik

**Kode Sumber:** [`src/embedded_cpp20_oop/QuadrupedRaiiController.cpp`](src/embedded_cpp20_oop/QuadrupedRaiiController.cpp)

### Deskripsi Sistem

Modul ini memodelkan manajemen siklus hidup periferal keras pada pengendali gerak dan kalibrasi IMU robot kuadruped melalui enkapsulasi register memory-mapped (`g_simGpioOutReg` dan `g_simGpioEnableReg`) serta penjaga akses eksklusif bus SPI. Kelas `GpioPin` mengikat kepemilikan sebuah pin GPIO sejak konstruksi dengan memvalidasi indeks pin pada rentang 0 hingga 31 dan mengaktifkan bit konfigurasi pada `enableReg_`. Ketika objek keluar dari cakupan, destruktor `~GpioPin() noexcept` menonaktifkan bit keluaran maupun bit enable menggunakan operasi bitmask invers, sehingga pin fisik tidak pernah tertinggal dalam kondisi aktif saat terjadi kesalahan jalur eksekusi.

Baik `GpioPin` maupun `SpiBusGuard` menerapkan kepemilikan tunggal yang ketat dengan menonaktifkan copy constructor dan copy assignment operator guna mencegah dua objek mengendalikan register atau bus SPI yang sama secara bersamaan. Perpindahan kepemilikan lintas cakupan diakomodasi melalui move constructor dan move assignment operator bertanda `noexcept` yang mengosongkan flag `owned_` pada objek sumber dan terlebih dahulu melepaskan sumber daya lama milik objek tujuan sebelum mengambil alih handle baru. Pada `SpiBusGuard`, metode `transferImuPacket` memeriksa `owned_` sebelum memulai transaksi sehingga handle yang sudah dipindahkan tidak dapat memicu komunikasi bus secara tidak sah.

Keandalan pembersihan deterministik diuji pada dua lapisan sekaligus. Pada tingkat fungsi prosedural `calibrateQuadrupedImu(bool injectBusGlitch)`, urutan pendeklarasian `SpiBusGuard` diikuti `GpioPin` menjamin stack unwinding LIFO yang selalu memutus daya IMU sebelum melepas kunci bus SPI, baik pada jalur normal maupun saat early return akibat glitch komunikasi. Pada tingkat hierarki aktuator, kelas konkret `HipServoActuator` mewarisi antarmuka `IJointActuator` dan memiliki anggota `GpioPin powerEnablePin_` secara komposisi; keberadaan destruktor virtual pada `IJointActuator` memastikan operasi `delete` melalui pointer dasar menjalankan `~HipServoActuator()` dan langsung merambat ke `~GpioPin()` untuk memutus sinyal torsi servo.

### Diagram Kelas (UML)

```mermaid
classDiagram
    direction TB

    class GpioPin {
        -volatile uint32_t* const outReg_
        -volatile uint32_t* const enableReg_
        -uint8_t pin_
        -bool owned_
        +GpioPin(uint8_t pin)
        +~GpioPin() noexcept
        +GpioPin(const GpioPin&) = delete
        +operator=(const GpioPin&) = delete
        +GpioPin(GpioPin&& other) noexcept
        +operator=(GpioPin&& other) noexcept GpioPin&
        +write(bool high) void
        +read() bool
        +pinNumber() uint8_t
    }

    class SpiBusGuard {
        -uint8_t spiHostId_
        -bool owned_
        +SpiBusGuard(uint8_t hostId)
        +~SpiBusGuard() noexcept
        +SpiBusGuard(const SpiBusGuard&) = delete
        +operator=(const SpiBusGuard&) = delete
        +SpiBusGuard(SpiBusGuard&& other) noexcept
        +operator=(SpiBusGuard&& other) noexcept SpiBusGuard&
        +transferImuPacket(uint8_t regAdd, bool simulateGlitch) bool
    }

    class IJointActuator {
        <<interface>>
        +~IJointActuator()*
        +engageTorque()* void
        +jointName()* const char*
    }

    class HipServoActuator {
        -GpioPin powerEnablePin_
        -const char* name_
        +HipServoActuator(uint8_t enablePin, const char* name)
        +~HipServoActuator() noexcept
        +engageTorque() void
        +jointName() const char*
    }

    class CalibrationRoutine {
        <<free function>>
        +calibrateQuadrupedImu(bool injectBusGlitch) void
    }

    IJointActuator <|.. HipServoActuator
    HipServoActuator *-- GpioPin : composes
    CalibrationRoutine ..> SpiBusGuard : acquires on stack
    CalibrationRoutine ..> GpioPin : acquires on stack
```

---

## 4. Akuisisi Sensor Attitude Satelit CubeSat dengan Compile-Time LUT, NTTP, dan CRTP

**Kode Sumber:** [`src/embedded_cpp20_oop/CubeSatAdcsSensor.cpp`](src/embedded_cpp20_oop/CubeSatAdcsSensor.cpp)

### Deskripsi Sistem

Modul ini merancang subsistem akuisisi sensor Attitude Determination and Control System (ADCS) untuk satelit CubeSat yang mengombinasikan pra-komputasi waktu kompilasi, validasi kanal ADC berbasis non-type template parameter (NTTP), dan polimorfisme statis CRTP. Nilai reload timer perangkat keras untuk frekuensi sampling 400 Hz dari clock 80 MHz dievaluasi secara eksklusif pada waktu kompilasi melalui fungsi `consteval calcTimerReloadValue()` dengan pembulatan integer terdekat lalu diverifikasi tepat bernilai 200000 melalui `static_assert`. Secara paralel, fungsi `constexpr generateSunAngleLUT()` membangkitkan tabel kalibrasi 256 entri (`std::array<float, 256>`) yang menggabungkan pemetaan sudut linear sebesar plus minus 55 derajat dengan koreksi distorsi optik kubik sebesar 5 derajat pada ujung rentang, sehingga tabel tersebut langsung ditempatkan pada memori baca-saja flash dan operasi pembacaan sensor matahari di runtime tereduksi menjadi satu kali indeks array berwaktu konstan.

Keamanan pemetaan periferal keras dijaga oleh dua C++20 concept yang saling melengkapi. Concept `ValidAdcChannel` membatasi parameter template non-tipe `Channel` agar hanya menerima bilangan bulat non-boolean berukuran paling besar 1 byte, lalu masing-masing kelas driver `MagnetometerDriver<Channel>` dan `SunSensorDriver<Channel>` menegakkan batas fisik kanal ADC internal 0 hingga 7 melalui `static_assert(Channel <= 7)`. Sementara itu, concept `AttitudeSensor` memverifikasi kontrak const-correctness bahwa setiap sensor menyediakan `sampleHardware()` pada objek mutable serta `readMeasurement()` dan `sensorIdStr()` pada objek `const` sebelum dapat diterima oleh fungsi generik `sampleAdcsSensor(S&)`.

Kelas dasar `AdcSensorBase<Derived>` menerapkan pola CRTP untuk menyatukan antarmuka pengambilan sampel dan pembacaan antara magnetometer 12-bit (`MagnetometerDriver`, menskalakan rentang 0 sampai 4095 ke -100 hingga +100 mikrotesla) dan sensor matahari kasar 8-bit (`SunSensorDriver`, membaca langsung dari `kSunSensorLUT`). Dua pernyataan `static_assert(sizeof(magX) == 8)` dan `static_assert(sizeof(sunAlpha) == 8)` pada fungsi `main()` membuktikan bahwa kedua objek hanya menempati ukuran anggota datanya beserta padding perataan memori tanpa tambahan pointer tabel virtual maupun alokasi heap.

### Diagram Kelas (UML)

```mermaid
classDiagram
    direction TB

    class CompileTimeMath {
        <<compile-time utilities>>
        +kAdcsTimerReload : constexpr uint32_t
        +kSunSensorLUT : constexpr array~float, 256~
        +calcTimerReloadValue(uint32_t timerClockHz, uint32_t targetSampleRateHz) consteval uint32_t
        +generateSunAngleLUT() constexpr array~float, 256~
    }

    class ValidAdcChannel {
        <<concept>>
        is_integral_v and not bool and sizeof <= 1
    }

    class AttitudeSensor {
        <<concept>>
        +sampleHardware() void
        +readMeasurement() float
        +sensorIdStr() const char*
    }

    class AdcSensorBase~Derived~ {
        +sampleHardware() void
        +readMeasurement() float
        +sensorIdStr() const char*
    }

    class MagnetometerDriver~ValidAdcChannel Channel~ {
        -uint16_t rawAdc12Bit_
        -float magneticFieldMicroTesla_
        +MagnetometerDriver(uint16_t simAdc)
        +sampleHardwareImpl() void
        +readMeasurementImpl() float
        +sensorIdStrImpl() const char*
    }

    class SunSensorDriver~ValidAdcChannel Channel~ {
        -uint8_t rawAdc8Bit_
        -float sunAngleDeg_
        +SunSensorDriver(uint8_t simAdc)
        +sampleHardwareImpl() void
        +readMeasurementImpl() float
        +sensorIdStrImpl() const char*
    }

    class AdcsPoller {
        <<free function>>
        +sampleAdcsSensor~AttitudeSensor S~(S& sensor) void
    }

    AdcSensorBase~Derived~ <|-- MagnetometerDriver : CRTP
    AdcSensorBase~Derived~ <|-- SunSensorDriver : CRTP
    MagnetometerDriver ..> ValidAdcChannel : constrains NTTP
    SunSensorDriver ..> ValidAdcChannel : constrains NTTP
    SunSensorDriver ..> CompileTimeMath : indexes kSunSensorLUT
    AttitudeSensor <|.. MagnetometerDriver : satisfies
    AttitudeSensor <|.. SunSensorDriver : satisfies
    AdcsPoller ..> AttitudeSensor : constrains
```

---

## 5. Parser Frame Radio Biner Zero-Copy dan Flight Mode State Machine Drone Otonom

**Kode Sumber:** [`src/embedded_cpp20_oop/DroneRadioFrameParser.cpp`](src/embedded_cpp20_oop/DroneRadioFrameParser.cpp)

### Deskripsi Sistem

Modul ini mengimplementasikan parser protokol telemetri radio biner tanpa penyalinan memori serta mesin status kendali mode terbang untuk wahana drone otonom. Seluruh parameter fisika dan identitas status dibungkus ke dalam tipe kuat bertipe dasar eksplisit, yaitu scoped enum `TelemetrySource` dan `FlightMode` serta struct pembungkus `Milliseconds`, `Millivolts`, dan `Degrees` yang dilengkapi operator user-defined literal `constexpr` (`_ms`, `_mV`, `_deg`). Pemisahan tipe dimensi ini mencegah tertukarnya besaran waktu, tegangan baterai, dan sudut bank saat konstruksi `FlightModeController` maupun saat perbandingan ambang batas keselamatan.

Fungsi `parseRadioFrame(std::span<const uint8_t>)` membedah paket biner mentah secara aman tanpa mengalokasikan buffer baru di heap dan mengembalikan `std::optional<RadioCommandFrame>` sebagai pengganti mekanisme exception atau kode galat implisit. Parser pertama-tama memeriksa panjang minimal 6 byte, byte sinkronisasi awal `0xFC`, serta validitas pengenal sumber (`0x01` untuk `GroundControl` atau `0x02` untuk `OnboardBms`), lalu merekonstruksi tegangan baterai 16-bit Big-Endian dari byte indeks 2 dan 3. Setelah memastikan batas panjang tanda tangan kriptografi `5 + sigLen < rawFrame.size()` agar terhindar dari out-of-bounds read pada paket korup, parser memotong irisan tanda tangan melalui `rawFrame.subspan(5, sigLen)` dan membungkus sisa payload teks waypoint ke dalam `std::string_view` sambil memangkas karakter akhir baris `\r` dan `\n` secara in-place menggunakan `remove_suffix(1)`.

Di lapisan kendali, kelas `FlightModeController` menerima hasil `std::optional<RadioCommandFrame>` pada metode `updateFromRadio()` dan mengelola transisi status terbang antara `Cruise`, `LowBatteryWarning`, dan `EmergencyRTL`. Apabila paket ditolak oleh parser (`!frameOpt.has_value()`), pengendali langsung menurunkan status non-darurat ke `LowBatteryWarning` sebagai respons fail-safe terhadap korupsi tautan radio. Apabila tegangan baterai turun hingga ambang peringatan 14800 mV atau melewati ambang kritis 13600 mV, mesin status bertransisi ke mode terkait dengan sifat mengunci (latching) pada `EmergencyRTL` sehingga drone tidak pernah kembali ke mode jelajah secara sepihak meski tegangan sempat memantul naik, sementara `executeModeBehavior()` mengeksekusi aksi tiap status melalui `switch` yang mencakup seluruh enumerator.

### Diagram Kelas (UML)

```mermaid
classDiagram
    direction TB

    class TelemetrySource {
        <<enumeration>>
        GroundControl = 0x01
        OnboardBms = 0x02
    }

    class FlightMode {
        <<enumeration>>
        Cruise
        LowBatteryWarning
        EmergencyRTL
    }

    class Milliseconds {
        +uint32_t value
        +Milliseconds(uint32_t v)
    }

    class Millivolts {
        +float value
        +Millivolts(float v)
    }

    class Degrees {
        +float value
        +Degrees(float v)
    }

    class RadioCommandFrame {
        +TelemetrySource source
        +Millivolts batteryVoltage
        +span~const uint8_t~ authSignature
        +string_view waypointLabel
    }

    class RadioParser {
        <<free function>>
        +parseRadioFrame(span~const uint8_t~ rawFrame) optional~RadioCommandFrame~
    }

    class FlightModeController {
        -FlightMode mode_
        -Millivolts warningBattLimit_
        -Millivolts criticalRtlLimit_
        -Degrees maxBankAngle_
        -Milliseconds telemetryRate_
        +FlightModeController(Millivolts warnMv, Millivolts critMv, Degrees maxBank, Milliseconds rate)
        +updateFromRadio(const optional~RadioCommandFrame~& frameOpt) void
        +executeModeBehavior() void
    }

    RadioCommandFrame *-- TelemetrySource
    RadioCommandFrame *-- Millivolts
    RadioParser ..> RadioCommandFrame : returns optional
    FlightModeController *-- FlightMode
    FlightModeController *-- Millivolts
    FlightModeController *-- Degrees
    FlightModeController *-- Milliseconds
    FlightModeController ..> RadioCommandFrame : consumes optional
```
