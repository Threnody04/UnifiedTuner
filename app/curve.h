#pragma once
#include <vector>
#include <string>
#include <algorithm>

namespace Curve {
// Native units. Never derive ids from rounded voltage labels.
struct Point { int uv, khz, delta; };
struct Group { size_t first,end; }; // half-open
struct Table {
    std::vector<Point> points;
    std::vector<unsigned char> control;
    int low=0, high=0;
    bool editable=false;
    Group group(size_t i)const{
        if(i>=points.size())return {points.size(),points.size()};
        size_t a=i,b=i+1;
        while(a && points[a].uv-points[a-1].uv==5000)--a;
        while(b<points.size() && points[b].uv-points[b-1].uv==5000)++b;
        return {a,b};
    }
    bool grouped()const{
        size_t full=0;
        for(size_t a=0;a<points.size();){
            if(a && points[a].uv-points[a-1].uv!=10000)return false;
            const auto b=group(a).end;
            if(b-a==4)++full;
            else if(b-a>4 || (a && b!=points.size()))return false;
            a=b;
        }
        return full>=2;
    }
    bool valid(int delta) const {return delta>=low && delta<=high;}
    bool sameShape(const Table& t)const {
        if(points.empty() || points.size()!=t.points.size() || low!=t.low || high!=t.high)return false;
        for(size_t i=0;i<points.size();++i)if(points[i].uv!=t.points[i].uv)return false;
        return true;
    }
    std::vector<int> offsets()const{
        std::vector<int> a; for(auto p:points)a.push_back(p.delta);
        return a;
    }
    bool accepts(const std::vector<int>& a) const{
        if(a.size()!=points.size() || a.empty())return false;
        for(size_t i=0;i<a.size();++i){
            if(!valid(a[i]))return false;
            const auto projected=points[i].khz-points[i].delta+a[i];
            if(projected<0 || projected>5000000)return false;
        }
        return true;
    }
    bool edit(std::vector<int>& draft,size_t i,int delta,int mode,bool linked=false) const{
        if(i>=points.size() || draft.size()!=points.size() || !valid(delta))return false;
        if(mode<0 || mode>2 || (linked && !grouped()) || !accepts(draft))return false;
        auto next=draft;
        if(mode==1)std::fill(next.begin(),next.end(),delta);
        else {
            const Group g=linked?group(i):Group{i,i+1};
            // Translate the existing shape, preserving intra-group delta differences.
            for(size_t n=g.first;n<g.end;++n)next[n]+=delta-draft[i];
            if(mode==2){
                const auto anchor=g.end-1;
                const int cap=points[anchor].khz-points[anchor].delta+next[anchor];
                for(size_t n=g.end;n<next.size();++n)next[n]=cap-points[n].khz+points[n].delta;
            }
        }
        if(!accepts(next))return false;
        draft.swap(next);return true;
    }
};
bool read(Table&);
bool apply(const Table&,const std::vector<int>&,std::wstring&,Table& result);
bool nativePending();
bool conflicts();
bool nonUniform(bool rejectUnknown);
}