#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>
#include <ctype.h>
#include <limits.h>

static constexpr int dockCount = 3; 
static constexpr int notOwnDock = 0xFF; 
struct Task { 
    const char* taskName; 
    int id; 
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

struct DockConf { 
    bool dockBusy[dockCount]; 
    uint8_t totalCharged; 
    uint8_t totalAbandoned; 
}; 

DockConf globalDock {{false, false, false}, 0, 0}; 

Task MyTask[] = {
    {"BikeTask1", 1, 2, 2048, 0, NULL},
    {"BikeTask2", 2, 2, 2048, 0, NULL},
    {"BikeTask3", 3, 2, 2048, 0, NULL},
    {"BikeTask4", 4, 2, 2048, 0, NULL},
    {"BikeTask5", 5, 2, 2048, 0, NULL},
    {"BikeTask1", 6, 2, 2048, 0, NULL},
}; 

SemaphoreHandle_t dockSlot = NULL; 
SemaphoreHandle_t bikesDone = NULL; 
SemaphoreHandle_t stateMutex = NULL; 

static void Task_Bike(void *pv) {
    
    int localId = (int)(uintptr_t)pv;
    int localDock = notOwnDock;
    int T = 800 + localId * 150; 
    int maxTrytoFinish = 0;
    int firstTry = 1; 
    bool successTry = false; 
    int localAbandoned = 0; 

    for(;;) { 

    
        while(maxTrytoFinish < 3 && successTry == false) {
            Serial.printf("Bike - %d Tibe, mencoba pesan dock... | Percobaan ke - %d\n", localId, firstTry); 
            if(xSemaphoreTake(dockSlot, pdMS_TO_TICKS(1500))){ 
                if(xSemaphoreTake(stateMutex, pdMS_TO_TICKS(50))){ 
                    for(int i = 0; i < dockCount; i++){ 
                        if(globalDock.dockBusy[i] == false) { 
                            globalDock.dockBusy[i] = true; 
                            localDock = i; 
                            break; 
                        }
                    }
                    xSemaphoreGive(stateMutex); 
                    if(localDock != notOwnDock && localDock < dockCount){
                        Serial.printf("Bike-%d menempati Dock #%d, mengisi daya selama %d ms\n", localId, localDock, T); 
                        vTaskDelay(pdMS_TO_TICKS(T)); 

                        if(xSemaphoreTake(stateMutex, pdMS_TO_TICKS(50))){
                            if(globalDock.dockBusy[localDock] == true) { 
                                globalDock.dockBusy[localDock] = false; 
                                globalDock.totalCharged++;
                                int tempIndex = localDock; 
                                localDock = notOwnDock;
                                xSemaphoreGive(stateMutex); 
                                Serial.printf("Bike ke - %d Selesai, Dock %d dilepas.\n", localId, tempIndex);
                                }
                            else { 
                                xSemaphoreGive(stateMutex); 
                                Serial.printf("Bike-%d: Terdapat ketidaksesuaian pada nomor Dock.\n",localId); 
                                goto retry_end;
                                }
                        }
                        else {
                            Serial.printf("Bike-%d: Tidak bisa melepas Dock \n", localId);
                            goto retry_end; 
                        }
                        xSemaphoreGive(dockSlot); 
                        successTry = true; 
                    }
                    else { 
                        Serial.printf("Bike ke - %d : Nomor Dock tidak sesuai pada yang tertera.\n", localId); 
                        goto retry_end;
                        }      
                    }
                else { 
                    Serial.printf("Bike-%d tidak dapat menempati Dock\n", localId); 
                    retry_end:
                    //lebih baik pake fungsi pembantu bool, jadi fungsi goto goto itu bisa dihilangkan dengan return false saja. 
                    maxTrytoFinish++; 
                    firstTry++;  
                    xSemaphoreGive(dockSlot); //pengemmbalian yang attempt torned. 
                    }
                }
                else { 
                    Serial.printf("Bike ke-%d: Tidak bisa me-reservasi Dock / Percobaan ke - %d\n", localId, firstTry);
                    //ulang dari awal. //ingat ia tidak dapat dock ya.
                    maxTrytoFinish++; 
                    firstTry++;  
                    vTaskDelay(pdMS_TO_TICKS(300));                 
            }
        } 
        if(successTry){
            xSemaphoreGive(bikesDone);
            vTaskDelete(nullptr);//menghapus dirinya sendiri. 
        }
        else {    
            if(xSemaphoreTake(stateMutex, pdMS_TO_TICKS(50))) {
                if(localAbandoned < 1) {
                    globalDock.totalAbandoned++; 
                    xSemaphoreGive(stateMutex);       
                }
                else {
                globalDock.totalAbandoned += localAbandoned; 
                xSemaphoreGive(stateMutex); //menghapus dirinya sendiri.
                }
            //kalo dia menyerah, maka dockslot jangan diambil untuk dockSlot print laporan akhir. 
            xSemaphoreGive(bikesDone);
            Serial.printf("Bike ke %d menyerah, baterai kritis.\n", localId); 
            vTaskDelete(nullptr); 
            }
             else { 
                localAbandoned = 1; //jaga jaga untuk simpan untuk local. 
             }
        }     
    }
}

TaskFunction_t nameTask[] = {Task_Bike};

void setup(){
    Serial.begin(115200); 
    
    bool initFailed = false;

    dockSlot = xSemaphoreCreateCounting(3, 3);
    bikesDone = xSemaphoreCreateCounting(6, 0); 
    stateMutex = xSemaphoreCreateMutex(); 

    if(dockSlot == NULL || bikesDone == NULL || stateMutex == NULL) { 
        initFailed = true;
    } 
    else {
        for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]); i++) { 
            if(xTaskCreatePinnedToCore(
                nameTask[0], 
                MyTask[i].taskName, 
                MyTask[i].taskStack, 
                (void *)MyTask[i].id, //integer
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

        if(dockSlot != NULL) {
            vSemaphoreDelete(dockSlot);
            dockSlot = NULL;
        }
        if(bikesDone != NULL) {
            vSemaphoreDelete(bikesDone);
            bikesDone = NULL;
        }
        if(stateMutex != NULL) {
            vSemaphoreDelete(stateMutex);
            stateMutex = NULL;
        }
    }
}

void loop() {

    for(int i = 0; i < 6; i++){
        xSemaphoreTake(bikesDone, portMAX_DELAY); 
    }

    Serial.printf("Laporan akhir : \nBerhasil : %d,\nMenyerah : %d,\nDock tersisa: %d\n",globalDock.totalCharged, globalDock.totalAbandoned, (int)uxSemaphoreGetCount(dockSlot)); 
    
    vTaskDelay(portMAX_DELAY);
}
