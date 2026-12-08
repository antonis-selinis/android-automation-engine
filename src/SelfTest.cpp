#include "SelfTest.hpp"
#include "Log.hpp"

#include <opencv2/imgcodecs.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace fs = std::filesystem;

namespace {

std::string baselineFile(const Config& cfg) {
    std::string f = cfg.str("state_file", "a2bot_state.txt");
    size_t dot = f.rfind(".txt");
    return dot == std::string::npos ? f + "_selftest" : f.substr(0, dot) + "_selftest.txt";
}

std::map<std::string, double> loadScores(const std::string& file) {
    std::map<std::string, double> m;
    std::ifstream in(file);
    std::string name;
    double score;
    while (in >> name >> score) m[name] = score;
    return m;
}

// config/template_text.txt: "template_name = text on it"
std::map<std::string, std::string> loadLabels(const std::string& file) {
    std::map<std::string, std::string> m;
    std::ifstream in(file);
    std::string line;
    while (std::getline(in, line)) {
        size_t hash = line.find('#');
        if (hash != std::string::npos) line = line.substr(0, hash);
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
        if (!k.empty() && !v.empty()) m[k] = v;
    }
    return m;
}

std::string fmt(double v, int decimals = 2) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
    return buf;
}

std::vector<std::string> splitBar(const std::string& s) {
    std::vector<std::string> out;
    std::stringstream ss(s);
    std::string part;
    while (std::getline(ss, part, '|'))
        if (!part.empty()) out.push_back(part);
    return out;
}

// Replace a template with a new crop, keeping the old picture in _old/.
bool replaceTemplate(Vision& vision, const std::string& name, const cv::Mat& crop) {
    if (crop.empty()) return false;
    const fs::path dir = vision.dir();
    const fs::path file = dir / (name + ".png");
    std::error_code ec;
    fs::create_directories(dir / "_old", ec);
    if (fs::exists(file))
        fs::copy_file(file, dir / "_old" / (name + "_" + std::to_string(std::time(nullptr)) + ".png"),
                      fs::copy_options::overwrite_existing, ec);
    if (!cv::imwrite(file.string(), crop)) return false;
    vision.forget(name);
    return true;
}

}  // namespace

