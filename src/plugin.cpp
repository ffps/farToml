// FarToml - FAR Manager 3 x64 plugin.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cwchar>
#include <memory>
#include <string>
#include <vector>
#include "plugin.hpp"
#include "tomldocument.h"
#include "version.h"

static PluginStartupInfo g_fpsi{};
static HMODULE g_module = nullptr;
static const GUID PluginGuid = {0x6a91b7c2,0x5f34,0x4a81,{0x9d,0x26,0x41,0x7a,0xb3,0x08,0x52,0xe1}};
static const GUID DialogGuid = {0x6a91b7c3,0x5f34,0x4a81,{0x9d,0x26,0x41,0x7a,0xb3,0x08,0x52,0xe1}};
static const GUID CopyDialogGuid = {0x6a91b7c4,0x5f34,0x4a81,{0x9d,0x26,0x41,0x7a,0xb3,0x08,0x52,0xe1}};

struct TomlPanel
{
    std::wstring fileName;
    std::wstring title;
    std::wstring currentDir;
    TomlDocument document;
};
struct AnalysisContext
{
    std::wstring fileName;
    std::unique_ptr<TomlDocument> document;
    std::string error;
    bool failed = false;
    int errorLine = 0;
};

static std::wstring Utf8ToWide(const std::string& s)
{
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return L"<invalid UTF-8>";
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], n);
    return out;
}
static std::wstring BaseName(const std::wstring& path)
{
    const size_t p = path.find_last_of(L"\\/");
    return p == std::wstring::npos ? path : path.substr(p + 1);
}
static std::wstring FileStem(const std::wstring& path)
{
    std::wstring name = BaseName(path);
    const size_t dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos) name.resize(dot);
    return name;
}
static bool IsTomlFile(const wchar_t* name)
{
    if (!name) return false;
    const std::wstring s(name);
    const size_t p = s.find_last_of(L'.');
    return p != std::wstring::npos && _wcsicmp(s.c_str() + p, L".toml") == 0;
}
static bool ReadWholeFile(const std::wstring& path, std::string& data)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size) || size.QuadPart < 0 || size.QuadPart > 64LL * 1024 * 1024)
    { CloseHandle(h); return false; }
    data.resize(static_cast<size_t>(size.QuadPart));
    DWORD got = 0;
    const BOOL ok = data.empty() || ReadFile(h, &data[0], static_cast<DWORD>(data.size()), &got, nullptr);
    CloseHandle(h);
    if (!ok || got != data.size()) return false;
    if (data.size() >= 2 && ((unsigned char)data[0] == 0xFF || (unsigned char)data[0] == 0xFE)) return false;
    return true;
}
static bool LoadDocument(const std::wstring& path, TomlDocument& doc, std::string& error)
{
    std::string text;
    if (!ReadWholeFile(path, text)) { error = "Cannot read file (or file exceeds 64 MiB / uses unsupported encoding)"; return false; }
    if (!doc.LoadText(text)) { error = doc.Error(); return false; }
    return true;
}
static void AppendWrapped(std::vector<std::wstring>& lines,
    const std::wstring& text, size_t width)
{
    size_t pos = 0;
    if (text.empty()) { lines.push_back(L""); return; }
    while (pos < text.size())
    {
        size_t end = (std::min)(pos + width, text.size());
        if (end < text.size())
        {
            const size_t space = text.find_last_of(L" \t", end);
            if (space != std::wstring::npos && space > pos) end = space;
        }
        lines.push_back(text.substr(pos, end - pos));
        pos = end;
        while (pos < text.size() && (text[pos] == L' ' || text[pos] == L'\t')) ++pos;
    }
}

