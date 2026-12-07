#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#define CONTROLLER_POS 3

constexpr uint8_t MEASURES_PER_ARRANGEMENT = 6; 
constexpr uint32_t MEASURE_WORK_MS = 40;//waktu kerja mutex. 
constexpr uint32_t MEASURE_PARSE_MS =  20; //parsing diluar mutex. 
constexpr uint32_t CONDUCTOR_BEAT_MS = 10; //transaksi beat conduct. 
constexpr uint32_t  VISUALIZER_RENDER_MS = 500;  //CPU render. 
constexpr uint32_t BEAT_DEADLINE_MS =  80; //DEADLINE CONDUCTOR
constexpr uint8_t ORCHESTRA_WORKER_COUNT = 3; 
constexpr uint8_t SCHEDULER_MARGIN = 2; 

enum class ScopeMode  : uint8_t{ 
  LongScope, 
  Chunked, 
  Else
};

enum class OrchestraWorker : uint8_t{
  Arranger, 
  Visualizer, 
  Conductor
}; 

enum class Semchoose : uint8_t{
  A_READY, 
  A_OWN, 
  A_WORK, 
  V_START, 
  C_START
};

struct OrchestraReport{
  OrchestraWorker workerOrch; 
  bool okOrch; 
  TickType_t conductorBlockedTicks; //idiiisi conduct
  TickType_t conductorResponseTicks; //conduct. 
  bool deadlineMet; //ngecek deadline.
  UBaseType_t arrangerPriorityDuringBlock; //diisi L
  UBaseType_t arrangerpriorityAfterRelease; //diisi L
  TickType_t maxMutexHoldTicks; //diisi  oleh Arranger.
}; 

struct OrchestralSummary{
  ScopeMode modeScope; 
  TickType_t conductorBlockedTicks; 
  TickType_t conductorResponseTicks; 
  bool deadlineMet; 
  UBaseType_t arrangerPriorityDuringBlock; //diisi L
  UBaseType_t arrangerpriorityAfterRelease; //diisi L
  TickType_t maxMutexHoldTicks; //diisi  oleh Arranger.
  bool allOk; 
}; 

