#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#define CONTROLLER_PRIORITY 1 
#define WEATHER_PRIORITY 2 
#define FLIGHT_PRIORITY 3 
#define BEACON_PRIORITY 4 
#define WEATHER_RADIO_MS 120 
#define FLIGHT_PROCESSING_MS 700 
#define RESOURCE_TIMEOUT_MS 3000 
#define WORKER_TIMEOUT_TICKS 120
#define WORKER_STACK_BYTES 3072 
#define CONTROLLER_STACK_BYTES 4096 
#define ATTEMPT 2

portMUX_TYPE muxGLO = portMUX_INITIALIZER_UNLOCKED;
static constexpr uint8_t WORKER_COUNT = 3; 

enum class ModeState : uint8_t { 
  FIRST_RUN = 0,
  SECOND_RUN = 1,
  Count
};

ModeState GlobalState = ModeState::Count;

enum class WorkerId : uint8_t { 
  Weather = 0, 
  Flight = 1, 
  Beacon = 2, 
  Count
}; 

enum class Semchose : uint8_t { 
  W_START = 0, 
  W_WORK = 1, 
  F_START = 2, 
  B_START = 3, 
  R_OWNED
};

struct WorkerReport{ 
  WorkerId workerId;
  bool okWorker; 
  TickType_t maxbeaconBlockedTicks; //diisi oleh H 
  UBaseType_t weatherPriorityDuringBlock; //L saat H menunggu 
  UBaseType_t weatherPriorityAfterRelease; //L saat give.
  uint32_t verticalFailed; 
};

struct TrialSummary{ 
  ModeState modeTrial;
  TickType_t beaconBlockedTicks; 
  UBaseType_t weatherPriorityDuringBlock; //L saat H menunggu 
  UBaseType_t weatherPriorityAfterRelease; //L saat give.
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
    {"ControllerTask", 0, CONTROLLER_PRIORITY, CONTROLLER_STACK_BYTES, 0, NULL}, 
    {"WeatherUploadTask", 0, WEATHER_PRIORITY, WORKER_STACK_BYTES, 0, NULL}, 
    {"FlightDataTask", 0, FLIGHT_PRIORITY, WORKER_STACK_BYTES, 0, NULL}, 
    {"EmergencyBeaconTask", 0, BEACON_PRIORITY, WORKER_STACK_BYTES, 0, NULL}
};

SemaphoreHandle_t radioLockMux = NULL; 
SemaphoreHandle_t radioLockBin = NULL; 
QueueHandle_t reportQueue = NULL; 

struct SemaphoreOp{
  SemaphoreHandle_t semI; 
  const char* nameSem;
};

SemaphoreOp OperationalSemaphore[WORKER_COUNT + 2]{
  {NULL, "weatherStart"}, 
  {NULL, "weatherMayWork"},
  {NULL, "flightStart"},
  {NULL, "beaconStart"}, 
  {NULL, "radioOwned"}
}; 

//void busyLooping, sesuai soal. 

static void busyForMilliseconds(uint32_t ms){ 
  TickType_t startBusy = xTaskGetTickCount(); 
  while(xTaskGetTickCount() - startBusy < pdMS_TO_TICKS(ms)){

  }
}

static bool runTrial(uint8_t numberRun){

  if(numberRun == 0){
      radioLockMux = xSemaphoreCreateMutex(); 
      if(radioLockMux == NULL){
        return false; 
      }
        portENTER_CRITICAL(&muxGLO); 
        GlobalState = ModeState::FIRST_RUN;
        portEXIT_CRITICAL(&muxGLO);
        return true; 
      }
  if(numberRun == 1){
    radioLockBin = xSemaphoreCreateBinary(); 
    if(radioLockBin == NULL){
      return false; 
    }
    //kalo binary, jangan lupa give token. 
      xSemaphoreGive(radioLockBin);
      portENTER_CRITICAL(&muxGLO); 
      GlobalState = ModeState::SECOND_RUN;
      portEXIT_CRITICAL(&muxGLO);
      return true; 
  }
  return false;
}

static SemaphoreHandle_t *toBeHandle(){
  SemaphoreHandle_t *myHandle;

  if(GlobalState == ModeState::FIRST_RUN){
    return myHandle = &radioLockMux; 
  }
  else if(GlobalState == ModeState::SECOND_RUN){
    return myHandle = &radioLockBin; 
  }
  //untuk fungsi non void. 
  //harus ada return jadi ga ada panic non void return. 
  return nullptr; 
}

