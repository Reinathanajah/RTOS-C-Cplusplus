#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#define LED_KNOCK 18
#define LED_MATCHED 19 
#define LED_FAILED 21 //pin 20 adalah pin internal yang TERHUBUNG ke SPI FLASH / reserved.
#define GPIO_27 27
#define MAX_LINE_LEN 25

static constexpr size_t MAX_KNOCKS = 8; 
static constexpr size_t MAX_PATTERN = 8;
static constexpr uint32_t DEBOUNCE_MS =  30; 
static constexpr uint32_t PATTERN_TIMEOUT_MS = 2000; //2 detik tanpa ketukan maka pola  selesai. 
static constexpr float TOLERANCE = 0.25f; //tolerasi timing.
static constexpr int knockCap = 9; 
static constexpr int resultCap = 1; 

//aktifkan spinlock 
portMUX_TYPE muxGLO = portMUX_INITIALIZER_UNLOCKED; 
//timer hardware. 

hw_timer_t  *timerAlarm = nullptr;

QueueHandle_t knockQueue =  NULL; 
QueueHandle_t resultQueue =  NULL; 
QueueHandle_t statusQueue = NULL;

enum TurnMyLamp : uint8_t { KNOCK_VALID, PATTERN_MATCHED, PATTERN_FAILED, ELSE}; 

enum KnockEventType : uint8_t { KNOCK_EDGE, KNOCK_TIMEOUT }; 

struct KnockEvent { 
  KnockEventType typeKnock; 
  uint32_t  seqKnock; 
  TickType_t tickKnock; 
}; 

struct KnockPattern { 
  const char *knockName; 
  uint8_t knockCount; 
  float intervalsKnock[MAX_KNOCKS - 1];
  bool isActive; 
}; 

struct MatchResult { 
  const char *chosenName; 
  uint32_t attemptNumber; 
  bool matchedResult; 
  uint8_t knockCount; 
  float simPattern; //0.0-1.0
  TickType_t attemptTick; 
}; 

struct KnockStats { 
  uint32_t totalEdges; 
  uint32_t totalAttempts; 
  uint32_t totalSuccess;
  uint32_t debounceRejected; 
  uint32_t queueDrops; 
};

//satu pola rahasia shave and a haircut diormalisasi ke interval terpanjang yaitu (diskalakan)

static const KnockPattern SECRET_PATTERN[MAX_PATTERN] = { 
  {
  .knockName = "Shave and a Haircut", //pointer skalar tidak boleh diinisialiasi dengan kurung kurawal. 
  .knockCount = 7, 
  .intervalsKnock = {0.50f, 0.25f, 0.25f, 0.50f, 1.00f, 0.25f },//normalisasi jadi cepat atau lambat tidak pengaruh.
  .isActive = true
  }
};

static_assert(std::is_trivially_copyable<KnockEvent>::value, "KnockEvent harus trivially copyable!");
static_assert(std::is_trivially_copyable<MatchResult>::value, "MatchResult harus trivially copyable!");
static_assert(std::is_trivially_copyable<KnockStats>::value, "MatchResult harus trivially copyable!");

