// FarToml - lexical index of TOML source records.
// This header is independent of Windows, FAR SDK and toml11.
#pragma once

#include "tomldoc.h"
#include <cstddef>
#include <string>
#include <vector>

struct TomlSourceRecord
{
    enum Kind { Assignment, TableHeader, ArrayTableHeader };
    Kind kind = Assignment;
    std::string key;       // Raw key spelling, including dotted/quoted segments.
    std::string tablePath; // Raw path from a table header.
    std::string fullPath;  // tablePath + key for assignments.
    std::size_t begin = 0;
    std::size_t end = 0;   // Exclusive byte offset.
    int firstLine = 0;     // Zero-based, code line (leading comments excluded).
    int lastLine = 0;      // Zero-based, inclusive.
    int blockEndLine = -1; // Header's physical block end; -1 for assignments.
};

struct TomlSourceIndex
{
    std::vector<TomlSourceRecord> records;
    bool complete = true;
    std::string problem;

    bool Build(const TomlDoc& doc)
    {
        records.clear();
        complete = true;
        problem.clear();
        const std::string& s = doc.text;
        std::string currentTable;
        std::size_t pos = 0;

        while (pos < s.size())
        {
            std::size_t lineStart = pos;
            std::size_t p = pos;
            while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r')) ++p;
            if (p >= s.size()) break;
            if (s[p] == '\n') { pos = p + 1; continue; }
            if (s[p] == '#')
            {
                const std::size_t nl = s.find('\n', p);
                pos = nl == std::string::npos ? s.size() : nl + 1;
                continue;
            }

            const std::size_t begin = p;
            std::size_t end = p;
            int square = 0, curly = 0;
            char quote = 0;
            bool multiline = false;
            bool escaped = false;
            bool malformed = false;

            while (end < s.size())
            {
                const char c = s[end];
                if (quote)
                {
                    if (quote == '"' && !multiline && escaped) { escaped = false; ++end; continue; }
                    if (quote == '"' && c == '\\') { escaped = true; ++end; continue; }
                    if (c == quote)
                    {
                        if (multiline)
                        {
                            if (end + 2 < s.size() && s[end + 1] == quote && s[end + 2] == quote)
                            {
                                const char q = quote;
                                quote = 0; multiline = false;
                                while (end < s.size() && s[end] == q) ++end;
                                continue;
                            }
                        }
                        else { quote = 0; ++end; continue; }
                    }
                    ++end;
                    continue;
                }

                if (c == '#')
                {
                    const std::size_t nl = s.find('\n', end);
                    end = nl == std::string::npos ? s.size() : nl;
                    if (end < s.size() && square == 0 && curly == 0) break;
                    continue;
                }
                if ((c == '"' || c == '\'') )
                {
                    quote = c;
                    multiline = end + 2 < s.size() && s[end + 1] == c && s[end + 2] == c;
                    end += multiline ? 3 : 1;
                    continue;
                }
                if (c == '[') ++square;
                else if (c == ']') { if (square == 0) malformed = true; else --square; }
                else if (c == '{') ++curly;
                else if (c == '}') { if (curly == 0) malformed = true; else --curly; }
                if (c == '\n' && square == 0 && curly == 0)
                {
                    ++end;
                    break;
                }
                ++end;
            }

            if (quote || square != 0 || curly != 0) malformed = true;
            if (malformed)
            {
                complete = false;
                if (problem.empty()) problem = "Unterminated string or unbalanced TOML delimiter";
            }

            std::size_t codeEnd = end;
            while (codeEnd > begin && (s[codeEnd - 1] == '\n' || s[codeEnd - 1] == '\r' || s[codeEnd - 1] == ' ' || s[codeEnd - 1] == '\t')) --codeEnd;
            if (codeEnd > begin)
            {
                TomlSourceRecord r;
                r.begin = lineStart;
                r.end = end;
                r.firstLine = CountLine(s, lineStart);
                r.lastLine = CountLine(s, codeEnd - 1);

                std::size_t first = begin;
                if (s[first] == '[')
                {
                    const bool aot = first + 1 < codeEnd && s[first + 1] == '[';
                    std::size_t close = codeEnd;
                    if (aot)
                    {
                        close = s.rfind("]]", codeEnd - 1);
                        if (close == std::string::npos || close < first + 2) malformed = true;
                        else { r.kind = TomlSourceRecord::ArrayTableHeader; r.tablePath = Trim(s.substr(first + 2, close - first - 2)); }
                    }
                    else
                    {
                        close = s.rfind(']', codeEnd - 1);
                        if (close == std::string::npos || close <= first) malformed = true;
                        else { r.kind = TomlSourceRecord::TableHeader; r.tablePath = Trim(s.substr(first + 1, close - first - 1)); }
                    }
                    if (!malformed) currentTable = r.tablePath;
                }
                else
                {
                    const std::size_t eq = FindEquals(s, begin, codeEnd);
                    if (eq == std::string::npos)
                    {
                        complete = false;
                        if (problem.empty()) problem = "Unable to locate assignment delimiter";
                    }
                    else
                    {
                        r.kind = TomlSourceRecord::Assignment;
                        r.key = Trim(s.substr(begin, eq - begin));
                        r.fullPath = currentTable.empty() ? r.key : currentTable + "." + r.key;
                    }
                }
                records.push_back(std::move(r));
            }
            pos = end > pos ? end : pos + 1;
        }

        for (std::size_t i = 0; i < records.size(); ++i)
        {
            if (records[i].kind == TomlSourceRecord::Assignment) continue;
            int blockEnd = doc.LineCount() - 1;
            if (!doc.text.empty() && doc.text.back() == '\n') --blockEnd;
            for (std::size_t j = i + 1; j < records.size(); ++j)
            {
                if (records[j].kind == TomlSourceRecord::Assignment) continue;
                if (records[i].kind == TomlSourceRecord::ArrayTableHeader &&
                    IsDescendantPath(records[i].tablePath, records[j].tablePath))
                    continue;
                blockEnd = records[j].firstLine - 1;
                break;
            }
            records[i].blockEndLine = blockEnd;
        }
        return complete;
    }

