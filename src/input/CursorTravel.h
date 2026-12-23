#pragma once
#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <random>

namespace loot {
struct CursorTravel {
    POINT start{}, center{}, end{};
    unsigned long long started=0;
    int duration=0;

    // Sample once per approach so a stationary label has a stable endpoint.
    void begin(POINT from, POINT to, int level, int roomX, int roomY,
               unsigned long long now, std::mt19937& rng) {
        start=from; center=end=to; started=now; duration=0;
        if(level<=0)return;
        auto offset=[&](int room){
            int r=std::clamp(room,0,std::min(level,4));
            return std::uniform_int_distribution<int>(-r,r)(rng);
        };
        end.x+=offset(roomX);
        end.y+=offset(roomY);
        double distance=std::hypot(end.x-start.x,end.y-start.y);
        if(distance>0)
            duration=int(std::lround(level*(15.+std::min(distance,1200.)*.065)));
    }

    POINT position(unsigned long long now)const {
        if(!duration || now>=started+duration)return end;
        if(now<=started)return start;
        double t=double(now-started)/duration;
        double eased=t*t*(3.-2.*t);
        return {std::lround(start.x+(end.x-start.x)*eased),
                std::lround(start.y+(end.y-start.y)*eased)};
    }
};
}
