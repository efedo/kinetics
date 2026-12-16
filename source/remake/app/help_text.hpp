#pragma once

#include <span>

namespace app {

// Help topics. The Help menu and the help window list them in groups, in the
// order of help_contents().
enum class HelpId {
    GettingStarted,
    Equation,
    Data,
    FileData,
    Fitting,
    Plotting,
    Residuals,
    StandardCurve,
    FittingOptions,
    Reports,
    Changes,
};

// A topic's body is paragraphs separated by blank lines. A paragraph that
// starts with "## " is a heading, one whose lines start with four spaces is
// shown in a fixed-width font, and lines starting with "- " are a list.
struct HelpTopic {
    const char* title;
    const char* body;
};

// Indexed by HelpId.
std::span<const HelpTopic> help_topics();

// The topics in the order they are listed. `group`, when set, starts a group
// before the topic: its heading, or a plain line when empty.
struct HelpEntry {
    const char* group;
    HelpId id;
};

std::span<const HelpEntry> help_contents();

}  // namespace app
