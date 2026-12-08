#include "Vision.hpp"
#include "Log.hpp"

#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <cstdlib>

Vision::Vision(std::string templateDir, double defaultThreshold)
    : dir_(std::move(templateDir)), threshold_(defaultThreshold) {}

namespace {
// The match score ignores brightness, so a button behind a dimmed popup still
// "matches". Reject matches much darker or brighter than the template.
bool sameBrightness(const cv::Mat& gray, cv::Point topLeft, const cv::Mat& tpl) {
    cv::Rect r(topLeft.x, topLeft.y, tpl.cols, tpl.rows);
    double region = cv::mean(gray(r))[0];
    double ref = std::max(cv::mean(tpl)[0], 1.0);
    double ratio = region / ref;
    return ratio >= 0.75 && ratio <= 1.33;
}
}  // namespace

const cv::Mat* Vision::load(const std::string& name) {
    auto it = cache_.find(name);
    if (it != cache_.end()) return &it->second;
    if (missing_.count(name)) return nullptr;

    cv::Mat img = cv::imread(dir_ + "/" + name + ".png", cv::IMREAD_GRAYSCALE);
    if (img.empty()) {
        logx::warn("Template missing: " + dir_ + "/" + name + ".png");
        missing_.insert(name);
        return nullptr;
    }
    return &(cache_[name] = img);
}

bool Vision::hasTemplate(const std::string& name) { return load(name) != nullptr; }

cv::Size Vision::templateSize(const std::string& name) {
    const cv::Mat* t = load(name);
    return t ? t->size() : cv::Size();
}

bool Vision::hasBadge(const cv::Mat& screen, cv::Rect roi) {
    roi &= cv::Rect(0, 0, screen.cols, screen.rows);
    if (roi.empty() || screen.channels() != 3) return false;
    cv::Mat hsv;
    cv::cvtColor(screen(roi), hsv, cv::COLOR_BGR2HSV);
    // Saturated, bright red (hue wraps around 0).
    cv::Mat lo, hi, red;
    cv::inRange(hsv, cv::Scalar(0, 171, 171), cv::Scalar(7, 255, 255), lo);
    cv::inRange(hsv, cv::Scalar(173, 171, 171), cv::Scalar(180, 255, 255), hi);
    red = lo | hi;
    cv::Mat labels, stats, cents;
    int n = cv::connectedComponentsWithStats(red, labels, stats, cents);
    for (int i = 1; i < n; ++i) {
        int w = stats.at<int>(i, cv::CC_STAT_WIDTH), h = stats.at<int>(i, cv::CC_STAT_HEIGHT);
        int a = stats.at<int>(i, cv::CC_STAT_AREA);
        if (w < 38 || w > 64 || h < 38 || h > 64) continue;           // badge-sized
        double ratio = double(w) / h;
        if (ratio < 0.75 || ratio > 1.33 || a < 0.45 * w * h) continue; // round, filled
        cv::Rect r(stats.at<int>(i, cv::CC_STAT_LEFT), stats.at<int>(i, cv::CC_STAT_TOP), w, h);
        cv::Mat white;   // the "!" inside: unsaturated and bright
        cv::inRange(hsv(r), cv::Scalar(0, 0, 201), cv::Scalar(180, 59, 255), white);
        if (cv::countNonZero(white) > 0.03 * w * h) return true;
    }
    return false;
}

Match Vision::matchAt(const cv::Mat& gray, const cv::Mat& tpl, double threshold) const {
    Match m;
    if (tpl.empty() || tpl.cols > gray.cols || tpl.rows > gray.rows) return m;
    cv::Mat result;
    cv::matchTemplate(gray, tpl, result, cv::TM_CCOEFF_NORMED);
    double minVal, maxVal;
    cv::Point minLoc, maxLoc;
    cv::minMaxLoc(result, &minVal, &maxVal, &minLoc, &maxLoc);
    m.score = maxVal;
    m.box = cv::Rect(maxLoc, tpl.size());
    m.center = cv::Point(maxLoc.x + tpl.cols / 2, maxLoc.y + tpl.rows / 2);
    m.found = maxVal >= threshold && sameBrightness(gray, maxLoc, tpl);
    return m;
}

const cv::Mat* Vision::scaled(const std::string& name, double scale) {
    const cv::Mat* tpl = load(name);
    if (!tpl) return nullptr;
    if (std::abs(scale - 1.0) < 1e-3) return tpl;
    auto key = std::make_pair(name, static_cast<int>(std::lround(scale * 1000)));
    auto it = scaledCache_.find(key);
    if (it != scaledCache_.end()) return &it->second;
    cv::Mat out;
    cv::Size sz(std::max(1, static_cast<int>(std::lround(tpl->cols * scale))),
                std::max(1, static_cast<int>(std::lround(tpl->rows * scale))));
    cv::resize(*tpl, out, sz, 0, 0, scale < 1.0 ? cv::INTER_AREA : cv::INTER_LINEAR);
    return &(scaledCache_[key] = out);
}

