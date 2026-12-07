#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>
#include <ctype.h>
#include <limits.h>

struct SensorFusion {
  // Sensor values
  uint32_t temperature;
  uint32_t humidity;
  uint32_t vibration;

  // Update counters per sensor
  uint32_t tempUpdateCount;
  uint32_t humidityUpdateCount;
  uint32_t vibrationUpdateCount;

  // Fusion results
  uint32_t compositeIndex;  // CSI
  uint32_t fusionCount;

  // Timeout telemetry (di-update oleh masing-masing task saat berhasil take mutex)
  uint32_t sensorTimeouts[3];  // [temp, humidity, vibration]
  uint32_t fusionTimeouts;
};

static_assert(std::is_trivially_copyable<SensorFusion>::value, "Gak Copyable.");

SensorFusion GlobalFusion {0, 0, 0, 0, 0, 0, 0, 0, {0, 0, 0}, 0};

struct Task { 
    const char* taskName; 
    uint32_t taskTime;
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

Task MyTask[] = {
    {"TempSensorTask", 200, 2, 2048, 0, NULL},
    {"HumiditySensorTask", 300, 2, 2048, 0, NULL},
    {"VibrationSensorTask", 150, 2, 2048, 0, NULL},
    {"FusionTask", 500, 3, 2048, 0, NULL},
    {"ReporterTask", 1000, 1, 2048, 0, NULL}

}; 

enum  myField {
    TEMP, 
    HUM, 
    VIB, 
    FUSION
};

enum Status {
    STATUS_OK,
    STATUS_TIMEOUT,
    STATUS_NO_NEW_DATA
};

//tidak menggunakan flag karena race condiiton, apabila TaskFusion mengambil mutex dan gagal, maka di set menjadi false
//maka tipe fungsi dijadikan enum.
SemaphoreHandle_t tempMutex = NULL; 

static Status mutexSensor(myField fieldUpdate, SensorFusion *taskFusion, int *timeOut) { 
    
    switch(fieldUpdate) { 
        case TEMP : 
        if(xSemaphoreTake(tempMutex, pdMS_TO_TICKS(20))) {
            //timeout 5ms hanya sekitar 1 tick, kita berikan toleransi, karena terdapat banyak tumpukan task pada prioritas 2. 
            taskFusion->temperature = random(10,50); 
            taskFusion->tempUpdateCount += 2; 
            taskFusion->sensorTimeouts[0] += *timeOut;
            *timeOut = 0; //reset timeOut lokal setiap kali pemanggilan berhasil, karena hanya bertambah 1 toh.
            xSemaphoreGive(tempMutex);
            return STATUS_OK;
        }
        else { 
            (*timeOut)++; 
            return STATUS_TIMEOUT;
        }

        case HUM: 
        if(xSemaphoreTake(tempMutex, pdMS_TO_TICKS(20))) {
            taskFusion->humidity = random(5,50); 
            taskFusion->humidityUpdateCount += 3; 
            taskFusion->sensorTimeouts[1] += *timeOut;
            *timeOut = 0;
            xSemaphoreGive(tempMutex);
            return STATUS_OK;
        }
        else { 
            (*timeOut)++; 
            return STATUS_TIMEOUT;
        }

        case VIB:
        if(xSemaphoreTake(tempMutex, pdMS_TO_TICKS(20))) {
            taskFusion->vibration = random(0,50); 
            taskFusion->vibrationUpdateCount += 1; 
            taskFusion->sensorTimeouts[2] += *timeOut;
            *timeOut = 0;
            xSemaphoreGive(tempMutex);
            return STATUS_OK;
        }
        else { 
            (*timeOut)++;
            return STATUS_TIMEOUT;
        }

        case FUSION: 
        if(xSemaphoreTake(tempMutex, pdMS_TO_TICKS(20))) {
            
            taskFusion->fusionCount = taskFusion->tempUpdateCount + taskFusion->humidityUpdateCount + taskFusion->vibrationUpdateCount;

            if(taskFusion->tempUpdateCount > 0 && taskFusion->humidityUpdateCount > 0 && taskFusion->vibrationUpdateCount >0) {
                taskFusion->compositeIndex = taskFusion->temperature + (2 * taskFusion->humidity) + (3 * taskFusion->vibration);
                taskFusion->fusionTimeouts += *timeOut;
                
                xSemaphoreGive(tempMutex);
                
                return STATUS_OK;
            }
            else { 
                taskFusion->compositeIndex = 0;
                //kita akan membaca Flag ini di luar mutex pada Task Fusion, 
                //karena ESP32 adalah dual core dan akan bisa melakukan preemptive switch, maka variabel global biasa ini bisa terkena data race. 
                xSemaphoreGive(tempMutex);
                return STATUS_NO_NEW_DATA;
            }
        }
        else { 
            (*timeOut)++;
            //operator ++ memiliki prioritas lebih tinggi daripada dereference, apabila tidak ada tanda kurung
            //maka akan menggeser alamat memori pointer timeOut ke byte sebelah.
            return STATUS_TIMEOUT;
        }
    }
    return STATUS_TIMEOUT; 
}


static void Task_TempSensor(void *pv) { 

    TickType_t xLastWakeTIme = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[0].taskTime; 
    int tempTimeout = 0;

    for(;;) { 
        if(mutexSensor(TEMP, &GlobalFusion, &tempTimeout) == STATUS_OK) { 
            //mengapa passs by value ?
            //ukuran data menentukan bagaimana compiler mengirim data tersebut ke dalam fungsi. 
            //ukuran enum adalah 4 byte (diperlakukan sebagai int), pointer juga 4 byte.
            //maka di setiap *fieldUpdate pada fungsi mutexsensor, akan terjadi deferencing secara terus menerus karena memori di load dari instruksi l32i setiap kali pemanggilan variable. 
            //akibatnya CPu akan menjadi lebih lambat.
            Serial.println("Berhasil update suhu.");
        }
        else { 
            Serial.println("Gagal update suhu.");
        }
        vTaskDelayUntil(&xLastWakeTIme, pdMS_TO_TICKS(periodTime));
    }
}

static void Task_HumSensor(void *pv) { 

    TickType_t xLastWakeTIme = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[1].taskTime; 

    int humTimeout = 0;

    for(;;) { 
        if(mutexSensor(HUM, &GlobalFusion, &humTimeout) == STATUS_OK){
            Serial.println("Berhasil update kelembaban.");
        }
        else { 
            Serial.println("Gagal update kelembaban.");
        }
        vTaskDelayUntil(&xLastWakeTIme, pdMS_TO_TICKS(periodTime));
    }
}

static void Task_VibSensor(void *pv) { 

    TickType_t xLastWakeTIme = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[2].taskTime; 

    int vibTimeout = 0;

    for(;;) { 
        if(mutexSensor(VIB, &GlobalFusion, &vibTimeout) == STATUS_OK){
            Serial.println("Berhasil update getaran.");
        }
        else { 
            Serial.println("Gagal update getaran.");
        }
        vTaskDelayUntil(&xLastWakeTIme, pdMS_TO_TICKS(periodTime));
    }
}

static void Task_Fusion(void *pv) { 

    TickType_t xLastWakeTIme = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[3].taskTime; 

    int fusTimeout = 0;

    for(;;) { 
        Status fusStatus = mutexSensor(FUSION, &GlobalFusion, &fusTimeout);
        //kita simpan ke variable lokal terlebih dahulu. Untuk mencegah recurring mutex. 
        if(fusStatus == STATUS_OK) { 
            Serial.println("Berhasil update CSI.");
        }
        else if(fusStatus == STATUS_NO_NEW_DATA) {
                Serial.println("Gagal update CSI Note: Karena count Sensor belum berubah.");
        }
        else { 
                Serial.println("Gagal update CSI Note: Karena Timeout."); 
        }
    vTaskDelayUntil(&xLastWakeTIme, pdMS_TO_TICKS(periodTime));
    }
}

static void printSnapshot(TickType_t *xNow, SensorFusion *localFusion, int *timeOut) { 

    bool invariantFlag = false; 

    if(localFusion->fusionCount == localFusion->tempUpdateCount + localFusion->humidityUpdateCount + localFusion->vibrationUpdateCount){
        invariantFlag = true;
    }

    Serial.printf("[%lu]Temp = %d (Updates = %d),\nHumidity = %d (Updates = %d),\nVibration = %d (Updates = %d),\nCSI = %d | Fusion Count = %d,\nSensorTimeouts = [%d %d %d]\nFusionTimeouts = %d\nSnapshotTimeouts = %d\nInvariant = %s\n", *xNow, localFusion->temperature, localFusion->tempUpdateCount, localFusion->humidity, localFusion->humidityUpdateCount, 
        localFusion->vibration, localFusion->vibrationUpdateCount, localFusion->compositeIndex, localFusion->fusionCount, localFusion->sensorTimeouts[0], localFusion->sensorTimeouts[1], localFusion->sensorTimeouts[2], localFusion->fusionTimeouts, *timeOut, invariantFlag ? "Valid" : "Invalid");
}

static void Task_Reporter(void *pv) { 

    TickType_t xLastWakeTIme = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[4].taskTime;
    SensorFusion reportFusion; 
    int snapTimeOut = 0; 
    
    for(;;) { 
        if(xSemaphoreTake(tempMutex, pdMS_TO_TICKS(20))) { 
            reportFusion = GlobalFusion;
            xSemaphoreGive(tempMutex);
            TickType_t xNow = xTaskGetTickCount();

            printSnapshot(&xNow, &reportFusion, &snapTimeOut);
        }
        else { 
            snapTimeOut++;
        }
    vTaskDelayUntil(&xLastWakeTIme, pdMS_TO_TICKS(periodTime));   
    }
}

TaskFunction_t nameTask[] = {Task_TempSensor, Task_HumSensor, Task_VibSensor, Task_Fusion, Task_Reporter};

void setup(){
    Serial.begin(115200); 
    
    bool initFailed = false;

    tempMutex = xSemaphoreCreateMutex();

    if(tempMutex == NULL) { 
        initFailed = true;
    } 
    else {
        for(int i = 0; i < 5; i++) { 
            if(xTaskCreatePinnedToCore(
                nameTask[i], 
                MyTask[i].taskName, 
                MyTask[i].taskStack, 
                nullptr,
                MyTask[i].priorityTask, 
                &MyTask[i].taskHandle, 
                MyTask[i].coreId
            ) != pdPASS) {
                initFailed = true;
                break;
            }
        }
    }

    // Mekanisme rollback pembersihan resource saat inisialisasi gagal parsial
    if(initFailed) {
        Serial.println("ERR: Startup gagal sebagian, melakukan rollback resource...");
        for(int i = 0; i < 5; i++) {
            if(MyTask[i].taskHandle != NULL) {
                vTaskDelete(MyTask[i].taskHandle);
                MyTask[i].taskHandle = NULL;
            }
        }

        if(tempMutex != NULL) {
            vSemaphoreDelete(tempMutex);
            tempMutex = NULL;
        }
    }
}

void loop() {
    vTaskDelay(portMAX_DELAY);
}
