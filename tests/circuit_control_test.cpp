#include "../include/CircuitControl.h"
#include <cassert>
#include <cmath>
int main(){
    assert(std::fabs(circuitTemperature(1.65f)-25.f)<0.02f);
    assert(std::isnan(circuitTemperature(0.f)));
    assert(std::isnan(circuitTemperature(3.3f)));
    assert(circuitTemperature(1.0f)>25.f);
    MixerPreview m;
    m.tick(0,true,40,30);assert(m.direction==MixerDirection::Stop);
    m.setMode(MixerPreview::Mode::Auto,0);
    m.tick(1,true,40,30);assert(m.direction==MixerDirection::Open);
    m.tick(2001,true,40,30);assert(m.direction==MixerDirection::Stop);
    m.tick(3000,true,40,50);assert(m.direction==MixerDirection::Stop);
    m.tick(12001,true,40,50);assert(m.direction==MixerDirection::Close);
    m.tick(12002,false,40,50);assert(m.direction==MixerDirection::Stop);
    m.setMode(MixerPreview::Mode::Manual,12003);
    assert(!m.manual(MixerDirection::Open,12004,true));
    assert(m.manual(MixerDirection::Open,22002,true));
    assert(!m.manual(MixerDirection::Close,22003,true));
    m.tick(24002,true,40,30);assert(m.direction==MixerDirection::Stop);
    m.setMode(MixerPreview::Mode::Off,24003);
    assert(!m.manual(MixerDirection::Open,40000,true));
    // millis() rollover
    MixerPreview r;r.setMode(MixerPreview::Mode::Auto,0xfffffff0);
    r.tick(0xfffffff1,true,40,30);r.tick(0x00000800,true,40,30);
    assert(r.direction==MixerDirection::Stop);
}
