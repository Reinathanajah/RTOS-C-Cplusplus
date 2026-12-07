<div align="center">
  <img src="assets/rtos_cpp_logo.png" width="320" alt="C, C++, and FreeRTOS Stack Logo" />

  # RTOS C/C++

  Embedded ESP32 FreeRTOS Firmware and Modern C++20 OOP Architecture
</div>

This repository collects 26 ESP32 FreeRTOS real-time firmware modules alongside 5 standalone Modern C++20 embedded object-oriented architectures. Each source file is organized cleanly under `src/` in PascalCase and indexed through two focused technical catalogs containing detailed architectural narratives and UML class diagrams.

## Technical Catalogs

- **[ESP32 & FreeRTOS Real-Time Firmware Catalog](EMBEDDED_ESP32_FREERTOS_CATALOG.md)**: 26 embedded modules covering dual-core lock-free RCU with CRC-16, periodic FreeRTOS tasks, queues and queue sets, mutexes and semaphores, software/hardware timer ISRs, fixed-block static memory pools, deadlock and priority-inversion diagnostics, dual-core audio/radar pipelines, BLE GATT dual-characteristic server (with UML), and `painlessMesh` Wi-Fi networking.
- **[Modern C++20 Embedded OOP Catalog](MODERN_CPP20_EMBEDDED_OOP_CATALOG.md)**: 5 zero-overhead C++20 systems covering interface segregation without RTTI (BESS manager), CRTP with C++20 concepts and fold expressions, RAII Rule-of-Five hardware lifecycle management (quadruped IMU/servo), `consteval` LUT and NTTP sensors (CubeSat ADCS), and zero-copy `std::span`/`std::string_view` radio frame parsing with a latching flight-mode FSM (with UML class diagrams for all five).

## Technical Stack

### Embedded Firmware Layer

- Target Hardware: ESP32 DOIT DevKit V1 (dual-core Xtensa LX6)
- RTOS and Framework: FreeRTOS (ESP-IDF) via Arduino framework and PlatformIO (`platformio.ini`)
- Protocols and Primitives: UART, GPIO/Timer ISRs (`IRAM_ATTR`), BLE GATT (`BLEDevice`/`BLE2902`), Wi-Fi Mesh (`painlessMesh`), FreeRTOS Queues, Queue Sets, Mutexes, Counting/Binary Semaphores, and Software Timers

### Modern C++20 Systems Layer

- Standard and Toolchain: ISO C++20 compiled under `g++ -std=c++20 -Wall -Wextra -Wpedantic`
- Runtime Verification: AddressSanitizer (`ASan`) and UndefinedBehaviorSanitizer (`UBSan`) via `Makefile`
- Language Facilities: `concepts`, CRTP static dispatch, `consteval`/`constexpr` flash LUTs, RAII move semantics, `std::span`, `std::string_view`, `std::optional`, and strong physical-unit UDLs

## Repository Structure

- `src/esp32_freertos/`: 25 standalone ESP32/FreeRTOS firmware modules in PascalCase
- `src/main.cpp`: Active PlatformIO firmware entry point (`painlessMesh` intermediate node)
- `src/embedded_cpp20_oop/`: 5 standalone Modern C++20 OOP architecture modules in PascalCase
- `EMBEDDED_ESP32_FREERTOS_CATALOG.md`: Narrative index and hyperlinks to all 26 ESP32/FreeRTOS modules
- `MODERN_CPP20_EMBEDDED_OOP_CATALOG.md`: Narrative index, UML class diagrams, and hyperlinks to all 5 C++20 OOP modules
- `platformio.ini` & `Makefile`: Build configurations for ESP32 PlatformIO and native C++20 verification

## Local Build and Verification

### Modern C++20 OOP Modules (`g++` + Sanitizers)

```bash
git clone https://github.com/Reinathanajah/RTOS-C-Cplusplus.git
cd RTOS-C-Cplusplus
make run
make sanitize
```

### ESP32 FreeRTOS Firmware (PlatformIO)

```bash
pio run
```

To compile any archived firmware module under `src/esp32_freertos/`, update the `build_src_filter` directive in `platformio.ini` to point to the desired `.cpp` file.
