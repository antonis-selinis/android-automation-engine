#pragma once
#include <string>

namespace logx {
void info(const std::string& msg);
void warn(const std::string& msg);
void error(const std::string& msg);
void setFile(const std::string& path);   // default a2bot.log
}
