#include <Arduino.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#define PRIORITY_MIC 3
#define PRIORITY_MIX 3
#define PRIORITY_STREAM 2
#define PRIORITY_MONITOR 1

#define CORE_MIC 0
#define CORE_MIX 1
#define CORE_STREAM 1
#define CORE_TERMINATE 0 //agar imbang.
#define SAMPLE_PER_FRAME 32 
#define RAW_QUEUE_DEPTH 8
#define MIXED_QUEUE_DEPTH 20 
#define CLIPPING_THRESHOLD 380
#define EXPERIMENT_DURATION_MS 30000

constexpr uint32_t MIXER_TIMEOUT = 500; 

portMUX_TYPE muxGLO = portMUX_INITIALIZER_UNLOCKED;

struct AudioFrame{
  uint16_t frameId; 
  int16_t samplesAudio[SAMPLE_PER_FRAME]; 
  TickType_t capturedAt; 
}; 

struct MixedFrame{
  uint16_t frameId; 
  int16_t mixedSamples[SAMPLE_PER_FRAME]; 
  int32_t peakLevel; //nilai absolut tertinggi setelah mixing.
  TickType_t capturedAt;
  TickType_t rawCapturedAt; 
}; 

struct PipelineStat{ 
  uint16_t framesCaptured; 
  uint16_t frammesMixed; 
  uint16_t framesStreamed; 
  uint16_t rawQueueOverflows; //capture gagal kirim
  uint16_t mixedQueueOverflows; //mixer gagal kirim
  uint16_t clippingEvents; //terjadi ketika peak level > clipping_threshold.
  TickType_t maxCaptureToMixLatency; 
  TickType_t maxMixToStreamLatency; 
  TickType_t maxEndtoEndLatency; 
}; 

PipelineStat GlobalPipeline{};

struct Task { 
    const char* taskName; 
    uint32_t taskParam; 
    UBaseType_t priorityTask;
    uint32_t taskStack; 
    BaseType_t coreId;
    TaskHandle_t taskHandle;
};

Task MyTask[] = {
    {"MicCaptureTask", 30, PRIORITY_MIC, 2048, CORE_MIC, NULL},
    {"MixerTask", 0, PRIORITY_MIX, 2048, CORE_MIX, NULL},
    {"StreamTask", 5000, PRIORITY_STREAM, 2048, CORE_STREAM, NULL}, 
    {"MonitorTask", 5000, PRIORITY_MONITOR, 2048, tskNO_AFFINITY, NULL},
    {"TerminationTask", 0, PRIORITY_MIC + 1, 2048, CORE_TERMINATE}
};

QueueHandle_t rawQueue = NULL; 
QueueHandle_t mixedQueue = NULL;

static void busyforMilliseconds(uint32_t  ms){
  TickType_t startAt = xTaskGetTickCount(); 
  while(xTaskGetTickCount() - startAt < ms){ }
}

static void Task_Mic(void *pv){

  AudioFrame localFrame;  
  TickType_t xLastWakeTime = xTaskGetTickCount(); 
  uint32_t periodTime = MyTask[0].taskParam; 

  for(;;){
    localFrame.capturedAt = xTaskGetTickCount(); 
    localFrame.frameId++; 

    for(int i = 0; i < SAMPLE_PER_FRAME; i++){
      localFrame.samplesAudio[i] =  (int16_t)(((int16_t)(localFrame.frameId) * 11 + i * 7 + 31) % 601 - 300);
    }
    
    if(!xQueueSend(rawQueue, &localFrame, 0)){
      portENTER_CRITICAL(&muxGLO); 
      GlobalPipeline.rawQueueOverflows++; 
      portEXIT_CRITICAL(&muxGLO); 
    }
    else{
      portENTER_CRITICAL(&muxGLO); 
      GlobalPipeline.framesCaptured++;
      portEXIT_CRITICAL(&muxGLO);         
    }
    vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime)); 
  }
}

static void Task_Mix(void *pv){
  AudioFrame localFrame{};
  MixedFrame localMix{}; 

  for(;;){

    if(xQueueReceive(rawQueue, &localFrame, pdMS_TO_TICKS(MIXER_TIMEOUT))){

      localMix.frameId++;
      localMix.rawCapturedAt = localFrame.capturedAt; 
      localMix.capturedAt = xTaskGetTickCount();
      //reset untuk frame berikutnya
      localMix.peakLevel = 0;
      
      for(int i = 0; i < SAMPLE_PER_FRAME; i++){
        int32_t amplifiedFrame = constrain((int32_t)(localFrame.samplesAudio[i]) * 3 / 2, -400, 400);
        localMix.mixedSamples[i] = (int16_t)amplifiedFrame;
        
        int32_t absVal = abs(localMix.mixedSamples[i]);
        if(absVal > localMix.peakLevel){
          localMix.peakLevel = absVal; 
        }
      }
      busyforMilliseconds(12);

      TickType_t mixLatency = xTaskGetTickCount() - localFrame.capturedAt;
      
      if(!xQueueSend(mixedQueue, &localMix, 0)){
        portENTER_CRITICAL(&muxGLO); 
        GlobalPipeline.mixedQueueOverflows++; 
        portEXIT_CRITICAL(&muxGLO); 
      }
      else{
        portENTER_CRITICAL(&muxGLO); 
        GlobalPipeline.frammesMixed++;
        if(mixLatency > GlobalPipeline.maxCaptureToMixLatency){
          GlobalPipeline.maxCaptureToMixLatency = mixLatency; 
        }
        if(fabsf((float)localMix.peakLevel) > CLIPPING_THRESHOLD){
          GlobalPipeline.clippingEvents++;
        }
        portEXIT_CRITICAL(&muxGLO);       
      }
    }
  }
}

