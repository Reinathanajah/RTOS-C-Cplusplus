#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#define SCAN_PERIOD_MS 30 
#define TIMEOUT_QUEUE 500
#define ANALYSIS_BUSY_MS 15
#define SCAN_QUEUE_DEPTH 10 
#define DISPLAY_PERIOD_MS 3000
#define EXPERIMENT_DURATION_MS 15000
#define STORM_THRESHOLD 70 
#define STORM_CELL_MIN 3
#define SCANNER_PRIORITY 3 
#define ANALYZER_PRIORITY 2
#define DISPLAY_PRIORITY 1
#define STACK_BYTES 3072
#define CORE_ONE 1
#define CONTROLLER_POS 3

constexpr uint8_t MAX_SCAN_POINTS = 16; 
portMUX_TYPE muxSystem = portMUX_INITIALIZER_UNLOCKED; 

enum class ExpMode : uint8_t{
  SAME_CORE,
  DIFF_CORE 
}; 

struct RadarScanData{
  uint16_t scanId; 
  int16_t signalPoints[MAX_SCAN_POINTS]; //radar echo values.
  TickType_t capturedAt; 
}; 

struct RadarAnalysisResult{
  uint16_t scanId; 
  int32_t peakAmplitude; 
  int32_t averageAmplitude; 
  uint8_t stormCells; //jumlah badai terdeteksi. 
  TickType_t analysisCompletedAt; 
};

struct SystemStats{
  uint16_t scansProduced; 
  uint16_t scansAnalyzed; 
  uint16_t scanQueueOverflows; //scanner gagal kirim. 
  uint16_t stormAlerts; 
  TickType_t maxAnalysisLatency; 
}; 

SystemStats GlobalStats{}; 

struct Task { 
    const char* taskName; 
    uint32_t taskParam; 
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

QueueHandle_t scanQueue = NULL; 

Task MyTask[] = {
    {"ScannerTask", SCAN_PERIOD_MS, SCANNER_PRIORITY, STACK_BYTES, CORE_ONE, NULL},
    {"AnalyzerTask", 0, ANALYZER_PRIORITY, STACK_BYTES, CORE_ONE, NULL},
    {"DisplayTask", DISPLAY_PERIOD_MS, DISPLAY_PRIORITY, STACK_BYTES, CORE_ONE, NULL},
    {"ControllerTask", 0, SCANNER_PRIORITY + 1, STACK_BYTES, tskNO_AFFINITY, NULL}
};

static void busyForMilliseconds(uint32_t ms){
  TickType_t startAt = xTaskGetTickCount(); 
  while(xTaskGetTickCount() - startAt < pdMS_TO_TICKS(ms)){}
}

static void Task_Scanner(void *pv){

    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[0].taskParam; 
    RadarScanData localData{}; 

    for(;;){
      localData.scanId++; 
      localData.capturedAt = xTaskGetTickCount(); 
      for(int i = 0; i < MAX_SCAN_POINTS; i++){ 
        localData.signalPoints[i] = (int16_t)((localData.scanId * 7 + i * 13 + 42) % 201 - 100);
      }

      if(!xQueueSend(scanQueue, &localData, 0)){
        portENTER_CRITICAL(&muxSystem); 
        GlobalStats.scanQueueOverflows++;
        portEXIT_CRITICAL(&muxSystem); 
      }
      else{
        portENTER_CRITICAL(&muxSystem); 
        GlobalStats.scansProduced++;
        portEXIT_CRITICAL(&muxSystem); 
      }
      vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime));
    }
}

static void Task_Analyzer(void *pv){

    RadarScanData localData; 
    RadarAnalysisResult localResult; 


    for(;;){

      while(xQueueReceive(scanQueue, &localData, pdMS_TO_TICKS(TIMEOUT_QUEUE))){
        int totAbs = 0; 
        //reset
        localResult.stormCells = 0; 
        localResult.averageAmplitude = 0; 
        localResult.peakAmplitude = 0; 
        localResult.scanId++;
        busyForMilliseconds(ANALYSIS_BUSY_MS); 
        for(int i = 0; i < MAX_SCAN_POINTS; i++){

          int32_t absVal = abs(localData.signalPoints[i]); 
          totAbs += absVal; 
          if(absVal > localResult.peakAmplitude){
            localResult.peakAmplitude = absVal; 
          }
          if(absVal > STORM_THRESHOLD){
            localResult.stormCells++;
          }
        }
        if(totAbs > 0){
          localResult.averageAmplitude = totAbs / MAX_SCAN_POINTS; 
        }

        localResult.analysisCompletedAt = xTaskGetTickCount() - localData.capturedAt;
        portENTER_CRITICAL(&muxSystem); 
        GlobalStats.scansAnalyzed++; 
        if(GlobalStats.maxAnalysisLatency < localResult.analysisCompletedAt){ 
          GlobalStats.maxAnalysisLatency = localResult.analysisCompletedAt;
        }
        if(localResult.stormCells >= 3){ 
          GlobalStats.stormAlerts++; 
        }
        portEXIT_CRITICAL(&muxSystem);   
      }      
    }
}

static void Task_Display(void *pv){

    TickType_t xLastWakeTime = xTaskGetTickCount(); 
    uint32_t periodTime = MyTask[2].taskParam; 
    SystemStats localStats{};    
    for(;;){
      portENTER_CRITICAL(&muxSystem); 
      localStats = GlobalStats; 
      portEXIT_CRITICAL(&muxSystem); 
      TickType_t radarAt = xTaskGetTickCount();

      Serial.printf("Radar at : %lu Ticks--\n", radarAt); 
      Serial.printf("Scanned are: %d\nAnalyzed are: %d\nOverflow are: %d\nAlerts->Storm: %d\nMax Latency: %lu Tick\n", localStats.scansProduced, localStats.scansAnalyzed, localStats.scanQueueOverflows, localStats.stormAlerts, localStats.maxAnalysisLatency); 
      vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime));
    }
}

