// FarToml - original TOML source text helpers.
// This header is independent of Windows, FAR SDK and the TOML parser.
// Source files are UTF-8; this implementation is ASCII-only.

#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

struct TomlDoc
{
    std::string text;                               // UTF-8, without BOM
    std::vector<std::size_t> starts;                // byte offset of each line
    std::unordered_map<int, std::string> trailing;  // comment after TOML code
    std::unordered_map<int, std::string> own;       // full-line comments
    std::unordered_set<int> claimedLeading;
    std::unordered_set<int> claimedTrailing;
    int encoding = 0;                               // 0 - UTF-8, 1 - UTF-8 BOM
    std::string eol = "\n";

    void Init(std::string source)
    {
        encoding = 0;
        if (source.size() >= 3 &&
            static_cast<unsigned char>(source[0]) == 0xEF &&
            static_cast<unsigned char>(source[1]) == 0xBB &&
            static_cast<unsigned char>(source[2]) == 0xBF)
        {
            source.erase(0, 3);
            encoding = 1;
        }

        text = std::move(source);
        starts.clear();
        starts.push_back(0);
        for (std::size_t i = 0; i < text.size(); ++i)
            if (text[i] == '\n') starts.push_back(i + 1);

        eol = text.find("\r\n") != std::string::npos ? "\r\n" : "\n";
        trailing.clear();
        own.clear();
        claimedLeading.clear();
        claimedTrailing.clear();
        ScanComments();
    }

    int LineCount() const { return static_cast<int>(starts.size()); }

    std::string Line(int index) const
    {
        if (index < 0 || index >= LineCount()) return std::string();
        const std::size_t begin = starts[static_cast<std::size_t>(index)];
        std::size_t end = index + 1 < LineCount()
            ? starts[static_cast<std::size_t>(index + 1)] - 1 : text.size();
        if (end > begin && text[end - 1] == '\r') --end;
        return text.substr(begin, end - begin);
    }

    static bool IsBlankText(const std::string& value)
    {
        return value.find_first_not_of(" \t") == std::string::npos;
    }

    int LeadingStart(int line) const
    {
        if (line < 0 || line >= LineCount()) return line;
        int first = line;
        while (first > 0 && own.find(first - 1) != own.end()) --first;
        return first;
    }

    std::string Describe(int line, bool allowTrailing = true)
    {
        std::string result;
        if (line < 0 || line >= LineCount()) return result;

        if (!claimedLeading.count(line))
        {
            const int first = LeadingStart(line);
            if (first < line)
            {
                claimedLeading.insert(line);
                for (int i = first; i < line; ++i)
                {
                    const auto it = own.find(i);
                    if (it != own.end()) Append(result, it->second);
                }
            }
        }

        if (allowTrailing && !claimedTrailing.count(line))
        {
            const auto it = trailing.find(line);
            if (it != trailing.end())
            {
                claimedTrailing.insert(line);
                Append(result, it->second);
            }
        }
        return result;
    }

    // Extract complete source lines. No indentation is added or removed.
    std::string Extract(int firstLine, int lastLine) const
    {
        if (firstLine < 0 || lastLine < firstLine || lastLine >= LineCount())
            return std::string();
        const std::size_t begin = starts[static_cast<std::size_t>(firstLine)];
        const std::size_t end = lastLine + 1 < LineCount()
            ? starts[static_cast<std::size_t>(lastLine + 1)] : text.size();
        return text.substr(begin, end - begin);
    }

    // Replace complete source lines. `edited` is inserted verbatim; TOML has
    // no indentation-rewriting rules. The original file outside the range is
    // preserved byte for byte. `firstLine` should include leading comments.
    bool Splice(int firstLine, int lastLine, const std::string& edited,
                std::string& result, std::string& problem) const
    {
        if (firstLine < 0 || lastLine < firstLine || lastLine >= LineCount())
        {
            problem = "The source range is invalid";
            return false;
        }

        const std::size_t begin = starts[static_cast<std::size_t>(firstLine)];
        const std::size_t end = lastLine + 1 < LineCount()
            ? starts[static_cast<std::size_t>(lastLine + 1)] : text.size();

        std::string replacement = edited;
        const bool hasFollowingText = end < text.size();
        const bool originalRangeHadFinalEol = end > begin && text[end - 1] == '\n';
        if (!replacement.empty() && replacement.back() != '\n' &&
            (hasFollowingText || originalRangeHadFinalEol))
            replacement += eol;

        result.assign(text, 0, begin);
        result += replacement;
        result.append(text, end, std::string::npos);
        return true;
    }

