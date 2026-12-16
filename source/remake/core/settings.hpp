#pragma once
// Persistent preferences in a small "key = value" text file. Replaces the
// binary OUTPUT.DAT / INPUT.DAT records of v3.51, which stored raw FILE*
// pointers and were read in text mode.

#include <filesystem>
#include <map>
#include <string>

namespace kin {

// A value is saved on one line and read back trimmed, so one that starts or
// ends with spaces, or holds a line break, does not survive a save and load.
class Settings {
public:
    // Adds the file's values to those held (a key in both takes the file's);
    // false if the file can't be opened.
    bool load(const std::filesystem::path& path);
    // Replaces the file with every key, in sorted order.
    bool save(const std::filesystem::path& path) const;

    std::string get(const std::string& key, const std::string& fallback = {}) const;
    // The value's leading integer (from_chars: "12abc" gives 12); the fallback if none.
    int get_int(const std::string& key, int fallback) const;
    // "1", "true" or "yes" are true; any other value is false.
    bool get_bool(const std::string& key, bool fallback) const;

    void set(const std::string& key, const std::string& value);
    void set_int(const std::string& key, int value);
    void set_bool(const std::string& key, bool value);

private:
    std::map<std::string, std::string> values_;
};

}  // namespace kin
