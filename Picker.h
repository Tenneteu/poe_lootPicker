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
    int range=25,interval=250,low=0,high=100,key=6,maxAttempts=2;
    bool random=true,preview=true;
    bool valid() const {
        return range>=1 && range<=100 && interval>=100 && interval<=2000 &&
            low>=0 && low<=high && high<=1500 && maxAttempts>=1 && maxAttempts<=10 &&
            (key==4 || key==5 || key==6 || (key>='A' && key<='Z') || (key>=112 && key<=123));
    }
    int delay(std::mt19937& rng) const {
        return interval+(random?std::uniform_int_distribution<int>(low,high)(rng):0);
    }
    void read(std::istream& in) {
        Config c;
        if(!(in>>c.range>>c.interval>>c.low>>c.high>>c.key>>c.random>>c.preview))return;
        in>>std::ws;
        if(!in.eof() && !(in>>c.maxAttempts))return;
        if(c.valid())*this=c;
    }
    void write(std::ostream& out) const {
        out<<range<<' '<<interval<<' '<<low<<' '<<high<<' '<<key<<' '<<random<<' '<<preview<<' '<<maxAttempts<<'\n';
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
    struct History { Time retryAt=0; int clicks=0; };
    std::unordered_map<uint32_t,History> history;
    uint64_t area=0;
    Time next=0;
    std::mt19937 rng{std::random_device{}()};
    void enterArea(uint64_t current){
        if(area!=current){area=current;history.clear();next=0;}
    }
    void attempted(uint32_t id,Time now,const Config& c) {
        next=now+c.delay(rng);
        auto& item=history[id];
        ++item.clicks;
        item.retryAt=now+std::max(1000,c.interval*3);
    }
    Pick choose(const std::vector<Drop>& drops,const std::vector<Label>& labels,
                float scale,Time now,const Config& c) {
        Pick best{};
        float bestGap=0;
        // Assign each label before applying retry limits so another same-name
        // drop cannot borrow the skipped item's label.
        std::vector<std::string> names;
        for(auto& d:drops)names.push_back(normalize(d.name));
        for(auto& label:labels) {
            if(!label.node)continue;
            const Drop* owner=nullptr;
            float gap=220*scale;
            for(size_t i=0;i<drops.size();++i) {
                auto& d=drops[i];
                if(!d.id || !std::isfinite(d.distance) || !matches(label.text,names[i]))continue;
                auto delta=std::hypot(label.x-d.x,label.y-d.y);
                if(delta<=gap && (!owner || delta<gap || d.id<owner->id)){
                    owner=&d;gap=delta;
                }
            }
            if(!owner || owner->distance>c.range)continue;
            auto it=history.find(owner->id);
            if(it!=history.end() && (it->second.clicks>=c.maxAttempts || now<it->second.retryAt))continue;
            if(!best.drop.id || owner->distance<best.drop.distance ||
               (owner->distance==best.drop.distance && gap<bestGap)){
                best={*owner,label};bestGap=gap;
            }
        }
        return best;
    }
};
}
