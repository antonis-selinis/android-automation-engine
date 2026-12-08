#include "TaskScript.hpp"
#include "ChapterRunner.hpp"
#include "Log.hpp"
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <cctype>
#include <ctime>
#include <fstream>
#include <map>

namespace {
double argNum(const std::vector<std::string>& w, size_t i, double def) {
    if (w.size() <= i) return def;
    try { return std::stod(w[i]); } catch (...) { return def; }
}
// "days tue,thu,sat" -> true if today (UTC, the game's reset clock) is listed.
bool todayIsListed(const std::string& list) {
    static const char* names[] = {"sun", "mon", "tue", "wed", "thu", "fri", "sat"};
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    std::string l = list;
    std::transform(l.begin(), l.end(), l.begin(), ::tolower);
    return l.find(names[tm.tm_wday]) != std::string::npos;
}
}  // namespace

bool TaskScript::load(const std::string& path) {
    std::ifstream in(path);
    if (!in) return false;
    std::string line, current;
    int lineNo = 0;
    while (std::getline(in, line)) {
        ++lineNo;
        size_t hash = line.find('#');
        if (hash != std::string::npos) line = line.substr(0, hash);
        auto words = splitWords(line);
        if (words.empty()) continue;

        if (words[0] == "task" && words.size() >= 2) {
            current = words[1];
            tasks_[current].clear();
        } else if (words[0] == "end") {
            current.clear();
        } else if (!current.empty()) {
            tasks_[current].push_back({lineNo, words});
        } else {
            logx::warn("tasks.txt line " + std::to_string(lineNo) + ": command outside a task");
        }
    }
    return true;
}

bool TaskScript::loadScreens(const std::string& path) {
    std::ifstream in(path);
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) {
        size_t hash = line.find('#');
        if (hash != std::string::npos) line = line.substr(0, hash);
        auto w = splitWords(line);
        if (w.size() < 2 || w[0] != "screen") continue;
        Screen sc;
        sc.name = w[1];
        for (size_t i = 2; i < w.size(); ++i) {
            if (w[i] == "parent" && i + 1 < w.size()) sc.parent = w[++i];
            else if (w[i] == "marker" && i + 1 < w.size()) sc.marker = w[++i];
            else if (w[i] == "check" && i + 1 < w.size()) {
                std::string list = w[++i];
                for (size_t a = 0, b; a <= list.size(); a = b + 1) {
                    b = list.find(',', a);
                    if (b == std::string::npos) b = list.size();
                    if (b > a) sc.checks.push_back(list.substr(a, b - a));
                }
            }
            else if (w[i] == "enter" && i + 2 < w.size()) {
                if (w[i + 1] == "tapxy" && i + 3 < w.size()) { sc.enter = {"tapxy", w[i + 2], w[i + 3]}; i += 3; }
                else { sc.enter = {w[i + 1], w[i + 2]}; i += 2; }
            }
        }
        if (!screens_.count(sc.name)) screenOrder_.push_back(sc.name);
        screens_[sc.name] = sc;
    }
    logx::info("Screen map: " + std::to_string(screens_.size()) + " screens");
    return true;
}

bool TaskScript::enterScreen(Bot& bot, const Screen& sc) const {
    if (!sc.marker.empty() && bot.find(sc.marker).found) return true;   // already there (e.g. tab already selected)
    if (sc.enter.size() >= 2 && sc.enter[0] == "tap") {
        if (!bot.waitAndTap(sc.enter[1], 6)) {
            logx::warn("  screen '" + sc.name + "': '" + sc.enter[1] + "' not found");
            return false;
        }
    } else if (sc.enter.size() >= 3 && sc.enter[0] == "tapxy") {
        bot.tap(cv::Point(std::stoi(sc.enter[1]), std::stoi(sc.enter[2])));
    } else {
        logx::warn("  screen '" + sc.name + "' has no way in");
        return false;
    }
    if (sc.marker.empty()) { bot.sleepMs(2500); return true; }
    if (!bot.waitFor(sc.marker, 8)) {
        logx::warn("  screen '" + sc.name + "' did not show up");
        return false;
    }
    return true;
}

