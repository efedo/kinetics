#include "app/platform.hpp"

#include <SDL3/SDL.h>
#include <imgui.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <mutex>

#include "core/import.hpp"
#include "core/project.hpp"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <imgui_internal.h>
#endif

namespace app {
namespace {

// The queue between the dialogs' callbacks (on any thread) and the UI thread.
std::mutex g_mutex;
std::vector<FileDialogResult> g_results;
std::optional<std::string> g_paste;  // web: text read for Paste data, until taken

void push_result(FilePurpose purpose, std::string path, bool upload = false) {
    std::lock_guard lock(g_mutex);
    g_results.push_back({purpose, upload, std::move(path)});
}

}  // namespace

std::vector<FileDialogResult> take_file_dialog_results() {
    std::lock_guard lock(g_mutex);
    std::vector<FileDialogResult> out;
    out.swap(g_results);
    return out;
}

std::optional<FileDialogResult> take_file_dialog_result(FilePurpose purpose) {
    std::lock_guard lock(g_mutex);
    for (auto it = g_results.begin(); it != g_results.end(); ++it)
        if (it->purpose == purpose) {
            auto r = std::move(*it);
            g_results.erase(it);
            return r;
        }
    return std::nullopt;
}

std::optional<std::string> take_clipboard_text() {
    std::lock_guard lock(g_mutex);
    auto out = std::move(g_paste);
    g_paste.reset();
    return out;
}

#ifdef __EMSCRIPTEN__
// (SDL_OpenURL would give the page a handle on this one, and stop the program
// if the browser threw.)
EM_JS(void, js_open_link, (const char* url), {
    try {
        window.open(UTF8ToString(url), '_blank', 'noopener');
    } catch (e) {
        console.error(e);
    }
});
#endif

void open_link(const std::string& url) {
    if (url.empty() || kin::citation_link(url) != url) return;
#ifdef __EMSCRIPTEN__
    js_open_link(url.c_str());
#else
    SDL_OpenURL(url.c_str());
#endif
}

bool platform_has_pending() {
    std::lock_guard lock(g_mutex);
    return !g_results.empty() || g_paste.has_value();
}

#ifndef __EMSCRIPTEN__
// ===========================================================================
// Desktop: SDL3 native dialogs
// ===========================================================================
namespace {

SDL_Window* g_window = nullptr;
// Must outlive the dialog. One for all dialogs: opening another while one
// is open (possible where SDL's dialogs are not modal) overwrites it.
std::string g_defaultLocation;

// Filters must stay valid until the callback runs, so they are static.
const SDL_DialogFileFilter kTableFilters[] = {{"Data tables (*.csv, *.txt)", "csv;txt"}, {"All files", "*"}};
const SDL_DialogFileFilter kSpreadsheetFilters[] = {{"Data files (*.csv, *.tsv, *.txt, *.prn)", "csv;tsv;txt;prn"},
                                                    {"All files", "*"}};
const SDL_DialogFileFilter kMpaFilters[] = {{"MPA output (*.txt, *.prn, *.dat)", "txt;prn;dat"}, {"All files", "*"}};
const SDL_DialogFileFilter kReportFilters[] = {{"Reports (*.txt, *.prn, *.csv)", "txt;prn;csv"}, {"All files", "*"}};
const SDL_DialogFileFilter kAnalysisFilters[] = {{"Kinetics analyses (*.kinetics)", "kinetics"}, {"All files", "*"}};
const SDL_DialogFileFilter kRunsFilters[] = {{"Spreadsheet (*.csv)", "csv"}, {"All files", "*"}};

const SDL_DialogFileFilter* filters_for(FilePurpose p) {
    switch (p) {
        case FilePurpose::SaveTable: return kTableFilters;
        case FilePurpose::ImportSpreadsheet:
        case FilePurpose::ImportData: return kSpreadsheetFilters;
        case FilePurpose::ExportResults:
        case FilePurpose::ExportRuns: return kRunsFilters;
        case FilePurpose::ImportMpa: return kMpaFilters;
        case FilePurpose::ReportFile: return kReportFilters;
        case FilePurpose::OpenAnalysis:
        case FilePurpose::SaveAnalysis: return kAnalysisFilters;
    }
    return kTableFilters;
}

// SDL's callback, on whatever thread SDL chooses (or at once, on failure):
// it only queues the UTF-8 path, which SDL frees on return.
void SDLCALL on_dialog(void* userdata, const char* const* filelist, int /*filter*/) {
    const auto purpose = static_cast<FilePurpose>(reinterpret_cast<intptr_t>(userdata));
    if (filelist && filelist[0]) push_result(purpose, filelist[0]);
    else if (purpose == FilePurpose::SaveAnalysis) push_result(purpose, {});  // cancel any deferred close
}

// The purpose travels as the callback's userdata pointer.
void* encode(FilePurpose p) { return reinterpret_cast<void*>(static_cast<intptr_t>(p)); }

}  // namespace

#ifdef _WIN32
// From dwmapi.h, without the rest of windows.h.
extern "C" __declspec(dllimport) long __stdcall DwmSetWindowAttribute(void* hwnd, unsigned long attribute,
                                                                      const void* value, unsigned long size);
#endif

namespace {

bool g_darkTitleBar = true;  // remembered until the window exists (platform_init)

void apply_title_bar() {
#ifdef _WIN32
    if (!g_window) return;
    void* hwnd = SDL_GetPointerProperty(SDL_GetWindowProperties(g_window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
    if (!hwnd) return;
    const int dark = g_darkTitleBar ? 1 : 0;  // a BOOL
    DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
#endif
}

}  // namespace

void platform_init(SDL_Window* window) {
    g_window = window;
    apply_title_bar();
}

void set_title_bar_dark(bool dark) {
    g_darkTitleBar = dark;
    apply_title_bar();
}

void show_open_dialog(FilePurpose purpose, const std::string& defaultLocation) {
    g_defaultLocation = defaultLocation;
    SDL_ShowOpenFileDialog(on_dialog, encode(purpose), g_window, filters_for(purpose), 2,
                           g_defaultLocation.empty() ? nullptr : g_defaultLocation.c_str(), false);
}

void show_save_dialog(FilePurpose purpose, const std::string& defaultLocation) {
    g_defaultLocation = defaultLocation;
    SDL_ShowSaveFileDialog(on_dialog, encode(purpose), g_window, filters_for(purpose), 2,
                           g_defaultLocation.empty() ? nullptr : g_defaultLocation.c_str());
}

void file_written(const std::filesystem::path&) {}

// Through ImGui's backend, i.e. SDL's clipboard (UTF-8).
std::optional<std::string> request_clipboard_text() {
    const char* t = ImGui::GetClipboardText();
    return std::string(t ? t : "");
}

void cancel_table_paste() {}
void cancel_file_read() {}

void persist_file(const std::filesystem::path&) {}
void restore_persisted_file(const std::filesystem::path&) {}

#else
// ===========================================================================
// Web: HTML file input, browser downloads, async clipboard, localStorage
// ===========================================================================
// Everything here runs on the browser's one thread: the JavaScript callbacks
// come between frames.
namespace {
// The browser may reply after another edit, focus change or paste request.
struct FieldPaste {
    unsigned ticket;
    ImGuiID field;
    int cursor, start, end;
    std::string before, text;
};
unsigned nextTicket = 0;
unsigned fileTicket = 0;
std::optional<unsigned> tableTicket;
std::optional<FieldPaste> fieldPaste;
}  // namespace

extern "C" {

// Called by js_open_file with the file's path in the in-memory file system.
EMSCRIPTEN_KEEPALIVE int kinetics_web_file_current(unsigned ticket) { return ticket == fileTicket; }

EMSCRIPTEN_KEEPALIVE void kinetics_web_file_chosen(unsigned ticket, int purpose, const char* path) {
    if (ticket == fileTicket) push_result(static_cast<FilePurpose>(purpose), path ? path : "", true);
}

// Late replies, including failures, must still belong to the active request.
EMSCRIPTEN_KEEPALIVE void kinetics_web_clipboard(unsigned ticket, const char* text) {
    if (ticket == tableTicket) {
        tableTicket.reset();
        std::lock_guard lock(g_mutex);
        g_paste = text ? text : "";
    } else if (fieldPaste && fieldPaste->ticket == ticket) {
        if (text && *text) fieldPaste->text = text;
        else fieldPaste.reset();
    }
}

}  // extern "C"

EM_JS_DEPS(kinetics_platform, "$stringToNewUTF8,$UTF8ToString");

// The file is read into the in-memory file system under /uploads (a file of
// the same name is replaced). Nothing is queued if the picker is cancelled,
// and the hidden input is then left in the page.
EM_JS(void, js_open_file, (unsigned ticket, int purpose, const char* accept), {
    const input = document.createElement('input');
    input.type = 'file';
    input.accept = UTF8ToString(accept);
    input.style.display = 'none';
    document.body.appendChild(input);
    input.addEventListener('cancel', () => input.remove(), {once: true});
    input.addEventListener('change', async () => {
        const file = input.files && input.files[0];
        input.remove();
        if (!file) return;
        try {
            const buf = await file.arrayBuffer();
            if (!_kinetics_web_file_current(ticket)) return;
            const dir = '/uploads/' + ticket;
            FS.mkdirTree(dir);
            const path = dir + '/' + file.name.replace(/[\\/]/g, '_');
            FS.writeFile(path, new Uint8Array(buf));
            const p = stringToNewUTF8(path);
            try { _kinetics_web_file_chosen(ticket, purpose, p); }
            finally { _free(p); }
        } catch (error) {
            _kinetics_web_file_chosen(ticket, purpose, 0);
        }
    }, {once: true});
    input.click();
});

// Offers the file in the in-memory file system as a download named `name`.
EM_JS(void, js_download, (const char* path, const char* name), {
    const data = FS.readFile(UTF8ToString(path));
    const url = URL.createObjectURL(new Blob([data], { type: 'text/plain' }));
    const a = document.createElement('a');
    a.href = url;
    a.download = UTF8ToString(name);
    document.body.appendChild(a);
    a.click();
    setTimeout(() => { URL.revokeObjectURL(url); a.remove(); }, 5000);
});

// Asynchronous: the text arrives through kinetics_web_clipboard.
EM_JS(void, js_read_clipboard, (unsigned ticket), {
    const done = (text) => {
        if (text === null || document.activeElement !== Module['canvas']) {
            _kinetics_web_clipboard(ticket, 0);
            return;
        }
        const p = stringToNewUTF8(text);
        _kinetics_web_clipboard(ticket, p);
        _free(p);
    };
    if (!navigator.clipboard || !navigator.clipboard.readText) { done(null); return; }
    navigator.clipboard.readText().then(done, () => done(null));
});

EM_JS(void, js_write_clipboard, (const char* text), {
    if (navigator.clipboard && navigator.clipboard.writeText)
        navigator.clipboard.writeText(UTF8ToString(text)).catch(() => {});
});

// The value in malloc'd memory for the caller to free, or null.
EM_JS(char*, js_storage_get, (const char* key), {
    try {
        const v = localStorage.getItem(UTF8ToString(key));
        return v === null ? 0 : stringToNewUTF8(v);
    } catch (e) { return 0; }
});

EM_JS(void, js_storage_set, (const char* key, const char* value), {
    try { localStorage.setItem(UTF8ToString(key), UTF8ToString(value)); } catch (e) {}
});

namespace {

// The file picker's accept list; saving purposes never open it.
const char* accept_for(FilePurpose p) {
    switch (p) {
        case FilePurpose::ImportSpreadsheet:
        case FilePurpose::ImportData: return ".csv,.tsv,.txt,.prn,text/csv,text/plain";
        case FilePurpose::OpenAnalysis: return ".kinetics,.txt,text/plain";
        case FilePurpose::ImportMpa: return ".txt,.prn,.dat,text/plain";
        default: return "";
    }
}

// ImGui asks synchronously. Defer insertion until this exact read succeeds.
const char* web_get_clipboard(ImGuiContext*) {
    const auto id = ImGui::GetActiveID();
    if (auto* state = ImGui::GetInputTextState(id)) {
        cancel_table_paste();
        fieldPaste = FieldPaste{++nextTicket, id, state->GetCursorPos(), state->GetSelectionStart(),
                                state->GetSelectionEnd(), state->GetText(), {}};
        js_read_clipboard(nextTicket);
    }
    return nullptr;
}

void web_set_clipboard(ImGuiContext*, const char* text) {
    js_write_clipboard(text ? text : "");
}

// localStorage keys go by file name alone ("kinetics:kinetics.ini").
std::string storage_key(const std::filesystem::path& p) { return "kinetics:" + p.filename().string(); }

}  // namespace

// After the frame has processed clicks and key releases, let the normal
// text editor replace the selection and apply its character filters.
void finish_field_paste() {
    if (!fieldPaste) return;
    const auto& p = *fieldPaste;
    auto* state = ImGui::GetInputTextState(ImGui::GetActiveID());
    if (!state || state->ID != p.field || state->GetCursorPos() != p.cursor || state->GetSelectionStart() != p.start ||
        state->GetSelectionEnd() != p.end || state->GetText() != p.before) {
        fieldPaste.reset();
        return;
    }
    auto& io = ImGui::GetIO();
    if (p.text.empty() || io.KeyCtrl || io.KeySuper) return;
    io.AddInputCharactersUTF8(p.text.c_str());
    fieldPaste.reset();
}

void set_title_bar_dark(bool) {}  // the browser's own

void platform_init(SDL_Window*) {
    // The virtual file system starts empty on every page load. A remembered
    // report name can be used before the first Save dialog of this session.
    std::error_code ec;
    std::filesystem::create_directories("/downloads", ec);
    ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
    pio.Platform_GetClipboardTextFn = web_get_clipboard;
    pio.Platform_SetClipboardTextFn = web_set_clipboard;
}

void cancel_file_read() {
    ++fileTicket;
    std::lock_guard lock(g_mutex);
    std::erase_if(g_results, [](const auto& r) { return r.upload; });
}

void show_open_dialog(FilePurpose purpose, const std::string&) {
    cancel_table_paste();
    cancel_file_read();
    js_open_file(fileTicket, static_cast<int>(purpose), accept_for(purpose));
}

// There is no save dialog in a browser: the file is written under
// /downloads and offered as a download by file_written().
void show_save_dialog(FilePurpose purpose, const std::string& defaultLocation) {
    std::string name = std::filesystem::path(defaultLocation).filename().string();
    if (name.empty())
        name = purpose == FilePurpose::ReportFile     ? "results.txt"
               : purpose == FilePurpose::SaveAnalysis ? "analysis.kinetics"
               : purpose == FilePurpose::ExportRuns   ? "runs.csv"
               : purpose == FilePurpose::ExportResults ? "fit-results.csv"
                                                      : "data.csv";
    std::error_code ec;
    std::filesystem::create_directories("/downloads", ec);
    push_result(purpose, "/downloads/" + name);
}

void file_written(const std::filesystem::path& path) {
    js_download(path.string().c_str(), path.filename().string().c_str());
}

void cancel_table_paste() {
    tableTicket.reset();
    std::lock_guard lock(g_mutex);
    g_paste.reset();
}

std::optional<std::string> request_clipboard_text() {
    cancel_table_paste();
    fieldPaste.reset();
    tableTicket = ++nextTicket;
    js_read_clipboard(*tableTicket);
    return std::nullopt;
}

void persist_file(const std::filesystem::path& path) {
    if (const auto text = kin::read_text_file(path)) js_storage_set(storage_key(path).c_str(), text->c_str());
}

void restore_persisted_file(const std::filesystem::path& path) {
    char* v = js_storage_get(storage_key(path).c_str());
    if (!v) return;
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    kin::write_text_file(path, v, false);
    free(v);
}

#endif

}  // namespace app
