#include <cstdio> 
#include <cstdint> 
#include <utility> 

static volatile uint32_t g_simGpioOutReg = 0; 
static volatile uint32_t g_simGpioEnableReg = 0; 

class GpioPin{
    private: 
        volatile uint32_t* const outReg_; 
        volatile uint32_t* const enableReg_; 
        uint8_t pin_; //no  const.
        bool  owned_ = false; 

    public:
    //konstruktor,
        explicit GpioPin(uint8_t pin) : outReg_(&g_simGpioOutReg), enableReg_(&g_simGpioEnableReg), pin_(pin)
        {
            if(pin_ <= 31){
                *enableReg_ |= (1u << pin_);//ngeset pin biar nyala 
                owned_ = true; 
                std::printf("GPIO dikonfigurasi.\n"); 
            }
        }

        ~GpioPin() noexcept{
            if(owned_){
                *outReg_ &= ~(1u << pin_); //matiin pakai demorghan
                *enableReg_ &= ~(1u << pin_); 
                owned_ = false; 
                std::printf("GPIO direset.\n"); 
            }
        }

        GpioPin(const GpioPin&) = delete; //hapus copy constructor. 
        GpioPin& operator = (const GpioPin&) = delete; 

        //move masih dibolehkan. 
        GpioPin(GpioPin&& other) noexcept : outReg_(other.outReg_), enableReg_(other.enableReg_), pin_(other.pin_), owned_(other.owned_)
        {
            other.owned_ = false; 
        }

        GpioPin& operator = (GpioPin&& other) noexcept{
            if(this != &other){
                if(owned_){
                *outReg_ &= ~(1u << pin_); //matiin pakai demorghan
                *enableReg_ &= ~(1u << pin_); 
                }

                pin_ = other.pin_; 
                owned_ = other.owned_; 
                other.owned_ = false; 
            }
            return *this;
        }

    void write(bool high){
        if(!owned_) return; 
        if(high) *outReg_ |= (1u << pin_); 
        else *outReg_ &= ~(1u << pin_); 
        std::printf("Pin diset.\n");
    }
    //tambahin const biar ga diubah.
    bool read() const{
        if(!owned_) return false; 
        return ((*outReg_ >> pin_) & 1u) != 0u; 
        //kembalikan nilai true or  false. 
    }

    uint8_t pinNumber() const { return pin_ ; }
};

class SpiBusGuard{
    private:
        uint8_t spiHostId_; 
        bool owned_ = false; 
    
    public:
        explicit SpiBusGuard(uint8_t hostId) : spiHostId_(hostId), owned_(true)
        {
            std::printf("Bus SPI dikunci.\n"); 
        }

        ~SpiBusGuard() noexcept{
            if(owned_){
                std::printf("Bus  SPI dilepas.\n"); 
                owned_ = false; 
            }
        }

        SpiBusGuard(const SpiBusGuard&) = delete; 
        SpiBusGuard& operator = (const SpiBusGuard&) = delete; 
        SpiBusGuard(SpiBusGuard&& other) noexcept : spiHostId_(other.spiHostId_), owned_(other.owned_)
        {
            other.owned_ = false; 
            std::printf("Via Move.\n"); 
        }

        SpiBusGuard& operator = (SpiBusGuard&& other) noexcept{
            if(this != &other){
                if(owned_){
                    std::printf("Bus  lama dilepas.\n"); 
                }
                spiHostId_  = other.spiHostId_;
                owned_ = other.owned_; 
                other.owned_ = false; 
            }
            return *this;
        }

        bool transferImuPacket(uint8_t regAdd, bool simulateGlitch) const{
            (void)regAdd;
            if(!owned_){
                std::printf("Hai.\n"); 
                return false;
            }
            if(simulateGlitch){
                std::printf("SPI Error.\n"); 
                return false; 
            }
            std::printf("SPI OK.\n"); 
            return true;
        }
};

void calibrateQuadrupedImu(bool injectBusGlitch){
    SpiBusGuard spiBus(2); 
    GpioPin imuPowerPin(5); 
    imuPowerPin.write(true); 

    if(!spiBus.transferImuPacket(0x75, injectBusGlitch)){
        return; 
    }
}

class IJointActuator{
public:
    virtual ~IJointActuator() = default; 
    virtual void engageTorque() = 0; 
    virtual const char* jointName() const = 0; 
}; 

class HipServoActuator : public IJointActuator{
    private: 
        GpioPin powerEnablePin_; 
        const char*  name_; 

    public: 
        HipServoActuator(uint8_t enablePin, const char* name) : powerEnablePin_(enablePin), name_(name){}
        
        ~HipServoActuator() noexcept override{
            std::printf("Actuator dieksekusi.\n");
        }

        void engageTorque() override{
            powerEnablePin_.write(true);
        }

        const char* jointName() const override { return name_; }
}; 

int main(){
    //pengujian alur normal RAII
    // 1. Pengujian RAII pada alur normal vs Early Return
    calibrateQuadrupedImu(false);
    calibrateQuadrupedImu(true);

    // 2. Pengujian serah terima kepemilikan periferal (Move Constructor & Move Assignment)
    SpiBusGuard tempBus(1);
    SpiBusGuard mainControllerBus = std::move(tempBus); // Move Constructor

    tempBus.transferImuPacket(0x3B, false);           // Ditolak (sudah moved-from)
    mainControllerBus.transferImuPacket(0x3B, false); // Berhasil

    SpiBusGuard backupBus(3);
    mainControllerBus = std::move(backupBus); // Move Assignment: SPI_1 dilepas otomatis, ambil alih SPI_3
    mainControllerBus.transferImuPacket(0x3B, false);

    // 3. Pengujian Virtual Destructor pada komposisi RAII melalui pointer kelas induk
    IJointActuator* frontLeftHip = new HipServoActuator(12, "FrontLeft-Hip");
    frontLeftHip->engageTorque();
    delete frontLeftHip; // Memicu ~HipServoActuator -> lalu memicu ~GpioPin(12)

    return 0;
}
