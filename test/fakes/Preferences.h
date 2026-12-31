#pragma once
#include <cstring>
#include <map>
#include <string>
extern std::map<std::string, std::string> fakeNvs;
struct Preferences {
  bool begin(const char*, bool readOnly) { return !readOnly || !fakeNvs.empty(); }
  size_t getBytes(const char* k, void* b, size_t n) { auto i = fakeNvs.find(k); if (i == fakeNvs.end() || i->second.size() > n) return 0; memcpy(b, i->second.data(), i->second.size()); return i->second.size(); }
  size_t putBytes(const char* k, const void* b, size_t n) { fakeNvs[k] = std::string((const char*)b, n); return n; }
  void end() {}
};