struct Task { 
    const char* taskName; 
    uint32_t taskTime; 
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

Task MyTask[] = {
    {"KnockWorkerTask", 0, 3, 4096, 0, NULL}, //flat loop
    {"CLITask", 100, 2, 4096, 0, NULL}, 
    {"LedTask", 0, 1, 4096, 0, NULL}
};

static int seqGlobal = 0; 
static char buffInput[MAX_LINE_LEN]; 
static int buffIdx = 0;
KnockStats GlobalStats{};


static void ARDUINO_ISR_ATTR onGpio(){ 
  BaseType_t woken = pdFALSE; 
  KnockEvent localEv{KNOCK_EDGE, 0, xTaskGetTickCountFromISR()}; 

  portENTER_CRITICAL_ISR(&muxGLO); 
  localEv.seqKnock = ++seqGlobal; 
  portEXIT_CRITICAL_ISR(&muxGLO);

  if(xQueueSendFromISR(knockQueue, &localEv, &woken)){ 
    if(woken == pdTRUE){ 
      portYIELD_FROM_ISR(); 
    }
  }
  else { 
    portENTER_CRITICAL_ISR(&muxGLO); 
    GlobalStats.queueDrops++;
    portEXIT_CRITICAL_ISR(&muxGLO);
  }
}

static void ARDUINO_ISR_ATTR onTimer(){ 
  BaseType_t woken = pdFALSE; 
  KnockEvent localEv{KNOCK_TIMEOUT, 0, xTaskGetTickCountFromISR()}; 
 
  portENTER_CRITICAL_ISR(&muxGLO); 
  localEv.seqKnock = ++seqGlobal; 
  portEXIT_CRITICAL_ISR(&muxGLO);

  if(xQueueSendFromISR(knockQueue, &localEv, &woken)){ 
    if(woken == pdTRUE){ 
      portYIELD_FROM_ISR(); 
    }
  }
  else { 
    portENTER_CRITICAL_ISR(&muxGLO); 
    GlobalStats.queueDrops++;
    portEXIT_CRITICAL_ISR(&muxGLO);
  }

}

static void KnockEdge(int *intIdx, KnockEvent *localEv, float* locKnocks, int *knockCount, float *debounceLoc, TurnMyLamp *myState){ 

  if(*intIdx == 0){
    locKnocks[(*intIdx)++] = localEv->tickKnock * portTICK_PERIOD_MS;

    portENTER_CRITICAL(&muxGLO); 
    GlobalStats.totalEdges++;
    portEXIT_CRITICAL(&muxGLO);

    timerRestart(timerAlarm);  
    timerAlarmWrite(timerAlarm, 2000000, false);
    timerAlarmEnable(timerAlarm);
    timerStart(timerAlarm);
    *myState = KNOCK_VALID; 
    if(!xQueueOverwrite(statusQueue, myState)){
      Serial.printf("Tidak bisa merubah State Knock Processing.\n"); 
    }
    (*knockCount)++;
  }

  else if(*intIdx < MAX_KNOCKS){
    *debounceLoc = (localEv->tickKnock * portTICK_PERIOD_MS) - locKnocks[*intIdx - 1];

    if(DEBOUNCE_MS > *debounceLoc){
      portENTER_CRITICAL(&muxGLO); 
      GlobalStats.debounceRejected++; 
      portEXIT_CRITICAL(&muxGLO);
    }
    else { 
      locKnocks[(*intIdx)++] = localEv->tickKnock * portTICK_PERIOD_MS; 

      portENTER_CRITICAL(&muxGLO); 
      GlobalStats.totalEdges++;
      portEXIT_CRITICAL(&muxGLO);

      timerRestart(timerAlarm);  
      timerAlarmWrite(timerAlarm, 2000000, false);
      timerAlarmEnable(timerAlarm);
      timerStart(timerAlarm);
      *myState = KNOCK_VALID; 
      if(!xQueueOverwrite(statusQueue, myState)){
        Serial.printf("Tidak bisa merubah State Knock Processing.\n"); 
      }
      (*knockCount)++;
    }   
  }
  else { 
    //reset
    *intIdx = 0; 
    *knockCount = 0;
  } 
}

static bool KnockTimeout(int *knockCount, int *intIdx, float* locInterval, float *locKnocks){

  float maxInterval = 0;

  if(*knockCount >= 2){     
    for(int i = 0; i < *knockCount - 1; i++){
      locInterval[i] = locKnocks[i + 1] - locKnocks[i];         
        if(locInterval[i] > maxInterval){
            maxInterval = locInterval[i]; 
          }  
    }

    if(maxInterval <= 0.0f){ 
      return false;
    }
    for(int i = 0; i < *knockCount - 1; i++){ 
      locInterval[i] = locInterval[i] / maxInterval;
    }
    return true; 
  }
  else{
    *intIdx = 0; 
    *knockCount = 0;
    return false; 
  }
  return false; 
}

static void Task_KnockWorker(void *pv){ 

  KnockEvent localEv{}; 
  MatchResult localMatch{};
  KnockPattern chosenPattern{}; 

  TurnMyLamp localState = ELSE; 

  float debounceLoc = 0;
  float locKnocks[MAX_KNOCKS] = {};
  float locInterval[MAX_KNOCKS - 1] = {};

  float chosenSim;
  
  int intIdx = 0, knockCount = 0;
  bool timeOut = false;
  
  for(;;){ 

      if(xQueueReceive(knockQueue, &localEv, portMAX_DELAY)){
        if(localEv.typeKnock == KNOCK_EDGE){
            KnockEdge(&intIdx, &localEv, locKnocks, &knockCount, &debounceLoc, &localState);
        }
        if(localEv.typeKnock == KNOCK_TIMEOUT){
            timeOut = KnockTimeout(&knockCount, &intIdx, locInterval, locKnocks);
        }
      }

      if(timeOut){
        int susPattern = 0;
        KnockPattern suspectPattern[MAX_PATTERN] = {};

        localMatch.attemptNumber++; 
        localMatch.attemptTick = xTaskGetTickCount(); 
        localMatch.knockCount = knockCount; 

        for(int i = 0; i < MAX_PATTERN; i++){
          if(SECRET_PATTERN[i].isActive){
            if(knockCount == SECRET_PATTERN[i].knockCount){
              suspectPattern[susPattern++] = SECRET_PATTERN[i]; 
            }
          }
        }

        if(susPattern > 0){ 
          float locDiff[MAX_PATTERN][MAX_KNOCKS - 1] = {}, avgSim[MAX_PATTERN] = {};
          float simResult[MAX_PATTERN] = {}, trueSim[MAX_PATTERN] = {};     
          
          bool matchPool[MAX_PATTERN] = {}; 
          
          for(int i = 0; i < susPattern; i++){
            matchPool[i] = true; 

            for(int j = 0; j < MAX_KNOCKS - 1; j++){
              locDiff[i][j] = fabsf(locInterval[j] - suspectPattern[i].intervalsKnock[j]);
              avgSim[i] += locDiff[i][j] / suspectPattern[i].knockCount;
              
              if(locDiff[i][j] > TOLERANCE){
                matchPool[i] = false; 
              }
            }
            simResult[i] = 1.0 - avgSim[i]; 
          }

          int truePattern = 0;
          for(int i = 0; i < susPattern; i++){
            if(matchPool[i]){             
                suspectPattern[truePattern] = suspectPattern[i];
                trueSim[truePattern] = simResult[i]; 
                truePattern++;       
            }
          }

          if(truePattern > 0){
            localMatch.matchedResult = true;
            chosenPattern = suspectPattern[0]; 
            chosenSim = trueSim[0];

            for(int i = 0; i < truePattern; i++){     
                if(trueSim[i] >  chosenSim){
                    chosenSim = trueSim[i]; 
                    chosenPattern = suspectPattern[i];
                }
              }
            localMatch.chosenName = chosenPattern.knockName; 

            portENTER_CRITICAL(&muxGLO); 
            GlobalStats.totalSuccess++;
            portEXIT_CRITICAL(&muxGLO); 
            
            localState = PATTERN_MATCHED; 
            if(!xQueueOverwrite(statusQueue, &localState)){
              Serial.printf("Tidak bisa merubah State Knock Processing.\n"); 
            }
          }
          else{
            localMatch.matchedResult = false; 
            localMatch.chosenName = "None"; 
            chosenSim = simResult[0]; 

            for(int i = 0; i < susPattern; i++){
              if(simResult[i] > chosenSim){
                chosenSim = simResult[i]; 
              }
            }
            localState = PATTERN_FAILED; 
            if(!xQueueOverwrite(statusQueue, &localState)){
              Serial.printf("Tidak bisa merubah State Knock Processing.\n"); 
            }
          }
        localMatch.simPattern = chosenSim; 

        portENTER_CRITICAL(&muxGLO); 
        GlobalStats.totalAttempts++; 
        portEXIT_CRITICAL(&muxGLO);

        if(!xQueueOverwrite(resultQueue, &localMatch)){
          Serial.printf("Tidak bisa mengirim hasil Pattern.\n"); 
        }
      }
    else {
      localMatch.matchedResult = false; 
      localMatch.chosenName = "None"; 
      localMatch.simPattern = 0.0f; 
  
      portENTER_CRITICAL(&muxGLO); 
      GlobalStats.totalAttempts++; 
      portEXIT_CRITICAL(&muxGLO);

      localState = PATTERN_FAILED; 
      if(!xQueueOverwrite(statusQueue, &localState)){
        Serial.printf("Tidak bisa merubah State Knock Processing.\n"); 
      }

      if(!xQueueOverwrite(resultQueue, &localMatch)){
        Serial.printf("Tidak bisa mengirim hasil Pattern.\n"); 
      }
    }
    //reset.
    intIdx = 0; 
    knockCount = 0;
    timeOut = false; 
    localState = ELSE; 
    }
  }
}

static void Task_CLI(void *pv){

  TickType_t xLastWakeTime = xTaskGetTickCount(); 
  uint32_t periodTime = MyTask[1].taskTime; 

  MatchResult localMatch{};
  KnockStats snapStats{}; 
  KnockPattern activePattern[MAX_PATTERN] = {};

  for(;;){
    int activePatt = 0; 

    for(int i = 0; i < MAX_PATTERN; i++){ 
      if(SECRET_PATTERN[i].isActive){
        activePattern[activePatt++] = SECRET_PATTERN[i];
      }
    }

    while(Serial.available()){

      char Input = (char)Serial.read(); 
      if(Input == '\r') continue; 
      if(Input == '\n'){ 

        buffInput[buffIdx] = '\0'; 
        char *argIdx = buffInput;
        while(*argIdx == ' '){
          argIdx++;
        }
        if(strncmp(argIdx, "status", 6) == 0){ 
          if(xQueuePeek(resultQueue, &localMatch, 0)){
            Serial.printf("Hasil pencocokan terakhir (Attempt -> %d [%lu]) : %s\nPattern Name : %s\nSimilarity : %.2f\nKnock Count : %d\n", localMatch.attemptNumber, localMatch.attemptTick, (localMatch.matchedResult) ? "Berhasil" : "Gagal", localMatch.chosenName, localMatch.simPattern, localMatch.knockCount);
          }
        }
        else if(strncmp(argIdx, "stats", 5) == 0){
          portENTER_CRITICAL(&muxGLO); 
          snapStats = GlobalStats;
          portEXIT_CRITICAL(&muxGLO); 

          Serial.printf("Total Knocks : %d\nTotal Attempts : %d\nTotal Success : %d\nTotal Debounce Rejected: %d\nTotal Queue Drops: %d\n", snapStats.totalEdges, snapStats.totalAttempts, snapStats.totalSuccess, snapStats.debounceRejected, snapStats.queueDrops);
        }
        else if(strncmp(argIdx, "pattern", 7) == 0){ 
          for(int i = 0; i < activePatt; i++){
            Serial.printf("Aktif ke -  %d:\nPattern's Name: %s\nPattern tot.Knocks: %d\n", i + 1, activePattern[i].knockName, activePattern[i].knockCount);
            Serial.printf("Interval : ");
            for(int j = 0; j < activePattern[i].knockCount - 1; j++){
              if(j < activePattern[i].knockCount - 2){
                Serial.printf("%.1fms ",activePattern[i].intervalsKnock[j]);
              }
              else if ( j == activePattern[i].knockCount - 2){
                Serial.printf("%.1fms\n ",activePattern[i].intervalsKnock[j]); 
              }
            }
          }
        }
      buffIdx = 0; 
      }
      else{
        if(buffIdx < MAX_LINE_LEN - 1){ 
          buffInput[buffIdx++] = Input; 
        }
        else { buffIdx = 0; }
      }
    }
  vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime));
  }
}