static void ShowError(const std::wstring& path, const std::string& error, int errorLine)
{
    if (!g_fpsi.Message) return;

    std::vector<std::wstring> lines;
    lines.push_back(L"FarToml: invalid TOML file");
    AppendWrapped(lines, path, 88);
    lines.push_back(errorLine > 0
        ? L"Error at line " + std::to_wstring(errorLine)
        : L"Error details:");

    const std::wstring message = Utf8ToWide(error);
    size_t pos = 0;
    while (pos < message.size())
    {
        const size_t end = message.find(L'\n', pos);
        AppendWrapped(lines, message.substr(pos,
            end == std::wstring::npos ? std::wstring::npos : end - pos), 88);
        if (end == std::wstring::npos) break;
        pos = end + 1;
    }
    lines.push_back(L"");
    lines.push_back(L"Edit");
    lines.push_back(L"Close");

    std::vector<const wchar_t*> items;
    items.reserve(lines.size());
    for (const auto& line : lines) items.push_back(line.c_str());

    const intptr_t result = g_fpsi.Message(&PluginGuid, &DialogGuid,
        FMSG_WARNING | FMSG_LEFTALIGN, nullptr, items.data(), items.size(), 2);
    if (result == 0 && g_fpsi.Editor)
        g_fpsi.Editor(path.c_str(), L"FarToml - TOML error",
            -1, -1, -1, -1, EF_NONE,
            errorLine > 0 ? errorLine - 1 : 0, 0, CP_UTF8);
}
static HANDLE MakePanel(const std::wstring& path, std::unique_ptr<TomlDocument> doc)
{
    std::unique_ptr<TomlPanel> panel(new TomlPanel());
    panel->fileName = path;
    panel->document = std::move(*doc);
    panel->title = L" TOML: " + BaseName(path);
    return reinterpret_cast<HANDLE>(panel.release());
}
static std::wstring SafeName(const std::string& key)
{
    std::wstring name = Utf8ToWide(key);
    for (wchar_t& c : name)
    {
        if (c == L'/' || c == L'\\' || c == L':') c = L'\x2215';
        else if (c == L'*' || c == L'?' || c == L'"' || c == L'<' || c == L'>' || c == L'|') c = L'_';
    }
    if (name.empty()) name = L"(empty)";
    if (name == L"." || name == L"..") name.insert(name.begin(), L'_');
    if (name.size() > 200) name.resize(200);
    return name;
}
static std::wstring PanelNameAt(const std::vector<TomlPanelItem>& items, size_t index)
{
    if (index >= items.size()) return std::wstring();
    std::wstring name = SafeName(items[index].key);
    size_t duplicate = 1;
    for (size_t i = 0; i < index; ++i)
        if (SafeName(items[i].key) == name) ++duplicate;
    if (duplicate > 1) name += L" (" + std::to_wstring(duplicate) + L")";
    return name;
}
static void FreeItems(PluginPanelItem* items, size_t count)
{
    if (!items) return;
    for (size_t i = 0; i < count; ++i)
    {
        delete[] items[i].FileName;
        if (items[i].CustomColumnData)
        {
            delete[] items[i].CustomColumnData[0];
            delete[] items[i].CustomColumnData[1];
            delete[] items[i].CustomColumnData;
        }
        delete[] items[i].Description;
    }
    delete[] items;
}
static wchar_t* DupWide(const std::wstring& s)
{
    wchar_t* p = new wchar_t[s.size() + 1];
    std::copy(s.begin(), s.end(), p); p[s.size()] = 0; return p;
}
static const wchar_t* g_columnTitles[] = { L"Key", L"Type", L"Value", L"Description" };
static const PanelMode g_panelModes[] = {
    { L"N,C0,C1,Z", L"0,12,25,0", g_columnTitles, nullptr, nullptr, PMFLAGS_NONE },
    { L"N,C0,C1,Z", L"0,12,25,0", g_columnTitles, nullptr, nullptr, PMFLAGS_NONE },
    { L"N,C0,C1,Z", L"0,12,25,0", g_columnTitles, nullptr, nullptr, PMFLAGS_NONE },
    { L"N,C0,C1,Z", L"0,12,25,0", g_columnTitles, nullptr, nullptr, PMFLAGS_NONE },
    { L"N,C0,C1,Z", L"0,12,25,0", g_columnTitles, nullptr, nullptr, PMFLAGS_NONE },
    { L"N,C0,C1,Z", L"0,12,25,0", g_columnTitles, nullptr, nullptr, PMFLAGS_NONE },
    { L"N,C0,C1,Z", L"0,12,25,0", g_columnTitles, nullptr, nullptr, PMFLAGS_NONE },
    { L"N,C0,C1,Z", L"0,12,25,0", g_columnTitles, nullptr, nullptr, PMFLAGS_NONE },
    { L"N,C0,C1,Z", L"0,12,25,0", g_columnTitles, nullptr, nullptr, PMFLAGS_NONE },
    { L"N,C0,C1,Z", L"0,12,25,0", g_columnTitles, nullptr, nullptr, PMFLAGS_NONE }
};

