#pragma once
#include <cstdlib>
#include <initializer_list>
namespace encore_manual_qa {
inline constexpr char tokenName[]="RUSH_SUPER_MANUAL_ELIGIBILITY_QA";
inline constexpr char tokenValue[]="ENCORE12-MANUAL-REAL-RINGS-STORY-ONLY";
constexpr bool exactToken(const char* s) noexcept {
 if(!s)return false;
 unsigned i=0;for(;tokenValue[i]&&s[i]==tokenValue[i];++i){}
 return !tokenValue[i]&&!s[i];
}
constexpr bool readEligibility(bool nativeClear,bool allowedOverride,bool cleanEnvironment,bool genuineConditions) noexcept {
 return nativeClear||(allowedOverride&&cleanEnvironment&&genuineConditions);
}
#if defined(ENCORE_QA_MANUAL_ELIGIBILITY) && ENCORE_QA_MANUAL_ELIGIBILITY == 1
inline bool requested() noexcept {return exactToken(std::getenv(tokenName));}
inline const char* conflict() noexcept {
 // Reject fixture, forced unlock/state, ring grants, hurt and boss probes.
 for(const char* key:{"RUSH_SUPER_QA_TEST_UNLOCK","RUSH_SUPER_STAGE_LOAD","RUSH_SUPER_RESULT_LOAD",
                      "RUSH_EXTRA_QA_LOAD","RUSH_EXTRA_QA_SAVE","RUSH_SUPER_QA_RINGS",
                      "RUSH_SUPER_QA_AUTO","RUSH_SUPER_QA_HURT_PROBE","RUSH_QA_BOSS",
                      "RUSH_QA_SPECIAL","RUSH_GLIDER_QA","RUSH_EXTRA_QA_ONE_HIT",
                      "RUSH_EXTRA_QA_PHASE4_ONE_HIT","RUSH_EXTRA_QA_ROUTE_PROBE",
                      "RUSH_EXTRA_QA_SEEK_BLAZE","RUSH_EXTRA_QA_SEEK_SONIC","RUSH_EXTRA_QA_SEEK_FINALE"})
  if(std::getenv(key))return key;
 return nullptr;
}
inline bool enabled() noexcept {return requested()&&!conflict();}
#else
inline constexpr bool requested() noexcept {return false;}
inline constexpr const char* conflict() noexcept {return nullptr;}
inline constexpr bool enabled() noexcept {return false;}
#endif
static_assert(exactToken(tokenValue));
static_assert(!exactToken(nullptr)&&!exactToken("")&&!exactToken("1")&&!exactToken("ENCORE12-MANUAL-REAL-RINGS-STORY-ONLYx"));
static_assert(readEligibility(true,false,false,false));
static_assert(!readEligibility(false,false,true,true)&&!readEligibility(false,true,false,true)&&!readEligibility(false,true,true,false));
static_assert(readEligibility(false,true,true,true));
}
