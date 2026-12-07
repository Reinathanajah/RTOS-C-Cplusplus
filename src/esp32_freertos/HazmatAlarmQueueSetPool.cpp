#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <stdlib.h>
#include <ctype.h>
#include <limits.h> 
#include "esp_heap_caps.h"


constexpr size_t sensorCap = 5; 
constexpr size_t EmerCap = 4; 
//buat pool statis. 
constexpr size_t POOL_BLOCK_SIZE = 64; 
constexpr size_t POOL_BLOCK_COUNT = 6; 

static constexpr int normalGas = 320; 
static constexpr int normalTemp = 30;

static constexpr int gasGap = 250; 
static constexpr int tempGap = 12; 

#define BUTTON_PIN 18

static char StaticBuffer[POOL_BLOCK_COUNT][POOL_BLOCK_SIZE]; //membuat block Buffer. 
static int freeBufIndex[POOL_BLOCK_COUNT] = {0, 1, 2, 3, 4, 5}; 
static int stackTop = POOL_BLOCK_COUNT - 1;  ///placeholder teratas. 
static int globalPoolCount = 0; 

static portMUX_TYPE stackMux = portMUX_INITIALIZER_UNLOCKED; //untuk meng enablekan spinlock. 

QueueHandle_t gSensorQueue =  NULL; 
QueueHandle_t gEmerQueue = NULL; 
QueueSetHandle_t gSetQueue = NULL; 

enum EmergencySource : uint8_t { 
    BUTTON_ISR = 1,
    SENSOR_ESCALATION = 2
};

enum IdSource : uint8_t { 
    GAS_SENSOR = 1,
    TEMP_SENSOR = 2,
    BUTTON_ID = 18
};

struct EmergencyEvent { 
    EmergencySource sourceEmer; 
    uint8_t sourceId; 
    float triggerValue; 
    TickType_t timestampEmer; 
};

struct SensorEvent { 
    uint8_t sensorType; 
    float readingValue; 
    TickType_t timestampSensor; 
    char *diagnoseSensor; //pointer ke Buffer Fixed-Block di custom memory pool. 
    bool diagTruncate; //true jika string diagnostik ditiadakan karena pool penuh.
    bool abnormalValue; 

};

static_assert(std::is_trivially_copyable<EmergencyEvent>::value, "EmergencyEvent harus trivially copyable!");
static_assert(std::is_trivially_copyable<SensorEvent>::value, "SensorEvent harus trivially copyable!");