static void Task_Stream(void *pv){
  
  MixedFrame localMix{}; 
  TickType_t xLastWakeTime = xTaskGetTickCount(); 
  uint32_t periodTime = MyTask[2].taskParam; 

  for(;;){
    while(xQueueReceive(mixedQueue, &localMix, 0)){
      //drain queue. 
      TickType_t EtoELatency = xTaskGetTickCount() - localMix.rawCapturedAt;
      TickType_t streamLatency = xTaskGetTickCount() - localMix.capturedAt; 

      portENTER_CRITICAL(&muxGLO); 
      GlobalPipeline.framesStreamed++;      
      if(streamLatency > GlobalPipeline.maxMixToStreamLatency){
        GlobalPipeline.maxMixToStreamLatency = streamLatency;
      }

      if(EtoELatency > GlobalPipeline.maxEndtoEndLatency){
        GlobalPipeline.maxEndtoEndLatency = EtoELatency;
      }
      portEXIT_CRITICAL(&muxGLO);
    }
    busyforMilliseconds(50); 
    vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime)); 
  }
}

static void Task_Monitor(void *pv){
  PipelineStat localStat{}; 
  TickType_t xLastWakeTime = xTaskGetTickCount(); 
  uint32_t periodTime = MyTask[3].taskParam; 

  for(;;){
    portENTER_CRITICAL(&muxGLO); 
    localStat = GlobalPipeline; 
    portEXIT_CRITICAL(&muxGLO); 

    Serial.printf("Stats Pipeline Audio\n"); 
    Serial.printf("Frames Captured :%d\nFrames Mixed : %d\nFrames Streamed: %d\nRawQueue Overflows: %d\nMixedQueue Overflows: %d\nClipping Events: %d\nMax Capture - Mix Latency: %lu Tick\nMax Mix - Stream Latency: %lu Tick\nMax E2E Latency: %lu Tick\n", localStat.framesCaptured, localStat.frammesMixed, localStat.framesStreamed, localStat.rawQueueOverflows, localStat.mixedQueueOverflows, localStat.clippingEvents, localStat.maxCaptureToMixLatency, localStat.maxMixToStreamLatency, localStat.maxEndtoEndLatency);

    vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(periodTime)); 
  }
}

static void Task_Terminate(void *pv){
  PipelineStat localStat{};
  vTaskDelay(pdMS_TO_TICKS(EXPERIMENT_DURATION_MS)); 

  for(int i = 0; i < sizeof(MyTask)/sizeof(MyTask[0]) - 1; i++){
    vTaskDelete(MyTask[i].taskHandle);
    //Task Handle itu basically  udh pointer. 
    //kita pake & itu untuk balikin alamatnya saja, apabila NULL
  }
  portENTER_CRITICAL(&muxGLO); 
  localStat = GlobalPipeline; 
  portEXIT_CRITICAL(&muxGLO); 

  Serial.printf("Stats Pipeline Audio Final\n"); 
  Serial.printf("Frames Captured :%d\nFrames Mixed : %d\nFrames Streamed: %d\nRawQueue Overflows: %d\nMixedQueue Overflows: %d\nClipping Events: %d\nMax Capture - Mix Latency: %lu Tick\nMax Mix - Stream Latency: %lu Tick\nMax E2E Latency: %lu Tick\n", localStat.framesCaptured, localStat.frammesMixed, localStat.framesStreamed, localStat.rawQueueOverflows, localStat.mixedQueueOverflows, localStat.clippingEvents, localStat.maxCaptureToMixLatency, localStat.maxMixToStreamLatency, localStat.maxEndtoEndLatency);
  vTaskDelete(nullptr);
}

TaskFunction_t nameTask[] = {Task_Mic, Task_Mix, Task_Stream, Task_Monitor, Task_Terminate};
//haram hukumnya mengapus task dan memanggil serial di isr. 

void setup(){

    Serial.begin(115200);  
    bool initFailed = false;

    rawQueue = xQueueCreate(RAW_QUEUE_DEPTH, sizeof(AudioFrame)); 
    mixedQueue = xQueueCreate(MIXED_QUEUE_DEPTH, sizeof(MixedFrame));

    if(mixedQueue == NULL || rawQueue == NULL){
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
        if(rawQueue != NULL){ 
          vQueueDelete(rawQueue); 
          rawQueue = NULL;
        }
        if(mixedQueue != NULL){ 
          vQueueDelete(mixedQueue); 
          mixedQueue = NULL;
        }
        return;
    }
}

void loop() {
    vTaskDelay(portMAX_DELAY);
}
