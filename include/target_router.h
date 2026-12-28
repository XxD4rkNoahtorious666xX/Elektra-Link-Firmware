#pragma once
#include "settings.h"
// An event is offered independently to each selected destination. The returned
// mask records only destinations whose transport accepted that event.
template<typename Send>
TargetMask routeTargets(size_t count, TargetMask selected, Send send) {
    TargetMask accepted=0;
    for(size_t j=0;j<count;j++)
        if((selected&targetBit(j)) && send(j)) accepted|=targetBit(j);
    return accepted;
}
inline size_t targetCountInMask(TargetMask mask) {
    size_t count=0;
    while(mask) {count+=mask&1U; mask>>=1;}
    return count;
}
