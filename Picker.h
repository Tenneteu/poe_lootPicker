#pragma once
#include "plugin_sdk/PluginSDK.h"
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
    // The game can decorate a base type with a trailing "(Tier N)".
    // Strip only a complete numeric tier, never arbitrary name text.
    auto end=raw.find_last_not_of(" \t\r\n");
    if(end==std::string::npos)return {};
    if(raw[end]==')'){
        auto open=raw.rfind('(',end);
        if(open!=std::string::npos){
            auto tag=raw.substr(open+1,end-open-1);
            for(auto& c:tag)c=char(std::tolower(static_cast<unsigned char>(c)));
            auto digit=tag.find_first_not_of(" \t",4);
            if(tag.starts_with("tier") && digit!=std::string::npos && digit>4 &&
               tag.find_first_not_of("0123456789",digit)==std::string::npos){
                end=open;
            }
        }
    }
    for(size_t i=0;i<=end;++i){
        unsigned char c=raw[i];
        if(c==0xe2 && raw.compare(i,3,"\xe2\x80\x99")==0){i+=2;continue;}
        if(c>=128 || std::isalnum(c))s+=char(std::tolower(c));
    }
    return s;
}
inline bool matches(const std::string& text,const std::string& base) {
    if(base.empty() || !text.ends_with(base))return false;
    auto n=text.size()-base.size();
    if(!n)return true;
    if(text[n-1]=='x')--n;
    return n && std::all_of(text.begin(),text.begin()+n,[](unsigned char c){return std::isdigit(c)!=0;});
}
inline bool recordAttempt(std::unordered_map<uint32_t,int>& counts,uint32_t id,int limit){
    return ++counts[id]>=limit;
}
inline bool labelMatches(const std::string& text,const std::string& base){
    for(size_t start=0;start<text.size();){
        auto end=text.find('\n',start);
        if(matches(normalize(text.substr(start,end-start)),base))return true;
        if(end==std::string::npos)break;
        start=end+1;
    }
    return false;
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
inline std::vector<Label> labels(const PluginSDK::Context* host,const std::vector<Drop>& items,float w,float h) {
        auto& ui=host->Ui;
        std::vector<Label> result;
        if(items.empty())return result;
        std::vector<uintptr_t> nodes;
        std::unordered_set<uintptr_t> seen;
        auto add=[&](uintptr_t n){
            if(n && nodes.size()<2400 && seen.insert(n).second && ui.IsVisible(n))nodes.push_back(n);
        };
        add(ui.GetGameUiRoot());
        for(size_t i=0;i<nodes.size() && nodes.size()<2400;++i)
            for(auto child:ui.GetChildren(nodes[i]))add(child);
        auto rects=ui.ComputeScreenRects(nodes);
        if(rects.size()!=nodes.size())return result;
        for(size_t i=0;i<nodes.size();++i){
            auto r=rects[i];
            if(!r.ok || r.w<=0 || r.h<=0 || r.w>w*.45f || r.h>h*.16f)continue;
            float x=r.x+r.w/2,y=r.y+r.h/2;
            if(!(x>=0 && y>=0 && x<w && y<h))continue;
            if(std::none_of(items.begin(),items.end(),[&](auto& d){return std::hypot(d.x-x,d.y-y)<220*h/1440;}))continue;
            auto text=ui.GetText(nodes[i]);
            if(text.empty())text=ui.GetStringId(nodes[i]);
            // Equipment can include a separate rarity or unique-name line.
            for(size_t start=0;start<text.size();) {
                auto end=text.find('\n',start);
                auto label=normalize(text.substr(start,end-start));
                if(!label.empty() && std::any_of(items.begin(),items.end(),[&](const auto& d){
                    return matches(label,normalize(d.name));
                })){
                    result.push_back({nodes[i],x,y,label});break;
                }
                if(end==std::string::npos)break;
                start=end+1;
            }
        }
        return result;
    }

// A label's screen centre and size.
struct Box {
    float x=0,y=0,w=0,h=0;
};
// How far apart two labels look: the space between their edges, so labels side
// by side count as neighbours like stacked ones do. The centre distance keeps
// the cursor travel short among labels that touch.
inline float separation(const Box& a,const Box& b){
    float dx=std::abs(a.x-b.x),dy=std::abs(a.y-b.y);
    return std::hypot(std::max(0.f,dx-(a.w+b.w)/2),std::max(0.f,dy-(a.h+b.h)/2))+.25f*std::hypot(dx,dy);
}
struct Candidate {
    uint32_t id;
    Box box;
};
// Candidates come nearest to the character first. An approach under way keeps
// its target. Otherwise the label closest to the last clicked one is next, or
// the first candidate when there is no last click to continue from.
inline int chooseTarget(const std::vector<Candidate>& items,const Box* last,uint32_t current){
    if(items.empty())return -1;
    if(current)for(size_t i=0;i<items.size();++i)if(items[i].id==current)return int(i);
    if(!last)return 0;
    size_t best=0;
    for(size_t i=1;i<items.size();++i)
        if(separation(items[i].box,*last)<separation(items[best].box,*last))best=i;
    return int(best);
}

struct Modes {
    bool automatic=false, holding=false, previous=true, armed=false;
    void update(bool allowed,bool toggle,bool hold){
        if(!allowed)armed=false;
        else if(!hold)armed=true;
        if(allowed && toggle && !previous)automatic=!automatic;
        previous=toggle;
        holding=allowed && armed && hold;
    }
    bool active()const{return automatic || holding;}
    bool blockedByEnemy(bool nearby)const{return nearby && !holding;}
};
}
