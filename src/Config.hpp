#pragma once
#include <map>
#include <string>
#include <vector>

// Simple "key = value" config file. Lines starting with # are comments.
class Config {
public:
    bool load(const std::string& path);

    std::string str(const std::string& key, const std::string& def = "") const;
    int integer(const std::string& key, int def = 0) const;
    double number(const std::string& key, double def = 0.0) const;
    bool boolean(const std::string& key, bool def = false) const;
    // Comma-separated list, entries trimmed, empty entries dropped.
    std::vector<std::string> list(const std::string& key) const;

private:
    std::map<std::string, std::string> values_;
};

std::string trim(const std::string& s);
std::vector<std::string> splitWords(const std::string& s);