double Vision::learnedScale(const std::string& name) const {
    auto it = learned_.find(name);
    return it == learned_.end() ? 1.0 : it->second;
}

void Vision::forget(const std::string& name) {
    cache_.erase(name);
    missing_.erase(name);
    learned_.erase(name);
    for (auto it = scaledCache_.begin(); it != scaledCache_.end();)
        it = it->first.first == name ? scaledCache_.erase(it) : std::next(it);
}

std::vector<std::string> Vision::templateNames() const {
    std::vector<std::string> out;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(dir_, ec))
        if (e.is_regular_file() && e.path().extension() == ".png") out.push_back(e.path().stem().string());
    std::sort(out.begin(), out.end());
    return out;
}

bool Vision::scalable(const std::string& name, const cv::Mat& tpl) const {
    for (const auto& p : scaleSkip_)
        if (!p.empty() && name.rfind(p, 0) == 0) return false;
    return std::min(tpl.cols, tpl.rows) >= 30 && tpl.cols * tpl.rows >= 2500;
}

Match Vision::find(const cv::Mat& screen, const std::string& name, double threshold) {
    Match m;
    if (screen.empty()) return m;
    const double th = threshold < 0 ? threshold_ : threshold;
    cv::Mat gray = toGray(screen);

    // 1. The size it was last found at (normally the cropped size).
    const double first = learnedScale(name);
    const cv::Mat* tpl = scaled(name, first);
    if (!tpl) return m;
    m = matchAt(gray, *tpl, th);
    m.scale = first;
    if (m.found || !multiScale_ || scales_.empty()) return m;

    // 2. Other sizes. Small templates (digits, tiny icons) are skipped: at other sizes
    //    they "match" random spots. First every size on a half-size screen (4x less work),
    //    then only the most promising size at full resolution.
    if (!scalable(name, *load(name))) return m;
    if (screen.data != halfSrc_.data) {
        halfSrc_ = screen;
        cv::resize(gray, half_, cv::Size(), 0.5, 0.5, cv::INTER_AREA);
    }
    std::vector<double> tryScales = scales_;
    if (std::abs(first - 1.0) > 1e-3) tryScales.insert(tryScales.begin(), 1.0);
    double bestCoarse = -1, bestScale = 0;
    for (double sc : tryScales) {
        if (std::abs(sc - first) < 1e-3) continue;
        const cv::Mat* t = scaled(name, sc * 0.5);
        if (!t || t->cols < 8 || t->rows < 8) continue;
        Match c = matchAt(half_, *t, th);
        if (c.score > bestCoarse) { bestCoarse = c.score; bestScale = sc; }
    }
    if (bestScale > 0 && bestCoarse >= th - 0.15) {
        // Text templates only match within a few percent of the right size: refine around
        // the best coarse size at full resolution.
        for (double d : {0.0, -0.025, 0.025, -0.012, 0.012, -0.037, 0.037}) {
            const double sc = std::round((bestScale + d) * 1000) / 1000;
            const cv::Mat* t = scaled(name, sc);
            if (!t) continue;
            Match s = matchAt(gray, *t, th);
            s.scale = sc;
            if ((s.found && !m.found) || (s.found == m.found && s.score > m.score)) m = s;
            if (m.found && m.score > 0.97) break;
        }
    }
    if (m.found && std::abs(m.scale - first) > 1e-3) {
        learned_[name] = m.scale;
        if (std::abs(m.scale - 1.0) > 1e-3)
            logx::warn("Template '" + name + "' only matches at " + std::to_string(m.scale).substr(0, 4) +
                       "x its size (game update?): recrop it, e.g. with 'a2bot selftest fix'");
    }
    return m;
}

cv::Mat Vision::toGray(const cv::Mat& img) {
    if (img.channels() == 1) return img;
    cv::Mat gray;
    cv::cvtColor(img, gray, cv::COLOR_BGR2GRAY);
    return gray;
}

