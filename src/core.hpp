#pragma once
#include <string>
#include <vector>
#include <map>
#include <set>
#include <sstream>
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace core {
using obj = std::map<int, std::string>;

inline std::vector<std::string> split(std::string const& s, char c) {
    std::vector<std::string> v; std::stringstream ss(s); std::string p;
    while (std::getline(ss, p, c)) v.push_back(p);
    return v;
}
inline obj parse(std::string const& s) {
    obj o; auto v = split(s.substr(0, s.find(';')), ',');
    for (size_t i = 0; i + 1 < v.size(); i += 2) o[std::atoi(v[i].c_str())] = v[i + 1];
    return o;
}
inline float num(obj const& o, int k, float d = 0) {
    auto it = o.find(k); return it == o.end() ? d : std::strtof(it->second.c_str(), nullptr);
}

struct item { int id; float x, y, rot, scale; int col, z; };

inline std::string row(item const& i) {
    std::ostringstream s;
    s << i.id << ',' << i.x << ',' << i.y << ',' << i.rot << ',' << i.scale << ',' << i.col << ',' << i.z;
    return s.str();
}
// chi nhan dong du 7 so, bo dong rac/markdown
inline std::vector<item> read(std::string const& txt, float w, float h, size_t max) {
    std::vector<item> out;
    for (auto& l : split(txt, '\n')) {
        auto v = split(l, ',');
        if (v.size() != 7) continue;
        float n[7]; bool ok = true;
        for (int i = 0; i < 7; i++) {
            char* e; n[i] = std::strtof(v[i].c_str(), &e);
            while (*e == ' ' || *e == '\r') e++;
            if (e == v[i].c_str() || *e || !std::isfinite(n[i])) ok = false;
        }
        if (!ok) continue;
        if (n[0] < 1 || n[0] > 5000 || n[1] < -90 || n[1] > w + 90 || n[2] < -90 || n[2] > h + 90) continue;
        if (n[4] < .1f || n[4] > 4 || n[5] < 0 || n[5] > 1100 || std::fabs(n[6]) > 1000) continue;
        out.push_back({(int)n[0], n[1], n[2], n[3], n[4], (int)n[5], (int)n[6]});
        if (out.size() >= max) break;
    }
    return out;
}
inline std::string build(std::vector<item> const& v, float ox, float oy) {
    std::ostringstream s;
    for (auto& i : v) {
        s << "1," << i.id << ",2," << i.x + ox << ",3," << i.y + oy << ",6," << i.rot << ",32," << i.scale;
        if (i.col) s << ",21," << i.col;
        s << ",25," << i.z << ",20,4;";
    }
    return s.str();
}
inline std::set<std::string> words(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    std::stringstream ss(s); std::set<std::string> r; std::string w;
    while (ss >> w) r.insert(w);
    return r;
}
// mau: dong 1 = tag, dong 2 = "w h", con lai L,... (layout) hoac D,... (deco)
inline float score(std::string const& sample, std::string const& prompt, float w, float h) {
    auto v = split(sample, '\n');
    if (v.size() < 2) return -1e9f;
    auto a = words(v[0]), b = words(prompt);
    float s = 0, sw = 0, sh = 0;
    for (auto& x : a) s += b.count(x) * 10;
    std::stringstream(v[1]) >> sw >> sh;
    return s - std::fabs(std::log((sw + 30) / (sh + 30)) - std::log((w + 30) / (h + 30)));
}
}