extern "C"
{
void WINAPI SetStartupInfoW(const PluginStartupInfo* Info)
{
    if (Info) g_fpsi = *Info;
}
void WINAPI GetGlobalInfoW(GlobalInfo* Info)
{
    if (!Info) return;
    ZeroMemory(Info, sizeof(*Info));
    Info->StructSize = sizeof(*Info);
    Info->MinFarVersion = MAKEFARVERSION(3,0,0,0,VS_RELEASE);
    Info->Version = MAKEFARVERSION(FARTOML_VERSION_MAJOR,FARTOML_VERSION_MINOR,FARTOML_VERSION_PATCH,0,VS_RELEASE);
    Info->Guid = PluginGuid;
    Info->Title = L"FarToml";
    Info->Description = L"TOML browser for FAR Manager";
    Info->Author = L"Claude (Anthropic)";
}
void WINAPI GetPluginInfoW(PluginInfo* Info)
{
    if (!Info) return;
    ZeroMemory(Info, sizeof(*Info));
    Info->StructSize = sizeof(*Info);
    Info->Flags = PF_NONE;
    Info->CommandPrefix = L"toml";
}
HANDLE WINAPI AnalyseW(const AnalyseInfo* Info)
{
    try
    {
        if (!Info || !Info->FileName || !IsTomlFile(Info->FileName)) return nullptr;
        const bool interactive = (Info->OpMode & (OPM_FIND | OPM_QUICKVIEW | OPM_VIEW | OPM_EDIT)) == 0;
        std::unique_ptr<AnalysisContext> ctx(new AnalysisContext());
        ctx->fileName = Info->FileName;
        ctx->document.reset(new TomlDocument());
        ctx->failed = !LoadDocument(ctx->fileName, *ctx->document, ctx->error);
        if (ctx->failed) ctx->errorLine = ctx->document->ErrorLine();
        if (ctx->failed && !interactive) return nullptr;
        return reinterpret_cast<HANDLE>(ctx.release());
    }
    catch (...) { return nullptr; }
}
HANDLE WINAPI OpenW(const OpenInfo* Info)
{
    if (!Info) return nullptr;
    try
    {
        if (Info->OpenFrom == OPEN_ANALYSE)
        {
            const OpenAnalyseInfo* ai = reinterpret_cast<const OpenAnalyseInfo*>(Info->Data);
            if (!ai || !ai->Handle) return nullptr;
            AnalysisContext* ctx = reinterpret_cast<AnalysisContext*>(ai->Handle);
            if (ctx->failed) { ShowError(ctx->fileName, ctx->error, ctx->errorLine); return INVALID_HANDLE_VALUE; }
            return MakePanel(ctx->fileName, std::move(ctx->document));
        }
        if (Info->OpenFrom == OPEN_COMMANDLINE)
        {
            const OpenCommandLineInfo* ci = reinterpret_cast<const OpenCommandLineInfo*>(Info->Data);
            if (!ci || !ci->CommandLine) return nullptr;
            std::wstring path(ci->CommandLine);
            while (!path.empty() && (path.front() == L' ' || path.front() == L'\t')) path.erase(path.begin());
            while (!path.empty() && (path.back() == L' ' || path.back() == L'\t')) path.pop_back();
            if (path.size() >= 2 && path.front() == L'"' && path.back() == L'"') path = path.substr(1, path.size()-2);
            wchar_t full[32768]{};
            const DWORD n = GetFullPathNameW(path.c_str(), 32768, full, nullptr);
            if (n && n < 32768) path = full;
            std::unique_ptr<TomlDocument> doc(new TomlDocument()); std::string error;
            if (!LoadDocument(path, *doc, error)) { ShowError(path, error, doc->ErrorLine()); return nullptr; }
            return MakePanel(path, std::move(doc));
        }
    }
    catch (...) {}
    return nullptr;
}
void WINAPI CloseAnalyseW(const CloseAnalyseInfo* Info)
{
    if (Info && Info->Handle) delete reinterpret_cast<AnalysisContext*>(Info->Handle);
}
void WINAPI ClosePanelW(const ClosePanelInfo* Info)
{
    if (Info && Info->hPanel) delete reinterpret_cast<TomlPanel*>(Info->hPanel);
}
void WINAPI GetOpenPanelInfoW(OpenPanelInfo* Info)
{
    try
    {
        if (!Info || !Info->hPanel) return;
        TomlPanel* p = reinterpret_cast<TomlPanel*>(Info->hPanel);
        p->title = L" TOML: " + BaseName(p->fileName);
        if (!p->currentDir.empty()) p->title += L"\\" + p->currentDir;
        Info->StructSize = sizeof(*Info); Info->Flags = OPIF_ADDDOTS;
        Info->HostFile = p->fileName.c_str(); Info->CurDir = p->currentDir.c_str();
        Info->PanelTitle = p->title.c_str(); Info->PanelModesArray = g_panelModes;
        Info->PanelModesNumber = sizeof(g_panelModes) / sizeof(g_panelModes[0]);
        Info->StartPanelMode = 3; Info->StartSortMode = SM_UNSORTED; Info->StartSortOrder = 0;
    }
    catch (...) {}
}
intptr_t WINAPI GetFindDataW(GetFindDataInfo* Info)
{
    if (!Info || !Info->hPanel) return FALSE;
    Info->PanelItem = nullptr;
    Info->ItemsNumber = 0;
    TomlPanel* p = reinterpret_cast<TomlPanel*>(Info->hPanel);
    PluginPanelItem* items = nullptr;
    size_t allocated = 0;
    try
    {
        const std::vector<TomlPanelItem> data = p->document.Items();
        items = new PluginPanelItem[data.size()]();
        allocated = data.size();
        for (size_t i = 0; i < data.size(); ++i)
        {
            const TomlPanelItem& src = data[i]; PluginPanelItem& dst = items[i];
            dst.FileName = DupWide(PanelNameAt(data, i));
            const wchar_t** cols = new const wchar_t*[2](); dst.CustomColumnData = cols; dst.CustomColumnNumber = 2;
            cols[0] = DupWide(Utf8ToWide(src.type)); cols[1] = DupWide(Utf8ToWide(src.value));
            dst.Description = DupWide(Utf8ToWide(src.description));
            dst.FileAttributes = src.container ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
            dst.FileSize = src.value.size(); dst.UserData.Data = reinterpret_cast<void*>(static_cast<intptr_t>(src.nodeId + 1));
        }
        Info->PanelItem = items; Info->ItemsNumber = data.size(); return TRUE;
    }
    catch (...) { FreeItems(items, allocated); return FALSE; }
}
void WINAPI FreeFindDataW(const FreeFindDataInfo* Info)
{
    if (Info) FreeItems(Info->PanelItem, Info->ItemsNumber);
}
intptr_t WINAPI SetDirectoryW(const SetDirectoryInfo* Info)
{
    try
    {
    if (!Info || !Info->hPanel || !Info->Dir) return FALSE;
    TomlPanel* p = reinterpret_cast<TomlPanel*>(Info->hPanel);
    const std::wstring path(Info->Dir);
    size_t pos = 0;
    if (!path.empty() && (path[0] == L'\\' || path[0] == L'/'))
    {
        p->document.ToRoot();
        p->currentDir.clear();
        pos = 1;
    }
    while (pos < path.size())
    {
        size_t end = path.find_first_of(L"\\/", pos);
        if (end == std::wstring::npos) end = path.size();
        const std::wstring part = path.substr(pos, end - pos);
        pos = end + 1;
        if (part.empty() || part == L".") continue;
        if (part == L"..")
        {
            if (!p->document.Up()) return FALSE;
            const size_t slash = p->currentDir.find_last_of(L"\\");
            p->currentDir = slash == std::wstring::npos ? L"" : p->currentDir.substr(0, slash);
            continue;
        }
        const auto items = p->document.Items();
        bool found = false;
        for (size_t i = 0; i < items.size(); ++i)
        {
            if (PanelNameAt(items, i) == part && items[i].container)
            {
                if (!p->document.Enter(static_cast<int>(i))) return FALSE;
                if (!p->currentDir.empty()) p->currentDir += L"\\";
                p->currentDir += part;
                found = true;
                break;
            }
        }
        if (!found) return FALSE;
    }
    return TRUE;

    }
    catch (...) { return FALSE; }
}
static void CollectSourceRange(const TomlPanel* panel, const TomlTreeNode* node,
    int& firstLine, int& lastLine);

static bool WriteExportFile(const std::wstring& path, const std::string& data)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;

    bool ok = true;
    std::size_t offset = 0;
    while (offset < data.size())
    {
        const DWORD chunk = static_cast<DWORD>(
            (std::min)(data.size() - offset, static_cast<std::size_t>(1024 * 1024)));
        DWORD written = 0;
        if (!WriteFile(h, data.data() + offset, chunk, &written, nullptr) ||
            written != chunk)
        {
            ok = false;
            break;
        }
        offset += written;
    }
    CloseHandle(h);
    if (!ok) DeleteFileW(path.c_str());
    return ok;
}

