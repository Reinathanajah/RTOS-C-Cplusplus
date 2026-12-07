#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>
#include <ctype.h>
#include <limits.h>

#define MAX_DELAY 20
//mekanisme Queue sebagian besar dibuat unblocking. 
#define MAX_LINE_LEN 25

static const uint8_t stationId[] = {1, 2, 3}; 

struct PackageEvent {
    uint8_t stationId; 
    uint32_t sequence; 
    uint32_t weightGrams; 
    uint32_t droppedBeforeThis;
};

static_assert(std::is_trivially_copyable<PackageEvent>::value, "Gak Copyable.");

uint32_t totalDrop = 0;
float defaultRate = 20.0f;

//kalau mau ada logika rollback, berarti Taskhandle diinisialisasi sebagai variabel biasa aja. 
//jadi esp punya ruang untuk mengembalikannya menjadi null. 
//pakai flag di setup
struct Task { 
    const char* taskName; 
    uint32_t taskTime;
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

Task MyTask[] = {
    {"LineControllerTask", 0, 2, 2048, 0, NULL},
    {"SupervisorTask", 1000, 1, 2048, 0, NULL}
}; 

Task StationTask[] = { 
    {"StationTask1", 0, 3, 2048, 0, NULL},
    {"StationTask2", 0, 3, 2048, 0, NULL}, 
    {"StationTask3", 0, 3, 2048, 0, NULL}
};

QueueHandle_t gPackageQueue = NULL;
QueueHandle_t gRateQueue = NULL;

static float calculateRate(int deltaPacket, TickType_t deltaTime) { 
    uint32_t deltaMs = deltaTime * portTICK_PERIOD_MS;
    if(deltaMs == 0) { 
        return 0.0f;
    }
    //rumus simple per menit.
    //type casting ke float.
    return (float)deltaPacket / (float)deltaMs * 60000.0f;
}

static bool intParser(char *digitInput, float *outRate) { 
    //pendekatan sistemik dan bertahap
    //seperti pada CS dimana tidak memasuki loop terlebih dahulu melainkan cek satu satu 

    while(*digitInput == ' ') digitInput++; 
    if(*digitInput == '\r' || *digitInput == '\n' || *digitInput == '\0') return false; 

    uint32_t inputDigit = 0; 
    while(*digitInput != '\r' && *digitInput != '\n' && *digitInput != '\0') {
    
        if(!isdigit((unsigned char)*digitInput)) {
            return false; 
        }
        uint32_t nextDigit = *digitInput - '0';
        if(inputDigit > (UINT32_MAX - nextDigit) / 10) return false; 
            //ini adalah cara horner standar untuk memvalidasi suatu operasi untuk mengecek overflow sebelum dikali. 
            //untuk memforecast antara uintmax dan digit setelahnya, maka itu harus dibagi dulu supaya kita tahu hasilnya apabila setelah dikali akan lebih besar atau tidak 
            
        inputDigit = (inputDigit * 10) + nextDigit;
        digitInput++; //digitInput untuk membaca alamat memorinya saat increment, bukan data.
    }

    if(inputDigit < 1 || inputDigit > 100) { 
        return false;
    }

    *outRate = (float)inputDigit;
    return true;
}

static void Task_Station(void *pvParam) { 
    uint8_t stationId = (uint8_t)(uintptr_t)pvParam; //pada ESP 32, pointer berukuran 4 byte, sedangkan uint8_t adlah 1 byte
    TickType_t xLastWakeTIme = xTaskGetTickCount(); 
    uint32_t periodTime = 200 + ((uint32_t)stationId * 50); 

    PackageEvent myPackage {stationId, 0, 1, 0};
    //tidak perlu heap_malloc , karena alokasi tidak overhead the stack daripada task.

    for(;;) {
        myPackage.sequence++; 
        myPackage.weightGrams++; 

        if(!xQueueSendToBack(gPackageQueue, (void *)&myPackage, 0))
        {
            PackageEvent dumpedQueue; 
            xQueueReceive(gPackageQueue, (void *)&dumpedQueue, 0); //drop Oldest dulu diimplementasikan dengan cara membuang antrean paling pertama. kemudian di tes lagi.
            //kalo memang tetep gabisa maka
            if(!xQueueSendToBack(gPackageQueue, (void *)&myPackage, 0)) {
                myPackage.droppedBeforeThis++; //ini penunjuk total yang sudah di drop dari masing masing statiun, jadi tidak perlu totalDrop
            }
        }
        //void * digunakan untuk menyalin hanya alamat pertama dari sesuatu, karena Queue hanya butuh alamat pertama
        //dan menyalin byte mentah. 
        vTaskDelayUntil(&xLastWakeTIme, pdMS_TO_TICKS(periodTime));
    }
}

static void Task_LineController(void *pvParam) { 
    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    PackageEvent lineBuffer;
    int idOne = 0, idTwo = 0, idThree = 0, weightOne = 0, weightTwo = 0, weightThree = 0, dropOne = 0, dropTwo = 0, dropThree = 0;
    int eventIndex = 0;
    int dropTotal = 0;

    float targetRate = defaultRate, nowRate = 0;

    for(;;) { 
        if(xQueueReceive(gPackageQueue, (void *)&lineBuffer, portMAX_DELAY) == pdPASS) {
            eventIndex++; 
              
            if(lineBuffer.stationId == 1) {
                idOne++; 
                weightOne += lineBuffer.weightGrams;
                dropOne = lineBuffer.droppedBeforeThis;
            }
            else if(lineBuffer.stationId == 2) {
                idTwo++; 
                weightTwo += lineBuffer.weightGrams;
                dropTwo = lineBuffer.droppedBeforeThis;
            }
            else { 
                idThree++; 
                weightThree += lineBuffer.weightGrams;
                dropThree = lineBuffer.droppedBeforeThis;
            } 
        }

        if(eventIndex >= 10) {
            TickType_t xNow = xTaskGetTickCount(); 
            nowRate = calculateRate(eventIndex, xNow - xLastWakeTime);

            xLastWakeTime = xNow; 
            eventIndex = 0;
            
            dropTotal = dropOne + dropTwo + dropThree;
             
            xQueueReceive(gRateQueue, &targetRate, 0); //untuk pencetakan maka dibuat non blocking. 
            Serial.printf("Packet/Total Berat dari Statiun 1 : %d/%d, Statiun 2 : %d/%d, Statiun 3 : %d/%d,\n Rate Target : %.1f, Rate sekarang : %.1f\n Drop Total : %d\n", idOne, weightOne, idTwo, weightTwo, idThree, weightThree, targetRate, nowRate, dropTotal);
        }
    }
} //untuk task ini tidak ada period, karena ditentukan dengan tidur atau tidaknya dari xQueueReceive-nya. 

static void Task_Supervisor(void *pvParam){ 
    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    char commandSupervisor[MAX_LINE_LEN]; 
    uint32_t periodTime = (uint32_t)(uintptr_t)pvParam; 

    for(;;){
        while(Serial.available()) {
            int len = Serial.readBytesUntil('\n', commandSupervisor, (size_t)MAX_LINE_LEN - 1); //read sampai sebelum null termiantor. 
            commandSupervisor[len] = '\0'; 

            if(strncmp(commandSupervisor, "rate ", 5) == 0) { 
                char *rateInput = commandSupervisor + 5; 
                
                //saat kita pass * di parameter, berarti itu menuju ke alamat memori, tapi di inputnya sendiri, itu berarti adalah parameter.
                if(intParser(rateInput, &defaultRate)) {
                    xQueueOverwrite(gRateQueue, &defaultRate);
                }
            }
        }
        vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime));
    }
}

