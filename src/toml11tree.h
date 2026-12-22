// FarToml - toml11 4.4.0 ordered-value tree adapter.
#pragma once

#include "tomltree.h"
#include <toml.hpp>
#include <sstream>
#include <utility>

struct Toml11TreeAdapter
{
    bool Build(const toml::ordered_value& parsed,
               const TomlDoc& doc,
               const TomlSourceIndex& index,
               TomlTree& tree) const
    {
        tree.Clear();
        if (!index.complete)
            return Fail(tree, index.problem.empty() ? "Source index is incomplete" : index.problem);
        if (!parsed.is_table())
            return Fail(tree, "The TOML document root is not a table");

        TomlTreeNode root;
        root.kind = TomlTreeNode::Root;
        tree.nodes.push_back(root);
        TomlSourceBinder binder(index, const_cast<TomlDoc&>(doc));
        const auto& table = parsed.as_table();
        for (const auto& item : table)
        {
            if (!AddValue(item.first, item.second, 0, doc, binder, tree))
                return false;
        }
        return true;
    }

private:
    static bool Fail(TomlTree& tree, const std::string& message)
    {
        tree.problem = message;
        tree.nodes.clear();
        return false;
    }

    static int AddNode(TomlTree& tree, int parent, TomlTreeNode node)
    {
        const int id = static_cast<int>(tree.nodes.size());
        node.parent = parent;
        tree.nodes.push_back(std::move(node));
        tree.nodes[static_cast<std::size_t>(parent)].children.push_back(id);
        return id;
    }

    static std::string ChildPath(const TomlTree& tree, int parent, const std::string& key)
    {
        const TomlTreeNode* p = tree.Get(parent);
        if (!p || p->kind == TomlTreeNode::Root || p->path.empty()) return key;
        return p->path + "." + key;
    }

    static TomlTreeNode::Kind ScalarKind(const toml::ordered_value& value)
    {
        if (value.is_string()) return TomlTreeNode::String;
        if (value.is_integer()) return TomlTreeNode::Integer;
        if (value.is_floating()) return TomlTreeNode::Float;
        if (value.is_boolean()) return TomlTreeNode::Boolean;
        if (value.is_local_date()) return TomlTreeNode::Date;
        if (value.is_local_time()) return TomlTreeNode::Time;
        if (value.is_local_datetime() || value.is_offset_datetime()) return TomlTreeNode::DateTime;
        return TomlTreeNode::Unknown;
    }

    static bool IsInlineTable(const TomlDoc& doc, const TomlNodeSource& source)
    {
        if (!source.record || source.record->kind != TomlSourceRecord::Assignment) return false;
        const TomlSourceRecord& r = *source.record;
        if (r.begin >= doc.text.size() || r.end > doc.text.size()) return false;
        const std::string statement = doc.text.substr(r.begin, r.end - r.begin);
        char quote = 0;
        bool escaped = false;
        std::size_t equal = std::string::npos;
        for (std::size_t i = 0; i < statement.size(); ++i)
        {
            const char c = statement[i];
            if (quote)
            {
                if (quote == '"' && escaped) { escaped = false; continue; }
                if (quote == '"' && c == '\\') { escaped = true; continue; }
                if (c == quote) quote = 0;
            }
            else if (c == '"' || c == '\'') quote = c;
            else if (c == '=') { equal = i; break; }
        }
        if (equal == std::string::npos) return false;
        std::size_t p = equal + 1;
        while (p < statement.size() && (statement[p] == ' ' || statement[p] == '\t' || statement[p] == '\r' || statement[p] == '\n')) ++p;
        return p < statement.size() && statement[p] == '{';
    }

    static std::string DisplayValue(const toml::ordered_value& value)
    {
        return toml::format(value);
    }

    static bool AddValue(const std::string& key,
                         const toml::ordered_value& value,
                         int parent,
                         const TomlDoc& doc,
                         TomlSourceBinder& binder,
                         TomlTree& tree,
                         bool inlineArrayElement = false)
    {
        TomlTreeNode node;
        node.key = key;
        node.path = ChildPath(tree, parent, key);
        node.source = binder.Value(value);
        node.description = node.source.description;

        if (value.is_table())
        {
            node.kind = (inlineArrayElement || IsInlineTable(doc, node.source)) ? TomlTreeNode::InlineTable : TomlTreeNode::Table;
            const int id = AddNode(tree, parent, std::move(node));
            const auto& members = value.as_table();
            for (const auto& item : members)
            {
                if (!AddValue(item.first, item.second, id, doc, binder, tree)) return false;
            }
            return true;
        }

        if (value.is_array())
        {
            const bool aot = node.source.record &&
                node.source.record->kind == TomlSourceRecord::ArrayTableHeader;
            node.kind = aot ? TomlTreeNode::ArrayTable : TomlTreeNode::Array;
            const int id = AddNode(tree, parent, std::move(node));
            const auto& elements = value.as_array();
            for (std::size_t i = 0; i < elements.size(); ++i)
            {
                std::ostringstream label;
                label << '[' << i << ']';
                if (aot)
                {
                    TomlTreeNode entry;
                    entry.kind = TomlTreeNode::Table;
                    entry.key = label.str();
                    entry.path = ChildPath(tree, id, entry.key);
                    entry.arrayIndex = i;
                    entry.source = binder.Value(elements[i]);
                    entry.description = entry.source.description;
                    const int entryId = AddNode(tree, id, std::move(entry));
                    const auto& members = elements[i].as_table();
                    for (const auto& item : members)
                    {
                        if (!AddValue(item.first, item.second, entryId, doc, binder, tree)) return false;
                    }
                }
                else
                {
                    if (!AddValue(label.str(), elements[i], id, doc, binder, tree, true)) return false;
                    TomlTreeNode* arrayItem = tree.Get(tree.nodes[static_cast<std::size_t>(id)].children.back());
                    if (arrayItem) arrayItem->arrayIndex = i;
                }
            }
            return true;
        }

        node.kind = ScalarKind(value);
        node.value = DisplayValue(value);
        AddNode(tree, parent, std::move(node));
        return true;
    }
};
