#include "menu_diagnostics.hpp"

#include <cstdio>

namespace fallout76::modBrowser {
namespace {

std::string describeField(const xscal::Value& item, const char* name)
{
    return describeValue(item.get(name));
}

}

std::string describeValue(const xscal::Value& value)
{
    if (!value.valid())
        return "<unreadable>";
    char number[32];
    switch (value.type()) {
    case XSCAL_MOVIE_TYPE_UNDEFINED:
        return "undefined";
    case XSCAL_MOVIE_TYPE_NULL:
        return "null";
    case XSCAL_MOVIE_TYPE_BOOLEAN:
        return value.as<bool>() ? "true" : "false";
    case XSCAL_MOVIE_TYPE_INT32:
    case XSCAL_MOVIE_TYPE_UINT32:
    case XSCAL_MOVIE_TYPE_NUMBER:
        std::snprintf(number, sizeof(number), "%g", value.as<double>());
        return number;
    case XSCAL_MOVIE_TYPE_STRING:
    case XSCAL_MOVIE_TYPE_WIDE_STRING:
        return "'" + std::string{value.as<std::string_view>()} + "'";
    case XSCAL_MOVIE_TYPE_ARRAY:
        return "<array>";
    case XSCAL_MOVIE_TYPE_DISPLAY_OBJECT:
        return "<display object>";
    default:
        return "<object>";
    }
}

std::uint32_t logMainListItems(const XScalHost* host, xscal::Movie& movie, const char* reason)
{
    const xscal::Value items =
        movie.get("root1.MainList.MenuList_mc.List_mc.MenuListData");
    if (!items.isObject())
        return 0;
    const std::uint32_t count = items.size();
    if (count == 0)
        return 0;
    xscal::log(host, "[menu-items] %s: MenuListData has %u items", reason, count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const xscal::Value item = items.at(i);
        const std::string text = describeField(item, "text");
        const std::string action = describeField(item, "action");
        const std::string keyword = describeField(item, "dataKeyword");
        const std::string style = describeField(item, "entryStyle");
        const std::string disabled = describeField(item, "disabled");
        xscal::log(host, "[menu-items] %u: text %s, action %s, dataKeyword %s, entryStyle %s, disabled %s",
            i, text.c_str(), action.c_str(), keyword.c_str(), style.c_str(), disabled.c_str());
    }
    return count;
}

void logCodeObject(const XScalHost* host, xscal::Movie& movie)
{
    const xscal::Value codeObject = movie.get("root1.__SFCodeObj");
    xscal::log(host, "[codeobj] root1.__SFCodeObj get %s, isObject %s, value %s",
        codeObject.valid() ? "ok" : "failed", codeObject.isObject() ? "yes" : "no",
        describeValue(codeObject).c_str());
}

void InvokeLog::log(std::string_view path, const xscal::Args& args)
{
    if (lines_.load() >= kMaxLines)
        return;
    const bool isFirstCall = callsThisLoad_.fetch_add(1) < kFirstCalls;
    const bool isUserEvent = path.find("UserEvent") != std::string_view::npos;
    if (!isFirstCall && !isUserEvent)
        return;
    if (lines_.fetch_add(1) >= kMaxLines)
        return;

    std::string firstString;
    for (std::uint32_t i = 0; i < args.size(); ++i) {
        if (args.type(i) != XSCAL_MOVIE_TYPE_STRING)
            continue;
        const xscal::Value argument = args.at(i);
        firstString = std::string{argument.as<std::string_view>()};
        break;
    }
    xscal::log(host_, "[invoke] %.*s, %u args, first string '%s'", static_cast<int>(path.size()),
        path.data(), args.size(), firstString.c_str());
}

}