TaskFunction_t nameTask[] = {Task_Station, Task_LineController, Task_Supervisor};

void setup(){
    Serial.begin(115200); 
    
    bool initFailed = false;

    gPackageQueue = xQueueCreate(5, sizeof(PackageEvent));
    gRateQueue = xQueueCreate(1, sizeof(float));

    if(gPackageQueue == NULL || gRateQueue == NULL) { 
        initFailed = true;
    } else {
        xQueueOverwrite(gRateQueue, &defaultRate);

        // Buat 3 StationTask
        for(int i = 0; i < 3; i++) { 
            if(xTaskCreatePinnedToCore(
                nameTask[0], 
                StationTask[i].taskName, 
                StationTask[i].taskStack, 
                (void *)(uintptr_t)(stationId[i]),
                StationTask[i].priorityTask, 
                &StationTask[i].taskHandle, 
                StationTask[i].coreId
            ) != pdPASS) {
                initFailed = true;
                break;
            }
        }

        // Buat LineControllerTask dan SupervisorTask jika stasiun aman
        if(!initFailed) {
            for(int i = 0; i < 2; i++) { 
                if(xTaskCreatePinnedToCore(
                    nameTask[i+1], 
                    MyTask[i].taskName, 
                    MyTask[i].taskStack, 
                    (void *)(uintptr_t)(MyTask[i].taskTime),
                    MyTask[i].priorityTask, 
                    &MyTask[i].taskHandle, 
                    MyTask[i].coreId
                ) != pdPASS) {
                    initFailed = true;
                    break;
                }
            }
        }
    }

    // Mekanisme rollback pembersihan resource saat inisialisasi gagal parsial
    if(initFailed) {
        Serial.println("ERR: Startup gagal sebagian, melakukan rollback resource...");
        for(int i = 0; i < 3; i++) {
            if(StationTask[i].taskHandle != NULL) {
                vTaskDelete(StationTask[i].taskHandle);
                StationTask[i].taskHandle = NULL;
            }
        }
        for(int i = 0; i < 2; i++) {
            if(MyTask[i].taskHandle != NULL) {
                vTaskDelete(MyTask[i].taskHandle);
                MyTask[i].taskHandle = NULL;
            }
        }
        if(gPackageQueue != NULL) {
            vQueueDelete(gPackageQueue);
            gPackageQueue = NULL;
        }
        if(gRateQueue != NULL) {
            vQueueDelete(gRateQueue);
            gRateQueue = NULL;
        }
    }
}

void loop() {
    vTaskDelay(pdMS_TO_TICKS(MAX_DELAY));
}
