#include "ui_text.hpp"

#include <utility>

namespace fallout76::modBrowser {
namespace {

UiTextMap& loadedTexts()
{
    static UiTextMap texts;
    return texts;
}

}

void setUiTexts(UiTextMap texts)
{
    loadedTexts() = std::move(texts);
}

std::string uiText(std::string_view key, std::string_view english, std::initializer_list<std::string_view> args)
{
    const UiTextMap& texts = loadedTexts();
    const auto found = texts.find(key);
    std::string text{found != texts.end() && !found->second.empty() ? std::string_view{found->second} : english};
    std::size_t index = 0;
    for (const std::string_view arg : args) {
        const std::string placeholder = "{" + std::to_string(index++) + "}";
        for (std::size_t position = text.find(placeholder); position != std::string::npos;
             position = text.find(placeholder, position + arg.size()))
            text.replace(position, placeholder.size(), arg);
    }
    return text;
}

}