int runSelfTest(Bot& bot, const TaskScript& scripts, bool fix) {
    const Config& cfg = bot.cfg();
    Vision& vision = bot.vision();
    const std::string scoresFile = baselineFile(cfg);
    auto baseline = loadScores(scoresFile);
    auto labels = loadLabels(cfg.str("template_text", "config/template_text.txt"));
    const double dropBy = cfg.number("selftest_drop", 0.06);
    std::error_code ec;
    fs::create_directories("screenshots/selftest", ec);

    struct Row { std::string screen, tpl, status; double score, scale; };
    std::vector<Row> rows;
    int bad = 0, fixed = 0;

    for (const auto& sc : scripts.screenList()) {
        if (sc.marker.empty() && sc.checks.empty()) continue;   // nothing to check there
        logx::info("selftest: screen '" + sc.name + "'");
        bool reached = sc.name == "home" ? bot.goHome() : scripts.gotoScreen(bot, sc.name);
        bot.sleepMs(cfg.integer("selftest_settle_ms", 1500));
        cv::Mat screen = bot.grab();
        if (screen.empty()) { logx::warn("  no screenshot"); continue; }
        cv::imwrite("screenshots/selftest/" + sc.name + ".png", screen);

        // The marker counts as one item: OK if any of its alternatives is there.
        std::vector<std::vector<std::string>> items;
        if (!sc.marker.empty()) items.push_back(splitBar(sc.marker));
        for (const auto& c : sc.checks) items.push_back({c});

        for (const auto& alts : items) {
            std::string best;
            Match bm;
            for (const auto& t : alts) {
                if (t.rfind("text:", 0) == 0) continue;           // OCR items have no picture to test
                Match m = vision.find(screen, t);
                if (best.empty() || (m.found && !bm.found) || (m.found == bm.found && m.score > bm.score)) {
                    best = t;
                    bm = m;
                }
            }
            if (best.empty()) continue;
            std::string status;
            if (!bm.found) status = "BROKEN";
            else if (std::abs(bm.scale - 1.0) > 1e-3) status = "RESIZED";
            else if (baseline.count(best) && bm.score < baseline[best] - dropBy) status = "DROPPED";
            else status = "OK";

            if (fix && status == "RESIZED") {
                // Crop what matched, at the size it is on screen now.
                cv::Rect r = bm.box & cv::Rect(0, 0, screen.cols, screen.rows);
                if (r.area() > 0 && replaceTemplate(vision, best, screen(r).clone())) {
                    logx::info("  fixed: '" + best + "' recropped at its new size");
                    status = "FIXED";
                    ++fixed;
                }
            } else if (fix && status == "BROKEN" && labels.count(best)) {
                Match t = bot.findText(screen, labels[best]);
                if (t.found) {
                    const int pad = cfg.integer("selftest_text_pad", 6);
                    cv::Rect r(t.box.x - pad, t.box.y - pad, t.box.width + 2 * pad, t.box.height + 2 * pad);
                    r &= cv::Rect(0, 0, screen.cols, screen.rows);
                    if (r.area() > 0 && replaceTemplate(vision, best, screen(r).clone())) {
                        logx::info("  fixed: '" + best + "' recropped around the text \"" + labels[best] + "\"");
                        status = "FIXED";
                        ++fixed;
                    }
                } else {
                    logx::warn("  '" + best + "': its text \"" + labels[best] + "\" isn't on screen either");
                }
            }
            if (status == "FIXED") {
                Match again = vision.find(screen, best);
                bm.score = again.score;
                bm.scale = again.scale;
            }
            if (status == "OK" || status == "FIXED") baseline[best] = bm.score;
            else ++bad;
            rows.push_back({sc.name + (reached ? "" : " (not reached)"), best, status, bm.score, bm.scale});
        }
    }
    bot.goHome();

    // Keep the scores for next time.
    {
        std::ofstream out(scoresFile, std::ios::trunc);
        for (const auto& [n, s] : baseline) out << n << " " << fmt(s, 3) << "\n";
    }
    // Report: problems first.
    std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
        auto rank = [](const std::string& s) { return s == "BROKEN" ? 0 : s == "RESIZED" ? 1 : s == "DROPPED" ? 2 : s == "FIXED" ? 3 : 4; };
        return rank(a.status) < rank(b.status);
    });
    std::ofstream rep("screenshots/selftest/report.txt", std::ios::trunc);
    std::string head = "Self-test: " + std::to_string(rows.size()) + " templates, " + std::to_string(bad) +
                       " need attention" + (fix ? ", " + std::to_string(fixed) + " fixed" : "");
    logx::info(head);
    rep << head << "\n\n";
    for (const auto& r : rows) {
        std::string line = r.status + std::string(8 - std::min<size_t>(8, r.status.size()), ' ') + r.tpl +
                           "  score " + fmt(r.score) + (std::abs(r.scale - 1.0) > 1e-3 ? "  at " + fmt(r.scale) + "x" : "") +
                           "  (" + r.screen + ")";
        rep << line << "\n";
        if (r.status != "OK") logx::info("  " + line);
    }
    rep << "\nScreenshots: screenshots/selftest/<screen>.png\n";
    if (bad && !fix) logx::info("Run 'a2bot selftest fix' to recrop RESIZED ones (and BROKEN ones with a text label).");
    logx::info("Report: screenshots/selftest/report.txt");
    return bad ? 2 : 0;
}

int scanImage(Bot& bot, const std::string& file, double minScore) {
    cv::Mat img = cv::imread(file, cv::IMREAD_COLOR);
    if (img.empty()) { logx::error("Cannot read " + file); return 1; }
    Vision& vision = bot.vision();
    struct Hit { std::string name; Match m; };
    std::vector<Hit> hits;
    for (const auto& n : vision.templateNames()) {
        Match m = vision.find(img, n);
        if (m.score >= minScore) hits.push_back({n, m});
    }
    std::sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) { return a.m.score > b.m.score; });
    std::printf("%s: %zu templates score %.2f or more\n", file.c_str(), hits.size(), minScore);
    for (const auto& h : hits)
        std::printf("  %.3f  %-32s at %4d,%-4d%s%s\n", h.m.score, h.name.c_str(), h.m.center.x, h.m.center.y,
                    std::abs(h.m.scale - 1.0) > 1e-3 ? ("  size " + fmt(h.m.scale) + "x").c_str() : "",
                    h.m.found ? "" : (h.m.score >= bot.cfg().number("match_threshold", 0.85)
                                          ? "  (not counted: much darker/brighter, e.g. behind a popup)"
                                          : "  (below match_threshold)"));
    if (bot.ocrAvailable()) {
        std::printf("Text on it (OCR):\n");
        for (const auto& t : bot.readText(img))
            std::printf("  %.2f  %4d,%-4d  %s\n", t.confidence, t.box.x + t.box.width / 2,
                        t.box.y + t.box.height / 2, t.text.c_str());
    }
    return 0;
}