TaskFunction_t nameTask[] = {Task_Scanner, Task_Analyzer, Task_Display};


static bool RunExperiment(ExpMode myMode){ 
  switch(myMode){
    case ExpMode::SAME_CORE : 
    for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]) - 1; i++) { 
        if(xTaskCreatePinnedToCore(
            nameTask[i], 
            MyTask[i].taskName, 
            MyTask[i].taskStack, 
            nullptr,
            MyTask[i].priorityTask, 
            &MyTask[i].taskHandle, 
            MyTask[i].coreId
            ) != pdPASS) {
            return false; 
        }
      } 
    break; 
    case ExpMode::DIFF_CORE :
    for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]) - 1; i++) { 
      if(i == 0){  
        if(xTaskCreatePinnedToCore(
              nameTask[i], 
              MyTask[i].taskName, 
              MyTask[i].taskStack, 
              nullptr,
              MyTask[i].priorityTask, 
              &MyTask[i].taskHandle, 
              MyTask[i].coreId - 1
              ) != pdPASS) {
              return false; 
          }
        } 
      else{
        if(xTaskCreatePinnedToCore(
              nameTask[i], 
              MyTask[i].taskName, 
              MyTask[i].taskStack, 
              nullptr,
              MyTask[i].priorityTask, 
              &MyTask[i].taskHandle, 
              MyTask[i].coreId
              ) != pdPASS) {
              return false; 
          }
      }
    }
    break;
  }
  return true; 
}

static void DeleteTasks(){
  for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]) - 1; i++) {
      vTaskDelete(MyTask[i].taskHandle);
      MyTask[i].taskHandle = NULL;           
  }
}

static void Task_Controller(void *pv){

  int ExpRun = 0; 
  SystemStats tempStats;
  for(;;){
    if(ExpRun == 0){
      if(RunExperiment(ExpMode::SAME_CORE)){
        ExpRun++; 
        vTaskDelay(pdMS_TO_TICKS(EXPERIMENT_DURATION_MS)); 
        DeleteTasks();
        //reset Queue apabila terdapat masih ada queue yang menggantung. 
        xQueueReset(scanQueue);
        portENTER_CRITICAL(&muxSystem); 
        tempStats = GlobalStats; 
        GlobalStats = {}; 
        portEXIT_CRITICAL(&muxSystem); 
      }
    }
    else if(ExpRun < 2){
      if(RunExperiment(ExpMode::DIFF_CORE)){
        ExpRun++; 
        vTaskDelay(pdMS_TO_TICKS(EXPERIMENT_DURATION_MS)); 
        DeleteTasks();
        Serial.printf("%s : %lu\n", (tempStats.maxAnalysisLatency > GlobalStats.maxAnalysisLatency) ? "Experiment 2 lebih unggul dalam Latency" : "Experiment 1 lebih unggul dalam Latency", (tempStats.maxAnalysisLatency > GlobalStats.maxAnalysisLatency) ? GlobalStats.maxAnalysisLatency : tempStats.maxAnalysisLatency);
        Serial.printf("%s : %d\n", (tempStats.scanQueueOverflows > GlobalStats.scanQueueOverflows) ? "Experiment 2 lebih unggul dalam jumlah Overflows" : "Experiment 1 lebih unggul dalam jumlah Overflows", (tempStats.scanQueueOverflows > GlobalStats.scanQueueOverflows) ? GlobalStats.scanQueueOverflows : tempStats.scanQueueOverflows);
        Serial.printf("%s : %d\n", (tempStats.scansAnalyzed > GlobalStats.scansAnalyzed) ? "Experiment 1 lebih unggul dalam jumlah analisis" : "Experiment 2 lebih unggul dalam jumlah analisis", (tempStats.scansAnalyzed > GlobalStats.scansAnalyzed) ? tempStats.scansAnalyzed : GlobalStats.scansAnalyzed);
        Serial.printf("%s : %d\n", (tempStats.scansProduced > GlobalStats.scansProduced) ? "Experiment 1 lebih unggul dalam jumlah produksi" : "Experiment 2 lebih unggul dalam jumlah produksi", (tempStats.scansProduced > GlobalStats.scansProduced) ? tempStats.scansProduced : GlobalStats.scansProduced);
      }
    }
    else{
      vTaskDelete(nullptr);
    }
  }
}


void setup(){

    Serial.begin(115200);  
    bool initFailed = false;

    scanQueue = xQueueCreate(SCAN_QUEUE_DEPTH, sizeof(RadarScanData));
    if(scanQueue == NULL){
      initFailed = true;
    }

    if(!initFailed){
        if(xTaskCreatePinnedToCore(
              Task_Controller, 
              MyTask[CONTROLLER_POS].taskName, 
              MyTask[CONTROLLER_POS].taskStack, 
              nullptr,
              MyTask[CONTROLLER_POS].priorityTask, 
              &MyTask[CONTROLLER_POS].taskHandle, 
              MyTask[CONTROLLER_POS].coreId
              ) != pdPASS) {
              initFailed = true;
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
        if(scanQueue != NULL){
          vQueueDelete(scanQueue); 
          scanQueue = NULL; 
        }
        return;
    }
}

void loop() {
    vTaskDelay(portMAX_DELAY);
}