struct Task { 
    const char* taskName; 
    uint32_t taskParam; 
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

Task MyTask[] = {
    {"ArrangerTask", 0, 2, 3072, 0, NULL}, 
    {"VisualizerTask", 0, 3, 3072, 0, NULL}, 
    {"Conductor", 0, 4, 3072, 0, NULL}, 
    {"OrchestraControllerTask", 0, 1, 4096, 0, NULL}
};

SemaphoreHandle_t partOrchestra[ORCHESTRA_WORKER_COUNT + 2] = {NULL};
SemaphoreHandle_t scoreMutex = NULL; 
QueueHandle_t reportQueue = NULL; 

ScopeMode GlobalState = ScopeMode::Else; 

static void busyForMilliesconds(uint32_t ms){  
  TickType_t StartAt = xTaskGetTickCount(); 
  while(xTaskGetTickCount() - StartAt < pdMS_TO_TICKS(ms)){
  }
}

static void Task_Arranger(void *pv){

  OrchestraReport localReport{}; 
  localReport.workerOrch = OrchestraWorker::Arranger;

  switch(GlobalState){
    case ScopeMode::LongScope: {
    if(!xSemaphoreTake(partOrchestra[(int)Semchoose::A_READY], portMAX_DELAY)){
        break;
    }
    if(!xSemaphoreTake(scoreMutex, pdMS_TO_TICKS(1000))){
        break;
    }
    xSemaphoreGive(partOrchestra[(int)Semchoose::A_OWN]); 
    if(!xSemaphoreTake(partOrchestra[(int)Semchoose::A_WORK], portMAX_DELAY)){
        xSemaphoreGive(scoreMutex);
        break;
    }
    localReport.arrangerPriorityDuringBlock = (int)uxTaskPriorityGet(nullptr); 
    TickType_t startLong = xTaskGetTickCount();
    for(int i = 0; i < MEASURES_PER_ARRANGEMENT; i++){
      busyForMilliesconds(MEASURE_WORK_MS);
    } 
    xSemaphoreGive(scoreMutex); 
    TickType_t blockedLong = xTaskGetTickCount() - startLong; 
    if(blockedLong > localReport.maxMutexHoldTicks){
      localReport.maxMutexHoldTicks = blockedLong;
    }

    localReport.arrangerpriorityAfterRelease = (int)uxTaskPriorityGet(nullptr); 
    localReport.okOrch = true;
    xQueueSend(reportQueue, &localReport, portMAX_DELAY);
    vTaskDelete(nullptr);
    break; 
    }

    case ScopeMode::Chunked: {
    if(!xSemaphoreTake(partOrchestra[(int)Semchoose::A_READY], portMAX_DELAY)){
        break;
    }
    for(int i = 0; i < MEASURES_PER_ARRANGEMENT; i++){
      TickType_t startChunk = xTaskGetTickCount();
      if(!xSemaphoreTake(scoreMutex, pdMS_TO_TICKS(1000))){
          break;
      } 
      else{
        // Bangunkan Conductor saat Arranger telah mengunci measure 0
        if(i == 0){
          xSemaphoreGive(partOrchestra[(int)Semchoose::C_START]); 
          localReport.arrangerPriorityDuringBlock = (int)uxTaskPriorityGet(nullptr);
        }
      } 
      busyForMilliesconds(MEASURE_WORK_MS);
      xSemaphoreGive(scoreMutex); 
      
      TickType_t blockedChunk = xTaskGetTickCount() - startChunk; 
      if(blockedChunk > localReport.maxMutexHoldTicks){
        localReport.maxMutexHoldTicks = blockedChunk;
      }
      busyForMilliesconds(MEASURE_PARSE_MS);
    }
    localReport.arrangerpriorityAfterRelease = (int)uxTaskPriorityGet(nullptr); 
    localReport.okOrch = true; 
    xQueueSend(reportQueue, &localReport, portMAX_DELAY);
    vTaskDelete(nullptr);
    break;
    }
  }
  //untuk menghindari error jumpcase melewati inisialisasi variabel ke case berikutnya pada Switch. pakai kurung kurawal.
  localReport.okOrch = false;
  xQueueSend(reportQueue, &localReport, portMAX_DELAY);
  vTaskDelete(nullptr);
}

static void Task_Visualizer(void *pv){

  OrchestraReport localReport{}; 
  localReport.workerOrch = OrchestraWorker::Visualizer;
  if(!xSemaphoreTake(partOrchestra[(int)Semchoose::V_START], portMAX_DELAY)){
      localReport.okOrch = false; 
  }
  busyForMilliesconds(VISUALIZER_RENDER_MS); 
  localReport.okOrch = true;
  xQueueSend(reportQueue, &localReport, portMAX_DELAY);
  vTaskDelete(nullptr);  
}

static void Task_Conductor(void *pv){

  OrchestraReport localReport{}; 
  localReport.workerOrch = OrchestraWorker::Conductor;
  if(!xSemaphoreTake(partOrchestra[(int)Semchoose::C_START], portMAX_DELAY)){
      localReport.okOrch = false; 
  }
  xSemaphoreGive(partOrchestra[(int)Semchoose::A_WORK]); 
  xSemaphoreGive(partOrchestra[(int)Semchoose::V_START]); 
  TickType_t releaseTick = xTaskGetTickCount(); 
  if(!xSemaphoreTake(scoreMutex, pdMS_TO_TICKS(BEAT_DEADLINE_MS))){
    localReport.okOrch = true; 
    localReport.deadlineMet = false; 
    localReport.conductorBlockedTicks = xTaskGetTickCount() - releaseTick;  
    localReport.conductorResponseTicks = localReport.conductorBlockedTicks;
  }
  else{
    localReport.conductorBlockedTicks = xTaskGetTickCount() - releaseTick;
    busyForMilliesconds(CONDUCTOR_BEAT_MS);
    xSemaphoreGive(scoreMutex);
    localReport.conductorResponseTicks = xTaskGetTickCount() - releaseTick;
    localReport.deadlineMet = (localReport.conductorResponseTicks <= pdMS_TO_TICKS(BEAT_DEADLINE_MS)) ? true : false; 
    localReport.okOrch = true;
  }
  xQueueSend(reportQueue, &localReport, portMAX_DELAY);
  vTaskDelete(nullptr);  
}

TaskFunction_t nameTask[] = {Task_Arranger, Task_Visualizer, Task_Conductor};

static bool runOrchestraTrial(ScopeMode myScope){

  GlobalState = myScope; 
  for(int i = 0; i < ORCHESTRA_WORKER_COUNT; i++){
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
  xSemaphoreGive(partOrchestra[((int)Semchoose::A_READY)]);
  switch(myScope){

  case ScopeMode::LongScope:
  if(!xSemaphoreTake(partOrchestra[((int)Semchoose::A_OWN)], portMAX_DELAY)){
    return false; 
  }
  xSemaphoreGive(partOrchestra[((int)Semchoose::C_START)]); 
  break;
  
  case ScopeMode::Chunked: 
  // Pada chunked, Arranger langsung bangunkan Conductor setelah lock measure 0
  break;
  }
  return true; 
}

static void printThemAll(){
  
  OrchestraReport localReport{}; 
  OrchestralSummary localSummary{};
  localSummary.deadlineMet = true; 
  localSummary.allOk = true; 
  localSummary.modeScope = GlobalState; 
  for(int i = 0; i < ORCHESTRA_WORKER_COUNT; i++){
    xQueueReceive(reportQueue, &localReport, portMAX_DELAY); 
    if(localReport.workerOrch == OrchestraWorker::Arranger){
      localSummary.arrangerPriorityDuringBlock = localReport.arrangerPriorityDuringBlock; 
      localSummary.arrangerpriorityAfterRelease = localReport.arrangerpriorityAfterRelease; 
      localSummary.maxMutexHoldTicks = localReport.maxMutexHoldTicks;
    }
    else if(localReport.workerOrch == OrchestraWorker::Conductor){
      localSummary.conductorBlockedTicks = localReport.conductorBlockedTicks;
      localSummary.conductorResponseTicks = localReport.conductorResponseTicks;
      localSummary.deadlineMet = localReport.deadlineMet;
    }
    if(localReport.okOrch == false){
      localSummary.allOk = false; 
    }
  }
  Serial.printf("\n--Trial: %s--\n", (localSummary.modeScope == ScopeMode::LongScope) ? "Long-Scope" : "Chunked");
  if(localSummary.deadlineMet){
    Serial.printf("Conductor Response Duration : [%lu tick]\n", localSummary.conductorResponseTicks);
  }
  else{
    Serial.printf("Conductor Blocked Duration  : [%lu tick]\n", localSummary.conductorBlockedTicks);
  }
  Serial.printf("Arranger Priority During Block  : %d\n", localSummary.arrangerPriorityDuringBlock);
  Serial.printf("Arranger Priority After Release : %d\n", localSummary.arrangerpriorityAfterRelease);
  Serial.printf("Arranger Max Hold               : %lu tick\n", localSummary.maxMutexHoldTicks);

  Serial.printf("\n--Budget Analysis--\n"); 
  Serial.printf("Mode : %s\n", (localSummary.modeScope == ScopeMode::LongScope) ? "Long-Scope" : "Chunked"); 
  Serial.printf("Conductor Bus Time: %d ms\n", CONDUCTOR_BEAT_MS); 
  Serial.printf("Scheduler Margin  : %d ms\n", SCHEDULER_MARGIN);
  Serial.printf("Budget: %lu + %d + %d = %lu ms\n", localSummary.maxMutexHoldTicks, CONDUCTOR_BEAT_MS, SCHEDULER_MARGIN, localSummary.maxMutexHoldTicks + CONDUCTOR_BEAT_MS + SCHEDULER_MARGIN); 
  Serial.printf("Verdict : %s\n", (localSummary.deadlineMet) ? "Budget Ok" : "Budget Miss"); 

  if(localSummary.allOk){
    Serial.printf("All Ok\n"); 
  }
  else{
    Serial.printf("Not Ok, there is who failed.\n");
  } 
}

static void Task_Controller(void *pv){
  
    runOrchestraTrial(ScopeMode::LongScope);
    printThemAll();
    vTaskDelay(pdMS_TO_TICKS(1000));
    runOrchestraTrial(ScopeMode::Chunked);
    printThemAll();
    vTaskDelete(nullptr); 
}

void setup(){

    Serial.begin(115200);  
    bool initFailed = false;
    //inisialisasi output. 
    reportQueue = xQueueCreate(ORCHESTRA_WORKER_COUNT, sizeof(OrchestraReport)); 
    scoreMutex = xSemaphoreCreateMutex(); 

    if(reportQueue == NULL || scoreMutex == NULL){ 
      initFailed = true; 
    }

    for(int  i = 0; i < ORCHESTRA_WORKER_COUNT + 2; i++){
      partOrchestra[i] = xSemaphoreCreateBinary();
      if(partOrchestra[i] == NULL){ 
        initFailed = true; 
        break; 
      } 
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
    else if(initFailed) {
        Serial.println("ERR: Startup gagal sebagian, melakukan rollback resource...");
        if(MyTask[CONTROLLER_POS].taskHandle != NULL) { 
                vTaskDelete(MyTask[CONTROLLER_POS].taskHandle);
                MyTask[CONTROLLER_POS].taskHandle = NULL;           
        }

        for(int  i = 0; i < ORCHESTRA_WORKER_COUNT + 2; i++){
          if(partOrchestra[i] != NULL){ 
          vSemaphoreDelete(partOrchestra[i]); 
          partOrchestra[i] = NULL;  
          } 
        }
        if(reportQueue != NULL){
          vQueueDelete(reportQueue); 
          reportQueue = NULL; 
        }
        if(scoreMutex != NULL){
          vSemaphoreDelete(scoreMutex); 
          scoreMutex = NULL; 
        }
      return;
    }
}
void loop() {
    vTaskDelay(portMAX_DELAY);
}