struct Task { 
    const char* taskName; 
    uint32_t taskTime; 
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

Task MyTask[] = {
    {"GasSensorTask", 300, 2, 2048, 0, NULL}, //flat loop
    {"TempSensorTask", 400, 2, 2048, 0, NULL},
    {"AlarmControllerTask", 0, 3, 2048, 0, NULL},
    {"MemoryMonitorTask", 2000, 1, 2048, 0, NULL},
};

//mengembalikan pointer. 
//tipe data void* adalah netral. 
void* PoolAlloc(void){ 
    void* allocatedPtr =  NULL; 
    taskENTER_CRITICAL(&stackMux); 

    if(stackTop >= 0){ 
        int freeIndex = freeBufIndex[stackTop--];//kurangi stackTop setelah alokasi. 
        allocatedPtr = (void *)StaticBuffer[freeIndex];
        //pada dasarnya, fungsi free di C itu hanya memberi tahu bahwa sebuah block itu dipakai atau tidak. 
        memset(allocatedPtr, 0, POOL_BLOCK_SIZE); 
    } 

    if(allocatedPtr != nullptr){ 
        globalPoolCount++;
    }
    taskEXIT_CRITICAL(&stackMux); 
    //uint8_t  sama seperti char. 
    return allocatedPtr; 
}

void FreePool(void *poolPointer){ 
    if(poolPointer == NULL)return; 
    //membuat variable static char* yang menunjuk ke alamat pointer. 
    char* targetPtr = (char *)poolPointer; 
    //menghitung selisih jarak antara pointer. 
    //ptrdiff_t  disini berupa int yang bisa menandakan bahwa - berarti pointer tersebut berada di belakang sebuah memori. 
    ptrdiff_t diffPtr = targetPtr - (char *)StaticBuffer; //alamat  memori pertama dari buffer.
    //kemudian membagi  selisih tersebut dengan ukuran block yang sesungguhnya untuk mengetahui lokasi pasti pointer tersebut. 

    int blockIdx = diffPtr / POOL_BLOCK_SIZE; 
    //mengguard pembacaan pointer dari pointer liar.
    if(blockIdx < 0 || blockIdx >= POOL_BLOCK_COUNT || (diffPtr % POOL_BLOCK_SIZE != 0)){ 
        return;
    }
    //mekanisme  pengembalian ptr 
    //INGAT : INI BUKAN buffer  sirkular, tetapi dengan mekanisme stack dan pop.
    taskENTER_CRITICAL(&stackMux); 
    if(stackTop < (POOL_BLOCK_COUNT - 1)){ 
        stackTop++; 
        freeBufIndex[stackTop] = blockIdx; 
    }
    taskEXIT_CRITICAL(&stackMux); 
    globalPoolCount--; 
}
static void queueSensor(SensorEvent *localSen, SensorEvent *dumpSen, const char* sName, const char* normalOr, const char*  unitT){
    
    if(!xQueueSendToBack(gSensorQueue, localSen, pdMS_TO_TICKS(100))){ 
        if(xQueueReceive(gSensorQueue, dumpSen, 0)){ 
            if(dumpSen->diagnoseSensor != nullptr){
                FreePool(dumpSen->diagnoseSensor); 
                dumpSen->diagnoseSensor = nullptr; 
            //karena dalam queue, kita membawa pointer diagnostik, maka blok memori tersebut harus dikembalikan ke pool lewat free pool.
            //pecah jadi dua if. 
            }
        }
        if(!xQueueSendToBack(gSensorQueue, localSen, pdMS_TO_TICKS(100))){ 
            Serial.printf("Pengiriman data dari %s gagal.\n", sName); 
            if(localSen->diagnoseSensor != nullptr){
                FreePool(localSen->diagnoseSensor); 
                localSen->diagnoseSensor = nullptr; //pembebasan bersih. 
                //ketika kita menyerah untuk mengirimkannya ke Queue, maka blok daignostik harus di free segera. 
            }
        }
        else { Serial.printf("Pengiriman data dari %s berhasil.\n", sName); }
    }
    else { Serial.printf("%s : %.1f %s (%s)\n", sName, localSen->readingValue, unitT, normalOr); }

}
static void queueEmer(EmergencyEvent *localEmer, EmergencyEvent *dumpEmer, const char *printEmer){ 
    //lapis dua tidak perlu pakai &, itu akan mengakibatkan **
    if(!xQueueSendToBack(gEmerQueue, localEmer, pdMS_TO_TICKS(100))){ 
        xQueueReceive(gEmerQueue, dumpEmer, 0); 

        if(!xQueueSendToBack(gEmerQueue, localEmer, pdMS_TO_TICKS(100))){ 
            Serial.printf("Tidak bisa mengirim notifikasi Emergency dari %s.\n", printEmer);
        }
        else { Serial.printf("Terjadi situasi genting dari %s. Dikirim ke Alarm.\n", printEmer); }
    }
    else{ Serial.printf("Terjadi situasi genting dari %s. Dikirim ke Alarm.\n", printEmer); }
}

static void cekAnomali(SensorEvent *localSen, float readValue, int inThreshold, int Gap, char *defaultDesc, int *countLoc){ 
    
    if((readValue - inThreshold) > (float)Gap){ 
        //check anomali. 
        //jika kita cast ke unsigned, maka readValue akkan lebih kecil dari inThreshold, dan akan terjadi integer underflow, karena unsigned diletakkan post
        //precedence setelah pengunrangan.
        localSen->abnormalValue = true; 
        (*countLoc)++;
        //jangan lupa kalo int di pass pakai pointer bagimana.
    
        //Tutorial cara memasukkan int ke dalam sebuah char. 
        //DIGANTI JADI SNPRINTF
        localSen->diagnoseSensor = (char *)PoolAlloc(); 
    
        if(localSen->diagnoseSensor == nullptr){ 
            Serial.printf("String diagnosa tidak terkirim untuk Gas Sensor, Pool penuh.\n"); 
            localSen->diagTruncate = true; 
        }
        else { snprintf(localSen->diagnoseSensor, POOL_BLOCK_SIZE, "%s%d", defaultDesc, *countLoc); }
        //mnencegah overflow dengan snprintf karena ada parameter ukuran maks.
        //snprintf langsung mengirimkan string dan tambahan %dnya tanpa perlu tempdesc.
    }
}

static void eskalasiEmer(EmergencyEvent *localEmer, EmergencyEvent *dumpEmer, IdSource inpSource, float inValue){

    IdSource tempSource = inpSource; 
    const char* printEmer; 
    switch(tempSource){ 
        case GAS_SENSOR: 
        printEmer = "Gas Sensor";

        localEmer->sourceEmer = SENSOR_ESCALATION;  
        localEmer->sourceId = tempSource; 
        localEmer->triggerValue = inValue; 
        localEmer->timestampEmer = xTaskGetTickCount(); 
        break; 

        case TEMP_SENSOR: 
        printEmer = "Temperature Sensor";

        localEmer->sourceEmer = SENSOR_ESCALATION;  
        localEmer->sourceId = tempSource; 
        localEmer->triggerValue = inValue; 
        localEmer->timestampEmer = xTaskGetTickCount(); 
        break; 

        queueEmer(localEmer, dumpEmer, printEmer); 
    }
}

static void sensorInput(IdSource mySource, float readValue, SensorEvent *localSen, SensorEvent *localDump, int *countLoc, char *myChar){ 

    const char* tempName; 
    const char* checkNormal; 
    const char* unitTemp; 

    switch(mySource){    
        case GAS_SENSOR:
        tempName = "Gas Sensor"; 
        unitTemp = "ppm";
        localSen->sensorType = GAS_SENSOR; 
        cekAnomali(localSen, readValue, normalGas, gasGap, myChar, countLoc); 
        break;
        
        case TEMP_SENSOR: 
        tempName = "Temperature Sensor"; 
        unitTemp = "C";
        localSen->sensorType = TEMP_SENSOR; 
        cekAnomali(localSen, readValue, normalTemp, tempGap, myChar, countLoc);  
        break;
    }
    localSen->readingValue = readValue; 
    localSen->timestampSensor = xTaskGetTickCount(); 
    checkNormal = (localSen ->abnormalValue ) ? "Abnormal" : "Normal"; 

    queueSensor(localSen, localDump, tempName, checkNormal, unitTemp); 
}

static void ARDUINO_ISR_ATTR EmergencyISR(){ 
    
    BaseType_t taskWoken = pdFALSE; 
    EmergencyEvent localEmer; 
    if(gpio_get_level((gpio_num_t)BUTTON_PIN)){
        localEmer.sourceEmer = BUTTON_ISR; 
        localEmer.timestampEmer = xTaskGetTickCountFromISR(); 
        localEmer.sourceId = BUTTON_ID; 
        localEmer.triggerValue = 0; 

        xQueueSendFromISR(gEmerQueue, &localEmer, &taskWoken); 
        if(taskWoken == pdTRUE) portYIELD_FROM_ISR();         
    }
}

static void Task_GasSensor(void *pv){ 
    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[0].taskTime; 

    SensorEvent localSensor, dumpLocal; 
    EmergencyEvent localEmer, dumpEmer;

    float gasProduce = 0;
    int countLonjak = 0;
    char localDesc[64] = "Lonjakan Gas Sensor ke - "; 
        
    for(;;){ 
        //inisiasi untuk memberikan state yang jelas. 
        localSensor.diagnoseSensor = nullptr; 
        localSensor.abnormalValue = false; 
        localSensor.diagTruncate = false;  
        //isThereEmer = inputButtonEmer(&localEmer, &dumpEmer); 
        //if(isThereEmer) vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime));       
        gasProduce = constrain(random(0,900), 50, 900);
        
        if(gasProduce >= 700){ 
            eskalasiEmer(&localEmer, &dumpEmer, GAS_SENSOR, gasProduce); 
        }

        sensorInput(GAS_SENSOR, gasProduce, &localSensor, &dumpLocal, &countLonjak, localDesc); 
        
        vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime)); 
    }
}

