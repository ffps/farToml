// FarToml - parsed document facade and panel navigation model.
#pragma once

#include "toml11tree.h"
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct TomlPanelItem
{
    int nodeId = -1;
    std::string key;
    std::string type;
    std::string value;
    std::string description;
    bool container = false;
};

class TomlDocument
{
public:
    bool LoadText(const std::string& source)
    {
        Close();
        doc_.Init(source);

        try
        {
            parsed_.reset(new toml::ordered_value(
                toml::parse_str<toml::ordered_type_config>(doc_.text)));
        }
        catch (const toml::syntax_error& e)
        {
            error_ = e.what();
            if (!e.errors().empty() && !e.errors().front().locations().empty())
                errorLine_ = static_cast<int>(e.errors().front().locations().front().first.first_line_number());
            return false;
        }
        catch (const std::exception& e)
        {
            error_ = e.what();
            return false;
        }

        if (!index_.Build(doc_))
        {
            error_ = index_.problem.empty() ? "Cannot index TOML source" : index_.problem;
            parsed_.reset();
            return false;
        }

        Toml11TreeAdapter adapter;
        if (!adapter.Build(*parsed_, doc_, index_, tree_))
        {
            error_ = tree_.problem.empty() ? "Cannot build TOML tree" : tree_.problem;
            parsed_.reset();
            return false;
        }

        current_ = 0;
        return true;
    }

    void Close()
    {
        parsed_.reset();
        doc_ = TomlDoc();
        index_ = TomlSourceIndex();
        tree_.Clear();
        current_ = 0;
        error_.clear();
        errorLine_ = 0;
    }

    bool IsLoaded() const { return parsed_.get() != nullptr && !tree_.nodes.empty(); }
    const std::string& Error() const { return error_; }
    int ErrorLine() const { return errorLine_; }
    const TomlDoc& Source() const { return doc_; }
    const TomlSourceIndex& SourceIndex() const { return index_; }
    const TomlTree& Tree() const { return tree_; }
    int CurrentNode() const { return current_; }

    std::string CurrentPath() const
    {
        const TomlTreeNode* node = tree_.Get(current_);
        return node ? node->path : std::string();
    }

    bool Enter(int childIndex)
    {
        const TomlTreeNode* parent = tree_.Get(current_);
        if (!parent || childIndex < 0 || static_cast<std::size_t>(childIndex) >= parent->children.size())
            return false;
        const int id = parent->children[static_cast<std::size_t>(childIndex)];
        const TomlTreeNode* node = tree_.Get(id);
        if (!node || !IsContainer(node->kind)) return false;
        current_ = id;
        return true;
    }

    bool Up()
    {
        const TomlTreeNode* node = tree_.Get(current_);
        if (!node || node->parent < 0) return false;
        current_ = node->parent;
        return true;
    }

    void ToRoot() { if (IsLoaded()) current_ = 0; }

    std::vector<TomlPanelItem> Items() const
    {
        std::vector<TomlPanelItem> result;
        const TomlTreeNode* parent = tree_.Get(current_);
        if (!parent) return result;
        result.reserve(parent->children.size());
        for (int id : parent->children)
        {
            const TomlTreeNode* node = tree_.Get(id);
            if (!node) continue;
            TomlPanelItem item;
            item.nodeId = id;
            item.key = node->key;
            item.type = TypeName(node->kind);
            item.value = node->value;
            item.description = node->description;
            item.container = IsContainer(node->kind);
            if (item.container && item.value.empty())
            {
                const std::size_t count = node->children.size();
                if (node->kind == TomlTreeNode::Array || node->kind == TomlTreeNode::ArrayTable)
                    item.value = "[" + std::to_string(count) + "]";
                else
                    item.value = "{" + std::to_string(count) + "}";
            }
            result.push_back(item);
        }
        return result;
    }

    static bool IsContainer(TomlTreeNode::Kind kind)
    {
        return kind == TomlTreeNode::Table || kind == TomlTreeNode::ArrayTable ||
               kind == TomlTreeNode::Array || kind == TomlTreeNode::InlineTable;
    }

    static const char* TypeName(TomlTreeNode::Kind kind)
    {
        switch (kind)
        {
        case TomlTreeNode::Root: return "root";
        case TomlTreeNode::Table: return "table";
        case TomlTreeNode::ArrayTable: return "aot";
        case TomlTreeNode::Array: return "array";
        case TomlTreeNode::InlineTable: return "inline table";
        case TomlTreeNode::String: return "str";
        case TomlTreeNode::Integer: return "int";
        case TomlTreeNode::Float: return "float";
        case TomlTreeNode::Boolean: return "bool";
        case TomlTreeNode::Date: return "date";
        case TomlTreeNode::Time: return "time";
        case TomlTreeNode::DateTime: return "datetime";
        default: return "unknown";
        }
    }

private:
    TomlDoc doc_;
    TomlSourceIndex index_;
    TomlTree tree_;
    std::unique_ptr<toml::ordered_value> parsed_;
    int current_ = 0;
    std::string error_;
    int errorLine_ = 0;
};
