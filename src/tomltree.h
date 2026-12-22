// FarToml - parser-independent structural TOML tree.
// The validated TOML parser remains authoritative for syntax and values.
#pragma once

#include "tomlbind.h"
#include <cctype>
#include <cstddef>
#include <string>
#include <vector>

struct TomlTreeNode
{
    enum Kind
    {
        Root, Table, ArrayTable, Array, InlineTable,
        String, Integer, Float, Boolean, Date, Time, DateTime, Unknown
    };

    Kind kind = Unknown;
    std::string key;
    std::string path;
    std::string value;
    std::string description;
    int parent = -1;
    std::vector<int> children;
    TomlNodeSource source;
    std::size_t arrayIndex = 0;
};

struct TomlTree
{
    std::vector<TomlTreeNode> nodes;
    std::string problem;

    void Clear()
    {
        nodes.clear();
        problem.clear();
    }

    void ClearNodesOnly() { nodes.clear(); }

    const TomlTreeNode* Get(int id) const
    {
        return id >= 0 && static_cast<std::size_t>(id) < nodes.size() ? &nodes[static_cast<std::size_t>(id)] : nullptr;
    }

    TomlTreeNode* Get(int id)
    {
        return id >= 0 && static_cast<std::size_t>(id) < nodes.size() ? &nodes[static_cast<std::size_t>(id)] : nullptr;
    }
};

struct TomlTreeBuilder
{
    bool Build(const TomlDoc& doc, const TomlSourceIndex& index, TomlTree& tree)
    {
        tree.Clear();
        if (!index.complete)
        {
            tree.problem = index.problem.empty() ? "Source index is incomplete" : index.problem;
            return false;
        }

        tree.nodes.push_back(TomlTreeNode());
        tree.nodes[0].kind = TomlTreeNode::Root;
        TomlSourceBinder binder(index, const_cast<TomlDoc&>(doc));
        int currentTable = 0;

        for (const auto& record : index.records)
        {
            if (record.kind == TomlSourceRecord::TableHeader ||
                record.kind == TomlSourceRecord::ArrayTableHeader)
            {
                const std::vector<std::string> parts = SplitPath(record.tablePath);
                if (parts.empty()) return Fail(tree, "Empty table path");
                const bool arrayTable = record.kind == TomlSourceRecord::ArrayTableHeader;
                int parent = 0;
                for (std::size_t i = 0; i + 1 < parts.size(); ++i)
                    parent = ResolveTable(tree, parent, parts[i]);
                const std::string& key = parts.back();
                int node = arrayTable ? -1 : FindChild(tree, parent, key, TomlTreeNode::Table);
                if (node < 0)
                {
                    TomlTreeNode n;
                    n.kind = arrayTable ? TomlTreeNode::ArrayTable : TomlTreeNode::Table;
                    n.key = key;
                    n.parent = parent;
                    n.path = ChildPath(tree, parent, key);
                    n.source = binder.HeaderAtLocation(record.firstLine + 1);
                    n.description = n.source.description;
                    if (arrayTable) n.arrayIndex = CountChildren(tree, parent, key, TomlTreeNode::ArrayTable);
                    node = Add(tree, parent, n);
                }
                currentTable = node;
                continue;
            }

            const std::vector<std::string> parts = SplitPath(record.key);
            if (parts.empty()) return Fail(tree, "Empty assignment key");
            int parent = currentTable;
            for (std::size_t i = 0; i + 1 < parts.size(); ++i)
                parent = ResolveTable(tree, parent, parts[i]);

            const std::string& key = parts.back();
            if (FindChildAny(tree, parent, key) >= 0)
                return Fail(tree, "Duplicate tree key: " + record.fullPath);

            TomlTreeNode n;
            n.key = key;
            n.parent = parent;
            n.path = ChildPath(tree, parent, key);
            n.source = binder.Assignment(record.fullPath);
            n.description = n.source.description;
            n.value = ValueText(doc, record);
            n.kind = Classify(n.value);
            Add(tree, parent, n);
        }
        return true;
    }

private:
    static bool Fail(TomlTree& tree, const std::string& message)
    {
        tree.problem = message;
        tree.ClearNodesOnly();
        return false;
    }

