#include <iostream> 
#include <vector> 
#include <memory>
#include <type_traits> 
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <utility>
#include <string>

enum class HealthStatus : int{
    HEALTHY, 
    WARNING, 
    CRITICAL
};

class ICalibratable{

    public :
    virtual ~ICalibratable() = default; 
    virtual void setCalibrationOffset(float offset) = 0; 
    virtual bool runSelfCheck() = 0;
};

class IActuator{

    public :
    virtual ~IActuator() = default; 
    virtual void setThrottle(float percent) = 0; 
    virtual void emergencyCutOff() = 0; 
    virtual float getThrottle() const  = 0; 
    virtual bool isTripped() const = 0;
};

class IPowerDevice{

    public :
    virtual ~IPowerDevice() = default; 
    virtual void update(uint32_t deltaMs) = 0;
    virtual std::string getTelemetry() const = 0; 
    virtual const char* getName() const = 0; 
    virtual HealthStatus getHealth() const = 0; 

    virtual ICalibratable* asCalibratable() { return nullptr; }
    virtual IActuator* asActuator(){ return nullptr; }
};
//public huruf kecil.

class Device{

    private : 
    int myId; 

    public :
    Device(int Id) : myId(Id) {}
    virtual ~Device() = default; 
    //copy constructor
    Device(const Device&) = delete; 
    //copy assignment 
    Device& operator = (const Device&) = delete;

    int getId() const { return myId; }
};

class CellVoltageSensor : public Device, public IPowerDevice, public ICalibratable{

    private : 
    float currentMv; 
    float calOffsetMv;

    public : 
    CellVoltageSensor(int Id, float initialMv, float initialOffset = 0.0f) : Device(Id), currentMv(initialMv), calOffsetMv(initialOffset){}
    ~CellVoltageSensor() override{
        printf("CellVoltageSensor Offline\n");
    }

    void update(uint32_t deltaMs) override {
        // Tegangan sel stabil pada siklus reguler
        (void)deltaMs;
    }

    const char* getName() const override {
        return "CellVoltageSensor";
    }

    std::string getTelemetry() const override {
        return "Tegangan: " + std::to_string(currentMv + calOffsetMv) + " mV\n";
    }

    HealthStatus getHealth() const override{
        if(currentMv + calOffsetMv < 2800 || currentMv + calOffsetMv > 4350){
            return HealthStatus::CRITICAL; 
        }
        else if(currentMv + calOffsetMv < 3100 || currentMv + calOffsetMv > 4150){
            return HealthStatus::WARNING; 
        }
        else{
            return HealthStatus::HEALTHY;
        }
    }

    void setCalibrationOffset(float offset) override {
        calOffsetMv = offset;
    }

    bool runSelfCheck() override {
        return (currentMv + calOffsetMv >= 2000.0f && currentMv + calOffsetMv <= 5000.0f);
    }

    ICalibratable* asCalibratable() override{
        return this; 
    }
};

class ThermalZoneSensor : public Device, public IPowerDevice, public ICalibratable{

    private : 
    float tempCelcius; 
    float rateOfRise; 

    public : 
    ThermalZoneSensor(int Id, float initialTemp, float initialRate = 0.0f) : Device(Id), tempCelcius(initialTemp), rateOfRise(initialRate){}
    ~ThermalZoneSensor() override{
        printf("ThermalZoneSensor Offline\n");
    }

    void update(uint32_t deltaMs) override{
        tempCelcius += rateOfRise * (deltaMs / 1000.0f); 
    }

    const char* getName() const override {
        return "ThermalZoneSensor";
    }

    std::string getTelemetry() const override {
        return "Suhu: " + std::to_string(tempCelcius) + " C\n";
    }

    HealthStatus getHealth() const override{
        if(tempCelcius >= 65){
            return HealthStatus::CRITICAL; 
        }
        else if(tempCelcius >= 45 && tempCelcius < 65){
            return HealthStatus::WARNING; 
        }
        else{
            return HealthStatus::HEALTHY;
        }
    }

    void setCalibrationOffset(float offset) override {
        (void)offset;
    }

    bool runSelfCheck() override {
        return (tempCelcius >= -40.0f && tempCelcius <= 150.0f);
    }

    void injectThermalSpike(float newRate){
        rateOfRise = newRate;
    }

    ICalibratable* asCalibratable() override {
        return this;
    }
}; 

class CoolantPumpActuator : public Device, public IPowerDevice, public IActuator{

    private : 
    float pumpSpeedPct; 
    bool tripped; 

    public : 
    CoolantPumpActuator(int Id, float initialSpeed = 0.0f, bool initialTripped = false) : Device(Id), pumpSpeedPct(initialSpeed), tripped(initialTripped) {}

    ~CoolantPumpActuator() override{
        printf("Coolant shutdown\n"); 
    }

    void update(uint32_t deltaMs) override {
        (void)deltaMs;
    }

    const char* getName() const override {
        return "CoolantPumpActuator";
    }

    std::string getTelemetry() const override {
        return "Pump Speed: " + std::to_string(pumpSpeedPct) + "%\n";
    }

    void setThrottle(float pct) override{
        if(!tripped){
            pumpSpeedPct = (pct > 100) ? 100 : (pct < 0) ? 0 : pct; 
        }
    }

    void emergencyCutOff() override{
        tripped = true; 
        pumpSpeedPct = 0.0f;
    }

    float getThrottle() const override {
        return pumpSpeedPct;
    }

    bool isTripped() const override {
        return tripped;
    }