static std::wstring JoinPath(const std::wstring& dir, const std::wstring& name)
{
    if (dir.empty()) return name;
    if (dir.back() == L'\\' || dir.back() == L'/') return dir + name;
    return dir + L'\\' + name;
}

static void ShowCopyMessage(const std::wstring& text)
{
    if (!g_fpsi.Message) return;
    const wchar_t* lines[] = { L"FarToml", text.c_str() };
    g_fpsi.Message(&PluginGuid, &DialogGuid, FMSG_WARNING | FMSG_MB_OK,
        nullptr, lines, 2, 0);
}

static std::string ExportNodeFragment(TomlPanel* panel,
    const TomlTreeNode* node, const std::wstring& panelName, size_t index)
{
    if (!panel || !node) return std::string();

    if (TomlDocument::IsContainer(node->kind))
    {
        int firstLine = -1;
        int lastLine = -1;
        CollectSourceRange(panel, node, firstLine, lastLine);
        return firstLine >= 0 && lastLine >= firstLine
            ? panel->document.Source().Extract(firstLine, lastLine)
            : std::string();
    }

    if (node->source.record &&
        node->source.record->kind == TomlSourceRecord::Assignment &&
        node->source.record->fullPath == node->path &&
        node->source.editFirstLine >= 0 &&
        node->source.editLastLine >= node->source.editFirstLine)
    {
        return panel->document.Source().Extract(
            node->source.editFirstLine, node->source.editLastLine);
    }

    // Array elements have no independent assignment. Give each one a unique
    // valid TOML key so several selected elements can coexist in one file.
    std::string key = "item_" + std::to_string(index + 1);
    std::string value = node->value;
    std::string result = key + " = " + value + "\n";
    return result;
}