static void RunWeather(WorkerReport *myReport, int *trialAttempt){

  SemaphoreHandle_t *myHandle = toBeHandle(); 

  if(!xSemaphoreTake(OperationalSemaphore[(int)Semchose::W_START].semI, portMAX_DELAY)){
    return;
  }
  if(!xSemaphoreTake(*myHandle, pdMS_TO_TICKS(RESOURCE_TIMEOUT_MS))){     
    xSemaphoreGive(OperationalSemaphore[(int)Semchose::W_START].semI);
    myReport->verticalFailed++;
    return;
  }

  xSemaphoreGive(OperationalSemaphore[(int)Semchose::R_OWNED].semI);
  if(!xSemaphoreTake(OperationalSemaphore[(int)Semchose::W_WORK].semI, portMAX_DELAY)){
    xSemaphoreGive(OperationalSemaphore[(int)Semchose::W_START].semI);
    xSemaphoreGive(*myHandle);
    myReport->verticalFailed++;
    return;
  }

  myReport->weatherPriorityDuringBlock = uxTaskPriorityGet(nullptr); 
  busyForMilliseconds(WEATHER_RADIO_MS);
  
  //give all back.
  xSemaphoreGive(OperationalSemaphore[(int)Semchose::W_WORK].semI);
  xSemaphoreGive(*myHandle);
  //jangan give balik, nanti malah jadi dua, karena dari Controller ia nge give. 
  //nah worker  dia take, maka yasudah gausah diiniin lgi.
  myReport->weatherPriorityAfterRelease = uxTaskPriorityGet(nullptr); 
  myReport->okWorker = true;


  if(xQueueSend(reportQueue, myReport, portMAX_DELAY)){
    Serial.printf("Weather Task berhasil mengirim Report.\n"); 
    (*trialAttempt)++; 

    if(*trialAttempt == 2){
      vTaskDelete(nullptr);
    }
  }
  else{
    myReport->verticalFailed++;
    Serial.printf("Weather Task tidak berhasil mengirim Report. Mengulang Work\n"); 
    //tahan sampai 1 pekerjaan berhasil dimuat. mulai starting over again.
  }
}

static void RunBeacon(WorkerReport *myReport, int *trialAttempt, TickType_t *waitStartedAt, TickType_t *blockedAt){

  SemaphoreHandle_t *myHandle = toBeHandle(); 

  if(!xSemaphoreTake(OperationalSemaphore[(int)Semchose::B_START].semI, portMAX_DELAY)){
      return; 
  }
  xSemaphoreGive(OperationalSemaphore[(int)Semchose::W_WORK].semI); 
  xSemaphoreGive(OperationalSemaphore[(int)Semchose::F_START].semI); 
  *waitStartedAt = xTaskGetTickCount(); 

  if(!xSemaphoreTake(*myHandle, pdMS_TO_TICKS(RESOURCE_TIMEOUT_MS))){
    xSemaphoreGive(OperationalSemaphore[(int)Semchose::B_START].semI);
    myReport->verticalFailed++;
    return;
  }
  else{
    *blockedAt = xTaskGetTickCount() - *waitStartedAt; 

    if(myReport->maxbeaconBlockedTicks < *blockedAt){
      myReport->maxbeaconBlockedTicks = *blockedAt; 
    }

    myReport->okWorker = true;  
  }
  xSemaphoreGive(*myHandle); 

  if(xQueueSend(reportQueue, myReport, portMAX_DELAY)){
    Serial.printf("Beacon Task berhasil mengirim Report.\n"); 
    (*trialAttempt)++;  
    
    if(*trialAttempt == 2){
      vTaskDelete(nullptr);
    }
  }
  else{
    myReport->verticalFailed++;
    Serial.printf("Beacon Task tidak berhasil mengirim Report. Mengulang Work\n"); 
    //tahan sampai 1 pekerjaan berhasil dimuat. mulai starting over again. sampai berhasil.
  }
}

static void RunFlight(WorkerReport *myReport, int *trialAttempt){

  if(!xSemaphoreTake(OperationalSemaphore[(int)Semchose::F_START].semI, portMAX_DELAY)){
      return;
  }
  busyForMilliseconds(FLIGHT_PROCESSING_MS);
  //ciri  khas binary sem, yang take ga harus yang give, yang penting invariant 1 tetap terjaga. 
  myReport->okWorker = true;

  if(xQueueSend(reportQueue, myReport, portMAX_DELAY)){
    Serial.printf("Flight Task berhasil mengirim Report.\n"); 
    (*trialAttempt)++; 

    if(*trialAttempt == 2){
      vTaskDelete(nullptr);
    }
  }
  else{
    myReport->verticalFailed++;
    Serial.printf("Flight Task tidak berhasil mengirim Report. Mengulang Work\n"); 
    //tahan sampai 1 pekerjaan berhasil dimuat. mulai starting over again.
  }
}

