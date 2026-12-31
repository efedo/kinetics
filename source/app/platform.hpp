#pragma once
// Platform services that differ between the desktop and the browser build:
//  - file dialogs: native SDL3 dialogs on the desktop; on the web an HTML
//    file picker (the file is copied into the in-memory file system) and,
//    for saving, a path in /downloads that is offered as a browser download
//    once written;
//  - clipboard: on the web, reading the system clipboard is asynchronous;
//  - small persistent text files (preferences): browser localStorage.
// SDL may run desktop dialog callbacks on another thread, so all results are
// queued and collected by the UI thread each frame.

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

struct SDL_Window;

namespace app {

// ImportSpreadsheet and ImportMpa are the classic interface's; the modern one
// imports data (ImportData: a table, or a file of runs) and exports runs as a
// spreadsheet (ExportRuns).
enum class FilePurpose {
    SaveTable,
    ImportSpreadsheet,
    ImportMpa,
    ReportFile,
    ImportData,
    ExportRuns,
    ExportResults,
    OpenAnalysis,
    SaveAnalysis,
};

struct FileDialogResult {
    FilePurpose purpose;
    bool upload = false;
    std::string path;  // UTF-8 (app::path_from_utf8 makes it a path)
};

constexpr bool kIsWeb =
#ifdef __EMSCRIPTEN__
    true;
#else
    false;
#endif

// After the ImGui SDL backend's init: the web build replaces its clipboard
// functions.
void platform_init(SDL_Window* window);

// The window's title bar in the app's theme, dark or light (Windows; the
// other systems draw their own).
void set_title_bar_dark(bool dark);

// The answer comes later through take_file_dialog_results(). Cancelling
// SaveAnalysis sends an empty path so a pending close can be cancelled too.
// defaultLocation is UTF-8, a folder ending in '/' or
// a file name to suggest (the web only uses the name, for saving).
void show_open_dialog(FilePurpose purpose, const std::string& defaultLocation);
// The web has no save dialog: the answer, a path under /downloads, is
// queued at once.
void show_save_dialog(FilePurpose purpose, const std::string& defaultLocation);
// Every answer queued since the last call, whatever its purpose (thread-safe).
std::vector<FileDialogResult> take_file_dialog_results();
// The first result for `purpose` only, leaving the others queued.
std::optional<FileDialogResult> take_file_dialog_result(FilePurpose purpose);

// Call after writing a file chosen with show_save_dialog. On the web this
// downloads it; on the desktop it does nothing.
void file_written(const std::filesystem::path& path);

// Clipboard text for "Paste data". Desktop: returned at once. Web: requested
// from the browser; the text arrives later through take_clipboard_text().
std::optional<std::string> request_clipboard_text();
std::optional<std::string> take_clipboard_text();
// Discard pending reads and replies when the destination changes.
void cancel_table_paste();
void cancel_file_read();
#ifdef __EMSCRIPTEN__
void finish_field_paste();
#endif

// Opens a web page in the system's browser, or on the web in a new tab. Only
// https links: one may come from a file somebody else made.
void open_link(const std::string& url);

// True when a queued result (file, clipboard) is waiting: the UI should draw.
bool platform_has_pending();

// Web: copy a small text file to/from browser storage. Desktop: no-ops,
// since files persist anyway.
void persist_file(const std::filesystem::path& path);
void restore_persisted_file(const std::filesystem::path& path);

}  // namespace app
