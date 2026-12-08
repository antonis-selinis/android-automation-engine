#pragma once
#include <opencv2/core.hpp>
#include <map>
#include <set>
#include <string>
#include <vector>

struct Match {
    bool found = false;
    cv::Point center;   // centre of the match, in screen pixels
    double score = 0.0; // 0..1
    double scale = 1.0; // size of the template that matched (1 = as cropped)
    cv::Rect box;       // where it matched, in screen pixels
};

// Finds template images (PNG files cropped from your own screenshots) on screen.
class Vision {
public:
    Vision(std::string templateDir, double defaultThreshold);

    // threshold < 0 means "use the default threshold".
    // If the template isn't found at its own size, the other sizes in setScales() are tried
    // (a game update often just makes a button bigger or smaller); the size that worked
    // is remembered for next time and logged once, so the template can be recropped.
    Match find(const cv::Mat& screen, const std::string& name, double threshold = -1.0);

    // Sizes to try when the cropped size fails, e.g. {0.8, 0.9, 1.1, 1.25}. Empty = off.
    void setScales(std::vector<double> scales) { scales_ = std::move(scales); }
    // Templates whose name starts with one of these never try other sizes (digit sets).
    void setScaleSkip(std::vector<std::string> prefixes) { scaleSkip_ = std::move(prefixes); }
    // Turn the extra sizes off for a while (fast loops, e.g. during a battle).
    void setMultiScale(bool on) { multiScale_ = on; }
    bool multiScale() const { return multiScale_; }
    // Size this template was last found at (1 if never found at another size).
    double learnedScale(const std::string& name) const;
    std::vector<std::string> templateNames() const;    // every .png in the folder
    const std::string& dir() const { return dir_; }
    void forget(const std::string& name);                // reload from disk next time
    bool hasTemplate(const std::string& name);
    cv::Size templateSize(const std::string& name);   // 0x0 if missing

    // True if a red notification badge (red circle with a white "!") is inside roi.
    static bool hasBadge(const cv::Mat& screen, cv::Rect roi);

    // Reads white digits like "47/80" (stops at the slash) by cutting the white text into
    // characters and comparing each with num_<set>_0..9 / num_<set>_slash (white-on-black
    // masks). Works on any background colour. -1 if a character is unknown.
    int readWhiteNumber(const cv::Mat& screen, cv::Rect roi, const std::string& set, double minScore = 0.85);

    // Reads only the trailing number in a white-text label like "Stage 18": segments the
    // white glyphs, drops everything before the widest gap (the word + its space), and
    // reads the glyphs after it as digits num_<set>_0..9. -1 if unreadable.
    int readTrailingNumber(const cv::Mat& screen, cv::Rect roi, const std::string& set, double minScore = 0.80);

    // Every place the template appears (e.g. all "Fight" buttons), best first.
    std::vector<Match> findAll(const cv::Mat& screen, const std::string& name,
                               double threshold = -1.0, int maxResults = 10);

    // Reads a number like "123,456", "1.25M" or "980K" inside roi, using digit
    // templates num_<set>_0..9 plus optional num_<set>_dot, _k, _m, _b.
    // Each font/size on screen gets its own set (e.g. "pw" arena power, "pk" peak arena).
    // Returns -1 if it could not be read reliably.
    double readNumber(const cv::Mat& screen, cv::Rect roi, const std::string& set, double threshold = 0.8);

private:
    const cv::Mat* load(const std::string& name);
    const cv::Mat* scaled(const std::string& name, double scale);
    Match matchAt(const cv::Mat& gray, const cv::Mat& tpl, double threshold) const;
    bool scalable(const std::string& name, const cv::Mat& tpl) const;
    std::vector<double> scales_;
    std::vector<std::string> scaleSkip_{"num_"};
    bool multiScale_ = true;
    cv::Mat halfSrc_, half_;   // last screen (kept alive, so its pointer is a safe key) and its half-size copy
    std::map<std::string, double> learned_;                       // name -> scale that worked
    std::map<std::pair<std::string, int>, cv::Mat> scaledCache_;  // (name, scale*1000)
    static cv::Mat toGray(const cv::Mat& img);

    std::string dir_;
    double threshold_;
    std::map<std::string, cv::Mat> cache_;
    std::set<std::string> missing_;
};