std::vector<Match> Vision::findAll(const cv::Mat& screen, const std::string& name,
                                   double threshold, int maxResults) {
    std::vector<Match> out;
    if (screen.empty()) return out;
    const cv::Mat* tpl = scaled(name, learnedScale(name));   // a size learned by find()
    if (!tpl || tpl->cols > screen.cols || tpl->rows > screen.rows) return out;
    const double th = threshold < 0 ? threshold_ : threshold;

    cv::Mat gray = toGray(screen);
    cv::Mat result;
    cv::matchTemplate(gray, *tpl, result, cv::TM_CCOEFF_NORMED);
    for (int guard = 0; static_cast<int>(out.size()) < maxResults && guard < maxResults * 4; ++guard) {
        double minVal, maxVal;
        cv::Point minLoc, maxLoc;
        cv::minMaxLoc(result, &minVal, &maxVal, &minLoc, &maxLoc);
        if (maxVal < th) break;
        if (sameBrightness(gray, maxLoc, *tpl)) {
            Match m;
            m.found = true;
            m.score = maxVal;
            m.center = cv::Point(maxLoc.x + tpl->cols / 2, maxLoc.y + tpl->rows / 2);
            m.box = cv::Rect(maxLoc, tpl->size());
            m.scale = learnedScale(name);
            out.push_back(m);
        }
        // Blank this area so the next search finds a different spot.
        cv::Rect blank(maxLoc.x - tpl->cols / 2, maxLoc.y - tpl->rows / 2, tpl->cols, tpl->rows);
        blank &= cv::Rect(0, 0, result.cols, result.rows);
        result(blank).setTo(-1.0);
    }
    return out;
}

double Vision::readNumber(const cv::Mat& screen, cv::Rect roi, const std::string& set, double threshold) {
    if (screen.empty()) return -1;
    roi &= cv::Rect(0, 0, screen.cols, screen.rows);
    if (roi.area() == 0) return -1;
    cv::Mat area = toGray(screen(roi));

    struct Glyph { int x, w; char c; double score; };
    std::vector<Glyph> glyphs;
    const char* chars = "0123456789.kmb";
    const char* names[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "dot", "k", "m", "b"};
    const std::string prefix = set.empty() ? "num_" : "num_" + set + "_";
    for (int i = 0; i < 14; ++i) {
        std::string name = prefix + names[i];
        const cv::Mat* tpl = load(name);
        if (!tpl || tpl->cols > area.cols || tpl->rows > area.rows) continue;
        for (const Match& m : findAll(area, name, threshold, 16))
            glyphs.push_back({m.center.x, tpl->cols, chars[i], m.score});
    }
    if (glyphs.empty()) return -1;

    // Where glyphs overlap (e.g. a "1" found inside an "M"), keep the best score.
    auto overlaps = [](const Glyph& a, const Glyph& b) {
        double lo = std::max(a.x - a.w / 2.0, b.x - b.w / 2.0);
        double hi = std::min(a.x + a.w / 2.0, b.x + b.w / 2.0);
        return hi - lo > 0.3 * std::min(a.w, b.w);
    };
    std::sort(glyphs.begin(), glyphs.end(), [](const Glyph& a, const Glyph& b) { return a.score > b.score; });
    std::vector<Glyph> kept;
    for (const Glyph& g : glyphs) {
        bool hit = false;
        for (const Glyph& k : kept)
            if (overlaps(g, k)) { hit = true; break; }
        if (!hit) kept.push_back(g);
    }
    std::sort(kept.begin(), kept.end(), [](const Glyph& a, const Glyph& b) { return a.x < b.x; });

    // A wide gap means a character we have no template for: refuse rather than misread.
    double avgW = 0;
    for (const Glyph& g : kept) avgW += g.w;
    avgW /= kept.size();
    for (size_t i = 1; i < kept.size(); ++i) {
        double gap = (kept[i].x - kept[i].w / 2.0) - (kept[i - 1].x + kept[i - 1].w / 2.0);
        if (gap > 1.3 * avgW) return -1;
    }

    std::string digits;
    double mult = 1;
    for (const Glyph& g : kept) {
        if (g.c == 'k') mult = 1e3;
        else if (g.c == 'm') mult = 1e6;
        else if (g.c == 'b') mult = 1e9;
        else digits += g.c;
    }
    if (digits.empty() || digits[0] == '.' || std::count(digits.begin(), digits.end(), '.') > 1) return -1;
    try {
        return std::stod(digits) * mult;
    } catch (...) {
        return -1;
    }
}