static void Task_Led(void *pv){ 
  TurnMyLamp myLampLoc; 

  for(;;){ 
    if(xQueueReceive(statusQueue, &myLampLoc, portMAX_DELAY)){ 
      switch(myLampLoc){ 
        case KNOCK_VALID: 
          gpio_set_level((gpio_num_t)LED_KNOCK, HIGH); 
          vTaskDelay(pdMS_TO_TICKS(50)); 
          gpio_set_level((gpio_num_t)LED_KNOCK, LOW); 
          break; 

        case PATTERN_MATCHED: 
          gpio_set_level((gpio_num_t)LED_MATCHED, HIGH); 
          vTaskDelay(pdMS_TO_TICKS(2000)); 
          gpio_set_level((gpio_num_t)LED_MATCHED, LOW); 
          break; 

        case PATTERN_FAILED: 
          for(int i = 0; i < 3; i++){
            gpio_set_level((gpio_num_t)LED_FAILED, HIGH); 
            vTaskDelay(pdMS_TO_TICKS(100)); 
            gpio_set_level((gpio_num_t)LED_FAILED, LOW); 
            vTaskDelay(pdMS_TO_TICKS(100)); 
          }
          break; 

        default: 
          break; 
      }
    }
  }
}

TaskFunction_t nameTask[] = {Task_KnockWorker, Task_CLI, Task_Led};

