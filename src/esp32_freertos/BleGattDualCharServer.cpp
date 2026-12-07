#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include <Arduino.h>
#include <string>

#define DEVICE_NAME "ESP32_BLE_2406397675"
#define SERVICE_UUID        "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define CHARACTERISTIC_UUID "beb5483e-36e1-4688-b7f5-ea07361b26a8"
#define CHARACTERISTIC_UUID2 "beb5483e-36e1-4688-b7f5-ea07361b2618"

BLEServer* pServer = nullptr; 
BLECharacteristic* pTxCharacteristic = nullptr;


//streaming log
uint8_t streamCount = 0; 
unsigned long lastStreamTime = 0; 
const unsigned long STREAM_INTERVAL = 2000; //notif setiap 2 detik.
bool isStreaming = false; 
//global flag untuk connection
bool deviceConnected = false; 


// --- Callback untuk Event dari Server (Connect/Disconnect) ---
class MyServerCallbacks: public BLEServerCallbacks {
    void onConnect(BLEServer* pServer) {
        // TODO 2:
        Serial.println("Device Connected"); 
        deviceConnected = true; 
    }

    void onDisconnect(BLEServer* pServer) {
        // TODO 3:
        Serial.println("Device Disconnected");
        deviceConnected = false; 
        //mengenai streaming.
        if(isStreaming){
          isStreaming = false; 
          Serial.println("Stopping Telemetry Streaming.");
        }
        streamCount = 0; //reset
        gpio_set_level(gpio_num_t(LED_BUILTIN), LOW); 
        // TODO 4:
        pServer->startAdvertising(); 
        Serial.println("Advertising kembali.");

    }
};

// --- Callback untuk Event dari Characteristic (Data Diterima) ---
class FirstCharacteristicCallbacks: public BLECharacteristicCallbacks {   
  void onWrite(BLECharacteristic* pCharacteristic) {
        // TODO 5:
        std::string myValue = pCharacteristic->getValue();

        if(myValue.length() > 0){
          if(strncmp(myValue.c_str(), "LED_ON", 6) == 0){
            gpio_set_level((gpio_num_t)LED_BUILTIN, HIGH);
            pTxCharacteristic->setValue("ACK: LED_IS_ON\n"); 
          }
          else if (strncmp(myValue.c_str(), "LED_OFF", 7) == 0){
            gpio_set_level((gpio_num_t)LED_BUILTIN, LOW); 
            pTxCharacteristic->setValue("ACK: LED_IS_OFF\n"); 
          }
          else if (strncmp(myValue.c_str(), "GET_UPTIME", 10) == 0){
            unsigned long waktuNow = millis() / 1000; 
            String waktuNowStr = "UPTIME NOW IS "+ (String)waktuNow + "s\n";
            pTxCharacteristic->setValue(waktuNowStr.c_str()); 
          }
          else if(strncmp(myValue.c_str(), "STREAM_ON", 9) == 0){
            isStreaming = true; 
            lastStreamTime = millis(); 
            pTxCharacteristic->setValue("ACK: STREAM IS ON\n"); 
          }
          else if(strncmp(myValue.c_str(), "STREAM_OFF", 10) == 0){
            isStreaming = false; 
            pTxCharacteristic->setValue("ACK: STREAM IS OFF\n"); 
          }
          else{
            pTxCharacteristic->setValue("ERR: UNKNOWN_CMD\n"); 
          }
          pTxCharacteristic->notify();
        }
    }
};

class SecondCharacteristicCallbacks: public BLECharacteristicCallbacks {   
  void onWrite(BLECharacteristic* pCharacteristic) {
    //sejatinya karakteristik nya  hanya untuk push notification, tidak menerima write. 
    //jangan pass std::string untuk serial.printf. 
    }
};

void setup() {

    Serial.begin(115200);
    pinMode(LED_BUILTIN, OUTPUT); 
    Serial.println("Starting BLE work!");

    // Inisialisasi BLE Device
    BLEDevice::init(DEVICE_NAME);

    // TODO 7:
    // Buat BLE Server.
    pServer = BLEDevice::createServer(); 

    // TODO 8:
    pServer->setCallbacks(new MyServerCallbacks()); 
    // TODO 9:
    // Buat BLE Service.
    BLEService* pService = pServer->createService(SERVICE_UUID); 
    // TODO 10:
    // Buat BLE Characteristic di dalam service.
    // Characteristic harus memiliki property WRITE.
    BLECharacteristic* pCharacteristic = pService->createCharacteristic(CHARACTERISTIC_UUID, BLECharacteristic::PROPERTY_WRITE);
    pTxCharacteristic = pService->createCharacteristic(CHARACTERISTIC_UUID2, BLECharacteristic::PROPERTY_NOTIFY);

    
    pCharacteristic->setCallbacks(new FirstCharacteristicCallbacks);
    pTxCharacteristic->setCallbacks(new SecondCharacteristicCallbacks);
    pTxCharacteristic->addDescriptor(new BLE2902()); //agar bisa menyalakan toggle notifikasi.
    // TODO 12:
    // Start service.
    pService->start();

    // TODO 13:
    // Mulai advertising agar perangkat
    // dapat ditemukan oleh client.
    BLEAdvertising* pAdvertising = BLEDevice::getAdvertising(); 
    pAdvertising->addServiceUUID(SERVICE_UUID); 
    pAdvertising->setScanResponse(true); 
    pAdvertising->setMinPreferred(0x06); //koneksi iphoone
    pAdvertising->setMinPreferred(0x12);

    BLEDevice::startAdvertising();
    Serial.println(
        "Device is now advertising! Ready to connect."
    );
}


void loop() {
  //stream non block di Loop 
  if(deviceConnected && isStreaming){
    unsigned long currentMillis = millis(); 
    if(currentMillis - lastStreamTime >= STREAM_INTERVAL){
        lastStreamTime = currentMillis; 
        
        String forTelemetry = "TELEMETRY: "+ String(streamCount++); 
        pTxCharacteristic->setValue(forTelemetry.c_str()); 
        pTxCharacteristic->notify();
        Serial.println("Stream sent!");
    }
  }
  delay(10); //blocking untuk task di belakangnya
}
