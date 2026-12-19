#pragma once
#include <cmath>
#include <cstdint>

// Zusatzkreis: 10 kOhm NTC, 10 kOhm Festwiderstand, B3950 (Annahme).
// Festwiderstand an 3,3 V, NTC gegen GND.
inline float circuitTemperature(float volts, float beta=3950.f) {
    if (!std::isfinite(volts) || volts <= 0.04f || volts >= 3.26f || !std::isfinite(beta) || beta <= 0)
        return NAN;
    const float r = 10000.f * volts / (3.3f - volts);
    const float t = 1.f / (1.f/298.15f + std::log(r/10000.f)/beta) - 273.15f;
    return std::isfinite(t) && t >= -20.f && t <= 110.f ? t : NAN;
}

// Einzelnes persistentes Bitfeld: Beim ersten Start beide Erweiterungen AUS.
// Die Mischer-Vorschau darf nie ohne die Zusatzsensoren aktiviert sein.
class ExtensionConfig {
    uint8_t flags_=0;
public:
    bool sensors() const { return (flags_ & 1u)!=0; }
    bool mixer() const { return (flags_ & 3u)==3u; }
    uint8_t flags() const { return flags_; }
    static ExtensionConfig fromStored(uint8_t flags) {
        ExtensionConfig c;
        c.flags_=(flags<=3 && (flags&1u))?flags:0;
        return c;
    }
    void setSensors(bool enabled) {
        if(enabled)flags_|=1u;
        else flags_=0;
    }
    bool setMixer(bool enabled) {
        if(enabled&&!sensors())return false;
        if(enabled)flags_|=2u;
        else flags_&=~2u;
        return true;
    }
};

// P2/P3 sind reserviert. Vorschau ist bewusst keine physische Ansteuerung.
constexpr uint8_t MIXER_OPEN_MASK=0x04, MIXER_CLOSE_MASK=0x08;
enum class MixerDirection : uint8_t { Stop, Open, Close };
struct MixerPreview {
    enum class Mode : uint8_t { Off, Auto, Manual };
    Mode mode=Mode::Off;
    MixerDirection direction=MixerDirection::Stop;
    float deadband=1.f, maxTarget=55.f;
    uint32_t pulseMs=2000, pauseMs=10000;
    uint32_t started=0, stopped=0;
    bool waiting=false;
    void stop(uint32_t now) {
        if(direction!=MixerDirection::Stop){ stopped=now; waiting=true; }
        direction=MixerDirection::Stop;
    }
    void setMode(Mode m, uint32_t now) { stop(now); mode=m; }
    bool ready(uint32_t now) const { return !waiting || uint32_t(now-stopped)>=pauseMs; }
    bool manual(MixerDirection d,uint32_t now,bool valid) {
        if(mode!=Mode::Manual || !valid || d==MixerDirection::Stop ||
           direction!=MixerDirection::Stop || !ready(now)) return false;
        direction=d;started=now;return true;
    }
    void tick(uint32_t now, bool valid, float target, float flow) {
        if(!valid || mode==Mode::Off || !std::isfinite(target) || !std::isfinite(flow)){
            stop(now);return;
        }
        const float error=target-flow;
        if(direction!=MixerDirection::Stop){
            if(uint32_t(now-started)>=pulseMs ||
               (mode==Mode::Auto && ((direction==MixerDirection::Open && error<=deadband) ||
                                    (direction==MixerDirection::Close && error>=-deadband)))) stop(now);
            return;
        }
        if(mode!=Mode::Auto || !ready(now))return;
        if(error>deadband)direction=MixerDirection::Open;
        else if(error < -deadband)direction=MixerDirection::Close;
        if(direction!=MixerDirection::Stop)started=now;
    }
};
