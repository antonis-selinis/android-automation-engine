#include "Log.hpp"

#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>

namespace {
std::mutex g_mutex;
std::string g_path = "a2bot.log";
std::ofstream g_file;

std::string timestamp() {
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    std::ostringstream os;
    os << std::put_time(&tm, "%Y-%m-%d %H:%M:%S");
    return os.str();
}

void write(const char* level, const std::string& msg) {
    std::lock_guard<std::mutex> lock(g_mutex);
    std::string line = "[" + timestamp() + "] " + level + " " + msg;
    std::cout << line << std::endl;
    if (!g_file.is_open()) g_file.open(g_path, std::ios::app);
    if (g_file) g_file << line << std::endl;
}
}  // namespace

namespace logx {
void info(const std::string& msg) { write("INFO ", msg); }
void warn(const std::string& msg) { write("WARN ", msg); }
void error(const std::string& msg) { write("ERROR", msg); }
void setFile(const std::string& path) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file.is_open()) g_file.close();
    g_path = path;
}
}
