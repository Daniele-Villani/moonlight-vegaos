#pragma once

#include <optional>
#include <string>
#include <vector>

namespace moonlight::xml {

// Just enough XML for GameStream host replies: flat elements with text.

// Text of the first <tag>...</tag>, entities decoded; nullopt if absent.
std::optional<std::string> text(const std::string& xml, const std::string& tag);

// Text or a default.
std::string textOr(const std::string& xml, const std::string& tag, const std::string& fallback);

// Raw contents of every <tag>...</tag> block, in order.
std::vector<std::string> blocks(const std::string& xml, const std::string& tag);

// Throws std::runtime_error if the reply's <root status_code="..."> is not
// 200, using the host's status_message.
void checkStatus(const std::string& xml);

}  // namespace moonlight::xml
