// Decides which group an icon belongs to. Add your own words here if you like.
#pragma once
#include <string>
#include <vector>
#include <cwctype>

inline const std::vector<std::wstring>& defaultGroups() {
    static const std::vector<std::wstring> g = {
        L"Files", L"Browsers", L"Work", L"Coding", L"Video & Audio", L"Games & Fun", L"Tools", L"Other" };
    return g;
}

struct Rule { const wchar_t* group; std::vector<const wchar_t*> words; };

inline const std::vector<Rule>& rules() {
    static const std::vector<Rule> r = {
        { L"Browsers", { L"chrome", L"edge", L"brave", L"opera", L"firefox", L"vivaldi", L"tor browser", L"safari", L"browser" } },
        { L"Work", { L"upwork", L"word", L"excel", L"powerpoint", L"outlook", L"onenote", L"access", L"teams", L"zoom", L"slack",
                     L"notion", L"affine", L"obsidian", L"fathom", L"trello", L"asana", L"clickup", L"libreoffice", L"acrobat",
                     L"claude", L"chatgpt", L"canva", L"figma", L"telegram", L"whatsapp", L"viber", L"messenger", L"google meet",
                     L"google docs", L"google sheets", L"google drive", L"onedrive", L"grammarly", L"fireflies", L"otter", L"calendly", L"pacondo" } },
        { L"Coding", { L"visual studio", L"visual studio code", L"vscode", L"cursor", L"windsurf", L"antigravity", L"codeblocks",
                       L"code blocks", L"github", L"git", L"android studio", L"postman", L"docker", L"pycharm", L"intellij",
                       L"webstorm", L"sublime text", L"notepad++", L"terminal", L"powershell", L"anaconda", L"jupyter", L"arduino",
                       L"unity", L"xampp", L"python", L"node js", L"dev-c++", L"eclipse", L"netbeans", L"hermes", L"codex", L"n8n" } },
        { L"Video & Audio", { L"obs", L"obs studio", L"davinci", L"davinci resolve", L"capcut", L"audacity", L"premiere",
                              L"after effects", L"vlc", L"nvidia broadcast", L"filmora", L"handbrake", L"photoshop", L"lightroom",
                              L"gimp", L"krita", L"fl studio", L"reaper", L"blender", L"voicemeeter", L"media player", L"loom" } },
        { L"Games & Fun", { L"steam", L"epic games", L"monster hunter", L"mumuplayer", L"mumu", L"bluestacks", L"ldplayer",
                            L"dota", L"valorant", L"riot", L"league of legends", L"roblox", L"minecraft", L"genshin", L"garena",
                            L"discord", L"loklok", L"webtorrent", L"netflix", L"spotify", L"youtube", L"twitch", L"tiktok",
                            L"google play games", L"battle net", L"xbox", L"playstation", L"rockstar" } },
        { L"Tools", { L"cpu-z", L"gpu-z", L"nvidia app", L"nvidia", L"geforce", L"camera", L"hwinfo", L"afterburner", L"ccleaner",
                      L"7-zip", L"winrar", L"crystaldisk", L"control panel", L"teamviewer", L"anydesk", L"rufus", L"settings",
                      L"antivirus", L"driver", L"armoury", L"vantage", L"qbittorrent" } },
    };
    return r;
}

inline std::wstring lower(std::wstring s) { for (auto& c : s) c = (wchar_t)towlower(c); return s; }

// True when "word" stands on its own inside "text", so "word" does not match "wordpress".
inline bool hasWord(const std::wstring& text, const std::wstring& word) {
    for (size_t p = text.find(word); p != std::wstring::npos; p = text.find(word, p + 1)) {
        bool left = p == 0 || !iswalnum(text[p - 1]);
        size_t e = p + word.size();
        bool right = e >= text.size() || !iswalnum(text[e]);
        if (left && right) return true;
    }
    return false;
}

// path = the file on the desktop, target = what a shortcut opens (may be empty)
inline std::wstring classify(const std::wstring& name, const std::wstring& path, const std::wstring& target, bool opensFolder) {
    if (opensFolder) return L"Files";
    std::wstring p = lower(path), t = lower(target), n = lower(name);
    size_t dot = p.find_last_of(L'.'), slash = p.find_last_of(L'\\');
    std::wstring ext = dot != std::wstring::npos && (slash == std::wstring::npos || dot > slash) ? p.substr(dot) : L"";
    bool app = ext == L".lnk" || ext == L".url" || ext == L".exe" || ext == L".appref-ms" || ext.empty();
    if (!app) return L"Files";
    if (t.find(L"steam://") == 0 || t.find(L"steamapps") != std::wstring::npos || t.find(L"epicgames.launcher://") != std::wstring::npos)
        return L"Games & Fun";
    // the longest matching word wins, so "nvidia broadcast" beats "nvidia"
    const wchar_t* best = nullptr; size_t len = 0;
    for (auto& r : rules()) for (auto w : r.words) {
        std::wstring s = w;
        if (s.size() > len && hasWord(n, s)) { best = r.group; len = s.size(); }
    }
    if (best) return best;
    size_t ts = t.find_last_of(L'\\');
    std::wstring exe = ts == std::wstring::npos ? L"" : t.substr(ts + 1);
    for (auto& r : rules()) for (auto w : r.words) {
        std::wstring s = w;
        if (s.size() > len && hasWord(exe, s)) { best = r.group; len = s.size(); }
    }
    return best ? best : L"Other";
}
