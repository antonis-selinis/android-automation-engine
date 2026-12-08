#pragma once
#include "Bot.hpp"
#include "TaskScript.hpp"

#include <string>

// "a2bot selftest [fix]": visits every screen in screens.txt that has a marker, takes a
// screenshot (screenshots/selftest/<screen>.png) and scores its marker and "check"
// templates. Each one is reported as
//   OK       found at its own size, score close to last time
//   DROPPED  still found, but the score fell a lot since the last self-test (look at it)
//   RESIZED  only found at another size (the game update made it bigger/smaller)
//   BROKEN   not found at all
// Scores of good templates are kept in a2bot_state_selftest.txt for the next comparison.
// With "fix": RESIZED templates are recropped from the new screenshot, and BROKEN ones
// that have a text label in config/template_text.txt are recropped around that text
// (found with OCR). Old pictures are kept in templates/.../_old/.
int runSelfTest(Bot& bot, const TaskScript& scripts, bool fix);

// "a2bot scan FILE [MIN]": scores every template on a saved screenshot (all sizes) and
// lists the ones scoring at least MIN (default 0.7). Shows what is on a screen and which
// templates got worse after an update, without touching the phone.
int scanImage(Bot& bot, const std::string& file, double minScore);