    static int Add(TomlTree& tree, int parent, const TomlTreeNode& node)
    {
        const int id = static_cast<int>(tree.nodes.size());
        tree.nodes.push_back(node);
        tree.nodes[static_cast<std::size_t>(parent)].children.push_back(id);
        return id;
    }

    static int FindChild(const TomlTree& tree, int parent, const std::string& key, TomlTreeNode::Kind kind)
    {
        const TomlTreeNode* p = tree.Get(parent);
        if (!p) return -1;
        for (int id : p->children)
        {
            const TomlTreeNode* n = tree.Get(id);
            if (n && n->key == key && n->kind == kind) return id;
        }
        return -1;
    }

    static int FindChildAny(const TomlTree& tree, int parent, const std::string& key)
    {
        const TomlTreeNode* p = tree.Get(parent);
        if (!p) return -1;
        for (int id : p->children)
        {
            const TomlTreeNode* n = tree.Get(id);
            if (n && n->key == key) return id;
        }
        return -1;
    }

    static std::size_t CountChildren(const TomlTree& tree, int parent, const std::string& key, TomlTreeNode::Kind kind)
    {
        const TomlTreeNode* p = tree.Get(parent);
        std::size_t count = 0;
        if (!p) return count;
        for (int id : p->children)
        {
            const TomlTreeNode* n = tree.Get(id);
            if (n && n->key == key && n->kind == kind) ++count;
        }
        return count;
    }

    static int ResolveTable(TomlTree& tree, int parent, const std::string& key)
    {
        const TomlTreeNode* p = tree.Get(parent);
        if (p)
        {
            for (auto it = p->children.rbegin(); it != p->children.rend(); ++it)
            {
                const TomlTreeNode* child = tree.Get(*it);
                if (child && child->key == key &&
                    (child->kind == TomlTreeNode::Table || child->kind == TomlTreeNode::ArrayTable))
                    return *it;
            }
        }
        TomlTreeNode n;
        n.kind = TomlTreeNode::Table;
        n.key = key;
        n.parent = parent;
        n.path = ChildPath(tree, parent, key);
        return Add(tree, parent, n);
    }

    static std::string ChildPath(const TomlTree& tree, int parent, const std::string& key)
    {
        const TomlTreeNode* p = tree.Get(parent);
        return !p || p->kind == TomlTreeNode::Root || p->path.empty() ? key : p->path + "." + key;
    }

    static std::string Join(const std::vector<std::string>& parts, std::size_t first)
    {
        std::string result;
        for (std::size_t i = first; i < parts.size(); ++i)
        {
            if (!result.empty()) result += '.';
            result += parts[i];
        }
        return result;
    }

    static std::vector<std::string> SplitPath(const std::string& path)
    {
        std::vector<std::string> result;
        std::size_t start = 0;
        char quote = 0;
        bool escape = false;
        for (std::size_t i = 0; i < path.size(); ++i)
        {
            const char c = path[i];
            if (quote)
            {
                if (quote == '"' && escape) { escape = false; continue; }
                if (quote == '"' && c == '\\') { escape = true; continue; }
                if (c == quote) quote = 0;
            }
            else if (c == '"' || c == '\'') quote = c;
            else if (c == '.')
            {
                result.push_back(Trim(path.substr(start, i - start)));
                start = i + 1;
            }
        }
        result.push_back(Trim(path.substr(start)));
        for (const auto& part : result) if (part.empty()) return std::vector<std::string>();
        return result;
    }