static bool SamePath(const std::wstring& a, const std::wstring& b)
{
    wchar_t fullA[32768]{}, fullB[32768]{};
    const DWORD na = GetFullPathNameW(a.c_str(), 32768, fullA, nullptr);
    const DWORD nb = GetFullPathNameW(b.c_str(), 32768, fullB, nullptr);
    return na > 0 && na < 32768 && nb > 0 && nb < 32768 &&
        _wcsicmp(fullA, fullB) == 0;
}

// F5: export selected entries into one TOML file.
// Returns TRUE on success, FALSE on failure or cancellation.
static intptr_t CopySelection(TomlPanel* panel, GetFilesInfo* Info,
    const std::wstring& destDir)
{
    std::vector<const TomlTreeNode*> nodes;
    nodes.reserve(Info->ItemsNumber);

    for (size_t i = 0; i < Info->ItemsNumber; ++i)
    {
        const intptr_t raw = reinterpret_cast<intptr_t>(
            Info->PanelItem[i].UserData.Data);
        if (raw <= 0) return FALSE;
        const TomlTreeNode* node =
            panel->document.Tree().Get(static_cast<int>(raw - 1));
        if (!node) return FALSE;
        nodes.push_back(node);
    }
    if (nodes.empty()) return FALSE;

    const bool multiple = nodes.size() > 1;
    std::wstring defaultName = multiple
        ? L"selection.toml"
        : (Info->PanelItem[0].FileName
            ? FileStem(Info->PanelItem[0].FileName) : SafeName(nodes[0]->key)) + L".toml";
    std::wstring target = JoinPath(destDir, defaultName);
    const bool silent = (Info->OpMode & OPM_SILENT) != 0;

    if (!silent)
    {
        if (!g_fpsi.InputBox) return FALSE;
        const std::wstring prompt = multiple
            ? L"Copy " + std::to_wstring(nodes.size()) + L" items to:"
            : L"Copy \"" + (Info->PanelItem[0].FileName
                ? std::wstring(Info->PanelItem[0].FileName) : defaultName) + L"\" to:";
        std::vector<wchar_t> buffer(4096);
        if (!g_fpsi.InputBox(&PluginGuid, &CopyDialogGuid,
            L"Copy", prompt.c_str(), L"Copy",
            target.c_str(), buffer.data(), buffer.size(), nullptr,
            FIB_BUTTONS | FIB_NOUSELASTHISTORY | FIB_EDITPATH))
            return FALSE;

        target = buffer.data();
        const size_t first = target.find_first_not_of(L" \t");
        const size_t last = target.find_last_not_of(L" \t");
        target = first == std::wstring::npos
            ? std::wstring() : target.substr(first, last - first + 1);
        if (target.size() >= 2 && target.front() == L'"' && target.back() == L'"')
            target = target.substr(1, target.size() - 2);
        if (target.empty()) return FALSE;
    }

    const bool rooted = target[0] == L'\\' || target[0] == L'/' ||
        (target.size() >= 2 && target[1] == L':');
    if (!rooted) target = JoinPath(destDir, target);

    const bool wantsDirectory = target.back() == L'\\' || target.back() == L'/';
    wchar_t full[32768]{};
    const DWORD fullLen = GetFullPathNameW(target.c_str(), 32768, full, nullptr);
    if (fullLen > 0 && fullLen < 32768) target = full;

    DWORD attributes = GetFileAttributesW(target.c_str());
    if (wantsDirectory || (attributes != INVALID_FILE_ATTRIBUTES &&
        (attributes & FILE_ATTRIBUTE_DIRECTORY)))
    {
        target = JoinPath(target, defaultName);
        attributes = GetFileAttributesW(target.c_str());
    }

    if (SamePath(panel->fileName, target))
    {
        ShowCopyMessage(L"Cannot overwrite the TOML file being browsed");
        return FALSE;
    }

    if (!silent && attributes != INVALID_FILE_ATTRIBUTES)
    {
        const wchar_t* lines[] = {
            L"Copy", L"File already exists:", target.c_str(), L"Overwrite?"
        };
        if (!g_fpsi.Message) return FALSE;
        const intptr_t answer = g_fpsi.Message(&PluginGuid, &DialogGuid,
            FMSG_WARNING | FMSG_MB_YESNO, nullptr, lines, 4, 0);
        if (answer != 0) return FALSE;
    }

    std::string output;
    for (size_t i = 0; i < nodes.size(); ++i)
    {
        std::string fragment = ExportNodeFragment(
            panel, nodes[i],
            Info->PanelItem[i].FileName ? Info->PanelItem[i].FileName : L"",
            i);
        if (fragment.empty())
        {
            ShowCopyMessage(L"Cannot extract the selected TOML item");
            return FALSE;
        }
        if (!output.empty() && output.back() != '\n') output += '\n';
        if (!output.empty()) output += '\n';
        output += fragment;
        if (output.back() != '\n') output += '\n';
    }

    if (!WriteExportFile(target, output))
    {
        ShowCopyMessage(L"Cannot write file: " + target);
        return FALSE;
    }
    return TRUE;
}