    HealthStatus getHealth() const override{
        if(tripped){
            return HealthStatus::CRITICAL; 
        }
        else{
            return HealthStatus::HEALTHY;   
        }
    }

    IActuator* asActuator() override{
        return this;
    }
}; 

class PyroSwitchCutoff : public Device, public IPowerDevice, public IActuator{

    private : 
    bool blown; 

    public : 
    PyroSwitchCutoff(int Id, bool initialBlown = false) : Device(Id), blown(initialBlown) {}

    ~PyroSwitchCutoff() override{
        printf("PyroSwitchCutOff offline\n"); 
    }

    void update(uint32_t deltaMs) override {
        (void)deltaMs;
    }

    const char* getName() const override {
        return "PyroSwitchCutoff";
    }

    std::string getTelemetry() const override {
        return blown ? "PyroSwitch: BLOWN\n" : "PyroSwitch: ARMED\n";
    }

    HealthStatus getHealth() const override {
        return blown ? HealthStatus::CRITICAL : HealthStatus::HEALTHY;
    }

    void setThrottle(float pct) override{
        (void)pct;
    }

    void emergencyCutOff() override{
        if(!blown){
            blown = true; 
            printf("Bus Daya DC diputus permanen.\n"); 
        }
    }

    float getThrottle() const override {
        return blown ? 0.0f : 100.0f;
    }

    bool isTripped() const override{
        return blown;
    }

    IActuator* asActuator() override {
        return this;
    }
}; 

class BessManager{

    private :
    std::vector<IPowerDevice* > Devices; 
    std::vector<IActuator* > ActDevs; 

    public : 
    ~BessManager(){
        for(size_t i = 0; i < Devices.size(); i++){
            delete Devices[i];
        }
        Devices.clear();
        printf("Semua Device BESS berhasil dibebaskan.\n");
    }

    void registerAct(){
        ActDevs.clear();
        for(size_t i = 0; i < Devices.size(); i++){
            IActuator* theActuator = Devices[i]->asActuator(); 
            if(theActuator){
                ActDevs.push_back(theActuator);
            }
        }
    }

    void ActSet(float pct){
        for(size_t i = 0; i < ActDevs.size(); i++){
            ActDevs[i]->setThrottle(pct); 
        }
    }

    void registerDevice(IPowerDevice *Dev){
        if(Dev){
            Devices.push_back(Dev);
        }
    }

    void tickSystem(uint32_t deltaMs){
        for(size_t i = 0; i < Devices.size(); i++){
            Devices[i]->update(deltaMs); 
        }
    }

    void calibrateAllSensors(float offset){
        for(size_t i = 0; i < Devices.size(); i++){
            ICalibratable* Calibrated = Devices[i]->asCalibratable(); 
            if(Calibrated != nullptr){
                Calibrated->setCalibrationOffset(offset); 
                Calibrated->runSelfCheck(); 
            }
        }       
    }

    void printDashboard() const {
        for(size_t i = 0; i < Devices.size(); i++){
            std::cout << "[" << Devices[i]->getName() << "] " << Devices[i]->getTelemetry();
        }
    }

    void runSafetyInterlock(){
        if(ActDevs.size() == 0){
            registerAct();
        }

        bool WarningSet = false; 
        bool CriticalSet = false; 

        for(size_t i = 0; i < Devices.size(); i++){
            if(Devices[i]->getHealth() == HealthStatus::CRITICAL){
                CriticalSet = true;
                break;
            }
            else if(Devices[i]->getHealth() == HealthStatus::WARNING){
                WarningSet = true;
            }
        }        

        if(CriticalSet){
            printf("\n[INTERLOCK CRITICAL] Suhu/Tegangan Bahaya! Gaspol pompa 100%% & Putus Bus DC!\n");
            ActSet(100.0f); // gaspol pompa
            // Putus sekring darurat
            for(size_t j = 0; j < ActDevs.size(); j++){
                ActDevs[j]->emergencyCutOff(); 
            }
        }
        else if(WarningSet){
            printf("\n[INTERLOCK WARNING] Peringatan suhu/tegangan! Set pompa ke 75%%\n");
            ActSet(75.0f);
        }
        else{
            printf("\n[INTERLOCK NORMAL] Seluruh parameter aman.\n");
        }
    }
};

int main(){
    BessManager manager;

    CellVoltageSensor* voltSense = new CellVoltageSensor(1, 3700.0f); 
    ThermalZoneSensor* tempSense = new ThermalZoneSensor(2, 32.0f, 0.0f); 
    CoolantPumpActuator* pump = new CoolantPumpActuator(3); 
    PyroSwitchCutoff* pyroFuse = new PyroSwitchCutoff(4); 

    manager.registerDevice(voltSense);
    manager.registerDevice(tempSense);
    manager.registerDevice(pump);
    manager.registerDevice(pyroFuse);

    printf(">>> 1. KALIBRASI AWAL SENSOR <<<\n");
    manager.calibrateAllSensors(5.0f);

    printf("\n>>> 2. FASE NORMAL (Delta 1000ms) <<<\n");
    manager.tickSystem(1000);
    manager.runSafetyInterlock();
    manager.printDashboard();

    printf("\n>>> 3. FASE OVERHEAT & THERMAL RUNAWAY <<<\n");
    tempSense->injectThermalSpike(40.0f); // lonjakan suhu
    manager.tickSystem(1000);             // suhu melonjak
    manager.runSafetyInterlock();
    manager.printDashboard();

    printf("\n>>> 4. SHUTDOWN & CLEANUP <<<\n");
    return 0;
}
