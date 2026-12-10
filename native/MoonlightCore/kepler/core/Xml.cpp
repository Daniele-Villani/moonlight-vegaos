#include "core/Xml.h"

#include <cstdlib>
#include <stdexcept>

namespace moonlight::xml {

namespace {

std::string decodeEntities(const std::string& raw) {
  std::string decoded;
  decoded.reserve(raw.size());
  for (std::size_t i = 0; i < raw.size(); ++i) {
    if (raw[i] != '&') {
      decoded.push_back(raw[i]);
      continue;
    }
    const auto end = raw.find(';', i);
    if (end == std::string::npos) {
      decoded.push_back('&');
      continue;
    }
    const auto entity = raw.substr(i + 1, end - i - 1);
    if (entity == "amp") decoded.push_back('&');
    else if (entity == "lt") decoded.push_back('<');
    else if (entity == "gt") decoded.push_back('>');
    else if (entity == "quot") decoded.push_back('"');
    else if (entity == "apos") decoded.push_back('\'');
    else if (!entity.empty() && entity[0] == '#') {
      const long code = entity.size() > 1 && (entity[1] == 'x' || entity[1] == 'X')
                            ? std::strtol(entity.c_str() + 2, nullptr, 16)
                            : std::strtol(entity.c_str() + 1, nullptr, 10);
      // Encode as UTF-8.
      if (code < 0x80) {
        decoded.push_back(static_cast<char>(code));
      } else if (code < 0x800) {
        decoded.push_back(static_cast<char>(0xC0 | (code >> 6)));
        decoded.push_back(static_cast<char>(0x80 | (code & 0x3F)));
      } else {
        decoded.push_back(static_cast<char>(0xE0 | (code >> 12)));
        decoded.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
        decoded.push_back(static_cast<char>(0x80 | (code & 0x3F)));
      }
    } else {
      decoded.append(raw, i, end - i + 1);
    }
    i = end;
  }
  return decoded;
}

// Finds "<tag>" or "<tag attr...>" (not "<tagOther>") from position.
std::size_t findOpen(const std::string& xml, const std::string& tag, std::size_t from,
                     std::size_t& contentStart) {
  const auto needle = "<" + tag;
  for (auto at = xml.find(needle, from); at != std::string::npos;
       at = xml.find(needle, at + 1)) {
    const auto next = at + needle.size();
    if (next >= xml.size()) break;
    const char c = xml[next];
    if (c != '>' && c != ' ' && c != '/' && c != '\t' && c != '\n' && c != '\r') continue;
    const auto close = xml.find('>', next);
    if (close == std::string::npos) break;
    contentStart = xml[close - 1] == '/' ? std::string::npos : close + 1;  // <tag/>
    return at;
  }
  return std::string::npos;
}

}  // namespace

std::optional<std::string> text(const std::string& xml, const std::string& tag) {
  std::size_t start = 0;
  if (findOpen(xml, tag, 0, start) == std::string::npos) return std::nullopt;
  if (start == std::string::npos) return std::string();
  const auto end = xml.find("</" + tag + ">", start);
  if (end == std::string::npos) return std::nullopt;
  return decodeEntities(xml.substr(start, end - start));
}

std::string textOr(const std::string& xml, const std::string& tag, const std::string& fallback) {
  auto value = text(xml, tag);
  return value ? *value : fallback;
}

std::vector<std::string> blocks(const std::string& xml, const std::string& tag) {
  std::vector<std::string> found;
  std::size_t from = 0;
  while (true) {
    std::size_t start = 0;
    const auto at = findOpen(xml, tag, from, start);
    if (at == std::string::npos) break;
    if (start == std::string::npos) {
      from = at + 1;
      continue;
    }
    const auto end = xml.find("</" + tag + ">", start);
    if (end == std::string::npos) break;
    found.push_back(xml.substr(start, end - start));
    from = end;
  }
  return found;
}

void checkStatus(const std::string& xml) {
  const auto root = xml.find("<root");
  if (root == std::string::npos) throw std::runtime_error("unexpected reply from the host");
  const auto rootEnd = xml.find('>', root);
  const auto attributes = xml.substr(root, rootEnd - root);
  const auto attribute = [&](const std::string& name) -> std::string {
    const auto at = attributes.find(name + "=\"");
    if (at == std::string::npos) return {};
    const auto start = at + name.size() + 2;
    const auto end = attributes.find('"', start);
    return decodeEntities(attributes.substr(start, end - start));
  };
  const auto code = attribute("status_code");
  if (code.empty() || code == "200") return;
  auto message = attribute("status_message");
  if (message.empty()) message = "error " + code;
  throw std::runtime_error("host refused: " + message + " (" + code + ")");
}

}  // namespace moonlight::xml
