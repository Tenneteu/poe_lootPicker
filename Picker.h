#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <random>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <filesystem>
#include <cctype>

namespace loot {
using Time=uint64_t;
struct Config {
    int range=25,interval=250,low=0,high=100,key=6;
    bool random=true,preview=true;
    bool valid() const {
        return range>=1 && range<=100 && interval>=100 && interval<=2000 &&
            low>=0 && low<=high && high<=1500 &&
            (key==4 || key==5 || key==6 || (key>='A' && key<='Z') || (key>=112 && key<=123));
    }
    int delay(std::mt19937& rng) const {
        return interval+(random?std::uniform_int_distribution<int>(low,high)(rng):0);
    }
    void read(std::istream& in) {
        Config c;
        if(in>>c.range>>c.interval>>c.low>>c.high>>c.key>>c.random>>c.preview && c.valid())*this=c;
    }
    void write(std::ostream& out) const {
        out<<range<<' '<<interval<<' '<<low<<' '<<high<<' '<<key<<' '<<random<<' '<<preview<<'\n';
    }
};
inline std::string normalize(const std::string& raw){
    std::string s;
    for(unsigned char c:raw)if(c>=128 || std::isalnum(c))s+=char(std::tolower(c));
    return s;
}
inline bool matches(const std::string& text,const std::string& base) {
    if(base.empty() || !text.ends_with(base))return false;
    auto n=text.size()-base.size();
    if(!n)return true;
    if(text[n-1]=='x')--n;
    return n && std::all_of(text.begin(),text.begin()+n,[](unsigned char c){return std::isdigit(c)!=0;});
}
struct Drop {
    uint32_t id;
    uintptr_t address;
    float distance,x,y;
    std::string name;
};
struct Label {
    uintptr_t node;
    float x,y;
    std::string text;
};
struct Pick { Drop drop{}; Label label{}; };
struct Planner {
    std::unordered_map<uint32_t,Time> retry;
    Time next=0;
    std::mt19937 rng{std::random_device{}()};
    void reset(){retry.clear();next=0;}
    void attempted(uint32_t id,Time now,const Config& c) {
        next=now+c.delay(rng);
        retry[id]=now+std::max(1000,c.interval*3);
    }
    Pick choose(const std::vector<Drop>& drops,const std::vector<Label>& labels,
                float scale,Time now,const Config& c) {
        std::erase_if(retry,[&](auto& p){return p.second<=now;});
        Pick best{};
        float bestGap=0;
        for(auto& d:drops) {
            if(!d.id || !std::isfinite(d.distance) || d.distance>c.range || retry.contains(d.id))continue;
            if(best.drop.id && d.distance>best.drop.distance)continue;
            auto base=normalize(d.name);
            for(auto& label:labels) {
                if(!label.node || !matches(label.text,base))continue;
                auto gap=std::hypot(label.x-d.x,label.y-d.y);
                if(!std::isfinite(gap) || gap>220*scale)continue;
                if(!best.drop.id || d.distance<best.drop.distance || gap<bestGap) {
                    best={d,label};bestGap=gap;
                }
            }
        }
        return best;
    }
};
}
