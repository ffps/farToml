// FarToml - parser-to-source binding helpers.
// This header is independent of toml11 and FAR SDK.
#pragma once

#include "tomlindex.h"
#include <cstddef>
#include <string>

struct TomlNodeSource
{
    const TomlSourceRecord* record = nullptr;
    TomlSourceRecord::Kind kind = TomlSourceRecord::Assignment;
    std::size_t begin = 0;
    std::size_t end = 0;
    int codeFirstLine = -1;
    int codeLastLine = -1;
    int editFirstLine = -1;
    int editLastLine = -1;
    std::string description;

    bool IsValid() const { return record != nullptr; }
};

struct TomlSourceBinder
{
    const TomlSourceIndex* index = nullptr;
    TomlDoc* doc = nullptr;

    TomlSourceBinder(const TomlSourceIndex& sourceIndex, TomlDoc& sourceDoc)
        : index(&sourceIndex), doc(&sourceDoc) {}

    // Bind a toml11 source_location. toml11 line numbers are one-based.
    TomlNodeSource AtLocation(int firstLine, int firstColumn = 0)
    {
        if (!index || !doc) return TomlNodeSource();
        return Make(index->FindRecordAtLocation(firstLine, firstColumn));
    }

    // Bind a toml11 value directly without including toml11 headers here.
    // toml11 4.4.0 exposes first_line_number() and first_column_number().
    template<class TomlValue>
    TomlNodeSource Value(const TomlValue& value)
    {
        const auto location = value.location();
        return AtLocation(static_cast<int>(location.first_line_number()),
                          static_cast<int>(location.first_column_number()));
    }

    // Bind an assignment by its source spelling.
    TomlNodeSource Assignment(const std::string& rawFullPath)
    {
        if (!index || !doc) return TomlNodeSource();
        return Make(index->FindAssignment(rawFullPath));
    }

    // Bind a table/AoT header to its complete physical block.
    TomlNodeSource HeaderAtLocation(int firstLine)
    {
        if (!index || !doc || firstLine < 1) return TomlNodeSource();
        const int line = firstLine - 1;
        for (const auto& record : index->records)
        {
            if (record.kind != TomlSourceRecord::Assignment && record.firstLine == line)
                return Make(&record);
        }
        return TomlNodeSource();
    }

private:
    TomlNodeSource Make(const TomlSourceRecord* record)
    {
        TomlNodeSource result;
        if (!record || !doc) return result;
        result.record = record;
        result.kind = record->kind;
        result.begin = record->begin;
        result.end = record->end;
        result.codeFirstLine = record->firstLine;
        result.codeLastLine = record->lastLine;

        int last = record->lastLine;
        if (record->kind != TomlSourceRecord::Assignment && record->blockEndLine >= record->firstLine)
            last = record->blockEndLine;
        result.editFirstLine = doc->LeadingStart(record->firstLine);
        result.editLastLine = last;
        result.description = doc->Describe(record->firstLine, true);
        return result;
    }
};