    const TomlSourceRecord* FindAssignment(const std::string& fullPath) const
    {
        for (const auto& r : records)
            if (r.kind == TomlSourceRecord::Assignment && r.fullPath == fullPath) return &r;
        return nullptr;
    }

    // toml11 source_location uses one-based line numbers. Column is accepted
    // for call-site compatibility; record matching is line-based because a
    // value token may start after a quoted or dotted key on the same line.
    const TomlSourceRecord* FindRecordAtLocation(int line, int column = 0) const
    {
        (void)column;
        if (line < 1) return nullptr;
        const int zeroBased = line - 1;
        for (const auto& r : records)
            if (r.kind == TomlSourceRecord::Assignment &&
                zeroBased >= r.firstLine && zeroBased <= r.lastLine)
                return &r;
        for (const auto& r : records)
            if (r.kind != TomlSourceRecord::Assignment && r.firstLine == zeroBased)
                return &r;
        return nullptr;
    }

    static int CountLine(const std::string& s, std::size_t offset)
    {
        int line = 0;
        for (std::size_t i = 0; i < offset && i < s.size(); ++i) if (s[i] == '\n') ++line;
        return line;
    }

    static std::string Trim(const std::string& s)
    {
        std::size_t a = 0, b = s.size();
        while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
        while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
        return s.substr(a, b - a);
    }

private:
    static bool IsDescendantPath(const std::string& parent, const std::string& child)
    {
        return child.size() > parent.size() &&
            child.compare(0, parent.size(), parent) == 0 &&
            child[parent.size()] == '.';
    }

    static std::size_t FindEquals(const std::string& s, std::size_t a, std::size_t b)
    {
        char quote = 0;
        bool multi = false, escape = false;
        int square = 0, curly = 0;
        for (std::size_t i = a; i < b; ++i)
        {
            const char c = s[i];
            if (quote)
            {
                if (quote == '"' && escape) { escape = false; continue; }
                if (quote == '"' && c == '\\') { escape = true; continue; }
                if (c == quote)
                {
                    if (multi && i + 2 < b && s[i + 1] == quote && s[i + 2] == quote)
                    {
                        const char q = quote;
                        quote = 0; multi = false;
                        while (i + 1 < b && s[i + 1] == q) ++i;
                    }
                    else if (!multi) quote = 0;
                }
                continue;
            }
            if (c == '"' || c == '\'') { quote = c; multi = i + 2 < b && s[i + 1] == c && s[i + 2] == c; if (multi) i += 2; continue; }
            if (c == '[') ++square; else if (c == ']') --square;
            else if (c == '{') ++curly; else if (c == '}') --curly;
            else if (c == '=' && square == 0 && curly == 0) return i;
        }
        return std::string::npos;
    }
};
