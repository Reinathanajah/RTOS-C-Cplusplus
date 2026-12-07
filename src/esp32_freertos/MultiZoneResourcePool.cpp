#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>
#include <ctype.h>
#include <limits.h>

constexpr size_t kPoolSize = 4;
constexpr size_t kZoneCount = 3;
constexpr uint8_t kNoOwner = 0xFF;

struct EquipmentSlot {
  bool inUse;
  uint8_t ownerZoneId;       // kNoOwner jika tidak dipakai
  uint32_t allocCount;       // Berapa kali slot ini pernah dialokasi
};

struct PoolLedger {
  EquipmentSlot slots[kPoolSize];

  uint32_t totalAllocations;     // Jumlah total alokasi sukses (semua zone)
  uint32_t totalReleases;        // Jumlah total release sukses
  uint32_t allocationFailures;   // Jumlah total kegagalan (pool penuh)

  uint32_t zoneAllocCount[kZoneCount];   // Alokasi sukses per zone
  uint32_t zoneReleaseCount[kZoneCount]; // Release sukses per zone
  uint32_t zoneFailCount[kZoneCount];    // Gagal alokasi per zone

  uint32_t revision;
};


static_assert(std::is_trivially_copyable<EquipmentSlot>::value, "Gak Copyable.");
static_assert(std::is_trivially_copyable<PoolLedger>::value, "Gak Copyable.");

EquipmentSlot GlobalSlot {false, kNoOwner, 0}; 

PoolLedger GlobalPool {{GlobalSlot, GlobalSlot, GlobalSlot, GlobalSlot},
                         0, 0, 0, {0, 0, 0}, {0, 0, 0}, {0, 0, 0}};

