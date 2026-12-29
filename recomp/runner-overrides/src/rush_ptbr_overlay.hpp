#pragma once
// PT-BR dialogue archive overlay for a separately verified Sonic Rush USA ROM.
// Original cartridge is never modified on disk. Only one NitroFS data file is
// changed in the already validated in-memory image, not code, overlays or saves.
// The full dialogue bank may relocate into verified unused zero-padded ROM tail.
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
namespace rush_ptbr {
inline uint32_t u32(const std::vector<uint8_t>& v, size_t n) {
  return uint32_t(v[n]) | (uint32_t(v[n+1]) << 8) |
         (uint32_t(v[n+2]) << 16) | (uint32_t(v[n+3]) << 24);
}
inline void put32(std::vector<uint8_t>& v, size_t n, uint32_t x) {
  for (unsigned i = 0; i < 4; ++i) v[n+i] = uint8_t(x >> (8*i));
}
inline bool apply(std::vector<uint8_t>& rom, const std::string& verified_sha1,
                  const std::string& local_archive_path, std::string& error) {
  constexpr size_t RomSize = 67108864;
  constexpr size_t FileId = 1638;
  constexpr size_t FatEntry = 0x1bc530;
  constexpr size_t FileStart = 61158400;
  constexpr size_t FileEnd = 61519524;
  constexpr size_t TailStart = 0x3CB0000; // 64 KiB aligned, after all original files
  constexpr uint32_t Pages = 684;
  constexpr size_t TableEnd = 8+8*Pages;
  if (verified_sha1 != "bc617530bb9b6e4179f2e54d7816c38676812dde" ||
      rom.size() != RomSize || u32(rom, 0x48)+8*FileId != FatEntry ||
      u32(rom,FatEntry) != FileStart || u32(rom,FatEntry+4) != FileEnd) {
    error = "Base cartridge identity or NitroFS layout mismatch";
    return false;
  }
  std::ifstream file(local_archive_path, std::ios::binary | std::ios::ate);
  if (!file) { error = "Cannot open dialogue overlay"; return false; }
  const auto length = file.tellg();
  if (length < static_cast<std::streamoff>(TableEnd) ||
      length > static_cast<std::streamoff>(RomSize-TailStart)) {
    error = "Dialogue overlay outside verified ROM capacity"; return false;
  }
  const bool relocate = static_cast<size_t>(length)>FileEnd-FileStart;
  const size_t target=relocate?TailStart:FileStart;
  if (relocate) {
    const size_t fat=u32(rom,0x48), fatSize=u32(rom,0x4C);
    if (fat>RomSize || fatSize%8 || fatSize>RomSize-fat || fat+fatSize>TailStart) {
      error="Invalid original FAT"; return false;
    }
    for (size_t f=fat; f<fat+fatSize; f+=8) {
      const auto start=u32(rom,f), end=u32(rom,f+4);
      if(start>end || end>TailStart) {error="Original NitroFS file overlaps relocation";return false;}
    }
    if (!std::all_of(rom.begin()+TailStart,rom.end(),[](uint8_t x){return x==0;})) {
      error="ROM relocation area is not blank"; return false;
    }
  }
  file.seekg(0);
  std::vector<uint8_t> data(static_cast<size_t>(length));
  if (!file.read(reinterpret_cast<char*>(data.data()), length)) {
    error = "Cannot read dialogue overlay"; return false;
  }
  if (data[0]!='B' || data[1]!='B' || data[2]!=0 || data[3]!=0 ||
      u32(data,4)!=Pages) {
    error = "Invalid dialogue BB archive header"; return false;
  }
  size_t prev = TableEnd;
  for (size_t i=0;i<Pages;++i) {
    size_t start=u32(data,8+8*i), size=u32(data,12+8*i);
    if (start!=prev || size<32 || size%4 || start>data.size() ||
        size>data.size()-start || data[start]!='B' || data[start+1]!='B' ||
        data[start+2]!='G' || data[start+3]!=0 || u32(data,start+4)!=size ||
        u32(data,start+24)!=0x00070010u) {
      error = "Invalid dialogue BBG page " + std::to_string(i); return false;
    }
    const size_t a=u32(data,start+8), m=u32(data,start+12), p=u32(data,start+16);
    if (a!=32 || m<=a || p<=m || p>size-4) {
      error = "Invalid dialogue BBG blocks " + std::to_string(i); return false;
    }
    prev=start+size;
  }
  if (prev!=data.size()) {error="Trailing dialogue archive bytes"; return false;}
  // All validation precedes first write. The verified SHA-1 and dispatch bank
  // selection remain the ORIGINAL cartridge identity.
  std::copy(data.begin(),data.end(),rom.begin()+target);
  if (!relocate) std::fill(rom.begin()+target+data.size(),rom.begin()+FileEnd,0);
  put32(rom,FatEntry,static_cast<uint32_t>(target));
  put32(rom,FatEntry+4,static_cast<uint32_t>(target+data.size()));
  return true;
}
} // namespace rush_ptbr
