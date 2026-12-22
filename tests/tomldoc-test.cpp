#include "../src/tomldoc.h"
#include "../src/tomlindex.h"
#include "../src/tomlbind.h"
#include "../src/tomltree.h"

#include <cassert>
#include <iostream>

struct TestSourceLocation
{
    int first_line_number() const { return 2; }
    int first_column_number() const { return 9; }
};

struct TestTomlValue
{
    TestSourceLocation location() const { return TestSourceLocation(); }
};

int main()
{
    {
        TomlDoc doc;
        doc.Init("# lead\nkey = 1#tail\nplain = \"a # b\"\n");
        assert(doc.LineCount() == 4);
        assert(doc.own.count(0) == 1);
        assert(doc.trailing.count(1) == 1);
        assert(doc.trailing.at(1) == "tail");
        assert(doc.trailing.count(2) == 0);
        assert(doc.Describe(1) == "lead tail");
    }

    {
        TomlDoc doc;
        doc.Init("text = \"\"\"first\n# inside string\nlast\"\"\"\nnext = 1 # outside\n");
        assert(doc.own.count(1) == 0);
        assert(doc.trailing.count(3) == 1);
        assert(doc.trailing.at(3) == "outside");
    }

    {
        TomlDoc doc;
        doc.Init("text = '''first\n# inside literal\nlast'''\nnext = 2\n");
        assert(doc.own.count(1) == 0);
    }

    {
        TomlDoc doc;
        doc.Init("text = \"\"\"value\"\"\"\" # outside\nnext = 1\n");
        assert(doc.trailing.count(0) == 1);
        assert(doc.trailing.at(0) == "outside");
    }

    {
        std::string input("\xEF\xBB\xBF", 3);
        input += "one = 1\r\ntwo = 2\r\n";
        TomlDoc doc;
        doc.Init(input);
        assert(doc.encoding == 1);
        assert(doc.eol == "\r\n");
        assert(doc.text == "one = 1\r\ntwo = 2\r\n");
        assert(doc.WithBom() == input);
        assert(doc.Extract(0, 0) == "one = 1\r\n");

        std::string result, problem;
        assert(doc.Splice(0, 0, "one = 10", result, problem));
        assert(result == "one = 10\r\ntwo = 2\r\n");
    }

    {
        TomlDoc doc;
        doc.Init("a = 1\nb = 2\nc = 3\n");
        std::string result, problem;
        assert(doc.Splice(1, 1, "b = [\n  2,\n  3\n]", result, problem));
        assert(result == "a = 1\nb = [\n  2,\n  3\n]\nc = 3\n");
        assert(!doc.Splice(-1, 1, "x", result, problem));
        assert(!problem.empty());
    }

    {
        TomlDoc doc;
        doc.Init("first = 1\nlast = 2");
        std::string result, problem;
        assert(doc.Splice(1, 1, "last = 3", result, problem));
        assert(result == "first = 1\nlast = 3");
    }

    {
        const auto lines = TomlDoc::SplitLines("a\r\nb\nc\n");
        assert(lines.size() == 3);
        assert(lines[0] == "a" && lines[1] == "b" && lines[2] == "c");
    }

    {
        TomlDoc doc;
        doc.Init("title = \"demo\" # root\n"
                 "a.b.c = 1\n"
                 "tags = [\n  \"a\",\n  \"b # not comment\"\n]\n"
                 "[server]\n"
                 "host = \"localhost\"\n"
                 "[[server.node]]\n"
                 "name = \"one\"\n"
                 "[server.node.meta]\n"
                 "enabled = true\n");
        TomlSourceIndex index;
        assert(index.Build(doc));
        assert(index.records.size() == 9);
        assert(index.records[0].kind == TomlSourceRecord::Assignment);
        assert(index.records[0].fullPath == "title");
        assert(index.records[1].fullPath == "a.b.c");
        assert(index.records[2].fullPath == "tags");
        assert(index.records[2].lastLine == 5);
        assert(index.records[3].kind == TomlSourceRecord::TableHeader);
        assert(index.records[3].tablePath == "server");
        assert(index.records[4].fullPath == "server.host");
        assert(index.records[5].kind == TomlSourceRecord::ArrayTableHeader);
        assert(index.records[5].tablePath == "server.node");
        assert(index.records[5].blockEndLine == 11);
        assert(index.records[6].fullPath == "server.node.name");
        assert(index.records[7].kind == TomlSourceRecord::TableHeader);
        assert(index.records[7].tablePath == "server.node.meta");
        const TomlSourceRecord* title = index.FindAssignment("title");
        assert(title && doc.Extract(title->firstLine, title->lastLine) == "title = \"demo\" # root\n");
        assert(index.FindRecordAtLocation(1) == title);
        assert(index.FindRecordAtLocation(7)->kind == TomlSourceRecord::TableHeader);
    }

    {
        TomlDoc doc;
        doc.Init("message = \"\"\"first\n# inside string\nlast\"\"\"\n"
                 "values = [1, # array comment\n 2]\n"
                 "[quoted.\"key.with.dot\"] # header\n"
                 "value = { text = \"x=y\" }\n");
        TomlSourceIndex index;
        assert(index.Build(doc));
        assert(index.records.size() == 4);
        assert(index.records[0].lastLine == 2);
        assert(index.records[1].lastLine == 4);
        assert(index.records[2].tablePath == "quoted.\"key.with.dot\"");
        assert(index.records[3].fullPath == "quoted.\"key.with.dot\".value");
    }

    {
        TomlDoc doc;
        doc.Init("[[items]]\n"
                 "text = \"\"\"ends with quote\"\"\"\" # tail\n"
                 "[items.detail]\n"
                 "x = 1\n"
                 "[[items]]\n"
                 "x = 2\n"
                 "[other]\n"
                 "y = 3\n");
        TomlSourceIndex index;
        assert(index.Build(doc));
        assert(index.records.size() == 8);
        assert(index.records[0].kind == TomlSourceRecord::ArrayTableHeader);
        assert(index.records[0].blockEndLine == 3);
        assert(index.records[1].lastLine == 1);
        assert(index.records[4].kind == TomlSourceRecord::ArrayTableHeader);
        assert(index.records[4].blockEndLine == 5);
        assert(index.records[5].fullPath == "items.x");
    }

    {
        TomlDoc doc;
        doc.Init("# title comment\n"
                 "title = \"demo\" # inline title\n"
                 "[server]\n"
                 "# host comment\n"
                 "host = \"localhost\"\n"
                 "[[server.node]]\n"
                 "name = \"one\"\n"
                 "[server.node.meta]\n"
                 "enabled = true\n"
                 "[[server.node]]\n"
                 "name = \"two\"\n");
        TomlSourceIndex index;
        assert(index.Build(doc));
        TomlSourceBinder binder(index, doc);

        TomlNodeSource title = binder.AtLocation(2, 1);
        assert(title.IsValid());
        TomlNodeSource parsedTitle = binder.Value(TestTomlValue());
        assert(parsedTitle.IsValid() && parsedTitle.record == title.record);
        assert(title.record->fullPath == "title");
        assert(title.editFirstLine == 0 && title.editLastLine == 1);
        assert(title.description == "title comment inline title");

        TomlNodeSource host = binder.Assignment("server.host");
        assert(host.IsValid());
        assert(host.editFirstLine == 3 && host.editLastLine == 4);
        assert(host.description == "host comment");

        TomlNodeSource firstNode = binder.HeaderAtLocation(6);
        assert(firstNode.IsValid());
        assert(firstNode.kind == TomlSourceRecord::ArrayTableHeader);
        assert(firstNode.editLastLine == 8);

        TomlNodeSource secondNode = binder.HeaderAtLocation(10);
        assert(secondNode.IsValid());
        assert(secondNode.kind == TomlSourceRecord::ArrayTableHeader);
        assert(secondNode.editLastLine == 10);

        assert(!binder.AtLocation(99).IsValid());
    }


    {
        TomlDoc doc;
        doc.Init("title = \"demo\"\n"
                 "enabled = true\n"
                 "count = 42\n"
                 "ratio = 1.25\n"
                 "tags = [\"a\", \"b\"]\n"
                 "[server]\n"
                 "host = \"localhost\"\n"
                 "[[server.node]]\n"
                 "name = \"one\"\n"
                 "[server.node.meta]\n"
                 "active = false\n"
                 "[[server.node]]\n"
                 "name = \"two\"\n");
        TomlSourceIndex index;
        assert(index.Build(doc));
        TomlTree tree;
        TomlTreeBuilder builder;
        assert(builder.Build(doc, index, tree));
        assert(tree.nodes.size() > 10);
        assert(tree.nodes[0].kind == TomlTreeNode::Root);

        const TomlTreeNode* title = nullptr;
        const TomlTreeNode* enabled = nullptr;
        const TomlTreeNode* count = nullptr;
        const TomlTreeNode* ratio = nullptr;
        const TomlTreeNode* tags = nullptr;
        const TomlTreeNode* server = nullptr;
        for (int id : tree.nodes[0].children)
        {
            const TomlTreeNode* node = tree.Get(id);
            if (node->key == "title") title = node;
            if (node->key == "enabled") enabled = node;
            if (node->key == "count") count = node;
            if (node->key == "ratio") ratio = node;
            if (node->key == "tags") tags = node;
            if (node->key == "server") server = node;
        }
        assert(title && title->kind == TomlTreeNode::String && title->value == "\"demo\"");
        assert(enabled && enabled->kind == TomlTreeNode::Boolean);
        assert(count && count->kind == TomlTreeNode::Integer);
        assert(ratio && ratio->kind == TomlTreeNode::Float);
        assert(tags && tags->kind == TomlTreeNode::Array);
        assert(server && server->kind == TomlTreeNode::Table);

        int nodeEntries = 0;
        const TomlTreeNode* firstEntry = nullptr;
        for (int id : server->children)
        {
            const TomlTreeNode* node = tree.Get(id);
            if (node->key == "node" && node->kind == TomlTreeNode::ArrayTable)
            {
                ++nodeEntries;
                if (!firstEntry) firstEntry = node;
            }
        }
        assert(nodeEntries == 2);
        assert(firstEntry && firstEntry->arrayIndex == 0);
        bool foundMeta = false;
        for (int id : firstEntry->children)
        {
            const TomlTreeNode* child = tree.Get(id);
            if (child->key == "meta" && child->kind == TomlTreeNode::Table)
                foundMeta = true;
        }
        assert(foundMeta);
    }

    std::cout << "TomlDoc tests passed\n";
    return 0;
}
