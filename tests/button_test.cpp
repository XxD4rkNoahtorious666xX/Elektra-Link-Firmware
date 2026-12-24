#include "button.h"
#include <cassert>
#include <iostream>
using M=ButtonMode;
using E=ButtonEvent;
static E tick(Button& b,bool down,uint32_t t,M mode) {return b.update(down,t,mode,35,800);}
int main() {
    Button b;
    // Bounce: three unstable edges, then one press after 35 ms.
    b.reset(false,0);
    assert(tick(b,true,100,M::Press)==E::None);
    assert(tick(b,false,110,M::Press)==E::None);
    assert(tick(b,true,120,M::Press)==E::None);
    assert(tick(b,true,154,M::Press)==E::None);
    assert(tick(b,true,155,M::Press)==E::Press);
    assert(tick(b,true,2000,M::Press)==E::None);
    assert(tick(b,false,2010,M::Press)==E::None);
    assert(tick(b,false,2045,M::Press)==E::None);
    // Hold-only does not emit short press.
    b.reset(false,0);
    tick(b,true,100,M::Hold); assert(tick(b,true,135,M::Hold)==E::None);
    tick(b,false,220,M::Hold); assert(tick(b,false,255,M::Hold)==E::None);
    // Hold threshold fires exactly once, never again at release.
    tick(b,true,300,M::Hold); tick(b,true,335,M::Hold);
    assert(tick(b,true,1099,M::Hold)==E::None);
    assert(tick(b,true,1100,M::Hold)==E::Hold);
    assert(tick(b,true,3000,M::Hold)==E::None);
    tick(b,false,3010,M::Hold);assert(tick(b,false,3045,M::Hold)==E::None);
    // Combined: short only on stable release.
    b.reset(false,0);tick(b,true,100,M::Both);
    assert(tick(b,true,135,M::Both)==E::None);
    tick(b,false,400,M::Both);assert(tick(b,false,435,M::Both)==E::Short);
    // Release just before threshold, debounce crosses threshold: still short.
    tick(b,true,1000,M::Both);tick(b,true,1035,M::Both);tick(b,false,1799,M::Both);
    assert(tick(b,false,1834,M::Both)==E::Short);
    // Long emits once and suppresses short.
    tick(b,true,2000,M::Both);tick(b,true,2035,M::Both);
    assert(tick(b,true,2800,M::Both)==E::Hold);tick(b,false,3000,M::Both);
    assert(tick(b,false,3035,M::Both)==E::None);
    // A button down at boot or reconfiguration cannot trigger until released.
    b.reset(true,0);assert(tick(b,true,1000,M::Both)==E::None);
    tick(b,false,1100,M::Both);assert(tick(b,false,1135,M::Both)==E::None);
    tick(b,true,1200,M::Both);tick(b,true,1235,M::Both);
    assert(tick(b,true,2000,M::Both)==E::Hold);
    // Momentary: one debounced press and release, no hold event.
    b.reset(false,0);
    assert(tick(b,true,100,M::Momentary)==E::None);
    assert(tick(b,true,135,M::Momentary)==E::Press);
    assert(tick(b,true,5000,M::Momentary)==E::None);
    assert(tick(b,false,5010,M::Momentary)==E::None);
    assert(tick(b,true,5020,M::Momentary)==E::None); // bounced release
    assert(tick(b,false,5030,M::Momentary)==E::None);
    assert(tick(b,false,5065,M::Momentary)==E::Release);
    assert(tick(b,false,5066,M::Momentary)==E::None);
    b.reset(true,0);
    assert(tick(b,true,1000,M::Momentary)==E::None);
    assert(tick(b,false,1100,M::Momentary)==E::None);
    assert(tick(b,false,1135,M::Momentary)==E::None); // no stop without press
    assert(tick(b,true,1200,M::Momentary)==E::None);
    assert(tick(b,true,1235,M::Momentary)==E::Press);
    assert(tick(b,false,1250,M::Momentary)==E::None);
    assert(tick(b,false,1285,M::Momentary)==E::Release);
    // Rollover.
    b.reset(false,0xFFFFFF00u);
    tick(b,true,0xFFFFFF10u,M::Hold);tick(b,true,0xFFFFFF33u,M::Hold);
    assert(tick(b,true,0x00000230u,M::Hold)==E::Hold);
    std::cout << "Alle knappetester bestått.\n";
}
