// See albw_keyboard.h.
#include "albw_keyboard.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <SDL.h>
#include <SDL_syswm.h>
#else
#include <sys/wait.h>
#endif

namespace albw {

namespace {

std::u16string FromUtf8(const char* s) {
    std::u16string out;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p;) {
        uint32_t c = *p++;
        int extra = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (extra) c &= 0x3F >> extra;
        while (extra-- > 0 && (*p & 0xC0) == 0x80) c = (c << 6) | (*p++ & 0x3F);
        if (c >= 0x10000) {
            c -= 0x10000;
            out.push_back(char16_t(0xD800 + (c >> 10)));
            out.push_back(char16_t(0xDC00 + (c & 0x3FF)));
        } else {
            out.push_back(char16_t(c));
        }
    }
    return out;
}

#ifdef _WIN32

struct DialogState {
    std::wstring Title, Prompt, Text;
    size_t MaxLength = 0;
};

constexpr WORD kPromptId = 100, kEditId = 101;

INT_PTR CALLBACK DialogProc(HWND dialog, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* state = reinterpret_cast<DialogState*>(GetWindowLongPtrW(dialog, DWLP_USER));
    switch (message) {
    case WM_INITDIALOG: {
        SetWindowLongPtrW(dialog, DWLP_USER, lparam);
        state = reinterpret_cast<DialogState*>(lparam);
        SetWindowTextW(dialog, state->Title.c_str());
        SetDlgItemTextW(dialog, kPromptId, state->Prompt.c_str());
        SetDlgItemTextW(dialog, kEditId, state->Text.c_str());
        if (state->MaxLength) SendDlgItemMessageW(dialog, kEditId, EM_LIMITTEXT, state->MaxLength, 0);
        SendDlgItemMessageW(dialog, kEditId, EM_SETSEL, 0, -1);
        SetFocus(GetDlgItem(dialog, kEditId));
        SetForegroundWindow(dialog);
        return FALSE;  // focus set here
    }
    case WM_COMMAND:
        if (LOWORD(wparam) == IDOK) {
            wchar_t buffer[512] = {};
            GetDlgItemTextW(dialog, kEditId, buffer, 512);
            state->Text = buffer;
            EndDialog(dialog, IDOK);
            return TRUE;
        }
        if (LOWORD(wparam) == IDCANCEL) {
            EndDialog(dialog, IDCANCEL);
            return TRUE;
        }
        break;
    default: break;
    }
    return FALSE;
}

// An in-memory dialog template: a prompt, an edit box, OK and Cancel.
class Template {
public:
    void Word(WORD w) { mData.push_back(w); }
    void Dword(DWORD d) {
        Word(LOWORD(d));
        Word(HIWORD(d));
    }
    void String(const wchar_t* s) {
        do Word(*s); while (*s++);
    }
    void Align() {
        if (mData.size() % 2) Word(0);
    }
    void Item(DWORD style, short x, short y, short cx, short cy, WORD id, WORD atom, const wchar_t* text) {
        Align();
        Dword(style | WS_CHILD | WS_VISIBLE);
        Dword(0);
        Word(x), Word(y), Word(cx), Word(cy), Word(id);
        Word(0xFFFF), Word(atom);
        String(text);
        Word(0);  // no creation data
    }
    const DLGTEMPLATE* Get() const { return reinterpret_cast<const DLGTEMPLATE*>(mData.data()); }

private:
    std::vector<WORD> mData;
};

KeyboardResult AskWindows(SDL_Window* window, const KeyboardRequest& request, const std::u16string& initial) {
    DialogState state;
    state.Title = L"Enter a name";
    std::u16string prompt = request.Error.empty() ? request.HintText : request.Error;
    state.Prompt = prompt.empty() ? L"Type the name, then press Enter." : std::wstring(prompt.begin(), prompt.end());
    state.Text.assign(initial.begin(), initial.end());
    state.MaxLength = request.MaxLength;

    Template t;
    t.Dword(DS_SETFONT | DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU);
    t.Dword(0);
    t.Word(4);  // items
    t.Word(0), t.Word(0), t.Word(220), t.Word(68);
    t.Word(0), t.Word(0);  // no menu, default class
    t.String(L"");         // title set at init
    t.Word(9);
    t.String(L"Segoe UI");
    t.Item(SS_LEFT, 8, 8, 204, 18, kPromptId, 0x0082, L"");
    t.Item(ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, 8, 28, 204, 13, kEditId, 0x0081, L"");
    t.Item(BS_DEFPUSHBUTTON | WS_TABSTOP, 108, 48, 50, 14, IDOK, 0x0080, L"OK");
    t.Item(BS_PUSHBUTTON | WS_TABSTOP, 162, 48, 50, 14, IDCANCEL, 0x0080, L"Cancel");

    HWND parent = nullptr;
    SDL_SysWMinfo wm;
    SDL_VERSION(&wm.version);
    if (window && SDL_GetWindowWMInfo(window, &wm) && wm.subsystem == SDL_SYSWM_WINDOWS) parent = wm.info.win.window;
    // Exclusive fullscreen would hide the dialog (borderless fullscreen doesn't).
    const bool fullscreen =
        window && (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN;
    if (fullscreen) SDL_MinimizeWindow(window);
    const INT_PTR answer = DialogBoxIndirectParamW(GetModuleHandleW(nullptr), t.Get(), parent, DialogProc,
                                                   reinterpret_cast<LPARAM>(&state));
    if (fullscreen) SDL_RestoreWindow(window);

    const uint32_t buttons = static_cast<uint32_t>(request.Buttons.size());
    if (answer != IDOK) return {initial, 0};  // Cancel (the first button)
    return {std::u16string(state.Text.begin(), state.Text.end()), buttons ? buttons - 1 : 0};
}

#endif

}  // namespace

KeyboardResult AskForText(SDL_Window* window, const KeyboardRequest& request) {
    const uint32_t confirm = request.Buttons.empty() ? 0 : uint32_t(request.Buttons.size() - 1);
    if (const char* preset = std::getenv("ALBW_KEYBOARD_TEXT")) return {FromUtf8(preset), confirm};
#ifdef _WIN32
    return AskWindows(window, request, request.InitialText);
#else
    (void)window;
    // The desktop's own entry box (zenity, or kdialog on KDE), if there is
    // one; otherwise the name the game offered.
    std::string initial;
    for (const char16_t c : request.InitialText) {
        if (c < 0x80) initial += char(c);
        else if (c < 0x800) initial += char(0xC0 | c >> 6), initial += char(0x80 | (c & 0x3F));
        else initial += char(0xE0 | c >> 12), initial += char(0x80 | (c >> 6 & 0x3F)), initial += char(0x80 | (c & 0x3F));
    }
    // Quoted for the shell: inside '...', a ' becomes '\''.
    std::string quoted = "'";
    for (const char ch : initial) quoted += ch == '\'' ? std::string("'\\''") : std::string(1, ch);
    quoted += "'";
    const std::string command =
        "(command -v zenity >/dev/null && zenity --entry --title='Enter a name' --text='Type the name, then press Enter.' "
        "--entry-text=" + quoted + ") || (command -v kdialog >/dev/null && kdialog --title 'Enter a name' --inputbox "
        "'Type the name, then press Enter.' " + quoted + ") 2>/dev/null";
    if (FILE* p = popen(command.c_str(), "r")) {
        std::string answer;
        char buf[256];
        while (std::fgets(buf, sizeof buf, p)) answer += buf;
        const int status = pclose(p);
        while (!answer.empty() && (answer.back() == '\n' || answer.back() == '\r')) answer.pop_back();
        if (status == 0 && !answer.empty()) {
            std::u16string name = FromUtf8(answer.c_str());
            if (request.MaxLength > 0 && name.size() > size_t(request.MaxLength)) name.resize(size_t(request.MaxLength));
            return {name, confirm};
        }
        if (status != 0 && WIFEXITED(status) && WEXITSTATUS(status) == 1) return {request.InitialText, 0};  // Cancel
    }
    return {request.InitialText, confirm};
#endif
}

}  // namespace albw
