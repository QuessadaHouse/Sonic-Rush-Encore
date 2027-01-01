#pragma once
#include <array>
#include <cstdint>
#include <cstdio>
#include <vector>
#include <initializer_list>
namespace encore_hover_probe {
class MatrixBinaryCapture {
 using U=uint32_t;static constexpr U Magic=0x32424d48u,Version=1,HeaderWords=29,MaxPayload=500000;
 struct Slot{U token=0;std::vector<U> data;bool failed=false;};std::array<Slot,8> slots{};FILE* file=nullptr;U epoch=0;bool broken=false;
 static U digest(const U* p,size_t n){U h=2166136261u;for(size_t i=0;i<n;++i){U v=p[i];for(unsigned j=0;j<4;++j){h=(h^(v&255u))*16777619u;v>>=8;}}return h;}
 Slot* find(U t){if(!t||broken)return nullptr;auto& s=slots[t%slots.size()];return s.token==t?&s:nullptr;}
 void fail(){if(!broken)std::fprintf(stderr,"[HOVER_MATRIX_BINARY_ERROR] write, capacity or lifecycle failure\n");broken=true;}
 bool open(){if(broken)return false;if(file)return true;if(auto prior=std::fopen("hover-matrix-oracle.hmb","rb")){std::fclose(prior);fail();return false;}file=std::fopen("hover-matrix-oracle.hmb","wb");if(!file){fail();return false;}return true;}
public:
 ~MatrixBinaryCapture(){if(file)std::fclose(file);}
 void reset(){for(auto& s:slots){if(s.token&&!s.data.empty())fail();s.token=0;s.data.clear();s.failed=false;}++epoch;}
 void start(U t){if(!t||broken)return;auto& s=slots[t%slots.size()];if(s.token){fail();return;}s.token=t;s.failed=false;s.data.clear();s.data.reserve(90000);}
 bool append(U t,U type,const U* p,unsigned n){auto* s=find(t);if(!s||s->failed||!p||s->data.size()+2+n>MaxPayload){if(s)s->failed=true;return false;}s->data.push_back(type);s->data.push_back(n);s->data.insert(s->data.end(),p,p+n);return true;}
 bool append(U t,U type,std::initializer_list<U> p){return append(t,type,p.begin(),unsigned(p.size()));}
 template<class Stats> bool finish(U t,const Stats& q,bool ok){auto* s=find(t);if(!s||s->failed||!open()){fail();return false;}
  static_assert(sizeof(U)==4,"oracle word size");const U payloadWords=U(s->data.size());const U payloadHash=digest(s->data.data(),s->data.size());const std::array<U,HeaderWords> h={Magic,Version,HeaderWords,epoch,t,q.matrixSample,q.character,q.poseFrame,q.clock,q.owner,q.stage,q.resource,q.model,U(q.valid),U(ok),q.queued,q.read,q.vertices,q.submitted,q.accepted,q.mixed,q.begin,q.end,q.rootCount,q.rootMode,q.rootWord,q.cmdhash,payloadWords,payloadHash};
  std::vector<U> record;record.reserve(h.size()+s->data.size());record.insert(record.end(),h.begin(),h.end());record.insert(record.end(),s->data.begin(),s->data.end());
  if(std::fwrite(record.data(),sizeof(U),record.size(),file)!=record.size()||std::fflush(file)){fail();return false;}s->token=0;s->data.clear();return true;
 }
};
}