void setup(){

    Serial.begin(115200);  
    bool initFailed = false;
    pinMode(LED_KNOCK, OUTPUT);
    pinMode(LED_MATCHED, OUTPUT);
    pinMode(LED_FAILED, OUTPUT);

    timerAlarm = timerBegin(0, 80, true);

    knockQueue = xQueueCreate(knockCap, sizeof(KnockEvent)); 
    resultQueue = xQueueCreate(resultCap, sizeof(MatchResult)); 
    statusQueue = xQueueCreate(1, sizeof(TurnMyLamp)); 

    if(timerAlarm == NULL || knockQueue == NULL || resultQueue == NULL || statusQueue == NULL){ 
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

    if(initFailed) {
        Serial.println("ERR: Startup gagal sebagian, melakukan rollback resource...");
        for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]); i++) {
            if(MyTask[i].taskHandle != NULL) { 
                    vTaskDelete(MyTask[i].taskHandle);
                    MyTask[i].taskHandle = NULL;           
            }
        }
        if(timerAlarm != NULL) {
            timerAlarmDisable(timerAlarm); 
            timerDetachInterrupt(timerAlarm); 
            timerEnd(timerAlarm); 
            timerAlarm = NULL; 
        }
        if(knockQueue != NULL) {
            vQueueDelete(knockQueue);
            knockQueue = NULL;
        }
        if(resultQueue != NULL) {
            vQueueDelete(resultQueue);
            resultQueue = NULL;
        }
        if(statusQueue != NULL){ 
          vQueueDelete(statusQueue); 
          statusQueue = NULL; 
        }
        return;
    }
    else {
      timerStop(timerAlarm); 

      timerAttachInterrupt(timerAlarm, onTimer, true);

      timerAlarmWrite(timerAlarm, 2000000, false);
    
      timerAlarmEnable(timerAlarm); 
      
      pinMode(GPIO_27, INPUT_PULLDOWN); 
      attachInterrupt(GPIO_27, onGpio, FALLING);

      timerStart(timerAlarm);
    }
}

void loop() {
    vTaskDelay(portMAX_DELAY);
}