static void printThemAll(){
  WorkerReport localReport{};
  TrialSummary localSummary{}; 
  int SuccessCounter = 0;

  localSummary.modeTrial = GlobalState; 

  for(int i = 0; i < WORKER_COUNT; i++){
    if(xQueueReceive(reportQueue, &localReport, portMAX_DELAY)){
      if(localReport.workerId == WorkerId::Weather){
        Serial.printf("Worker : Weather (%s)\nPriority ketika Lock : %d\nPriority ketika Release : %d\nAttempt Failed : %d\n", (localReport.okWorker) ? "Success" : "Failed", (uint)localReport.weatherPriorityDuringBlock, (uint)localReport.weatherPriorityAfterRelease, localReport.verticalFailed);
      }
      else if(localReport.workerId == WorkerId::Flight){
        Serial.printf("Worker : Flight (%s)\nAttempt Failed : %d\n", (localReport.okWorker) ? "Success" : "Failed", localReport.verticalFailed);
      }
      else{
        Serial.printf("Worker : Beacon (%s)\nMax Blocked Ticks: %lu\nAttempt Failed : %d\n", (localReport.okWorker) ? "Success" : "Failed", localReport.maxbeaconBlockedTicks, localReport.verticalFailed);
      }

      if(localReport.okWorker){
        SuccessCounter++; 
      }
    }
  }

  if(SuccessCounter == 3){
    localSummary.allOk = true;
  }
  Serial.printf("Mode %s\n%s\n", (localSummary.modeTrial == ModeState::FIRST_RUN) ? "Pemakaian Mutex" : "Pemakaian Binary", (localSummary.allOk) ? "Sukses Semua!" : "Ada yang gagal.");
}

static void ControllerGiving(){

  int DummyNotice = 0;
  xSemaphoreGive(OperationalSemaphore[(int)Semchose::W_START].semI); 
  if(!xSemaphoreTake(OperationalSemaphore[(int)Semchose::R_OWNED].semI, portMAX_DELAY)){
    Serial.printf("Tidak bisa mengkonfirmasi Radio Owned atau tidak. Rekomendasi : RESET\n"); 
    configASSERT(DummyNotice == 1);
  }

  xSemaphoreGive(OperationalSemaphore[(int)Semchose::B_START].semI);
  return;  
}

static void Task_Controller(void *pv){

  int runCounter = 0, runIterate = 0;
  for(;;){ 
    //sekeunsial.
    bool runInitialized = false;
    if(runIterate < 2){
      if(runCounter == 0){
      runInitialized = runTrial(runIterate); 
      }
      if(!runInitialized){
          continue;
      }
      else{
        runCounter++; 
      }
      ControllerGiving();
      //printthemAll akan tetap tidur, jadi checkRun itu redundan.
        printThemAll(); 
        runIterate++;
        runCounter--;
      }
    else { vTaskDelete(nullptr); }
  }
}

static void Task_Weather(void *pv){

  WorkerReport localReport{}; 
  localReport.workerId = WorkerId::Weather; 
  int trialAttempt  = 0; 

  for(;;){
    //reset for next attempt hanya ada di 
    localReport.okWorker = false; 
    localReport.weatherPriorityAfterRelease = (UBaseType_t)0; 
    localReport.weatherPriorityDuringBlock = (UBaseType_t)0; 
    //sekuensial
    RunWeather(&localReport, &trialAttempt);
  }
}

static void Task_Flight(void *pv){

  int trialAttempt = 0;
  WorkerReport localReport{}; 
  localReport.workerId = WorkerId::Flight; 

  for(;;){
    localReport.okWorker = false; 
    RunFlight(&localReport, &trialAttempt);   
  }
}

static void Task_Beacon(void *pv){

  int trialAttempt = 0;
  TickType_t waitStartedAt, blockedAt;
  WorkerReport localReport{}; 
  localReport.workerId = WorkerId::Beacon; 

  for(;;){
    localReport.okWorker = false; 
    RunBeacon(&localReport, &trialAttempt, &waitStartedAt, &blockedAt);
  }
}


TaskFunction_t nameTask[] = {Task_Controller, Task_Weather, Task_Flight, Task_Beacon};

void setup(){

    Serial.begin(115200);  
    bool initFailed = false;
    //inisialisasi output. 
    reportQueue = xQueueCreate(WORKER_COUNT, sizeof(WorkerReport)); 

    if(reportQueue == NULL){ 
      initFailed = true; 
    }

    for(int  i = 0; i < WORKER_COUNT + 2; i++){
      OperationalSemaphore[i].semI = xSemaphoreCreateBinary();
      if(OperationalSemaphore[i].semI == NULL){ 
        initFailed = true; 
        break; 
      } 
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
        for(int  i = 0; i < WORKER_COUNT + 2; i++){
          if(OperationalSemaphore[i].semI != NULL){ 
          vSemaphoreDelete(OperationalSemaphore[i].semI); 
          OperationalSemaphore[i].semI = NULL;  
          } 
        }
        if(radioLockBin != NULL){
          vSemaphoreDelete(radioLockBin); 
          radioLockBin = NULL; 
        }
        if(radioLockMux != NULL){
          vSemaphoreDelete(radioLockMux); 
          radioLockMux = NULL; 
        }
        if(reportQueue != NULL){
          vSemaphoreDelete(reportQueue); 
          reportQueue = NULL; 
        }
      return;
    }
}

void loop() {
    vTaskDelay(portMAX_DELAY);
}
