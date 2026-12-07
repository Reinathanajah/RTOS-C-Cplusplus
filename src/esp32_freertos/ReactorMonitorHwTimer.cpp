#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#define GPIO_34 34
#define GPIO_35 35
#define RESET_PIN 25
#define MAX_LINE_LEN 25

static constexpr int triggerCap = 12;
static constexpr int analysisCap = 2;

//aktifkan spinlock 
portMUX_TYPE muxGLO = portMUX_INITIALIZER_UNLOCKED; 
//timer hardware. 

hw_timer_t  *timerPres = nullptr; 
hw_timer_t *timerTemp  = nullptr;

QueueHandle_t triggerQueue =  NULL; 
QueueHandle_t analysisQueue = NULL; 
QueueHandle_t statusQueue = NULL; 

enum Channel : uint8_t { 
  CH_PRESSURE = 0, 
  CH_TEMPERATURE = 1
}; 

struct ChannelTrigger { 
  Channel channelTri;
  uint32_t sequenceChan;
  TickType_t isrTick;
}; 

struct ReactorBatch { 
  uint32_t batchNumber;
  uint16_t pressureValues[10];
  uint16_t tempValues[5]; 
  uint8_t pressureCount; 
  uint8_t tempCount; 
  TickType_t maxDispatchDelay; 
  uint32_t coalescedTriggers;
  uint32_t topSequence; 
  uint32_t batchDrops;
};

enum ReactorState : uint8_t { 
  STANDBY, 
  HEATING, 
  STABLE, 
  OVERPRESSURE, 
  EMERGENCY_STOP
}; 

struct ReactorStatus { 
  uint32_t batchNumber; 
  ReactorState stateRea; 
  float avgPressure;
  float avgTemp; 
  uint16_t peakPressure; 
  uint32_t consecutiveDangerBatches; 
  uint32_t totalBatches; 
  uint32_t batchDrops;
}; 

struct ChannelStats { 
  uint32_t attempChan; 
  uint32_t queueDrops; 
}; 

ChannelStats GlobalStats[2]; 

static_assert(std::is_trivially_copyable<ChannelTrigger>::value, "ChannelTrigger harus trivially copyable!");
static_assert(std::is_trivially_copyable<ReactorBatch>::value, "ReactorBatch harus trivially copyable!");

