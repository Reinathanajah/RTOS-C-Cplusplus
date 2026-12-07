#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>
#include <ctype.h>
#include <limits.h>

#define SCANNER_DELAY 20
//mekanisme Queue sebagian besar dibuat unblocking. 
#define MAX_LINE_LEN 25

static const uint8_t stationId[] = {1, 2, 3}; 

struct PackageJob {
    uint32_t sequence; 
    uint32_t weightGrams; //clamp 100 - 5000 
    uint8_t destBin;
};

struct SortReport { 
    char armId; 
    uint32_t sequence; //lokal
    uint8_t destBin; 
    uint32_t durationMs; 
    uint32_t droppedBeforeThis; //lokal
}; 

enum State { 
    PAUSED,
    RESUMED
};

static_assert(std::is_trivially_copyable<PackageJob>::value, "Gak Copyable.");
static_assert(std::is_trivially_copyable<SortReport>::value, "Gak Copyable.");
static_assert(std::is_trivially_copyable<State>::value, "Gak Copyable.");


struct Task { 
    const char* taskName; 
    uint32_t taskTime;
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

Task MyTask[] = {
    {"ScannerTask", 250, 3, 2048, 0, NULL},
    {"SupervisorTask", 1000, 1, 2048, 0, NULL}
}; 

Task ArmTask[] { 
    {"ArmTaskA", 0, 2, 2048, 0, NULL},
    {"ArmTaskB", 0, 2, 2048, 0, NULL}
}; 

char armId[] = {'A','B'};

QueueHandle_t gJobQueue = NULL;
QueueHandle_t gLineStateQueue = NULL;
QueueHandle_t gReportQueue = NULL;

State defaultState = PAUSED;

static bool setState(char *stateInput) { 
    State lineStateIn;
    while(*stateInput == ' ')stateInput++; 

    if(*stateInput == '\0') return false; 

    if(strncmp(stateInput,"pause",5) == 0) { 
        lineStateIn = PAUSED;
        xQueueOverwrite(gLineStateQueue, &lineStateIn);
        return true;
    }

    else if(strncmp(stateInput,"resume",6) == 0) { 
        lineStateIn = RESUMED;
        xQueueOverwrite(gLineStateQueue, &lineStateIn);
        return true;
    }

    return false; 
}


static void Task_Scanner(void *pv) {

    TickType_t xLastWakeTIme = xTaskGetTickCount(); 
    uint32_t periodTime = (uint32_t)MyTask[0].taskTime; 
    State lineState;
    PackageJob jobPackage; 
    int jobCounter = 0;

    jobPackage = { 0, 0, 0};

    for(;;) {
        jobPackage.sequence++; 
        jobPackage.weightGrams = constrain(random(100,6000), 100, 5000);
            //? itu berarti maka, : berarti else (nested ternary)
            //contoh penggunaan constraint agar langsung memclamp. 
        jobPackage.destBin = random(0,10); 

        if (jobPackage.destBin >= 0 && jobPackage.destBin <= 3) { 
            xQueuePeek(gLineStateQueue, &lineState, 0);

            switch(lineState) { 
                case PAUSED : 
                break; 

                case RESUMED : 
                if(!xQueueSend(gJobQueue, (void *)&jobPackage, pdMS_TO_TICKS(SCANNER_DELAY))) { 
                    jobCounter++;
                }
            }
        }
        else { 
            jobCounter++;
        }
    vTaskDelayUntil(&xLastWakeTIme, pdMS_TO_TICKS(periodTime));
    }
}

static void Task_SortedArm(void *pv) { 
    
    TickType_t xLastWakeTIme = xTaskGetTickCount(); 
    char myId = *static_cast<char *>(pv);
    PackageJob myJob;
    SortReport myReport; 
    uint32_t durationJob = 0;

    myReport = {myId, 0, 0, 0, 0};
    for(;;) { 
        xQueueReceive(gJobQueue, &myJob, portMAX_DELAY);
        durationJob = (myJob.weightGrams / 50);

        durationJob = durationJob < 50 ?  50 : durationJob > 400 ? 400 : durationJob;
        //simpan kembali ke variable. 
        vTaskDelay(pdMS_TO_TICKS(durationJob)); 

        myReport.sequence++; 
        myReport.destBin = myJob.destBin; 
        myReport.durationMs = durationJob; 

        if(!xQueueSend(gReportQueue, &myReport, 0)) { 
            myReport.droppedBeforeThis++; 
        }
    }
}

static void Task_Supervisor(void *pv) { 
    TickType_t xLastWakeTIme = xTaskGetTickCount(); 
    uint32_t periodTime = (uint32_t)MyTask[1].taskTime; 
    SortReport armReport; 
    State lineState;
    static char CommandBuf[MAX_LINE_LEN]; 
    static int cmdIdx = 0;
    //bukan hanya untuk internal file, apabila kita menggunakan static, maka data tersebut akan langsung ditaro di .bss / global, maka tidak aakn mengomsumsi task stack dan akan aman selama peralihan antara task periode 1 detik (nilai nya tidak akan lenyap.)
    for(;;) { 
        for(int i = 0; i < 4; i++) {
        if(xQueueReceive(gReportQueue, &armReport, 0)) {
            Serial.printf("Report : arm = %c, seq = %d, destBin = %d, durationMs = %d, Dropped-before = %d\n", armReport.armId, armReport.sequence, armReport.destBin, armReport.durationMs, armReport.droppedBeforeThis);
        } //karena queue tidak pasti untuk menyentuh angka max : 4, maka pakai for loop saja, apabila tidak berhasil pada iterasi ke -i, maka akan lgsg
        else { 
            break;
            }
        }
        xQueuePeek(gLineStateQueue, &lineState, 0);
        //Peek tidak mengambil data lalu menghapusnya dari Queue, tetapi hanya membaca saja.
        Serial.printf("Line : %s\n", lineState == PAUSED ? "Paused" : "Resumed"); 

        while(Serial.available()) { 
            //char itu hanya menyimpan satu byte saja. 
            char commandIn = (char)Serial.read(); 
            if(commandIn == '\r') continue; 
            if(commandIn == '\0' || commandIn == '\n') { 
                if(cmdIdx > 0) {
                    CommandBuf[cmdIdx] = '\0';
                    setState(CommandBuf);
                    cmdIdx = 0;
                }
            }
            else if(cmdIdx < MAX_LINE_LEN - 1) { 
                CommandBuf[cmdIdx++] = commandIn; 
            }        
        }
        vTaskDelayUntil(&xLastWakeTIme, pdMS_TO_TICKS(periodTime));
        }  
    }

TaskFunction_t nameTask[] = {Task_SortedArm, Task_Scanner, Task_Supervisor};

void setup(){
    Serial.begin(115200); 
    
    bool initFailed = false;

    gJobQueue = xQueueCreate(4, sizeof(PackageJob));
    gLineStateQueue = xQueueCreate(1, sizeof(State));
    gReportQueue = xQueueCreate(6, sizeof(SortReport));

    if(gJobQueue == NULL || gLineStateQueue == NULL || gReportQueue == NULL) { 
        initFailed = true;
    } 
    else {
        xQueueOverwrite(gLineStateQueue, &defaultState);

        for(int i = 0; i < 2; i++) { 
            if(xTaskCreatePinnedToCore(
                nameTask[0], 
                ArmTask[i].taskName, 
                ArmTask[i].taskStack, 
                (void *)&armId[i],
                ArmTask[i].priorityTask, 
                &ArmTask[i].taskHandle, 
                ArmTask[i].coreId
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
        for(int i = 0; i < 2; i++) {
            if(ArmTask[i].taskHandle != NULL) {
                vTaskDelete(ArmTask[i].taskHandle);
                ArmTask[i].taskHandle = NULL;
            }
        }
        for(int i = 0; i < 2; i++) {
            if(MyTask[i].taskHandle != NULL) {
                vTaskDelete(MyTask[i].taskHandle);
                MyTask[i].taskHandle = NULL;
            }
        }
        if(gLineStateQueue != NULL) {
            vQueueDelete(gLineStateQueue);
            gLineStateQueue = NULL;
        }
        if(gJobQueue != NULL) {
            vQueueDelete(gJobQueue);
            gJobQueue = NULL;
        }
        if(gReportQueue != NULL) {
            vQueueDelete(gReportQueue);
            gReportQueue = NULL;
        }
    }
}

void loop() {
    vTaskDelay(portMAX_DELAY);
}
