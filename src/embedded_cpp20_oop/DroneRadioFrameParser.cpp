#include <cstdio> 
#include <cstdint> 
#include <array>
#include <span> 
#include <string_view>
#include <optional>

//scope enum
enum class TelemetrySource : uint8_t{
    GroundControl = 0x01, 
    OnboardBms = 0x02 
}; 

enum class FlightMode : uint8_t{
    Cruise, 
    LowBatteryWarning, 
    EmergencyRTL
}; 

struct Milliseconds{
    uint32_t value; 
    constexpr explicit Milliseconds(uint32_t v) : value(v){}
};

struct Millivolts{
    float value; 
    constexpr explicit Millivolts(float v) : value(v){}
};

struct Degrees{
    float value; 
    constexpr explicit Degrees(float v) : value(v){}
};
//kustom oeprator
constexpr Milliseconds operator""_ms(unsigned long long v){
    return Milliseconds(static_cast<uint32_t>(v));
}

constexpr Millivolts operator""_mV(long double v){
    return Millivolts(static_cast<float>(v));
}

constexpr Degrees operator""_deg(long double v){
    return Degrees(static_cast<float>(v));
}

//struct data.
struct RadioCommandFrame{
    TelemetrySource source; 
    Millivolts batteryVoltage; 
    //span tidak mengambil,
    std::span<const uint8_t> authSignature; 
    //string hanya bikin buffer saja. 
    std::string_view waypointLabel;
};

//optional value implementationnya, optional function
std::optional<RadioCommandFrame> parseRadioFrame(std::span<const uint8_t> rawFrame){
    if(rawFrame.size() < 6 || rawFrame[0] != 0xFC){
        return std::nullopt; //tidakbernilai.
    }

    if(rawFrame[1] != 0x01 && rawFrame[1] != 0x02){
        return std::nullopt;
    }
    //dicast terlebih dahulu dari spannya
    TelemetrySource src = static_cast<TelemetrySource>(rawFrame[1]);
    //rekonstruct nilai tegangan disini 
    //kita pake big endian, high byte di frame 2 di OR kan dnegan low byte di frame 3
    //karena dalam bit, dicast dulu juga
    uint16_t rawMv = (static_cast<uint16_t>(rawFrame[2]) << 8) | rawFrame[3];
    Millivolts battMv(static_cast<float>(rawMv));

    uint8_t sigLen =  rawFrame[4]; 
    //signature size constraint.
    if(5u + static_cast<size_t>(sigLen) >= rawFrame.size()){
        return std::nullopt;
    }

    //kita pake subspan untuk siglen 
    std::span<const uint8_t> sigSpan = rawFrame.subspan(5, sigLen);
    size_t textOffset = 5u + sigLen; 
    size_t textLength = rawFrame.size() - textOffset;
    //waypoint view buffer. konstruktor string view
    std::string_view wpView(reinterpret_cast<const char*>(&rawFrame[textOffset]), textLength);


    while(!wpView.empty() && (wpView.back() == '\r' || wpView.back() == '\n')){
        wpView.remove_suffix(1); //buang karakter.
    }

    return RadioCommandFrame{src, battMv, sigSpan, wpView}; //konstruct structnya
}

class FlightModeController{
    private:
        FlightMode mode_ = FlightMode::Cruise; 
        Millivolts warningBattLimit_ = 14800.0_mV;
        Millivolts criticalRtlLimit_ = 13600.0_mV; 
        Degrees maxBankAngle_ = 35.0_deg; 
        Milliseconds telemetryRate_ = 100_ms;

    public:
        FlightModeController(Millivolts warnMv, Millivolts critMv, Degrees maxBank, Milliseconds rate) : warningBattLimit_(warnMv), criticalRtlLimit_(critMv), maxBankAngle_(maxBank), telemetryRate_(rate){}
        //tadi fungsi pembentuk optional function, ini fungsi update.
        void updateFromRadio(const std::optional<RadioCommandFrame>& frameOpt){
            if(!frameOpt.has_value()){
                if(mode_ != FlightMode::EmergencyRTL){
                    mode_ = FlightMode::LowBatteryWarning;
                }
                executeModeBehavior(); 
                return; 
            }
            const RadioCommandFrame& frame = *frameOpt; //LValue Reference. punya nilai memori. 
            std::printf("Radio OK\n");
            //state machine dari flightnya
            if(mode_ != FlightMode::EmergencyRTL){
                if(frame.batteryVoltage.value <= criticalRtlLimit_.value){
                    mode_ = FlightMode::EmergencyRTL;
                }
                else if(frame.batteryVoltage.value <= warningBattLimit_.value){
                    mode_ = FlightMode::LowBatteryWarning;
                }
                else{
                    mode_ = FlightMode::Cruise;
                }
            }
            
            executeModeBehavior();
        }

        void executeModeBehavior() const{
            //implementasi exhaustive switch because possible value have been coovered by one of the switch cases.
            switch(mode_){
                case FlightMode::Cruise:
                    std::printf("  -> [Mode: CRUISE] Navigasi aktif (Max Bank=%.1f deg, Rate=%u ms)\n",
                                maxBankAngle_.value, static_cast<unsigned int>(telemetryRate_.value));
                    break;

                case FlightMode::LowBatteryWarning:
                    std::printf("  -> [Mode: LOW_BATT_WARN] Batasi manuver & siapkan jalur pulang!\n");
                    break;

                case FlightMode::EmergencyRTL:
                    std::printf("  -> [Mode: EMERGENCY_RTL] Baterai kritis! Kembali otomatis ke titik lepas landas!\n");
                    break;
            }
        }
};

int main(){
    FlightModeController reinathanPilot(14800.0_mV, 13600.0_mV, 35.0_deg, 100_ms);

    //paket normal 
    //constexpr  fleksibel, bisa runtime bsia ngga
    static constexpr std::array<uint8_t, 20> pktNormal = {
        0xFC, 0x01, 0x3E, 0x80, 0x02, 0xA1, 0xB2,
        'W','P','-','A','L','P','H','A','-','0','1','\r','\n'
    };
    reinathanPilot.updateFromRadio(parseRadioFrame(pktNormal));

    //paket korup
    static constexpr std::array<uint8_t, 10> pktCorrupt = {
        0xFC, 0x01, 0x3E, 0x80, 50, 0xA1, 'W','P','\r','\n'
    };
    reinathanPilot.updateFromRadio(parseRadioFrame(pktCorrupt));

    return 0;
}
