// How long the old console's two processors take for a program of our own (nothing of any game is in here)
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#define private public
#include "rom.hpp"
#undef private
#include "console/console.hpp"
using namespace partyboard::n64;
static std::vector<uint32_t> code;
static void w(uint32_t v){ code.push_back(v); }
static uint32_t I(int op,int s,int t,int im){ return (uint32_t)op<<26|(uint32_t)s<<21|(uint32_t)t<<16|(im&0xFFFF); }
static uint32_t R(int f,int s,int t,int d,int a=0){ return (uint32_t)s<<21|(uint32_t)t<<16|(uint32_t)d<<11|(uint32_t)a<<6|f; }
static uint32_t F(int f,int fd,int fs,int ft){ return 0x11u<<26|16u<<21|(uint32_t)ft<<16|(uint32_t)fs<<11|(uint32_t)fd<<6|f; }
static uint32_t V(int f,int d,int s,int t,int e=0){ return 0x12u<<26|1u<<25|(uint32_t)e<<21|(uint32_t)t<<16|(uint32_t)s<<11|(uint32_t)d<<6|f; }
static uint32_t LV(int op,int kind,int base,int t,int e,int off){ return (uint32_t)op<<26|(uint32_t)base<<21|(uint32_t)t<<16|(uint32_t)kind<<11|(uint32_t)e<<7|(off&0x7F); }
static void work(int loops){ // registers 8.. ; memory from 0x80100000
    w(I(0x0F,0,8,0x8010)); w(I(9,0,9,loops)); w(I(9,0,10,1)); w(I(9,0,11,3)); size_t top=code.size();
    w(I(0x23,8,12,0)); w(I(0x23,8,13,4)); w(R(0x21,12,13,14)); w(R(0x24,14,10,15)); w(I(0x2B,8,14,8)); w(I(0x24,8,16,3)); w(R(0,0,16,16,2)); w(R(0x21,16,15,16));
    w(I(0x21,8,17,6)); w(I(0x29,8,16,10)); w(R(0x2A,17,16,18)); w(I(4,18,0,2)); w(0); w(I(9,10,10,1)); w(R(0x26,10,14,19)); w(I(0x31,8,0,16)); w(I(0x31,8,2,20)); w(F(2,4,0,2)); w(F(0,6,4,0)); w(F(1,8,6,2));
    w(I(0x39,8,6,24)); w(F(0x3C,0,6,8)); w(I(0x11,8,1,2)); w(0); w(I(9,11,11,1)); w(R(0x25,19,11,20)); w(R(2,0,20,20,3)); w(I(0x28,8,20,28)); w(I(0x0C,20,21,255)); w(R(0x23,21,10,21)); w(I(0x37,8,22,32)); w(I(0x3F,8,22,40)); w(R(0x25,22,0,23));
    w(I(9,8,8,48)); w(I(0x0C,8,24,0x3FFF)); w(I(5,24,0,2)); w(0); w(I(0x0F,0,8,0x8010)); w(I(9,9,9,-1)); int back=(int)top-(int)code.size()-1; w(I(5,9,0,back)); w(0);
}
int main(){
  for(int kind=0;kind<2;kind++){
    code.clear(); w(I(0x0F,0,1,0x3400)); w(0x10u<<26|4u<<21|1u<<16|12u<<11); // floats on
    std::vector<uint32_t> sp;
    if(kind==0){ size_t top=code.size(); work(1000); w(2u<<26|((0x80000400u+(uint32_t)top*4)>>2&0x3FFFFFF)); w(0); }
    else { // the signal processor: copy its program there, start it, look whether it is done
        sp.push_back(I(9,0,1,2000)); sp.push_back(I(9,0,2,0x100)); sp.push_back(I(9,0,3,0x400)); size_t top=sp.size();
        for(int k=0;k<2;k++){ for(uint32_t x: { LV(0x32,4,2,1,0,0),LV(0x32,4,3,2,0,0),V(0,3,1,2),V(8,3,2,1,4),LV(0x32,3,2,4,0,2),LV(0x32,1,3,4,8,5),V(6,5,4,1,2),V(0xE,5,2,4),V(0xD,6,1,4,9),V(0xF,7,2,1),V(0x10,8,7,3),V(0x14,9,8,1),V(0x10,10,9,2),V(0x1D,11,0,0,8),V(0x23,12,8,9,3),LV(0x3A,4,3,8,0,1),LV(0x3A,3,2,12,8,3),I(0x23,2,5,4),I(9,5,5,3),I(0x2B,2,5,8),I(0x0C,5,6,0xFF),I(0x21,3,7,2),R(0x21,6,7,8),I(0x29,3,8,6),I(9,2,2,16),I(0x0C,2,2,0x3F0),I(9,3,3,8),I(0x0C,3,3,0x7F0) }) sp.push_back(x); }
        sp.push_back(I(9,1,1,-1)); sp.push_back(I(7,1,0,(int)top-(int)sp.size()-1)); sp.push_back(0); sp.push_back(0x0D);
        w(I(0x0F,0,4,0xA400)); w(I(0x0F,0,5,0x8020)); w(I(9,0,6,0)); size_t c0=code.size(); // copy words: 0x80200000 -> A4001000
        w(I(0x23,5,7,0)); w(I(0x2B,4,7,0x1000)); w(I(9,5,5,4)); w(I(9,4,4,4)); w(I(9,6,6,4)); w(I(0x0A,6,7,1024)); w(I(5,7,0,(int)c0-(int)code.size()-1)); w(0);
        w(I(0x0F,0,4,0xA404)); w(I(0x0F,0,3,0xA408)); size_t top2=code.size(); w(I(0x2B,3,0,0)); w(I(9,0,7,5)); w(I(0x2B,4,7,0x10)); size_t wait=code.size(); w(I(0x23,4,7,0x10)); w(I(0x0C,7,7,1)); w(I(4,7,0,(int)wait-(int)code.size()-1)); w(0); w(2u<<26|((0x80000400u+(uint32_t)top2*4)>>2&0x3FFFFFF)); w(0);
    }
    auto rom=std::make_shared<Rom>(); rom->m_game=2; rom->m_data.resize(0x200000); auto put=[&](size_t at,uint32_t v){ for(int i=0;i<4;i++) rom->m_data[at+i]=(uint8_t)(v>>(24-8*i)); };
    put(8,0x80000400); for(size_t i=0;i<code.size();i++) put(0x1000+4*i,code[i]);
    Console c(rom); for(size_t i=0;i<sp.size();i++) c.write32(0x80200000+(uint32_t)i*4,sp[i]);
    for(uint32_t i=0;i<0x4000;i+=4) c.write32(0x80100000+i,(i%48==16||i%48==20)?0x3F800000+i*64:i*2654435761u);
    double best=1e9,all=0; const int n=200; for(int i=0;i<n;i++){ auto t=std::chrono::steady_clock::now(); if(!c.frame()){ printf("stopped: %s\n",c.error().c_str()); return 1; } double d=std::chrono::duration<double>(std::chrono::steady_clock::now()-t).count(); all+=d; if(d<best) best=d; }
    printf("%s: %.2f ms per step, best %.2f, sum %016llx\n",kind?"signal processor":"processor",all/n*1e3,best*1e3,(unsigned long long)c.sum());
  }
}