static void Task_TempSensor(void *pv){ 
    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[1].taskTime; 

    SensorEvent localSensor, dumpLocal; 
    EmergencyEvent localEmer, dumpEmer;

    float tempProduce = 0;
    int countLonjak = 0;
    char localDesc[64] = "Lonjakan Temperature Sensor ke - "; 
        
    for(;;){ 
        localSensor.diagnoseSensor = nullptr; 
        localSensor.abnormalValue = false; 
        localSensor.diagTruncate = false;  
        //isThereEmer = inputButtonEmer(&localEmer, &dumpEmer); 
        //if(isThereEmer) vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime));       
        tempProduce = constrain(random(0,100), 15, 65);
        
        if(tempProduce >= 55){ 
            eskalasiEmer(&localEmer, &dumpEmer, TEMP_SENSOR, tempProduce); 
        }
        sensorInput(TEMP_SENSOR, tempProduce, &localSensor, &dumpLocal, &countLonjak, localDesc);    
        //mempass sebuah char, cukup dengan pass nama array char langsung saja karena  alokasi memori statis sudah dikonfigurasikan
        vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime)); 
    }
}

static void Task_AlarmCon(void *pv){ 
    xQueueSetMemberHandle xActivatedmember; 
    SensorEvent localSensor; 
    EmergencyEvent localEmer;
    const char* sumberMasalah; 
    const char* jenisMasalah; 
    //cara menggunakan receive pada Set. 

    for(;;){ 
    xActivatedmember = xQueueSelectFromSet(gSetQueue, portMAX_DELAY); 
    if(xActivatedmember == (xQueueSetMemberHandle)(gEmerQueue)) { 
        if(xQueueReceive(gEmerQueue, &localEmer, 0)){ 

            sumberMasalah = (localEmer.sourceId == GAS_SENSOR) ? "Gas Sensor" : (localEmer.sourceId == TEMP_SENSOR) ? "Temperature Sensor" : "ISR Button"; 
            jenisMasalah = (localEmer.sourceEmer == SENSOR_ESCALATION) ? "Masalah Sensor" : "Interupsi Pengguna";
           if(localEmer.sourceId == GAS_SENSOR){  
                Serial.printf("[%lu]Alarm Controller(Emergency) -- %s\nSumber -> %s\n : Tek ->%.1f ppm melampaui batas.\n", localEmer.timestampEmer, jenisMasalah, sumberMasalah, localEmer.triggerValue); 
           }
           else if(localEmer.sourceId == TEMP_SENSOR){ 
                Serial.printf("[%lu]Alarm Controller(Emergency) -- %s\nSumber -> %s\n : Suhu ->%.1f C melampaui batas.\n", localEmer.timestampEmer, jenisMasalah, sumberMasalah, localEmer.triggerValue); 
           }
           else if(localEmer.sourceId == BUTTON_ID){ 
                Serial.printf("[%lu]Alarm Controller(Emergency) -- %s\nSumber -> %s\n", localEmer.timestampEmer, jenisMasalah, sumberMasalah);        
           }
        }
    }
    
        if(xActivatedmember == (xQueueSetMemberHandle)(gSensorQueue)){ 
            if(xQueueReceive(gSensorQueue, &localSensor, 0)){
    
                if(localSensor.sensorType == GAS_SENSOR){
                    Serial.printf("[%lu]Alarm Controller(Sensor) : Tek ->%.1f ppm, Diagnostik -> %s\nPool terpakai: %d/6\n", localSensor.timestampSensor, localSensor.readingValue, localSensor.diagnoseSensor ? localSensor.diagnoseSensor : "None", globalPoolCount); 
                }  //menggunakan ternary untuk localSensor.diagnoseSensor untuk mencegah loadprohibited panic.
                else if(localSensor.sensorType == TEMP_SENSOR){
                    Serial.printf("[%lu]Alarm Controller(Sensor) : Tek ->%.1f C, Diagnostik -> %s\nPool terpakai: %d/6\n", localSensor.timestampSensor, localSensor.readingValue, localSensor.diagnoseSensor ? localSensor.diagnoseSensor : "None", globalPoolCount);   
                }
            FreePool((void *)localSensor.diagnoseSensor);        
            }
        }
    }
}