struct Task { 
    const char* taskName; 
    uint32_t taskTime; 
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

Task MyTask[] = {
    {"AcquisitionTask", 0, 3, 4096, 0, NULL}, //flat loop
    {"AnalysisTask", 0, 2, 4096, 0, NULL},
    {"CLITask", 100, 1, 4096, 0, NULL}
};
//jika task sering melakukan pemanggilan Serial.printf, naikkan stacknya agar tidak overflow. 

//setiap kali ISR dipanggil, maka struct dibuat baru terus. tidak disimpan. 
static uint32_t seqPres = 0;
static uint32_t seqTemp = 0;

static ReactorState globalState = STANDBY; 
static volatile bool globalStop = false; 
//untuk mencegah cache di core yang berbeda, maka perlu keyword volatile untuk mendistribusikan perubahan. 

static char buffInput[MAX_LINE_LEN]; 
static int buffIdx = 0; //selalu inisialisasi untuk keamanan.

void ARDUINO_ISR_ATTR onPressure(){ 

  ChannelTrigger localTri{CH_PRESSURE, 0, 0};  
  BaseType_t woken = pdFALSE; 

  localTri.sequenceChan = ++seqPres;
  localTri.isrTick = xTaskGetTickCountFromISR(); 
  
  portENTER_CRITICAL_ISR(&muxGLO); 
  GlobalStats[0].attempChan++;
  portEXIT_CRITICAL_ISR(&muxGLO); 
  if(xQueueSendFromISR(triggerQueue, &localTri, &woken)){ 
      portYIELD_FROM_ISR(); 
  }
  else { 
    portENTER_CRITICAL_ISR(&muxGLO); 
    GlobalStats[0].queueDrops++;
    portEXIT_CRITICAL_ISR(&muxGLO);
  }
}

void ARDUINO_ISR_ATTR onTempe(){ 

  ChannelTrigger localTri{CH_TEMPERATURE, 0, 0};  
  BaseType_t woken = pdFALSE; 

  localTri.sequenceChan = ++seqTemp;
  localTri.isrTick = xTaskGetTickCountFromISR(); 
  
  portENTER_CRITICAL_ISR(&muxGLO); 
  GlobalStats[1].attempChan++;
  portEXIT_CRITICAL_ISR(&muxGLO); 
  //jangan bungkus queue ISR dalam spinlock untuk menghemat waktu. //HANYA KHUSUS OPERASI queue send ISRNya
  if(xQueueSendFromISR(triggerQueue, &localTri, &woken)){ 
      portYIELD_FROM_ISR(); 
  }
  else { 
    portENTER_CRITICAL_ISR(&muxGLO); 
    GlobalStats[1].queueDrops++;
    portEXIT_CRITICAL_ISR(&muxGLO);
  }
}

void ARDUINO_ISR_ATTR resetIsr(){ 
  if(timerTemp != nullptr) timerStart(timerTemp); 
  if(timerPres != nullptr) timerStart(timerPres); 
  globalStop = false; 
  //timer restart hanya mengembalikan tick ke nol. tapi tidak pernah me restrat kembali. 
}

static void Task_Acquisition(void *pv){
  
  ChannelTrigger localTri; 
  ReactorBatch localBatch = {};
  //ini deklarasikan sebagai 0. 
   
  localBatch.pressureCount = 0; 
  localBatch.tempCount = 0; 

  int msgCount = 0;
  for(;;){ 
    
    TickType_t localDelay = 0;
    if(globalStop){
    //mencegah starvation.
    msgCount = 0;
    vTaskDelay(pdMS_TO_TICKS(50)); 
    continue; 
    }

    if(!globalStop && msgCount < 1){
      Serial.printf("Memulai mesin Reaktor.\n");
      msgCount++;
    }
    //drain queue, hingga trigger terbaru. 
    //jangan pake critical di Receive.
    if(xQueueReceive(triggerQueue, &localTri, portMAX_DELAY)){ 
      TickType_t xNow = xTaskGetTickCount(); 
      localBatch.topSequence = localTri.sequenceChan; 
      TickType_t curDelay = xNow - localTri.isrTick; 
      //menghindari overwrite.
      if(curDelay > localBatch.maxDispatchDelay){
        localBatch.maxDispatchDelay = curDelay;
      }

      //baca sampel trigger utama
      if(localTri.channelTri == CH_PRESSURE && localBatch.pressureCount < 10){ 
        localBatch.pressureValues[localBatch.pressureCount++] = analogRead(GPIO_34); 
      }
      else if(localTri.channelTri == CH_TEMPERATURE && localBatch.tempCount < 5){ 
        localBatch.tempValues[localBatch.tempCount++] = analogRead(GPIO_35); 
      }

      while(xQueueReceive(triggerQueue, &localTri, 0)){ 
        localBatch.coalescedTriggers++;
        localDelay = xNow - localTri.isrTick;

        xNow = xTaskGetTickCount(); 
        if(localDelay > localBatch.maxDispatchDelay){ 
          localBatch.maxDispatchDelay = localDelay; 
        }
        if(localTri.sequenceChan > localBatch.topSequence) { 
          localBatch.topSequence = localTri.sequenceChan; 
        }

        //baca sampel trigger yang dikuras (coalesced)
        if(localTri.channelTri == CH_PRESSURE && localBatch.pressureCount < 10){ 
          localBatch.pressureValues[localBatch.pressureCount++] = analogRead(GPIO_34); 
        }
        else if(localTri.channelTri == CH_TEMPERATURE && localBatch.tempCount < 5){ 
          localBatch.tempValues[localBatch.tempCount++] = analogRead(GPIO_35); 
        }
      }
    }

    if(localBatch.pressureCount >= 10 && localBatch.tempCount >= 5){ 
      localBatch.batchNumber++; 
      if(!xQueueSend(analysisQueue, &localBatch, pdMS_TO_TICKS(75))){
        localBatch.batchDrops++;         
      }
      //reset. 
      localBatch.pressureCount = 0; 
      localBatch.tempCount = 0; 
      localBatch.coalescedTriggers = 0; 
      localBatch.maxDispatchDelay = 0; //reset. 
      localBatch.topSequence = 0;
    }
  }
}

static void Task_Analysis(void *pv){ 

  ReactorBatch localBatch; 
  ReactorStatus localReactor{0, STANDBY, 0, 0, 0, 0, 0, 0};  
  ReactorState lastState = STANDBY; 
  uint8_t overpressureCount = 0;

  for(;;){ 
    if(globalStop){
    //mencegah starvation.
    vTaskDelay(pdMS_TO_TICKS(50)); 
    continue; 
    }
    //reset counter 
    localReactor.avgPressure = 0; 
    localReactor.avgTemp = 0; 

    if(xQueueReceive(analysisQueue, &localBatch, portMAX_DELAY)){ 

        localReactor.batchNumber = localBatch.batchNumber;
        localReactor.batchDrops = localBatch.batchDrops;
        localReactor.totalBatches++;
        for(int i = 0; i < 10; i++){ 
          localReactor.avgPressure += (float)localBatch.pressureValues[i] / 10.0f;
          
          if(localBatch.pressureValues[i] > localReactor.peakPressure) { 
            localReactor.peakPressure = localBatch.pressureValues[i];
          }
        }
        for(int i = 0; i < 5; i++){ 
          localReactor.avgTemp += (float)localBatch.tempValues[i] / 5.0f;
        } 
        
        if(localReactor.avgPressure < 2000 && localReactor.avgTemp < 500){ 
          localReactor.stateRea = STANDBY; 
          overpressureCount = 0;
        }
        else if(localReactor.avgPressure < 2000 && localReactor.avgTemp >= 500){
          localReactor.stateRea = HEATING; 
          overpressureCount = 0;
        }
        else if(localReactor.avgPressure <= 3000 && localReactor.avgTemp >= 500){
          localReactor.stateRea = STABLE; 
          overpressureCount = 0;
        }
        else if(localReactor.avgPressure > 3000){
          localReactor.stateRea = OVERPRESSURE; 
          overpressureCount++;
          if(lastState == localReactor.stateRea){
              //lgsg increment kedua, karena hitungan pertama tidak dihitung karena belum ada kesamaan state.
              //consecutive batches disini untuk counter kejadian.
              localReactor.consecutiveDangerBatches++; 
              if(overpressureCount >= 3){
                localReactor.stateRea = EMERGENCY_STOP; 
              }
          }
        }

        if(localReactor.stateRea == EMERGENCY_STOP){
          Serial.printf("Reactor Emergency Stop\n"); 
          timerStop(timerTemp); 
          timerStop(timerPres); 
          globalState = EMERGENCY_STOP;
          globalStop = true;
        }
        else if(localReactor.stateRea != globalState){ 
          Serial.printf("Terjadi perubahan state dari %s ke %s\n", (globalState == STANDBY) ? "Standby" : (globalState == HEATING) ? "Heating" : (globalState == STABLE) ? "Stable" : "Overpressure", (localReactor.stateRea == STANDBY) ? "Standby" : (localReactor.stateRea == HEATING) ? "Heating" : (localReactor.stateRea == STABLE) ? "Stable" : "Overpressure");
          globalState = localReactor.stateRea;
        }
        lastState = localReactor.stateRea; //update. 
        xQueueOverwrite(statusQueue, &localReactor); 
    }
  }
}

static void Task_CLI(void *pv){ 
    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = pdMS_TO_TICKS(MyTask[2].taskTime); 
    ReactorStatus locStatus; 
    ChannelStats locStat[2]; 

    for(;;){ 
      while(Serial.available()){

        char Input = (char)Serial.read(); 
        if(Input == '\r') continue; 
        if(Input == '\n'){ 

          buffInput[buffIdx] = '\0'; 
          char *argIdx = buffInput;
          while(*argIdx == ' '){
            argIdx++;
            //geser posisi.
          }
          if(strncmp(argIdx, "reactor", 7) == 0){
            //peek tidak ngambil data. tetapi apabila masih kosong, maka akan pdFalse. 
            if(xQueuePeek(statusQueue, &locStatus, 0)){
              Serial.printf("Total Batches Reactor : %d\nState Reactor : %s\nAvg.Pressure: %.1f Pa\nAvg.Temp : %.1f K\nPeak Pressure: %u Pa\nTotal Batches Processed: %d\nBatch drops: %d\n", locStatus.batchNumber, (locStatus.stateRea == STANDBY) ? "Standby" : (locStatus.stateRea == HEATING) ? "Heating" : (locStatus.stateRea == STABLE) ? "Stable" : (locStatus.stateRea == OVERPRESSURE) ? "Overpressure" : "Emergency Stop", locStatus.avgPressure, locStatus.avgTemp, locStatus.peakPressure, locStatus.totalBatches, locStatus.batchDrops);
            }
          }
          else if(strncmp(argIdx, "stats", 5) == 0){
            portENTER_CRITICAL(&muxGLO); 
            locStat[0].attempChan = GlobalStats[0].attempChan; 
            locStat[0].queueDrops = GlobalStats[0].queueDrops;
            locStat[1].attempChan = GlobalStats[1].attempChan; 
            locStat[1].queueDrops = GlobalStats[1].queueDrops;
            portEXIT_CRITICAL(&muxGLO); 
            Serial.printf("Pressure Channel tot. Attempt : %d, tot. Queue Drops : %d\nTemperature Channel tot. Attempt : %d, tot. Queue Drops: %d\n", locStat[0].attempChan, locStat[0].queueDrops, locStat[1].attempChan, locStat[1].queueDrops);
          }
          buffIdx = 0; 
        }
        else { 
          if(buffIdx < MAX_LINE_LEN - 1){ 
            buffInput[buffIdx++] = Input; 
          }
          else { 
            buffIdx = 0; 
          }
        }
       }
      vTaskDelayUntil(&xLastWakeTime, periodTime);
    }
}

TaskFunction_t nameTask[] = {Task_Acquisition, Task_Analysis, Task_CLI};

void setup(){

    Serial.begin(115200);  
    bool initFailed = false;

    timerPres = timerBegin(0, 80, true);
    timerTemp = timerBegin(1, 80, true);
    //timer 0, prescaler untuk 1MHz adalah 80, countup 

    triggerQueue = xQueueCreate(triggerCap, sizeof(ChannelTrigger)); 
    analysisQueue = xQueueCreate(analysisCap, sizeof(ReactorBatch)); 
    statusQueue = xQueueCreate(1, sizeof(ReactorStatus));

    if(timerPres == NULL || timerTemp == NULL || triggerQueue == NULL || analysisQueue == NULL || statusQueue == NULL){ 
      initFailed = true; 
    }   

    if(!initFailed){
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
    if(initFailed) {
        Serial.println("ERR: Startup gagal sebagian, melakukan rollback resource...");
        for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]); i++) {
            if(MyTask[i].taskHandle != NULL) { 
                    vTaskDelete(MyTask[i].taskHandle);
                    MyTask[i].taskHandle = NULL;           
            }
        }
        if(timerPres != NULL) {
            timerAlarmDisable(timerPres); 
            timerDetachInterrupt(timerPres); 
            timerEnd(timerPres); 
            timerPres = NULL; 
        }
        if(timerTemp != NULL) {
            timerAlarmDisable(timerTemp); 
            timerDetachInterrupt(timerTemp); 
            timerEnd(timerTemp); 
            timerTemp = NULL; 
        }
        if(triggerQueue != NULL) {
            vQueueDelete(triggerQueue);
            triggerQueue = NULL;
        }
        if(analysisQueue != NULL) {
            vQueueDelete(analysisQueue);
            analysisQueue = NULL;
        }
        if(statusQueue != NULL) {
            vQueueDelete(statusQueue);
            statusQueue = NULL;
        }
        return;
    }
    else {
      timerStop(timerPres); 
      timerStop(timerTemp); 

      timerAttachInterrupt(timerPres, onPressure, true);//trigger saat diedge.
      timerAttachInterrupt(timerTemp, onTempe, true);

      timerAlarmWrite(timerPres, 50000, true);//konfigurasi 20x per detik, autoreload
      timerAlarmWrite(timerTemp, 200000, true);
    
      timerAlarmEnable(timerPres); 
      timerAlarmEnable(timerTemp);
      
      pinMode(RESET_PIN, INPUT_PULLDOWN); 
      attachInterrupt(RESET_PIN, resetIsr, RISING);

      timerStart(timerPres);
      timerStart(timerTemp);
    }
}

void loop() {
    vTaskDelay(portMAX_DELAY);
}
