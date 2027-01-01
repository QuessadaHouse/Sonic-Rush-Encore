#pragma once
#include <cstdint>
#include <array>
namespace encore_boss_private {
struct Point { unsigned x,y; };
constexpr unsigned counts[]={12,12,12,15,9,15,6,9};
constexpr Point map[8][15]={
 {{48,464},{72,464},{144,488},{168,488},{120,488},{96,464},{336,496},{312,496},{288,496},{400,464},{376,464},{352,464}},
 {{312,496},{288,496},{264,496},{728,440},{680,440},{704,440},{1144,496},{1120,496},{1096,496},{1512,440},{1536,440},{1560,440}},
 {{376,456},{352,456},{328,456},{712,496},{760,496},{736,496},{1208,496},{1160,496},{1184,496},{1592,440},{1568,440},{1544,440}},
 {{112,496},{136,496},{88,496},{456,464},{480,464},{504,464},{832,464},{880,464},{856,464},{1168,496},{1192,496},{1216,496},{1584,496},{1608,496},{1632,496}},
 {{200,464},{224,464},{72,488},{120,488},{96,488},{248,464},{328,488},{352,488},{376,488}},
 {{176,472},{128,472},{152,472},{176,496},{152,496},{128,496},{480,496},{504,496},{432,448},{408,448},{384,448},{656,448},{680,448},{704,448},{528,496}},
 {{240,464},{48,464},{72,464},{96,464},{264,464},{288,464}},
 {{248,744},{160,704},{136,704},{272,744},{392,704},{416,704},{440,704},{608,720},{632,720}}};
constexpr int pointId(unsigned zone,unsigned x,unsigned y){
 if(zone>=8)return -1;
 for(unsigned j=0;j<counts[zone];++j)if(map[zone][j].x==x&&map[zone][j].y==y)return int(j);
 return -1;
}
constexpr unsigned fullMask(unsigned zone){return zone<8?(1u<<counts[zone])-1u:0;}
struct Book {
 unsigned zone=8,mask=0;
 std::array<uint32_t,15> origins{};
 struct Slot { uint32_t event=0; int id=-1; };
 std::array<Slot,64> slots{};
 void reset(unsigned z=8){*this=Book{};zone=z;}
 bool begin(unsigned slot,uint32_t event,unsigned x,unsigned y){
  if(slot>=64)return false;
  slots[slot]={}; const int id=pointId(zone,x,y);
  if(id<0||!event||(origins[id]&&origins[id]!=event))return false;
  origins[id]=event;slots[slot]={event,id};return true;
 }
 void discard(unsigned slot){if(slot<64)slots[slot]={};}
 bool collected(unsigned slot,uint32_t event,unsigned x,unsigned y,bool nativeIncrement){
  if(slot>=64)return false;
  const auto s=slots[slot]; discard(slot);
  if(!nativeIncrement||!event||s.event!=event||s.id<0||s.id!=pointId(zone,x,y)||origins[s.id]!=event)return false;
  const unsigned bit=1u<<s.id; const bool unique=(mask&bit)==0; mask|=bit;return unique;
 }
 bool ready(unsigned rings,bool nativeExtraCleared)const{
  return nativeExtraCleared&&zone<8&&mask==fullMask(zone)&&rings>=counts[zone];
 }
};
struct HitGate {
 bool direct=false, provenBoss=false, nativeAccepted=false, samePhase=false, transformed=false, ringWitness=false;
 bool sawThreshold2=false,sawFinalThreshold1=false;
};
// Hypothetical only. No opcode/register/HP mutation in diagnostic integration.
constexpr unsigned suggestedDamage(unsigned zone,unsigned hp,unsigned phase,HitGate g){
 if(!hp)return 0;
 if(zone>=8||!g.direct||!g.provenBoss||!g.nativeAccepted||!g.samePhase||!g.transformed||!g.ringWitness)return 1;
 unsigned floor=0;
 if(zone<6){if(hp>2)floor=2; else if(!g.sawThreshold2)return 1;}
 else if(zone==6)floor=1;
 else if(phase!=0x38)floor=1;
 else if(!g.sawFinalThreshold1)return 1;
 if(hp<=floor)return 1; // stock behavior only, even at native special/clamp path
 return hp-floor<3?hp-floor:3;
}
}
