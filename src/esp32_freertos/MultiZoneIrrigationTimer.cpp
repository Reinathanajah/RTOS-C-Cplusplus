#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>
#include <ctype.h>
#include <limits.h>

static constexpr int kZoneSize = 3; 

static constexpr int zoneLED[] = {18, 19, 20}; 

TimerHandle_t xZoneTimer = NULL; 
TimerHandle_t xReportTimer = NULL; 
QueueHandle_t gtimerNotice = NULL; 
QueueHandle_t gReportNotice = NULL; 

struct TimerConf { 
    const char* tName; 
    UBaseType_t tType; 
    uint8_t tId; 
    TimerCallbackFunction_t tFunc; 
}; 

struct ZoneConfig {
    uint32_t durationSec;   // Durasi penyiraman (default: Z1=10, Z2=15, Z3=20)
    uint32_t actualRunMs;   // Berapa lama zona benar-benar berjalan (diukur)
    uint32_t cycleCount;    // Berapa kali zona ini sudah menyelesaikan penyiraman
};

ZoneConfig zonePool[kZoneSize]{ 
    {1000, 0, 0}, 
    {2000, 0, 0}, 
    {3000, 0, 0}
};

struct Task { 
    const char* taskName; 
    uint32_t taskTime; 
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

Task MyTask[] = {
    {"irrigationControllerTask", 250, 3, 2048, 0, NULL}, //flat loop
    {"StatusReporterTask", 150, 2, 2048, 0, NULL},
    {"HeartbeatTask", 0, 1, 2048, 0, NULL}
}; 

enum irrigationState { IDLE, START, TRANSITION, WAITING};
enum ZoneNoticeType { ZONE_EXPIRED, REPORT_TICK };

irrigationState globalState = IDLE; 

struct ZoneNotice {
    ZoneNoticeType type;
    uint8_t zoneNumber;    // 1-3 untuk ZONE_EXPIRED, 0 untuk REPORT_TICK
    TickType_t callbackTick;
};

int zoneWorkID = 0; //place holder;

static TickType_t startZone = 0, endZone = 0; 

static void ZoneCallback(TimerHandle_t xTimer) { 
    uint8_t tId = (uintptr_t)pvTimerGetTimerID(xTimer);
    ZoneNotice localNotice;
    localNotice = {ZONE_EXPIRED, zoneWorkID, xTaskGetTickCount()};

    xQueueOverwrite(gtimerNotice, &localNotice); 
}

static void ReportCallback(TimerHandle_t xTimer) { 
    uint8_t tId = (uintptr_t)pvTimerGetTimerID(xTimer);
    ZoneNotice localNotice;
    localNotice = {REPORT_TICK, 0, xTaskGetTickCount()};

    xQueueOverwrite(gReportNotice, &localNotice); 
}

//inget prinsip forward declaration 
TimerConf MyTimer[]{ 
    {"ZoneTimer", pdFALSE, 1, ZoneCallback}, 
    {"ReportTimer", pdTRUE, 2, ReportCallback} //one shote timer semua. 
};

static void WakeZone(int *Id, TickType_t *startZ){

    digitalWrite(zoneLED[*Id - 1], HIGH);
    xTimerChangePeriod(xZoneTimer, pdMS_TO_TICKS(zonePool[*Id - 1].durationSec), pdMS_TO_TICKS(50)); 
    xTimerStart(xZoneTimer, pdMS_TO_TICKS(50));   
    *startZ = xTaskGetTickCount(); 

}

static void CloseZone(int *Id, TickType_t *startZ, TickType_t *endZ){
    
    *endZ = xTaskGetTickCount();   
    digitalWrite(zoneLED[*Id - 1], LOW);
    zonePool[*Id - 1].cycleCount++;  
    zonePool[*Id - 1].actualRunMs = (*endZ - *startZ)  * portTICK_PERIOD_MS; 
}

static void ForceCloseZone(int *Id){ 
    digitalWrite(zoneLED[*Id - 1], LOW);
    xTimerStop(xZoneTimer, pdMS_TO_TICKS(50)); 
    *Id = 0; 
    zoneWorkID = 0; 
}

static irrigationState takeInput(String *s){ 
    const char *inputSerial = s->c_str(); 
    
    int tempId; 
    int tempDur; 

    if(strncmp(inputSerial, "START", 5) == 0){ 
        return START; 
    }
    else if(strncmp(inputSerial, "STOP", 4) == 0){ 
        if(globalState != IDLE){
            ForceCloseZone(&zoneWorkID); 
        }
        return IDLE; 
    }

    else if(strncmp(inputSerial, "SET:", 4) == 0){ 
        const char *argInput = inputSerial + 4; 
        sscanf(argInput, "%d:%d", &tempId, &tempDur); 

        if (globalState == IDLE) {
            tempDur = constrain(tempDur, 1000, 120000); 
            if (tempId > 0 && tempId <= kZoneSize) { 
                zonePool[tempId - 1].durationSec = tempDur; 
            }
            return IDLE; 
        }
        return globalState; 
    }

    else if(strncmp(inputSerial, "STATUS", 6) == 0){

        if(globalState != IDLE && globalState != START){ 

            TickType_t periodTime =  xTimerGetPeriod(xZoneTimer); 
            TickType_t currentTime = xTaskGetTickCount(); 
            TickType_t targetTime = xTimerGetExpiryTime(xZoneTimer);
            
            if(targetTime > currentTime){
            TickType_t elapsedTime = currentTime - startZone; 
            Serial.printf("State : Running | Zone : %d | Elapsed : %ds / %ds\n", zoneWorkID, (elapsedTime * portTICK_PERIOD_MS) / 1000, (periodTime * portTICK_PERIOD_MS) / 1000);
            }
            else {
            Serial.printf("State : Running | Zone : %d | Overlap (Drift detected!)\n", zoneWorkID); 
            }
        }

        Serial.printf("Zone 1 --> Duration : %ds | Cycles : %d | Last run : %dms,\n",zonePool[0].durationSec / 1000, zonePool[0].cycleCount, zonePool[0].actualRunMs); 
        Serial.printf("Zone 2 --> Duration : %ds | Cycles : %d | Last run : %dms,\n",zonePool[1].durationSec / 1000, zonePool[1].cycleCount, zonePool[1].actualRunMs); 
        Serial.printf("Zone 3 --> Duration : %ds | Cycles : %d | Last run : %dms,\n",zonePool[2].durationSec / 1000, zonePool[2].cycleCount, zonePool[2].actualRunMs); 
    
    return globalState; 
    }

  return globalState; 
}

static void Task_IrrigationController(void *pv){ 
    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[0].taskTime; 
    ZoneNotice localNotice; 
    float summaryTime = 0; 


    for(;;){ 
        while(Serial.available()){ 
            String line = Serial.readStringUntil('\n'); 
            line.trim(); 
            globalState = takeInput(&line); 
        }
        switch(globalState){ 

            case START: 
            zoneWorkID++; 
            globalState = TRANSITION; 
            break; 

            case TRANSITION: 
            xTimerStart(xReportTimer, pdMS_TO_TICKS(50)); 
            WakeZone(&zoneWorkID, &startZone); 
            globalState = WAITING; 
            break; 


            case WAITING:
            if(xQueueReceive(gtimerNotice, &localNotice, 0)){ 
                if(localNotice.zoneNumber == zoneWorkID && localNotice.type == ZONE_EXPIRED && zoneWorkID != 3){ 
                    CloseZone(&zoneWorkID, &startZone, &endZone); 
                    globalState = START; 
                }
                else if(localNotice.zoneNumber == zoneWorkID && localNotice.type == ZONE_EXPIRED && zoneWorkID == 3){
                    CloseZone(&zoneWorkID, &startZone, &endZone); 
                    globalState = IDLE; 
                    zoneWorkID = 0; //reset

                    for(int i = 0; i < kZoneSize; i++){ 
                        summaryTime += (float)zonePool[i].actualRunMs / 1000.0f; 
                    }
                    Serial.printf("Cycle Complete, Total time : %.1fs\n Zone 1: %.2fs, Zone 2: %.2fs, Zone 3: %.2f\n",summaryTime, (float)zonePool[0].actualRunMs / 1000.0f, (float)zonePool[1].actualRunMs / 1000.0f, (float)zonePool[2].actualRunMs / 1000.0f);
                    summaryTime = 0; 
                }
            }
            break; 

            case IDLE: 
            xTimerStop(xReportTimer, pdMS_TO_TICKS(50)); 
            break; 
        }
        vTaskDelayUntil(&xLastWakeTime, periodTime); 
    }
}

static void Task_Reporter(void *pv){ 

    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[1].taskTime; 
    ZoneNotice localNotice; 
    TickType_t xNow = 0; 
    int localId; 

    for(;;){ 
    
    if(xQueueReceive(gReportNotice, &localNotice,  0)){ 
        localId = zoneWorkID; 
        if(localNotice.type == REPORT_TICK && zoneWorkID > 0){ 
            xNow = xTaskGetTickCount();
            TickType_t periodTime =  xTimerGetPeriod(xZoneTimer); 
            TickType_t targetTime = xTimerGetExpiryTime(xZoneTimer);
            
                if(targetTime > xNow){
                    TickType_t elapsedTime = xNow - startZone; 
                    Serial.printf("Report : Time -> %d ms, Zone -> %d, Elapsed -> %ds, Cycle -> %d\n", xNow * portTICK_PERIOD_MS, zoneWorkID, (elapsedTime * portTICK_PERIOD_MS) / 1000, zonePool[zoneWorkID - 1].cycleCount);
                }
                else { 
                    Serial.printf("Report : Time -> %d ms, Zone -> %d, Overlap\n", xNow * portTICK_PERIOD_MS, zoneWorkID);
                }
            }
        }
    vTaskDelayUntil(&xLastWakeTime, periodTime);
    }   
}

static void Task_Heartbeat(void *pv){ 

    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = 50; 

    for(;;){ 
    
    int lastState = digitalRead(LED_BUILTIN); 
    int targetState = 1 - lastState; 
        switch(globalState){ 

            case TRANSITION: 
            case WAITING: 
            digitalWrite(LED_BUILTIN, targetState); 
            periodTime =  100; 
            break; 

            default: 
            digitalWrite(LED_BUILTIN, targetState); 
            periodTime =  500; 
            break;     
        }
    vTaskDelayUntil(&xLastWakeTime, periodTime);
    }   
}


TaskFunction_t nameTask[] = {Task_IrrigationController, Task_Reporter, Task_Heartbeat};

void setup(){

    Serial.begin(115200);  
    bool initFailed = false;
    pinMode(LED_BUILTIN, OUTPUT); 

    for(int i = 0; i < kZoneSize; i++){ 
    pinMode(zoneLED[i], OUTPUT); 
    }
    
    gtimerNotice = xQueueCreate(1, sizeof(ZoneNotice));
    gReportNotice = xQueueCreate(1, sizeof(ZoneNotice));

    xZoneTimer = xTimerCreate(MyTimer[0].tName,
                                    1,
                                MyTimer[0].tType, 
                                (void *)MyTimer[0].tId, 
                                MyTimer[0].tFunc);

    xReportTimer = xTimerCreate(MyTimer[1].tName,
                                pdMS_TO_TICKS(3000),
                                MyTimer[1].tType, 
                                (void *)MyTimer[1].tId, 
                                MyTimer[1].tFunc);

    if(xZoneTimer == NULL || xReportTimer == NULL || gReportNotice == NULL || gtimerNotice == NULL) { 
        initFailed = true;
    } 
    else {
        for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]); i++) { 
            if(xTaskCreatePinnedToCore(
                nameTask[i], 
                MyTask[i].taskName, 
                MyTask[i].taskStack, 
                nullptr, //integer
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
        for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]); i++) {
            if(MyTask[i].taskHandle != NULL) { 
                    vTaskDelete(MyTask[i].taskHandle);
                    MyTask[i].taskHandle = NULL;           
            }
        }

        if(xZoneTimer != NULL) {
            xTimerDelete(xZoneTimer, pdMS_TO_TICKS(50));
            xZoneTimer= NULL;
        }
        if(xReportTimer != NULL) {
            xTimerDelete(xReportTimer, pdMS_TO_TICKS(50));
            xReportTimer= NULL;
        }
        if(gtimerNotice != NULL) {
            vQueueDelete(gtimerNotice);
            gtimerNotice = NULL;
        }
        if(gReportNotice != NULL) {
            vQueueDelete(gReportNotice);
            gReportNotice = NULL;
        }
    }
}

void loop() {
    vTaskDelay(portMAX_DELAY);
}