intptr_t WINAPI GetFilesW(GetFilesInfo* Info)
{
    try
    {
        if (!Info || !Info->hPanel || !Info->PanelItem || Info->ItemsNumber == 0)
            return FALSE;

        TomlPanel* panel = reinterpret_cast<TomlPanel*>(Info->hPanel);
        std::wstring destDir = Info->DestPath ? Info->DestPath : L"";
        if (destDir.empty())
        {
            wchar_t current[MAX_PATH * 4]{};
            const DWORD length = GetCurrentDirectoryW(
                static_cast<DWORD>(sizeof(current) / sizeof(current[0])), current);
            if (length == 0 || length >= sizeof(current) / sizeof(current[0]))
                return FALSE;
            destDir = current;
        }

        if (Info->OpMode & (OPM_VIEW | OPM_QUICKVIEW | OPM_EDIT))
        {
            bool allOk = true;
            for (size_t i = 0; i < Info->ItemsNumber; ++i)
            {
                const PluginPanelItem& item = Info->PanelItem[i];
                const intptr_t raw = reinterpret_cast<intptr_t>(item.UserData.Data);
                const TomlTreeNode* node = raw > 0
                    ? panel->document.Tree().Get(static_cast<int>(raw - 1))
                    : nullptr;
                if (!node) { allOk = false; continue; }

                const std::string fragment = ExportNodeFragment(
                    panel, node, item.FileName ? item.FileName : L"", i);
                if (fragment.empty()) { allOk = false; continue; }

                const std::wstring name = item.FileName
                    ? std::wstring(item.FileName) + L".toml"
                    : L"export.toml";
                if (!WriteExportFile(JoinPath(destDir, name), fragment))
                    allOk = false;
            }
            return allOk ? TRUE : FALSE;
        }

        return CopySelection(panel, Info, destDir);
    }
    catch (...) { return FALSE; }
}
static bool WriteBytes(const std::wstring& path, const std::string& data)
{
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok = data.empty() || WriteFile(h, data.data(),
        static_cast<DWORD>(data.size()), &written, nullptr);
    CloseHandle(h);
    return ok && written == data.size();
}

