#include "tomldocument.h"
#include <cassert>
#include <iostream>

int main()
{
    TomlDocument document;
    const std::string source =
        "title = \"demo\"\n"
        "values = [1, 2]\n"
        "[server]\n"
        "host = \"localhost\"\n"
        "[[products]]\n"
        "name = \"A\"\n"
        "[[products]]\n"
        "name = \"B\"\n";

    assert(document.LoadText(source));
    assert(document.IsLoaded());
    assert(document.CurrentNode() == 0);

    std::vector<TomlPanelItem> items = document.Items();
    assert(items.size() == 4);
    assert(items[0].key == "title" && items[0].type == "str" && !items[0].container);
    assert(items[1].key == "values" && items[1].type == "array" && items[1].container);
    assert(items[1].value == "[2]");

    assert(document.Enter(1));
    items = document.Items();
    assert(items.size() == 2);
    assert(items[0].key == "[0]" && items[0].type == "int");
    assert(!document.Enter(0));
    assert(document.Up());

    int serverIndex = -1;
    items = document.Items();
    for (std::size_t i = 0; i < items.size(); ++i)
        if (items[i].key == "server") serverIndex = static_cast<int>(i);
    assert(serverIndex >= 0 && document.Enter(serverIndex));
    items = document.Items();
    assert(items.size() == 1 && items[0].key == "host");
    assert(document.Up());

    int productsIndex = -1;
    items = document.Items();
    for (std::size_t i = 0; i < items.size(); ++i)
        if (items[i].key == "products") productsIndex = static_cast<int>(i);
    assert(productsIndex >= 0 && document.Enter(productsIndex));
    items = document.Items();
    assert(items.size() == 2 && items[0].key == "[0]" && items[1].key == "[1]");
    assert(document.Enter(0));
    items = document.Items();
    assert(items.size() == 1 && items[0].key == "name" && items[0].value == "\"A\"");

    assert(!document.LoadText("bad = [1,\n"));
    assert(!document.IsLoaded());
    assert(!document.Error().empty());

    std::cout << "TomlDocument tests passed\n";
    return 0;
}
