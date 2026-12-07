#include <Arduino.h>
#include <painlessmesh.h>
#include <string> 

#ifndef LED_BUILTIN 
#define LED_BUILTIN 2
#endif 

#define MESH_PREFIX "MESH_A17"
#define MESH_PASSWORD "mesha17pass"
#define MESH_PORT 5555
#define NODE_ID "Intermediate1"

painlessMesh mesh; 
QueueHandle_t LEDTrigger; 
QueueHandle_t processingQueue; 
SemaphoreHandle_t meshMutex; 

void receivedCallback(uint32_t from, String &msg){
    Serial.printf("Pesan diterima dari node %u: %s\n", from, msg.c_str());

    if(!msg.startsWith("Leaf")){
        return;
    }

    std::string *sendMsg = new std::string(msg.c_str()); 
    if(!xQueueSend(processingQueue, &sendMsg, 0)){
        delete sendMsg; //operasi penghapusan memori maan
    }
}

void ProcessingTask(void *){
    std::string *receivedMessage = nullptr; 
    for(;;){
        if(xQueueReceive(processingQueue, &receivedMessage, portMAX_DELAY)){
            float temp = 0.0f; 
            float hum = 0.0f; 
            char nodeName[100] = {0}; 

            int parsed = sscanf(receivedMessage->c_str(),"%99[^,],%f,%f", nodeName, &temp, &hum);
            delete receivedMessage;

            if(parsed == 3){
                float temperatureFahrenheit = (temp * 9.0f / 5.0f) + 32.0f;
                String msg = String(NODE_ID) + "," + String(temperatureFahrenheit, 2) + "," + String(hum, 2);

                bool sent = false; 
                if(xSemaphoreTake(meshMutex, portMAX_DELAY)){
                    sent = mesh.sendBroadcast(msg); 
                    xSemaphoreGive(meshMutex);
                }

                if(sent){
                    Serial.printf("Berhasil mengirim ke mesh: %s\n", msg.c_str()); 
                    bool signalLED = true;
                    xQueueSend(LEDTrigger, &signalLED, 0);
                }
                else{
                    Serial.println("Gagal mengirim pesan ke mesh."); 
                }
            }
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
}

void BlinkTask(void *){
    bool signalReceived = false; 
    for(;;){
        if(xQueueReceive(LEDTrigger, &signalReceived, portMAX_DELAY)){
            if(signalReceived){
                for(int i = 0; i < 2; i++){
                    digitalWrite(LED_BUILTIN, HIGH);
                    vTaskDelay(pdMS_TO_TICKS(200));
                    digitalWrite(LED_BUILTIN, LOW);
                    vTaskDelay(pdMS_TO_TICKS(200));            
                }
            }
        }
    }
}

void setup() {
    Serial.begin(115200);
    pinMode(LED_BUILTIN, OUTPUT);
    digitalWrite(LED_BUILTIN, LOW);

    LEDTrigger = xQueueCreate(10, sizeof(bool));
    processingQueue = xQueueCreate(10, sizeof(std::string *));
    meshMutex = xSemaphoreCreateMutex();

    mesh.setDebugMsgTypes(ERROR | STARTUP | CONNECTION);
    mesh.init(MESH_PREFIX, MESH_PASSWORD, MESH_PORT);
    mesh.setContainsRoot(true);
    mesh.onReceive(&receivedCallback);

    xTaskCreate(ProcessingTask, "Processing Task", 4096, NULL, 2, NULL);
    xTaskCreate(BlinkTask, "LED Task", 2048, NULL, 1, NULL);
}

void loop() {
    if (xSemaphoreTake(meshMutex, portMAX_DELAY) == pdTRUE) {
        mesh.update();
        xSemaphoreGive(meshMutex);
    }
    vTaskDelay(pdMS_TO_TICKS(1));
}
  