static bool MakeTempToml(const std::string& text, std::wstring& placeholder,
    std::wstring& tomlFile)
{
    wchar_t tempDir[MAX_PATH + 1]{};
    wchar_t tempFile[MAX_PATH + 1]{};
    if (!GetTempPathW(MAX_PATH, tempDir) ||
        !GetTempFileNameW(tempDir, L"ftv", 0, tempFile))
        return false;

    placeholder = tempFile;
    tomlFile = placeholder;
    if (tomlFile.size() >= 4 &&
        lstrcmpiW(tomlFile.c_str() + tomlFile.size() - 4, L".tmp") == 0)
        tomlFile.resize(tomlFile.size() - 4);
    tomlFile += L".toml";

    if (!WriteBytes(tomlFile, text))
    {
        DeleteFileW(placeholder.c_str());
        return false;
    }
    return true;
}

static void CollectSourceRange(const TomlPanel* panel, const TomlTreeNode* node,
    int& firstLine, int& lastLine)
{
    if (!panel || !node) return;
    if (node->source.editFirstLine >= 0 &&
        node->source.editLastLine >= node->source.editFirstLine)
    {
        if (firstLine < 0 || node->source.editFirstLine < firstLine)
            firstLine = node->source.editFirstLine;
        if (node->source.editLastLine > lastLine)
            lastLine = node->source.editLastLine;
    }
    for (int childId : node->children)
        CollectSourceRange(panel, panel->document.Tree().Get(childId),
            firstLine, lastLine);
}

static bool ShowTomlFragment(TomlPanel* panel, const TomlTreeNode* node)
{
    if (!panel || !node || !g_fpsi.Viewer) return false;

    std::string fragment;
    if (node->kind == TomlTreeNode::Root)
        fragment = panel->document.Source().text;
    else
    {
        int firstLine = -1;
        int lastLine = -1;
        CollectSourceRange(panel, node, firstLine, lastLine);
        if (firstLine >= 0 && lastLine >= firstLine)
            fragment = panel->document.Source().Extract(firstLine, lastLine);
    }

    if (fragment.empty()) return false;

    std::wstring placeholder, tomlFile;
    if (!MakeTempToml(fragment, placeholder, tomlFile)) return false;

    std::wstring title = Utf8ToWide(node->path);
    if (title.empty()) title = BaseName(panel->fileName);
    g_fpsi.Viewer(tomlFile.c_str(), title.c_str(), -1, -1, -1, -1,
        VF_DISABLEHISTORY, CP_UTF8);

    DeleteFileW(tomlFile.c_str());
    DeleteFileW(placeholder.c_str());
    return true;
}

static bool ShowPluginHelp()
{
    if (!g_fpsi.ShowHelp) return false;

    wchar_t modulePath[MAX_PATH * 4]{};
    const DWORD length = g_module
        ? GetModuleFileNameW(g_module, modulePath,
            static_cast<DWORD>(sizeof(modulePath) / sizeof(modulePath[0])))
        : 0;
    std::wstring helpFile;
    if (length && length < sizeof(modulePath) / sizeof(modulePath[0]))
    {
        helpFile.assign(modulePath, length);
        const size_t slash = helpFile.find_last_of(L"\\/");
        if (slash != std::wstring::npos) helpFile.resize(slash + 1);
        else helpFile.clear();
    }
    else if (g_fpsi.ModuleName)
    {
        helpFile = g_fpsi.ModuleName;
        const size_t slash = helpFile.find_last_of(L"\\/");
        if (slash != std::wstring::npos) helpFile.resize(slash + 1);
        else helpFile.clear();
    }
    helpFile += L"FarTomlRus.hlf";
    return g_fpsi.ShowHelp(helpFile.c_str(), nullptr, FHELP_CUSTOMFILE) != FALSE;
}