    static std::string Trim(const std::string& value)
    {
        std::size_t a = 0, b = value.size();
        while (a < b && std::isspace(static_cast<unsigned char>(value[a]))) ++a;
        while (b > a && std::isspace(static_cast<unsigned char>(value[b - 1]))) --b;
        return value.substr(a, b - a);
    }

    static std::string ValueText(const TomlDoc& doc, const TomlSourceRecord& record)
    {
        const std::string lineBlock = doc.Extract(record.firstLine, record.lastLine);
        char quote = 0;
        bool multi = false, escape = false;
        int square = 0, curly = 0;
        std::size_t eq = std::string::npos;
        for (std::size_t i = 0; i < lineBlock.size(); ++i)
        {
            const char c = lineBlock[i];
            if (quote)
            {
                if (quote == '"' && escape) { escape = false; continue; }
                if (quote == '"' && c == '\\') { escape = true; continue; }
                if (c == quote)
                {
                    if (multi && i + 2 < lineBlock.size() && lineBlock[i + 1] == quote && lineBlock[i + 2] == quote)
                    { quote = 0; multi = false; i += 2; }
                    else if (!multi) quote = 0;
                }
                continue;
            }
            if (c == '"' || c == '\'')
            {
                quote = c;
                multi = i + 2 < lineBlock.size() && lineBlock[i + 1] == c && lineBlock[i + 2] == c;
                if (multi) i += 2;
            }
            else if (c == '=') { eq = i; break; }
        }
        if (eq == std::string::npos) return std::string();
        const std::size_t start = lineBlock.find_first_not_of(" \t", eq + 1);
        if (start == std::string::npos) return std::string();
        quote = 0; multi = false; escape = false; square = curly = 0;
        std::size_t end = lineBlock.size();
        for (std::size_t i = start; i < lineBlock.size(); ++i)
        {
            const char c = lineBlock[i];
            if (quote)
            {
                if (quote == '"' && escape) { escape = false; continue; }
                if (quote == '"' && c == '\\') { escape = true; continue; }
                if (c == quote)
                {
                    if (multi && i + 2 < lineBlock.size() && lineBlock[i + 1] == quote && lineBlock[i + 2] == quote)
                    { quote = 0; multi = false; i += 2; }
                    else if (!multi) quote = 0;
                }
                continue;
            }
            if (c == '"' || c == '\'')
            {
                quote = c;
                multi = i + 2 < lineBlock.size() && lineBlock[i + 1] == c && lineBlock[i + 2] == c;
                if (multi) i += 2;
            }
            else if (c == '[') ++square;
            else if (c == ']' && square) --square;
            else if (c == '{') ++curly;
            else if (c == '}' && curly) --curly;
            else if (c == '#' && square == 0 && curly == 0) { end = i; break; }
        }
        return Trim(lineBlock.substr(start, end - start));
    }

    static TomlTreeNode::Kind Classify(const std::string& value)
    {
        if (value.empty()) return TomlTreeNode::Unknown;
        if (value[0] == '"' || value[0] == '\'') return TomlTreeNode::String;
        if (value[0] == '[') return TomlTreeNode::Array;
        if (value[0] == '{') return TomlTreeNode::InlineTable;
        if (value == "true" || value == "false") return TomlTreeNode::Boolean;
        if (value.find('T') != std::string::npos || value.find('t') != std::string::npos)
            return TomlTreeNode::DateTime;
        if (value.find(':') != std::string::npos) return TomlTreeNode::Time;
        if (value.find('-') != std::string::npos && value.size() >= 10) return TomlTreeNode::Date;
        bool digit = false;
        for (char c : value) if (c >= '0' && c <= '9') digit = true;
        if (digit)
        {
            if (value.find('.') != std::string::npos || value.find('e') != std::string::npos || value.find('E') != std::string::npos)
                return TomlTreeNode::Float;
            return TomlTreeNode::Integer;
        }
        return TomlTreeNode::Unknown;
    }
};
