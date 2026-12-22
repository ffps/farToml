#include "toml11tree.h"
#include <cassert>
#include <iostream>

static int Find(const TomlTree& tree, int parent, const std::string& key)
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

int main()
{
    const std::string source =
        "title = \"demo\"\n"
        "count = 42\n"
        "ratio = 1.5\n"
        "enabled = true\n"
        "day = 1979-05-27\n"
        "clock = 07:32:00\n"
        "stamp = 1979-05-27T07:32:00Z\n"
        "numbers = [1, 2, 3]\n"
        "inline = { name = \"one\", active = true, nested = { value = 9 } }\n"
        "inline_array = [{ name = \"first\" }, { name = \"second\" }]\n"
        "[server]\n"
        "host = \"localhost\"\n"
        "[[products]]\n"
        "name = \"A\"\n"
        "[[products]]\n"
        "name = \"B\"\n";

    TomlDoc doc;
    doc.Init(source);
    TomlSourceIndex index;
    assert(index.Build(doc));
    const toml::ordered_value parsed = toml::parse_str<toml::ordered_type_config>(source);

    TomlTree tree;
    Toml11TreeAdapter adapter;
    assert(adapter.Build(parsed, doc, index, tree));
    assert(tree.Get(0) && tree.Get(0)->kind == TomlTreeNode::Root);

    const int title = Find(tree, 0, "title");
    assert(tree.Get(title)->kind == TomlTreeNode::String);
    assert(tree.Get(title)->source.IsValid());
    assert(tree.Get(title)->source.record->fullPath == "title");
    assert(tree.Get(0)->children.front() == title);
    assert(tree.Get(Find(tree, 0, "count"))->kind == TomlTreeNode::Integer);
    assert(tree.Get(Find(tree, 0, "ratio"))->kind == TomlTreeNode::Float);
    assert(tree.Get(Find(tree, 0, "enabled"))->kind == TomlTreeNode::Boolean);
    assert(tree.Get(Find(tree, 0, "day"))->kind == TomlTreeNode::Date);
    assert(tree.Get(Find(tree, 0, "clock"))->kind == TomlTreeNode::Time);
    assert(tree.Get(Find(tree, 0, "stamp"))->kind == TomlTreeNode::DateTime);
    assert(tree.Get(Find(tree, 0, "numbers"))->kind == TomlTreeNode::Array);
    const int inlineTable = Find(tree, 0, "inline");
    assert(tree.Get(inlineTable)->kind == TomlTreeNode::InlineTable);
    assert(tree.Get(Find(tree, inlineTable, "nested"))->kind == TomlTreeNode::InlineTable);
    const int inlineArray = Find(tree, 0, "inline_array");
    assert(tree.Get(inlineArray)->kind == TomlTreeNode::Array);
    assert(tree.Get(inlineArray)->children.size() == 2);
    assert(tree.Get(tree.Get(inlineArray)->children[0])->kind == TomlTreeNode::InlineTable);
    assert(tree.Get(Find(tree, 0, "server"))->kind == TomlTreeNode::Table);

    const int products = Find(tree, 0, "products");
    assert(products >= 0 && tree.Get(products)->kind == TomlTreeNode::ArrayTable);
    assert(tree.Get(products)->children.size() == 2);
    const TomlTreeNode* first = tree.Get(tree.Get(products)->children[0]);
    const TomlTreeNode* second = tree.Get(tree.Get(products)->children[1]);
    assert(first && first->key == "[0]" && first->arrayIndex == 0);
    assert(second && second->key == "[1]" && second->arrayIndex == 1);
    assert(tree.Get(Find(tree, tree.Get(products)->children[0], "name"))->kind == TomlTreeNode::String);

    std::cout << "Toml11 tree adapter tests passed\n";
    return 0;
}