static const TomlTreeNode* CurrentPanelNode(TomlPanel* panel, HANDLE hPanel,
    bool& isParent)
{
    isParent = false;
    if (!panel || !g_fpsi.PanelControl) return nullptr;

    const intptr_t bytes = g_fpsi.PanelControl(
        hPanel, FCTL_GETCURRENTPANELITEM, 0, nullptr);
    if (bytes < static_cast<intptr_t>(sizeof(PluginPanelItem))) return nullptr;

    std::vector<unsigned char> buffer(static_cast<size_t>(bytes));
    FarGetPluginPanelItem request{};
    request.StructSize = sizeof(request);
    request.Size = buffer.size();
    request.Item = reinterpret_cast<PluginPanelItem*>(buffer.data());
    if (!g_fpsi.PanelControl(hPanel, FCTL_GETCURRENTPANELITEM, 0, &request))
        return nullptr;

    const PluginPanelItem* item = request.Item;
    if (!item->UserData.Data)
    {
        if (item->FileName && std::wcscmp(item->FileName, L"..") == 0)
        {
            isParent = true;
            return panel->document.Tree().Get(panel->document.CurrentNode());
        }
        return nullptr;
    }

    const intptr_t id = reinterpret_cast<intptr_t>(item->UserData.Data) - 1;
    return id >= 0 ? panel->document.Tree().Get(static_cast<int>(id)) : nullptr;
}

intptr_t WINAPI ProcessPanelInputW(const ProcessPanelInputInfo* Info)
{
    if (!Info || !Info->hPanel || Info->Rec.EventType != KEY_EVENT ||
        !Info->Rec.Event.KeyEvent.bKeyDown)
        return FALSE;

    const WORD key = Info->Rec.Event.KeyEvent.wVirtualKeyCode;
    const DWORD modifiers = LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED |
        LEFT_ALT_PRESSED | RIGHT_ALT_PRESSED | SHIFT_PRESSED;
    if (Info->Rec.Event.KeyEvent.dwControlKeyState & modifiers)
        return FALSE;

    if (key == VK_F1)
        return ShowPluginHelp() ? TRUE : FALSE;

    try
    {
        TomlPanel* panel = reinterpret_cast<TomlPanel*>(Info->hPanel);

        if (key == VK_F4)
        {
            if (!g_fpsi.Editor) return FALSE;

            bool isParent = false;
            const TomlTreeNode* node = CurrentPanelNode(panel, Info->hPanel, isParent);
            if (!node) return FALSE;

            int startLine = 0;
            if (!isParent)
            {
                if (node->source.editFirstLine >= 0)
                    startLine = node->source.editFirstLine;
                else if (node->source.codeFirstLine >= 0)
                    startLine = node->source.codeFirstLine;
            }

            const intptr_t editorResult = g_fpsi.Editor(
                panel->fileName.c_str(), L"FarToml - TOML",
                -1, -1, -1, -1, EF_NONE, startLine, 0, CP_UTF8);
            if (editorResult == EEC_OPEN_ERROR) return FALSE;

            const std::wstring oldDir = panel->currentDir;
            TomlDocument updated;
            std::string error;
            if (!LoadDocument(panel->fileName, updated, error))
            {
                ShowError(panel->fileName, error, updated.ErrorLine());
                return TRUE;
            }

            panel->document = std::move(updated);
            panel->currentDir.clear();
            if (!oldDir.empty())
            {
                const std::wstring dir = L"\\" + oldDir;
                SetDirectoryInfo setDir{};
                setDir.StructSize = sizeof(setDir);
                setDir.hPanel = Info->hPanel;
                setDir.Dir = dir.c_str();
                if (!SetDirectoryW(&setDir))
                {
                    panel->document.ToRoot();
                    panel->currentDir.clear();
                }
            }

            if (g_fpsi.PanelControl)
            {
                g_fpsi.PanelControl(Info->hPanel, FCTL_UPDATEPANEL, 1, nullptr);
                g_fpsi.PanelControl(Info->hPanel, FCTL_REDRAWPANEL, 0, nullptr);
            }
            return TRUE;
        }

        if (key != VK_F3) return FALSE;
        bool isParent = false;
        const TomlTreeNode* node = CurrentPanelNode(panel, Info->hPanel, isParent);
        if (!node) return FALSE;

        // F3 on a directory shows that directory; F3 on ".." shows
        // the current directory. Scalar values use FAR's normal viewer path.
        if (!isParent && !TomlDocument::IsContainer(node->kind))
            return FALSE;

        return ShowTomlFragment(panel, node) ? TRUE : FALSE;
    }
    catch (...) { return FALSE; }
}
intptr_t WINAPI CompareW(const CompareInfo*) { return -2; }

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) g_module = instance;
    return TRUE;
}
}
