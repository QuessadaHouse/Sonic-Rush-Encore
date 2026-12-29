#pragma once
#include <cstdint>
namespace hd_ost {
struct CertifiedCue {
 const char* id;const char* archive;unsigned sequence,fileId,seqBytes;
 uint64_t seqHead,seqFull;const char* filename;unsigned pcmBytes;uint64_t pcmHash;
 unsigned start,loopStart,loopEnd,seam;double gain;
};
inline constexpr CertifiedCue certified[]={
 {"z3s","snd/z3s/sound_data.sdat",4,0,7728,0x43c3c58f3206f118ull,0x3bc5f6adee73d05cull,"hd-ost-z3s.s16le",22478064,0xc6163988f8cab2d1ull,8411,8411,5619516,132,0.272},
 {"z4s","snd/z4s/sound_data.sdat",6,1,8868,0xbc9593922b164e0bull,0xe4a980ceeaed3dabull,"hd-ost-z4s.s16le",22463952,0xea1a933215e31d0cull,8808,43624,5615988,132,0.279944},
 {"z5s","snd/z5s/sound_data.sdat",8,1,7564,0xa410f72ad4554fdfull,0xc12a8bf6a42f4905ull,"hd-ost-z5s.s16le",23334192,0x2ac1dd85198e9c10ull,9034,18351,5833548,353,0.356835},
 {"z7s","snd/z7s/sound_data.sdat",12,1,7680,0x888fc10a4d30fddcull,0x81bcfccab6b6a8b0ull,"hd-ost-z7s.s16le",22169952,0x63cae0966d15f5aaull,8809,18396,5542488,529,0.275279},
 {"z3b","snd/z3b/sound_data.sdat",5,1,10508,0xdeb877a706f70587ull,0x9fc82bbf1ec2d99dull,"hd-ost-z3b.s16le",23879856,0x6590a0318caf8d04ull,0,276,5609796,132,0.346738},
 {"z4b","snd/z4b/sound_data.sdat",7,1,8868,0xf6a7139e96de1aa5ull,0x1ee035c829845adfull,"hd-ost-z4b.s16le",24411408,0x85bdf79e4f919307ull,0,34816,5605342,353,0.27345},
 {"z5b","snd/z5b/sound_data.sdat",9,1,8752,0x7d096391bd079dd4ull,0x0bad705029583003ull,"hd-ost-z5b.s16le",25178160,0x5669365dfebcf731ull,0,9317,5823063,353,0.51589},
 {"z7b","snd/z7b/sound_data.sdat",13,1,8388,0x8342411fa95fe44dull,0xf78741ddaa8534beull,"hd-ost-z7b.s16le",24119760,0xe0d5910415f1bf1eull,0,9587,5531674,353,0.33366},
 {"z2b","snd/z2b/sound_data.sdat",3,1,6640,0x014020f104d8f663ull,0x4e33ff1ae2839a21ull,"hd-ost-z2b.s16le",22586256,0xba0c49eab2c30f98ull,0,846720,5150880,132,0.297082},
 {"z6b","snd/z6b/sound_data.sdat",11,1,11772,0x9bfab09d9ab32d75ull,0xa5675ece05073c7bull,"hd-ost-z6b.s16le",21111552,0xa91202bb47736158ull,0,302400,4838400,220,0.302619},
 {"menu","snd/sys/sound_data.sdat",1,1,8180,0x32195edfb7b1d14full,0x4c4b6a5ed0e25b93ull,"hd-ost-menu.s16le",17346000,0x5804844de98c3a53ull,8808,18395,4006569,529,0.282737},
};
inline constexpr unsigned cueCount=sizeof(certified)/sizeof(certified[0]);
}