std::vector<TaskScript::ScreenInfo> TaskScript::screenList() const {
    std::vector<ScreenInfo> out;
    for (const auto& n : screenOrder_) {
        const Screen& sc = screens_.at(n);
        out.push_back({sc.name, sc.marker, sc.checks});
    }
    return out;
}

bool TaskScript::gotoScreen(Bot& bot, const std::string& target) const {
    if (!screens_.count(target)) {
        logx::error("goto: unknown screen '" + target + "' (add it to screens.txt)");
        return false;
    }
    std::vector<const Screen*> chain;   // home ... target
    for (std::string n = target; !n.empty() && screens_.count(n) && chain.size() < 20;
         n = screens_.at(n).parent)
        chain.insert(chain.begin(), &screens_.at(n));
    const int n = static_cast<int>(chain.size());

    cv::Mat screen = bot.grab();
    int start = -1;
    for (int i = n - 1; i >= 0 && start < 0; --i)       // deepest screen on the way that is showing
        if (!chain[i]->marker.empty() && bot.findOn(screen, chain[i]->marker).found) {
            start = i + 1;
            logx::info("  at '" + chain[i]->name + "'" + (start == n ? "" : ", going to '" + target + "'"));
        }
    for (int i = n - 1; i >= 1 && start < 0; --i)       // or a visible button into one (bottom-menu tabs...)
        if (chain[i]->enter.size() >= 2 && chain[i]->enter[0] == "tap" &&
            bot.findOn(screen, chain[i]->enter[1]).found) {
            start = i;
            logx::info("  shortcut: '" + chain[i]->enter[1] + "' is on screen");
        }
    if (start < 0) {
        if (!bot.goHome()) return false;
        start = 1;
    }
    for (int j = start; j < n; ++j)
        if (!enterScreen(bot, *chain[j])) return false;
    return true;
}

std::vector<std::string> TaskScript::names() const {
    std::vector<std::string> out;
    for (const auto& kv : tasks_) out.push_back(kv.first);
    return out;
}