static void Task_MemMonitor(void *pv){ 
    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[3].taskTime; 
    
    uint32_t freeHeap;
    BaseType_t alarmWM;
    
    for(;;){ 
        freeHeap = xPortGetFreeHeapSize(); 
        alarmWM = uxTaskGetStackHighWaterMark(&MyTask[2].taskHandle);
        
        
        Serial.printf("Monitor: Heap bebas yang tersisa -> %d, HWM dari AlarmWM %i (%s)\n", freeHeap, alarmWM, ((freeHeap * 50) / 100 > alarmWM) ? "Aman" : "Warning");
        vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime)); 
    }
}

TaskFunction_t nameTask[] = {Task_GasSensor, Task_TempSensor, Task_AlarmCon, Task_MemMonitor};

void setup(){

    Serial.begin(115200);  
    pinMode(BUTTON_PIN, INPUT_PULLDOWN); 
    //pin 18 tidak ada internal resistor, jika kita pakai tombol biasa tanpa resistor pulldown di PCB. 
    //pin akan berada dalam status floating dan memicu interupsi ribuan kali.
    bool initFailed = false;
    //inisialisasi interrupt 

    attachInterrupt(digitalPinToInterrupt(BUTTON_PIN), EmergencyISR, RISING);
    //interrupt aktif  saat sinyal pin input berubah dari LOW ke HIGH. 

    gSensorQueue = xQueueCreate(sensorCap, sizeof(SensorEvent)); 
    gEmerQueue = xQueueCreate(EmerCap, sizeof(EmergencyEvent)); 
    gSetQueue = xQueueCreateSet(sensorCap + EmerCap); 

    if(gSensorQueue == NULL || gEmerQueue == NULL || gSetQueue == NULL) { 
        initFailed = true;
    } 

    else {
        xQueueAddToSet(gSensorQueue, gSetQueue); 
        xQueueAddToSet(gEmerQueue, gSetQueue); 

        for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]); i++) { 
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
    //tambahan hehe
    if(initFailed) {
        Serial.println("ERR: Startup gagal sebagian, melakukan rollback resource...");
        for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]); i++) {
            if(MyTask[i].taskHandle != NULL) { 
                    vTaskDelete(MyTask[i].taskHandle);
                    MyTask[i].taskHandle = NULL;           
            }
        }

        if(gSensorQueue != NULL) {
            vQueueDelete(gSensorQueue);
            gSensorQueue = NULL;
        }
        if(gEmerQueue != NULL) {
            vQueueDelete(gEmerQueue);
            gEmerQueue = NULL;
        }
        if(gSetQueue != NULL) {
            vQueueDelete(gSetQueue);
            gSetQueue = NULL;
        }
    }
}

void loop() {
    vTaskDelay(portMAX_DELAY);
}
