#include "Config.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

std::string trim(const std::string& s) {
    const char* ws = " \t\r\n";
    size_t b = s.find_first_not_of(ws);
    if (b == std::string::npos) return "";
    size_t e = s.find_last_not_of(ws);
    return s.substr(b, e - b + 1);
}

std::vector<std::string> splitWords(const std::string& s) {
    // Whitespace-separated words; "double quotes" keep spaces inside one word
    // (e.g. taptext "Quick Raid").
    std::vector<std::string> out;
    std::string w;
    bool quoted = false, any = false;
    for (char c : s) {
        if (c == '"') { quoted = !quoted; any = true; continue; }
        if (!quoted && std::isspace(static_cast<unsigned char>(c))) {
            if (any) { out.push_back(w); w.clear(); any = false; }
            continue;
        }
        w += c;
        any = true;
    }
    if (any) out.push_back(w);
    return out;
}

bool Config::load(const std::string& path) {
    std::ifstream in(path);
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) {
        size_t hash = line.find('#');
        if (hash != std::string::npos) line = line.substr(0, hash);
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim(line.substr(0, eq));
        std::string val = trim(line.substr(eq + 1));
        if (!key.empty()) values_[key] = val;
    }
    return true;
}

std::string Config::str(const std::string& key, const std::string& def) const {
    auto it = values_.find(key);
    return it == values_.end() ? def : it->second;
}

int Config::integer(const std::string& key, int def) const {
    auto it = values_.find(key);
    if (it == values_.end() || it->second.empty()) return def;
    try { return std::stoi(it->second); } catch (...) { return def; }
}

double Config::number(const std::string& key, double def) const {
    auto it = values_.find(key);
    if (it == values_.end() || it->second.empty()) return def;
    try { return std::stod(it->second); } catch (...) { return def; }
}

bool Config::boolean(const std::string& key, bool def) const {
    auto it = values_.find(key);
    if (it == values_.end()) return def;
    std::string v = it->second;
    std::transform(v.begin(), v.end(), v.begin(), ::tolower);
    if (v == "true" || v == "1" || v == "yes" || v == "on") return true;
    if (v == "false" || v == "0" || v == "no" || v == "off") return false;
    return def;
}

std::vector<std::string> Config::list(const std::string& key) const {
    std::vector<std::string> out;
    std::istringstream is(str(key));
    std::string item;
    while (std::getline(is, item, ',')) {
        item = trim(item);
        if (!item.empty()) out.push_back(item);
    }
    return out;
}