    static std::vector<std::string> SplitLines(const std::string& value)
    {
        std::vector<std::string> result;
        std::size_t pos = 0;
        while (pos < value.size())
        {
            const std::size_t nl = value.find('\n', pos);
            const std::size_t end = nl == std::string::npos ? value.size() : nl;
            std::size_t stop = end;
            if (stop > pos && value[stop - 1] == '\r') --stop;
            result.push_back(value.substr(pos, stop - pos));
            if (nl == std::string::npos) break;
            pos = nl + 1;
        }
        if (value.empty()) return result;
        return result;
    }

    // Restore the original UTF-8 BOM when exporting the complete document.
    std::string WithBom() const
    {
        return encoding == 1 ? std::string("\xEF\xBB\xBF", 3) + text : text;
    }

private:
    static void Append(std::string& target, const std::string& part)
    {
        if (part.empty()) return;
        if (!target.empty()) target += ' ';
        target += part;
    }

    static std::string CleanComment(const std::string& raw)
    {
        std::size_t first = 0;
        while (first < raw.size() && (raw[first] == ' ' || raw[first] == '\t')) ++first;
        std::size_t last = raw.size();
        while (last > first && (raw[last - 1] == ' ' || raw[last - 1] == '\t' || raw[last - 1] == '\r')) --last;
        return raw.substr(first, last - first);
    }

    // TOML basic/literal and multiline strings. A quote run of 3 closes a
    // multiline string; escaped quotes are skipped only in basic strings.
    void ScanComments()
    {
        enum QuoteMode { None, Basic, Literal, MultiBasic, MultiLiteral };
        QuoteMode mode = None;
        const int count = LineCount();

        for (int line = 0; line < count; ++line)
        {
            const std::string s = Line(line);
            bool hasCode = false;
            std::size_t i = 0;

            while (i < s.size())
            {
                const char c = s[i];
                if (mode == MultiBasic || mode == MultiLiteral)
                {
                    const char q = mode == MultiBasic ? '"' : '\'';
                    if (c == q && i + 2 < s.size() && s[i + 1] == q && s[i + 2] == q)
                    {
                        mode = None;
                        while (i < s.size() && s[i] == q) ++i;
                    }
                    else if (mode == MultiBasic && c == '\\' && i + 1 < s.size()) i += 2;
                    else ++i;
                    hasCode = true;
                    continue;
                }
                if (mode == Basic)
                {
                    if (c == '\\' && i + 1 < s.size()) i += 2;
                    else if (c == '"') { mode = None; ++i; }
                    else ++i;
                    hasCode = true;
                    continue;
                }
                if (mode == Literal)
                {
                    if (c == '\'') { mode = None; ++i; }
                    else ++i;
                    hasCode = true;
                    continue;
                }

                if (c == '#')
                {
                    const std::string comment = CleanComment(s.substr(i + 1));
                    if (hasCode) trailing[line] = comment;
                    else own[line] = comment;
                    break;
                }
                if (c == '"')
                {
                    if (i + 2 < s.size() && s[i + 1] == '"' && s[i + 2] == '"')
                    { mode = MultiBasic; i += 3; }
                    else { mode = Basic; ++i; }
                    hasCode = true;
                    continue;
                }
                if (c == '\'')
                {
                    if (i + 2 < s.size() && s[i + 1] == '\'' && s[i + 2] == '\'')
                    { mode = MultiLiteral; i += 3; }
                    else { mode = Literal; ++i; }
                    hasCode = true;
                    continue;
                }
                if (c != ' ' && c != '\t') hasCode = true;
                ++i;
            }
        }
    }
};