struct Task { 
    const char* taskName; 
    uint32_t taskTime;
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

struct ZTaskConfig { 
    uint8_t zoneId; 
    uint32_t periodTime; 
}; 

Task ZTask[] = { 
    {"ZoneTask0", 0, 2, 2048, 0, NULL},
    {"ZoneTask1", 0, 2, 2048, 0, NULL},
    {"ZoneTask2", 0, 2, 2048, 0, NULL}
};

ZTaskConfig ZTaskConf[] = { 
    {0, 200}, 
    {1, 300}, 
    {2, 250}
};

Task MyTask[] = {
    {"SupervisorTask", 1500, 3, 2048, 0, NULL}
}; 

SemaphoreHandle_t poolMutex = NULL; 

enum State { 
    IDLE, 
    USING, 
    RELEASING
}; 

//best practice, apabila saat pass, yang dikirim adalah int yang dimana 
//ukurannya sama dengan *, dan variabel itu hanya diambil dan tidak memiliki kepentingan untuk diubah.
//maka pass by value aja.
static State Allocate_Zone(State taskState, PoolLedger *GlobalPool, int *localIndex, uint8_t zoneId, int *cycleLeft) { 

    TickType_t toUpdate; 

    switch(taskState) {
        //kode yang ditaruh sebelum case pertama tidak akan pernah dieksekusi. Variabel yang dideklarasi dalam 
        //switch tapi di atas case, akan ada crosses initialziation.
        case IDLE: 
            bool SuccessAlocate = false; 
            if(xSemaphoreTake(poolMutex,pdMS_TO_TICKS(20))){ 
                for(int i = 0; i < kPoolSize; i++) { 

                    if(GlobalPool->slots[i].inUse == false) { 
                        GlobalPool->slots[i].ownerZoneId = zoneId;
                        GlobalPool->slots[i].inUse = true; 
                        GlobalPool->slots[i].allocCount++; 
                        GlobalPool->totalAllocations++; 
                        GlobalPool->zoneAllocCount[zoneId]++;
                        *localIndex = i;
                        SuccessAlocate = true; 
                        break;
                    }
                }
                if(SuccessAlocate) {
                    xSemaphoreGive(poolMutex); 
                    *cycleLeft = zoneId + 3;
                    toUpdate = xTaskGetTickCount();
                    Serial.printf("[%lu]Zone%d: Allocated slot = %d (Cycles left = %d)\n",toUpdate, zoneId, *localIndex, *cycleLeft);
                    return USING; 
                }
                else { 
                    GlobalPool->allocationFailures++; 
                    GlobalPool->zoneFailCount[zoneId]++; 
                    xSemaphoreGive(poolMutex); 
                    toUpdate = xTaskGetTickCount();
                    Serial.printf("[%lu] Zone%d: Alloc Failed, pool is full.\n",toUpdate, zoneId);
                    return IDLE; 
                }
            }
            else { 
                return taskState;
            }
        
        case USING:
                //kondisi ini menyebabkan apabila 1, dan selanjutnya dikurang menjadi 0
                //ia bukannya releasing tapi tetap dengan USING.
                //pindahkan ke dekat RELEASING
                (*cycleLeft)--;
                toUpdate = xTaskGetTickCount();
                Serial.printf("[%lu]Zone%d: Using slot = %d (Cycles left = %d)\n",toUpdate, zoneId, *localIndex, *cycleLeft);
                if(*cycleLeft == 0) {
                    return RELEASING;
                }
                return USING;
        
        case RELEASING: 
            if(xSemaphoreTake(poolMutex,pdMS_TO_TICKS(20))) {
               //mencegah apabila terjadi race condition pada localIndex yang membuatnya menjadi 255, maka kita cek dulu indeksnya
                if(*localIndex >= 0 && *localIndex < kPoolSize && GlobalPool->slots[*localIndex].ownerZoneId == zoneId) { 
                        GlobalPool->slots[*localIndex].ownerZoneId = kNoOwner;
                        GlobalPool->slots[*localIndex].inUse = false; 
                        GlobalPool->zoneReleaseCount[zoneId]++;
                        GlobalPool->totalReleases++; 

                        xSemaphoreGive(poolMutex); 
                        int releasedSlot = *localIndex; //simpan sebelum diubah jadi kNoOwner
                        *localIndex = kNoOwner;
                        toUpdate = xTaskGetTickCount();
                        Serial.printf("[%lu]Zone%d: Release slot = %d\n",toUpdate, zoneId, releasedSlot);
                    }
                else { 
                    GlobalPool->revision++; 
                    xSemaphoreGive(poolMutex); 
                    Serial.printf("Error, Ownership slot indeks-%d tidak cocok dengan kepemilikan Zone %d\n", *localIndex, zoneId); 
                }
                return IDLE;
            }
            else { 
                return taskState;
            }
    }
    return taskState;
}

static void Task_Zone(void *pv) { 

    TickType_t xLastWakeTIme = xTaskGetTickCount(); 
    ZTaskConfig localConf = *static_cast<ZTaskConfig *>(pv); 


    uint32_t periodTime = localConf.periodTime; 
    uint8_t zoneId = localConf.zoneId; 
    int localIndex = kNoOwner;
    int useCyclesRemaining = 0;
    State localState = IDLE; 

    for(;;) { 
        localState = Allocate_Zone(localState, &GlobalPool, &localIndex, zoneId, &useCyclesRemaining);
        vTaskDelayUntil(&xLastWakeTIme, pdMS_TO_TICKS(periodTime));
    }
}

static void printSnapshot(PoolLedger *localPool, TickType_t *xNow) { 

    int totalAlloc = 0;
    int totalUse = 0;
    for(int i = 0; i < kZoneCount; i++) { 
        totalAlloc += localPool->zoneAllocCount[i];
    }

    Serial.printf("[%lu] --Supervisor Report--\n", *xNow);
    for(int i = 0; i < kPoolSize; i++) { 
        if(localPool->slots[i].inUse == false) {
            Serial.printf("Slot ke - %d Free | AllocationCount = %d\n", i, localPool->slots[i].allocCount); 
        }
        else { 
            Serial.printf("Slot ke - %d in use by Z%d | AllocationCount = %d\n", i, localPool->slots[i].ownerZoneId, localPool->slots[i].allocCount); 
            totalUse++;
        }
    }
    bool OccupOk = ((localPool->totalAllocations - localPool->totalReleases) == totalUse);

    Serial.println("---\n");

    for(int i = 0; i < kZoneCount; i++) { 
        Serial.printf("Zone%d: Alloc = %d, Release = %d, Fail = %d\n", i, localPool->zoneAllocCount[i], localPool->zoneReleaseCount[i], localPool->zoneFailCount[i]); 
    }
    Serial.printf("---\nTotal Alloc = %d,\nTotal Release = %d,\n Total Alloc Fail = %d,\nTotal Revision = %d\nUtilization = %d\nInvariant Pool Occupancy : %s, Invariant  Alloc : %s\n", localPool->totalAllocations, localPool->totalReleases, localPool->allocationFailures, localPool->revision, (totalUse*100)/kPoolSize, OccupOk ? "OK" : "NO OK", (totalAlloc == localPool->totalAllocations) ? "OK" : "NO OK");
}

static void Task_Supervisor(void *pv) { 

    TickType_t xLastWakeTIme = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[0].taskTime;
    PoolLedger localPool; 
    int snapTimeOut = 0; 
    
    for(;;) { 
        if(xSemaphoreTake(poolMutex, pdMS_TO_TICKS(20))) { 
            localPool = GlobalPool;
            xSemaphoreGive(poolMutex);
            TickType_t xNow = xTaskGetTickCount();
            printSnapshot(&localPool, &xNow);
        }
    vTaskDelayUntil(&xLastWakeTIme, pdMS_TO_TICKS(periodTime));   
    }
}

TaskFunction_t nameTask[] = {Task_Zone, Task_Supervisor};

void setup(){
    Serial.begin(115200); 
    
    bool initFailed = false;

    poolMutex = xSemaphoreCreateMutex();

    if(poolMutex == NULL) { 
        initFailed = true;
    } 
    else {
        for(int i = 0; i < 3; i++) { 
            if(xTaskCreatePinnedToCore(
                nameTask[0], 
                ZTask[i].taskName, 
                ZTask[i].taskStack, 
                (void *)&ZTaskConf[i],
                ZTask[i].priorityTask, 
                &ZTask[i].taskHandle, 
                ZTask[i].coreId
            ) != pdPASS) {
                initFailed = true;
                break;
            }
        }
    }
    
    if(!initFailed){
            if(xTaskCreatePinnedToCore(
                nameTask[1], 
                MyTask[0].taskName, 
                MyTask[0].taskStack, 
                nullptr,
                MyTask[0].priorityTask, 
                &MyTask[0].taskHandle, 
                MyTask[0].coreId
                ) != pdPASS) {
                initFailed = true;
        }  
    }
    // Mekanisme rollback pembersihan resource saat inisialisasi gagal parsial
    if(initFailed) {
        Serial.println("ERR: Startup gagal sebagian, melakukan rollback resource...");
        for(int i = 0; i < 3; i++) {
            if(ZTask[i].taskHandle != NULL) {
                vTaskDelete(ZTask[i].taskHandle);
                ZTask[i].taskHandle = NULL;
            }
        }

        if(MyTask[0].taskHandle != NULL) { 
                vTaskDelete(MyTask[0].taskHandle);
                MyTask[0].taskHandle = NULL;           
        }
        if(poolMutex != NULL) {
            vSemaphoreDelete(poolMutex);
            poolMutex = NULL;
        }
    }
}

void loop() {
    vTaskDelay(portMAX_DELAY);
}