namespace {
std::string todayUtc() {
    std::time_t t = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif
    char buf[16];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d", &tm);
    return buf;
}

// a2bot_state.txt remembers which "daily" tasks finished on which UTC day.
std::string kStateFile = "a2bot_state.txt";

std::map<std::string, std::string> readState() {
    std::map<std::string, std::string> st;
    std::ifstream in(kStateFile);
    std::string line;
    while (std::getline(in, line)) {
        size_t eq = line.find('=');
        if (eq != std::string::npos) st[trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
    }
    return st;
}

void writeState(const std::string& key, const std::string& value) {
    auto st = readState();
    st[key] = value;
    std::ofstream out(kStateFile, std::ios::trunc);
    for (const auto& kv : st) out << kv.first << "=" << kv.second << "\n";
}

// "guild_store_mymu" -> "mymu"
std::string heroOf(const std::string& item) {
    size_t us = item.find("guild_store_");
    return us == 0 ? item.substr(12) : item;
}

// Gear > Characters: for every hero of LIST, find its portrait (hero_<name>)
// and check whether the counter below shows the maxed bar (0 + green line).
bool checkMaxed(Bot& bot, const std::string& listKey) {
    cv::Mat screen = bot.grab();
    if (screen.empty()) return false;
    for (const auto& item : bot.cfg().list(listKey)) {
        const std::string hero = heroOf(item);
        Match p = bot.findOn(screen, "hero_" + hero);
        if (!p.found) {
            logx::info("  " + hero + ": portrait not on screen, keeping last result");
            continue;
        }
        cv::Rect below(p.center.x - 110, p.center.y + 150, 240, 100);
        below &= cv::Rect(0, 0, screen.cols, screen.rows);
        bool maxed = below.area() > 0 && bot.vision().find(screen(below), "hero_maxed_bar").found;
        writeState("maxed_" + hero, maxed ? "1" : "0");
        logx::info("  " + hero + (maxed ? ": maxed" : ": not maxed"));
    }
    return true;
}

void markDone(const std::string& task) {
    auto st = readState();
    st[task] = todayUtc();
    std::ofstream out(kStateFile, std::ios::trunc);
    for (const auto& kv : st) out << kv.first << "=" << kv.second << "\n";
}

// Finds every BTN, reads the number at (button centre + dx, dy) size w x h
// next to each one, and taps the button with the lowest number.
bool pickWeakest(Bot& bot, const std::vector<std::string>& w) {
    const std::string& btn = w[1];
    int dx = static_cast<int>(argNum(w, 2, 0)), dy = static_cast<int>(argNum(w, 3, 0));
    int rw = static_cast<int>(argNum(w, 4, 300)), rh = static_cast<int>(argNum(w, 5, 60));
    const std::string set = w.size() > 6 ? w[6] : "";

    cv::Mat screen;
    std::vector<Match> buttons;
    for (int i = 0; i < 10 && buttons.empty(); ++i) {   // list may still be loading
        screen = bot.grab();
        buttons = bot.vision().findAll(screen, btn);
        if (buttons.empty()) bot.sleepMs(500);
    }
    if (buttons.empty()) return false;

    const Match* best = nullptr;
    double bestPower = 0;
    for (const Match& b : buttons) {
        cv::Rect roi(b.center.x + dx, b.center.y + dy, rw, rh);
        double power = bot.vision().readNumber(screen, roi, set);
        logx::info("  opponent at y=" + std::to_string(b.center.y) + " power " +
                   (power < 0 ? std::string("unreadable") : std::to_string(static_cast<long long>(power))));
        if (power >= 0 && (!best || power < bestPower)) {
            best = &b;
            bestPower = power;
        }
    }
    if (!best) {
        logx::warn("  could not read any opponent's power (check num_* templates and the region)");
        return false;
    }
    bot.tap(best->center);
    return true;
}
// Shop with a priority list: for each item (template of its card) that is on
// screen, open it, take Max and pay. Items that are sold out or missing are
// skipped; stops when a purchase does not go through (not enough currency).
bool buyFromList(Bot& bot, const std::string& listKey) {
    const Config& cfg = bot.cfg();
    const auto items = cfg.list(listKey);
    if (items.empty()) {
        logx::warn("  " + listKey + " is empty in bot.ini");
        return false;
    }
    const cv::Point payButton(cfg.integer("buy_button_x", 540), cfg.integer("buy_button_y", 1565));
    int bought = 0;
    const auto state = readState();
    for (const auto& item : items) {
        auto mx = state.find("maxed_" + heroOf(item));
        if (mx != state.end() && mx->second == "1") {
            logx::info("  " + item + ": hero is maxed, skipping");
            continue;
        }
        Match card = bot.find(item);
        if (!card.found) {
            logx::info("  " + item + ": not in the shop today");
            continue;
        }
        bot.tap(card.center);
        if (!bot.waitFor("buy_title", 3)) {
            logx::info("  " + item + ": no purchase window (sold out / maxed), next");
            continue;
        }
        bot.waitAndTap("buy_max", 2);
        bot.tap(payButton);
        bot.sleepMs(1500);
        if (bot.find("buy_title").found) {
            logx::info("  " + item + ": purchase did not go through (not enough currency), stopping");
            bot.adb().back();
            bot.sleepMs(800);
            break;
        }
        ++bought;
        logx::info("  " + item + ": bought (Max)");
        // Close the rewards screen ("Tap empty area to close"): always tap a spot
        // that is harmless when no rewards screen is showing (the store banner).
        bot.sleepMs(1000);
        bot.tap(cv::Point(cfg.integer("shop_close_x", 540), cfg.integer("shop_close_y", 300)));
        bot.sleepMs(800);
    }
    logx::info("  shop: " + std::to_string(bought) + " item(s) bought");
    return true;
}
}  // namespace

void TaskScript::setStateFile(const std::string& path) { kStateFile = path; }

TaskScript::Result TaskScript::runSteps(Bot& bot, const std::string& task, const std::vector<Step>& steps,
                                        size_t begin, size_t end) const {
    for (size_t i = begin; i < end; ++i) {
        const Step& s = steps[i];
        const auto& w = s.words;
        const std::string& cmd = w[0];
        const std::string where = task + " (tasks.txt line " + std::to_string(s.line) + ")";
        bool ok = true;

        if (cmd == "repeat") {
            // Find the matching endrepeat (repeats may be nested).
            size_t depth = 1, j = i + 1;
            for (; j < end; ++j) {
                if (steps[j].words[0] == "repeat") ++depth;
                else if (steps[j].words[0] == "endrepeat" && --depth == 0) break;
            }
            if (j >= end) {
                logx::error("repeat without endrepeat in " + where);
                return Result::Failed;
            }
            int times = static_cast<int>(argNum(w, 1, 1));
            for (int n = 1; n <= times; ++n) {
                logx::info("  round " + std::to_string(n) + "/" + std::to_string(times));
                Result r = runSteps(bot, task, steps, i + 1, j);
                if (r != Result::Done) return r;
            }
            i = j;
            continue;
        } else if (cmd == "resume" && w.size() >= 3) {
            // resume NAME LABEL: if NAME (a|b allowed) is already on screen, skip ahead to
            // "label LABEL" instead of walking there from the home screen.
            size_t k = i + 1;
            for (; k < end; ++k)
                if (steps[k].words[0] == "label" && steps[k].words.size() >= 2 && steps[k].words[1] == w[2]) break;
            if (k >= end) {
                logx::error("resume: no 'label " + w[2] + "' after it in " + where);
                return Result::Failed;
            }
            if (bot.find(w[1]).found) {
                logx::info("  already there ('" + w[1] + "' on screen): jumping to " + w[2]);
                i = k;
            }
            continue;
        } else if (cmd == "label") {
            continue;
        } else if (cmd == "endrepeat" || cmd == "endif") {
            continue;
        } else if (cmd == "done") {
            logx::info("  finished early");
            return Result::Stopped;   // counts as done (also for "daily"), then goes home
        } else if (cmd == "ifnot" && w.size() >= 2) {
            // ifnot NAME [sec] ... endif: run the block only when NAME is NOT on screen.
            size_t depth = 1, j = i + 1;
            for (; j < end; ++j) {
                const std::string& c = steps[j].words[0];
                if (c == "iftap" || c == "ifsetting" || c == "ifnot" || c == "if") ++depth;
                else if (c == "endif" && --depth == 0) break;
            }
            if (j >= end) {
                logx::error("ifnot without endif in " + where);
                return Result::Failed;
            }
            if (bot.waitFor(w[1], argNum(w, 2, 2))) i = j;
            continue;
        } else if (cmd == "if" && w.size() >= 2) {
            // if NAME [sec] ... endif: run the block only when NAME IS on screen.
            size_t depth = 1, j = i + 1;
            for (; j < end; ++j) {
                const std::string& c = steps[j].words[0];
                if (c == "iftap" || c == "ifsetting" || c == "ifnot" || c == "if") ++depth;
                else if (c == "endif" && --depth == 0) break;
            }
            if (j >= end) {
                logx::error("if without endif in " + where);
                return Result::Failed;
            }
            if (!bot.waitFor(w[1], argNum(w, 2, 2))) {
                logx::info("  '" + w[1] + "' not there, skipping its steps");
                i = j;
            }
            continue;
        } else if (cmd == "ifsetting" && w.size() >= 3) {
            // ifsetting KEY VALUE ... endif: run the block only when bot.ini has KEY = VALUE.
            size_t depth = 1, j = i + 1;
            for (; j < end; ++j) {
                const std::string& c = steps[j].words[0];
                if (c == "iftap" || c == "ifsetting" || c == "ifnot" || c == "if") ++depth;
                else if (c == "endif" && --depth == 0) break;
            }
            if (j >= end) {
                logx::error("ifsetting without endif in " + where);
                return Result::Failed;
            }
            if (bot.cfg().str(w[1]) != w[2]) i = j;
            continue;
        } else if (cmd == "iftap" && w.size() >= 2) {
            // iftap NAME [sec] ... endif: tap NAME if it shows up and run the block,
            // otherwise skip the whole block.
            size_t depth = 1, j = i + 1;
            for (; j < end; ++j) {
                const std::string& c = steps[j].words[0];
                if (c == "iftap" || c == "ifsetting" || c == "ifnot" || c == "if") ++depth;
                else if (c == "endif" && --depth == 0) break;
            }
            if (j >= end) {
                logx::error("iftap without endif in " + where);
                return Result::Failed;
            }
            if (!bot.waitAndTap(w[1], argNum(w, 2, 2))) {
                logx::info("  '" + w[1] + "' not there, skipping its steps");
                i = j;
            } else {
                logx::info("  tapped '" + w[1] + "'");
            }
            continue;
        } else if (cmd == "stopifnodot" && w.size() >= 2) {
            // stopifnodot NAME [pad] | stopifnodot X Y [pad]: skip the task when the button has
            // no red notification badge (nothing new to collect). Not marked done, so a later
            // cycle tries again. If NAME isn't on screen the task just carries on.
            cv::Mat screen = bot.grab();
            cv::Rect box;
            bool numeric = w.size() >= 3 && std::isdigit(static_cast<unsigned char>(w[1][0]));
            if (numeric) {
                int pad = static_cast<int>(argNum(w, 3, 90));
                int x = static_cast<int>(argNum(w, 1, 0)), y = static_cast<int>(argNum(w, 2, 0));
                box = cv::Rect(x - pad, y - pad, 2 * pad, 2 * pad);
            } else {
                Match m = bot.findOn(screen, w[1]);
                if (!m.found) {
                    logx::info("  '" + w[1] + "' not on screen, can't check its red dot: carrying on");
                    continue;
                }
                std::string first = w[1].substr(0, w[1].find('|'));
                cv::Size sz = bot.vision().templateSize(first);
                // Badges sit on the top-right corner: look mostly up and to the right.
                int pad = static_cast<int>(argNum(w, 2, 110)), near = 15;
                box = cv::Rect(m.center.x - sz.width / 2 - near, m.center.y - sz.height / 2 - pad,
                               sz.width + near + pad, sz.height + pad + near);
            }
            if (!Vision::hasBadge(screen, box)) {
                logx::info("  no red dot: nothing new, skipping");
                return Result::Skipped;
            }
            logx::info("  red dot found");
            continue;
        } else if (cmd == "daily") {
            if (!ignoreDaily_ && readState()[task] == todayUtc()) {
                logx::info("  already done today (UTC), skipping");
                return Result::Skipped;
            }
        } else if (cmd == "home") {
            ok = bot.goHome();
        } else if (cmd == "stopifsame" && w.size() >= 6) {
            // stopifsame KEY X Y W H: stop the task when this screen region is unchanged since
            // the previous call with the same KEY (e.g. a weekly cap that stopped increasing).
            std::string key = w[1];
            cv::Rect roi((int)argNum(w,2,0),(int)argNum(w,3,0),(int)argNum(w,4,0),(int)argNum(w,5,0));
            cv::Mat screen = bot.grab();
            roi &= cv::Rect(0, 0, screen.cols, screen.rows);
            if (roi.empty()) { logx::warn("stopifsame: bad region"); continue; }
            cv::Mat cur = screen(roi).clone();
            auto it = lastCrops_.find(key);
            if (it != lastCrops_.end() && it->second.size() == cur.size()) {
                cv::Mat res;
                cv::matchTemplate(cur, it->second, res, cv::TM_CCOEFF_NORMED);
                double corr = res.at<float>(0, 0);
                if (corr > 0.985) {
                    logx::info("  '" + key + "' unchanged since last run: stopping");
                    return Result::Stopped;
                }
            }
            lastCrops_[key] = cur;
            continue;
        } else if (cmd == "setstage" && w.size() >= 11) {
            // setstage TARGET SET ROIx ROIy ROIw ROIh LEFTx LEFTy RIGHTx RIGHTy
            // Reads the current stage number and taps left/right to reach TARGET.
            // Falls back to flooring with the left arrow if the number can't be read.
            int target = (int)argNum(w, 1, 1);
            std::string set = w[2];
            cv::Rect roi((int)argNum(w,3,0),(int)argNum(w,4,0),(int)argNum(w,5,0),(int)argNum(w,6,0));
            cv::Point L((int)argNum(w,7,0),(int)argNum(w,8,0)), R((int)argNum(w,9,0),(int)argNum(w,10,0));
            int cur = bot.vision().readTrailingNumber(bot.grab(), roi, set);
            if (cur > 0) {
                logx::info("  stage is " + std::to_string(cur) + ", going to " + std::to_string(target));
                int delta = cur - target;
                for (int k = 0; k < std::abs(delta) && k < 60; ++k) {
                    bot.tap(delta > 0 ? L : R);
                    bot.sleepMs(70);
                }
            } else {
                logx::warn("  couldn't read the stage number: flooring with the left arrow, then stepping up");
                for (int k = 0; k < 40; ++k) { bot.tap(L); bot.sleepMs(60); }   // floor at stage 1
                for (int k = 1; k < target; ++k) { bot.tap(R); bot.sleepMs(70); }
            }
            continue;
        } else if (cmd == "playrun" && w.size() >= 2) {
            if (!runner_) { logx::error("playrun: no run engine wired in"); return Result::Failed; }
            ok = runner_->runProfile(w[1]);
            if (!ok) { logx::warn("  playrun '" + w[1] + "' did not finish"); return Result::Skipped; }
        } else if ((cmd == "goto" || cmd == "goto?") && w.size() >= 2) {
            ok = gotoScreen(bot, w[1]);
            if (!ok && cmd == "goto?") {          // e.g. a mode that is closed today
                logx::info("  couldn't open '" + w[1] + "' (closed today?): skipping");
                return Result::Skipped;
            }
        } else if ((cmd == "tap" || cmd == "tap?") && w.size() >= 2) {
            bool optional = cmd == "tap?";
            ok = bot.waitAndTap(w[1], argNum(w, 2, optional ? 3 : 6));
            if (!ok && optional) {
                logx::info("  optional '" + w[1] + "' not found, skipping");
                ok = true;
            }
        } else if ((cmd == "wait" || cmd == "wait?") && w.size() >= 2) {
            bool optional = cmd == "wait?";
            ok = bot.waitFor(w[1], argNum(w, 2, 6)) || optional;
        } else if (cmd == "tapall" && w.size() >= 2) {
            int n = bot.tapWhileVisible(w[1], static_cast<int>(argNum(w, 2, 10)));
            if (n > 0) logx::info("  tapped '" + w[1] + "' x" + std::to_string(n));
        } else if (cmd == "checkmaxed" && w.size() >= 2) {
            ok = checkMaxed(bot, w[1]);
        } else if (cmd == "buyfrom" && w.size() >= 2) {
            ok = buyFromList(bot, w[1]);
        } else if (cmd == "pickweakest" && w.size() >= 2) {
            ok = pickWeakest(bot, w);
        } else if (cmd == "stopif" && w.size() >= 2) {
            if (bot.waitFor(w[1], argNum(w, 2, 1.5))) {
                logx::info("  '" + w[1] + "' visible, task stops here");
                return Result::Stopped;
            }
        } else if (cmd == "stopifzero" && w.size() >= 5) {
            // Reads the number in a fixed box (e.g. tickets left); stops the task at 0.
            cv::Rect box(static_cast<int>(argNum(w, 1, 0)), static_cast<int>(argNum(w, 2, 0)),
                         static_cast<int>(argNum(w, 3, 0)), static_cast<int>(argNum(w, 4, 0)));
            bot.sleepMs(800);  // let the counter update after the last fight
            double n = bot.vision().readNumber(bot.grab(), box, w.size() > 5 ? w[5] : "");
            if (n < 0) {
                logx::warn("  could not read the counter at line " + std::to_string(s.line) + ", stopping to be safe");
                return Result::Stopped;
            }
            logx::info("  counter: " + std::to_string(static_cast<long long>(n)));
            if (n <= 0) {
                logx::info("  none left, task stops here");
                return Result::Stopped;
            }
        } else if (cmd == "tapxyif" && w.size() >= 5) {
            // tapxyif KEY VALUE X Y: tap only when bot.ini has KEY = VALUE.
            if (bot.cfg().str(w[1]) == w[2])
                bot.tap(cv::Point(static_cast<int>(argNum(w, 3, 0)), static_cast<int>(argNum(w, 4, 0))));
        } else if (cmd == "stopifsetting" && w.size() >= 2) {
            // End the task when a yes/no setting in bot.ini is on (e.g. hatching_paused).
            if (bot.cfg().boolean(w[1], false)) {
                logx::info("  " + w[1] + " is on in bot.ini, skipping");
                return Result::Skipped;
            }
        } else if (cmd == "days" && w.size() >= 2) {
            if (!todayIsListed(w[1])) {
                logx::info("  not open today (UTC), skipping");
                return Result::Skipped;
            }
        } else if (cmd == "tapuntil" && w.size() >= 4) {
            // Tap X,Y until TARGET is visible (e.g. cycle a multiplier to x1).
            int maxTaps = static_cast<int>(argNum(w, 4, 5));
            cv::Point p(static_cast<int>(argNum(w, 1, 0)), static_cast<int>(argNum(w, 2, 0)));
            ok = false;
            for (int n = 0; n <= maxTaps && !ok; ++n) {
                if (bot.find(w[3]).found) ok = true;
                else if (n < maxTaps) bot.tap(p);
            }
        } else if (cmd == "swipe" && w.size() >= 5) {
            // swipe X1 Y1 X2 Y2 [ms]: drag the finger (scroll a list)
            bot.adb().swipe(static_cast<int>(argNum(w, 1, 0)), static_cast<int>(argNum(w, 2, 0)),
                            static_cast<int>(argNum(w, 3, 0)), static_cast<int>(argNum(w, 4, 0)),
                            static_cast<int>(argNum(w, 5, 500)));
            bot.sleepMs(900);
        } else if (cmd == "tapxy" && w.size() >= 3) {
            logx::info("  tap at " + w[1] + "," + w[2]);
            bot.tap(cv::Point(static_cast<int>(argNum(w, 1, 0)), static_cast<int>(argNum(w, 2, 0))));
        } else if (cmd == "sleep" && w.size() >= 2) {
            bot.sleepMs(static_cast<int>(argNum(w, 1, 1000)));
        } else if (cmd == "back") {
            bot.adb().back();
            bot.sleepMs(1000);
        } else {
            logx::warn("Unknown command in " + where);
            continue;
        }

        if (!ok) {
            logx::warn("Task failed at " + where + ": '" + (w.size() > 1 ? w[1] : cmd) + "'");
            return Result::Failed;
        }
    }
    return Result::Done;
}

bool TaskScript::run(Bot& bot, const std::string& task) const {
    auto it = tasks_.find(task);
    if (it == tasks_.end()) {
        logx::error("Unknown task: " + task);
        return false;
    }
    logx::info("Task start: " + task);
    const auto& steps = it->second;
    Result r = runSteps(bot, task, steps, 0, steps.size());

    if (r == Result::Failed || r == Result::Stopped) bot.goHome();
    if (r == Result::Done || r == Result::Stopped) {
        bool isDaily = std::any_of(steps.begin(), steps.end(),
                                   [](const Step& s) { return s.words[0] == "daily"; });
        if (isDaily) markDone(task);
        logx::info("Task done: " + task);
    }
    return r != Result::Failed;
}