int Vision::readWhiteNumber(const cv::Mat& screen, cv::Rect roi, const std::string& set, double minScore) {
    roi &= cv::Rect(0, 0, screen.cols, screen.rows);
    if (roi.empty() || screen.channels() != 3) return -1;
    cv::Mat hsv, mask;
    cv::cvtColor(screen(roi), hsv, cv::COLOR_BGR2HSV);
    cv::inRange(hsv, cv::Scalar(0, 0, 201), cv::Scalar(180, 69, 255), mask);   // white text

    std::vector<std::pair<std::string, const cv::Mat*>> glyphs;
    const char* names[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "slash"};
    for (const char* n : names) {
        const cv::Mat* t = load("num_" + set + "_" + n);
        if (t) glyphs.emplace_back(n, t);
    }
    if (glyphs.empty()) return -1;

    cv::Mat colSum;
    cv::reduce(mask, colSum, 0, cv::REDUCE_MAX);
    std::string digits;
    int x = 0;
    while (x < mask.cols) {
        if (!colSum.at<uchar>(0, x)) { ++x; continue; }
        int a = x;
        while (x < mask.cols && colSum.at<uchar>(0, x)) ++x;
        cv::Mat g = mask.colRange(a, x);
        cv::Mat rows;
        cv::reduce(g, rows, 1, cv::REDUCE_MAX);
        int top = 0, bot = g.rows - 1;
        while (top < g.rows && !rows.at<uchar>(top, 0)) ++top;
        while (bot > top && !rows.at<uchar>(bot, 0)) --bot;
        g = g.rowRange(top, bot + 1);

        double best = 0;
        std::string bestName;
        for (const auto& gl : glyphs) {
            const cv::Mat& t = *gl.second;
            if (std::abs(g.cols - t.cols) > 6 || std::abs(g.rows - t.rows) > 4) continue;
            cv::Mat r, diff;
            cv::resize(g, r, t.size(), 0, 0, cv::INTER_NEAREST);
            cv::Mat rb = r > 127, tb = t > 127;
            cv::bitwise_xor(rb, tb, diff);
            double score = 1.0 - double(cv::countNonZero(diff)) / diff.total();
            if (score > best) { best = score; bestName = gl.first; }
        }
        if (best < minScore) return -1;          // a character we have no picture of
        if (bestName == "slash") break;
        digits += bestName;
    }
    if (digits.empty() || digits.size() > 6) return -1;
    return std::stoi(digits);
}

int Vision::readTrailingNumber(const cv::Mat& screen, cv::Rect roi, const std::string& set, double minScore) {
    roi &= cv::Rect(0, 0, screen.cols, screen.rows);
    if (roi.empty() || screen.channels() != 3) return -1;
    cv::Mat hsv, mask;
    cv::cvtColor(screen(roi), hsv, cv::COLOR_BGR2HSV);
    cv::inRange(hsv, cv::Scalar(0, 0, 201), cv::Scalar(180, 69, 255), mask);   // white text

    cv::Mat colMax;
    cv::reduce(mask, colMax, 0, cv::REDUCE_MAX);
    // Segment glyph column-ranges.
    std::vector<std::pair<int, int>> segs;
    int x = 0;
    while (x < mask.cols) {
        if (!colMax.at<uchar>(0, x)) { ++x; continue; }
        int a = x;
        while (x < mask.cols && colMax.at<uchar>(0, x)) ++x;
        if (x - a >= 8) segs.push_back({a, x});   // ignore specks
    }
    if (segs.empty()) return -1;

    // Drop everything before the widest gap (the label word + the space before the number).
    size_t startIdx = 0;
    int widest = 0;
    for (size_t i = 0; i + 1 < segs.size(); ++i) {
        int gap = segs[i + 1].first - segs[i].second;
        if (gap > widest) { widest = gap; startIdx = i + 1; }
    }

    // Load digit templates for this set.
    std::vector<std::pair<std::string, const cv::Mat*>> glyphs;
    for (int d = 0; d <= 9; ++d) {
        const cv::Mat* t = load("num_" + set + "_" + std::to_string(d));
        if (t) glyphs.emplace_back(std::to_string(d), t);
    }
    if (glyphs.empty()) return -1;

    std::string digits;
    for (size_t i = startIdx; i < segs.size(); ++i) {
        cv::Mat g = mask.colRange(segs[i].first, segs[i].second);
        cv::Mat rows;
        cv::reduce(g, rows, 1, cv::REDUCE_MAX);
        int top = 0, bot = g.rows - 1;
        while (top < g.rows && !rows.at<uchar>(top, 0)) ++top;
        while (bot > top && !rows.at<uchar>(bot, 0)) --bot;
        g = g.rowRange(top, bot + 1);

        double best = 0;
        std::string bestName;
        for (const auto& gl : glyphs) {
            const cv::Mat& t = *gl.second;
            if (std::abs(g.cols - t.cols) > 6 || std::abs(g.rows - t.rows) > 5) continue;
            cv::Mat r, diff;
            cv::resize(g, r, t.size(), 0, 0, cv::INTER_NEAREST);
            cv::Mat rb = r > 127, tb = t > 127;
            cv::bitwise_xor(rb, tb, diff);
            double score = 1.0 - double(cv::countNonZero(diff)) / diff.total();
            if (score > best) { best = score; bestName = gl.first; }
        }
        if (best < minScore) return -1;   // a digit we don't have a template for
        digits += bestName;
    }
    if (digits.empty() || digits.size() > 4) return -1;
    return std::stoi(digits);
}
