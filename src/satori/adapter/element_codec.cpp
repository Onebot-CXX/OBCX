#include "satori/adapter/element_codec.hpp"
#include "core/bot/reply_evidence.hpp"
#include <algorithm>
#include <boost/uuid/random_generator.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <charconv>
#include <cstdint>
#include <stdexcept>

namespace obcx::satori::adapter {
namespace {
[[noreturn]] void invalid() {
  throw std::invalid_argument("Invalid or oversized Satori markup");
}
bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
bool initial(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
bool name_char(char c) {
  return initial(c) || (c >= '0' && c <= '9') || c == '-' || c == ':' ||
         c == '.';
}
bool valid_name(std::string_view s) {
  if (s.empty() || !initial(s.front()))
    return false;
  for (char c : s)
    if (!name_char(c))
      return false;
  return true;
}
auto is_valid_xml_scalar(std::uint32_t c) -> bool {
  return c == 9 || c == 10 || c == 13 || (c >= 32 && c <= 0xd7ff) ||
         (c >= 0xe000 && c <= 0xfffd) || (c >= 0x10000 && c <= 0x10ffff);
}
void append_scalar(std::string &out, std::uint32_t c) {
  if (!is_valid_xml_scalar(c))
    invalid();
  if (c < 0x80)
    out += static_cast<char>(c);
  else {
    if (c < 0x800)
      out += static_cast<char>(0xc0 | (c >> 6));
    else {
      if (c < 0x10000)
        out += static_cast<char>(0xe0 | (c >> 12));
      else {
        out += static_cast<char>(0xf0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 63));
      }
      out += static_cast<char>(0x80 | ((c >> 6) & 63));
    }
    out += static_cast<char>(0x80 | (c & 63));
  }
}
void validate_utf8(std::string_view s) {
  for (std::size_t i = 0; i < s.size();) {
    auto c = static_cast<unsigned char>(s[i++]);
    std::uint32_t scalar = c;
    unsigned n = 0;
    std::uint32_t minimum = 0;
    if (c >= 0xc2 && c <= 0xdf) {
      n = 1;
      scalar = c & 31;
      minimum = 0x80;
    } else if (c >= 0xe0 && c <= 0xef) {
      n = 2;
      scalar = c & 15;
      minimum = 0x800;
    } else if (c >= 0xf0 && c <= 0xf4) {
      n = 3;
      scalar = c & 7;
      minimum = 0x10000;
    } else if (c >= 0x80)
      invalid();
    while (n--) {
      if (i == s.size())
        invalid();
      c = static_cast<unsigned char>(s[i++]);
      if ((c & 0xc0) != 0x80)
        invalid();
      scalar = (scalar << 6) | (c & 63);
    }
    if (scalar < minimum || !is_valid_xml_scalar(scalar))
      invalid();
  }
}
auto decode(std::string_view s) -> std::string {
  std::string out;
  for (std::size_t i = 0; i < s.size();) {
    if (s[i] != '&') {
      out += s[i++];
      continue;
    }
    auto end = s.find(';', ++i);
    if (end == s.npos)
      invalid();
    auto e = s.substr(i, end - i);
    if (e == "amp")
      out += '&';
    else if (e == "lt")
      out += '<';
    else if (e == "gt")
      out += '>';
    else if (e == "quot")
      out += '"';
    else if (e == "apos")
      out += '\'';
    else {
      if (e.empty() || e.front() != '#')
        invalid();
      e.remove_prefix(1);
      int base = 10;
      if (!e.empty() && (e.front() == 'x' || e.front() == 'X')) {
        base = 16;
        e.remove_prefix(1);
      }
      std::uint32_t c = 0;
      const auto result =
          std::from_chars(e.data(), e.data() + e.size(), c, base);
      if (result.ec != std::errc{} || result.ptr != e.data() + e.size())
        invalid();
      append_scalar(out, c);
    }
    i = end + 1;
  }
  return out;
}
} // namespace

auto parse_elements(std::string_view input, ElementLimits limits)
    -> std::vector<Element> {
  if (input.size() > limits.bytes)
    invalid();
  validate_utf8(input);
  std::vector<Element> result;
  std::vector<std::string> stack;
  std::size_t p = 0;
  auto skip = [&] {
    while (p < input.size() && space(input[p]))
      ++p;
  };
  auto name = [&] {
    auto start = p;
    while (p < input.size() && name_char(input[p]))
      ++p;
    auto s = input.substr(start, p - start);
    if (!valid_name(s))
      invalid();
    return std::string(s);
  };
  while (p < input.size()) {
    if (result.size() >= limits.nodes)
      invalid();
    Element e{Element::Kind::Text, {}, {}, {}};
    if (input[p] != '<') {
      auto end = input.find('<', p);
      if (end == input.npos)
        end = input.size();
      e.text = decode(input.substr(p, end - p));
      p = end;
    } else {
      ++p;
      bool close = p < input.size() && input[p] == '/';
      if (close)
        ++p;
      e.name = name();
      e.kind = close ? Element::Kind::Close : Element::Kind::Open;
      while (true) {
        auto before = p;
        skip();
        if (p == input.size())
          invalid();
        if (input[p] == '>') {
          ++p;
          break;
        }
        if (!close && input[p] == '/' && p + 1 < input.size() &&
            input[p + 1] == '>') {
          p += 2;
          e.kind = Element::Kind::Empty;
          break;
        }
        if (close || p == before || e.attributes.size() >= limits.attributes)
          invalid();
        auto key = name();
        const auto key_end = p;
        skip();
        std::string value = "true";
        if (p < input.size() && input[p] == '=') {
          ++p;
          skip();
          if (p == input.size() || (input[p] != '\'' && input[p] != '"'))
            invalid();
          const char quote = input[p++];
          const auto end = input.find(quote, p);
          if (end == input.npos ||
              input.substr(p, end - p).find('<') != input.npos)
            invalid();
          value = decode(input.substr(p, end - p));
          p = end + 1;
        } else {
          // Leave the separator for the next attribute or tag delimiter.
          p = key_end;
          e.valueless_attributes.insert(key);
        }
        if (!e.attributes.emplace(std::move(key), std::move(value)).second)
          invalid();
      }
      if (close) {
        if (stack.empty() || stack.back() != e.name)
          invalid();
        stack.pop_back();
      } else {
        if (stack.size() >= limits.depth)
          invalid();
        if (e.kind == Element::Kind::Open)
          stack.push_back(e.name);
      }
    }
    result.push_back(std::move(e));
  }
  if (!stack.empty())
    invalid();
  return result;
}

auto serialize_elements(const std::vector<Element> &elements,
                        ElementLimits limits) -> std::string {
  if (elements.size() > limits.nodes)
    invalid();
  std::string out;
  auto append = [&](std::string_view s) {
    if (s.size() > limits.bytes - out.size())
      invalid();
    out += s;
  };
  auto escape = [&](std::string_view s) {
    validate_utf8(s);
    for (char c : s) {
      switch (c) {
      case '&':
        append("&amp;");
        break;
      case '<':
        append("&lt;");
        break;
      case '>':
        append("&gt;");
        break;
      case '"':
        append("&quot;");
        break;
      case '\'':
        append("&apos;");
        break;
      default:
        append(std::string_view(&c, 1));
      }
    }
  };
  for (const auto &e : elements) {
    if (e.kind == Element::Kind::Text) {
      if (!e.name.empty() || !e.attributes.empty())
        invalid();
      escape(e.text);
      continue;
    }
    if (!valid_name(e.name) || !e.text.empty() ||
        e.attributes.size() > limits.attributes)
      invalid();
    append(e.kind == Element::Kind::Close ? "</" : "<");
    append(e.name);
    if (e.kind == Element::Kind::Close && !e.attributes.empty())
      invalid();
    for (const auto &[k, v] : e.attributes) {
      if (!valid_name(k))
        invalid();
      append(" ");
      append(k);
      // Satori interprets a bare attribute as boolean true.
      if (v == "true" && e.valueless_attributes.contains(k))
        continue;
      append("=\"");
      escape(v);
      append("\"");
    }
    append(e.kind == Element::Kind::Empty ? "/>" : ">");
  }
  // Reuse the bounded grammar/depth validation, without recursive traversal.
  (void)parse_elements(out, limits);
  return out;
}

namespace bot = obcx::bot;
namespace {
using MediaKind = bot::SatoriMediaId::Kind;
auto attribute(const Element &e, const std::string &name) -> std::string_view {
  if (const auto it = e.attributes.find(name);
      it != e.attributes.end() && !e.valueless_attributes.contains(name))
    return it->second;
  return {};
}

auto media_kind(std::string_view tag) -> std::optional<MediaKind> {
  if (tag == "img")
    return MediaKind::Image;
  if (tag == "audio")
    return MediaKind::Audio;
  if (tag == "video")
    return MediaKind::Video;
  if (tag == "file")
    return MediaKind::File;
  return std::nullopt;
}

auto text_style_from_tag(std::string_view tag)
    -> std::optional<bot::TextStyle> {
  if (tag == "b" || tag == "strong")
    return bot::TextStyle::Bold;
  if (tag == "i" || tag == "em")
    return bot::TextStyle::Italic;
  if (tag == "code")
    return bot::TextStyle::Code;
  return std::nullopt;
}

auto tag_for_text_style(bot::TextStyle style) -> std::string_view {
  switch (style) {
  case bot::TextStyle::Bold:
    return "b";
  case bot::TextStyle::Italic:
    return "i";
  case bot::TextStyle::Code:
    return "code";
  }
  invalid();
}
} // namespace

auto portable_media_kind(MediaKind kind) -> bot::MediaKind {
  switch (kind) {
  case MediaKind::Image:
    return bot::MediaKind::Image;
  case MediaKind::Audio:
    return bot::MediaKind::Audio;
  case MediaKind::Video:
    return bot::MediaKind::Video;
  case MediaKind::File:
    return bot::MediaKind::File;
  }
  invalid();
}

auto valid_asset_url(std::string_view url) -> bool {
  if (url.empty() || url.size() > 8192 ||
      url.find_first_of("#\\") != url.npos ||
      std::ranges::any_of(
          url, [](unsigned char c) { return c <= 0x20 || c == 0x7f; }))
    return false;
  if (url.starts_with("internal:"))
    return url.size() > 9;
  if (url.starts_with("satori:"))
    return url.size() > 7;
  if (url.starts_with("https://"))
    url.remove_prefix(8);
  else if (url.starts_with("http://"))
    url.remove_prefix(7);
  else
    return false;
  const auto authority = url.substr(0, url.find_first_of("/?"));
  return !authority.empty() && authority.find_first_of("@%") == authority.npos;
}

auto decode_body(std::string_view markup, const bot::MessageRef &source,
                 const MediaRegistrar &register_media) -> DecodedBody {
  source.validate();
  const auto &installation = source.conversation.installation;
  if (installation.platform != bot::Platform::Satori)
    invalid();
  const auto elements = parse_elements(markup, message_element_limits);
  DecodedBody result;
  bot::ReceivedRichText text;
  std::vector<bot::TextStyle> active_styles;
  auto append = [&](std::string_view value) {
    if (value.empty())
      return;
    if (!text.empty()) {
      if (auto *last = std::get_if<bot::Text>(&text.back());
          last && last->styles == active_styles) {
        last->content += value;
        return;
      }
    }
    text.emplace_back(bot::Text{std::string(value), active_styles});
  };
  auto flush = [&] {
    if (!text.empty())
      result.body.emplace_back(std::exchange(text, {}));
  };
  struct Frame {
    bool literal_only;
    bool hidden;
    std::string_view href;
    std::optional<bot::TextStyle> added_style;
  };
  std::vector<Frame> stack;
  const auto &route =
      std::get<bot::SatoriConversationId>(source.conversation.id);
  for (std::size_t i = 0; i < elements.size(); ++i) {
    const auto &e = elements[i];
    const bool literal = !stack.empty() && stack.back().literal_only;
    const bool hidden = !stack.empty() && stack.back().hidden;
    if (e.kind == Element::Kind::Close) {
      if (!stack.back().href.empty()) {
        append(" (");
        append(stack.back().href);
        append(")");
      }
      if (stack.back().added_style)
        std::erase(active_styles, *stack.back().added_style);
      stack.pop_back();
      continue;
    }
    if (e.kind == Element::Kind::Text) {
      if (!hidden)
        append(e.text);
      continue;
    }
    Frame next{literal, hidden, {}, std::nullopt};
    if (!hidden) {
      if (e.name == "text") {
        append(attribute(e, "content"));
      } else if (e.name == "br") {
        append("\n");
        next.literal_only = true;
      } else if (literal) {
        // Unknown containers never confer mention, reply or media authority.
        append(attribute(e, "text"));
      } else if (const auto style = text_style_from_tag(e.name)) {
        if (e.kind == Element::Kind::Open &&
            std::ranges::find(active_styles, *style) == active_styles.end()) {
          active_styles.push_back(*style);
          next.added_style = *style;
        }
      } else if (e.name == "a") {
        const auto href = attribute(e, "href");
        if (e.kind == Element::Kind::Empty)
          append(href);
        else
          next.href = href;
        next.literal_only = true;
      } else if (e.name == "at") {
        const auto type = attribute(e, "type");
        const auto id = attribute(e, "id");
        if (type == "all")
          text.emplace_back(bot::MentionEveryone{});
        else if (type == "here")
          append("@here");
        else if ((type.empty() || type == "user") && !id.empty()) {
          bot::UserRef user{installation, bot::SatoriUserId{std::string(id)}};
          user.validate();
          text.emplace_back(bot::Mention{std::move(user)});
        } else {
          append(attribute(e, "name"));
        }
        next.literal_only = true;
      } else if (e.name == "quote") {
        const auto id = attribute(e, "id");
        // Koishi can embed a quote's native channel. Do not silently turn an
        // explicitly foreign or incomplete channel into local evidence.
        bool local = true;
        if (e.kind == Element::Kind::Open) {
          std::size_t depth = 0;
          for (auto j = i + 1; j < elements.size(); ++j) {
            const auto &child = elements[j];
            if (child.kind == Element::Kind::Close) {
              if (!depth)
                break;
              --depth;
            } else {
              if (!depth && child.name == "channel" &&
                  attribute(child, "id") != route.channel_id) {
                local = false;
                break;
              }
              if (child.kind == Element::Kind::Open)
                ++depth;
            }
          }
        }
        if (!result.reply && local && !id.empty()) {
          const bot::MessageRef target{source.conversation,
                                       bot::SatoriMessageId{std::string(id)}};
          auto ref = bot::binding::EvidenceFactory::reply_ref(
              source, target,
              boost::uuids::to_string(boost::uuids::random_generator_pure{}()));
          result.reply = bot::binding::EvidenceFactory::reply_info(
              source, std::move(ref), std::nullopt,
              bot::ReplyRelation::SameConversation,
              bot::ReplyAvailability::ReferenceOnly);
        }
        next.hidden = true; // Quoted content is not part of this message.
      } else if (const auto kind = media_kind(e.name)) {
        flush();
        const auto src = attribute(e, "src");
        auto receipt = valid_asset_url(src) && register_media
                           ? register_media(*kind, src)
                           : std::nullopt;
        if (receipt) {
          receipt->validate();
          const auto *media = std::get_if<bot::SatoriMediaId>(&receipt->id);
          if (receipt->installation != installation || !media ||
              media->kind != *kind)
            invalid();
          result.body.emplace_back(
              bot::ReceivedMedia{std::move(*receipt),
                                 portable_media_kind(*kind),
                                 {},
                                 std::nullopt,
                                 {}});
        } else {
          result.body.emplace_back(
              bot::UnsupportedContent{e.name, std::nullopt});
        }
        next.literal_only = true;
      } else {
        append(attribute(e, "text"));
        next.literal_only = true;
      }
    }
    if (e.kind == Element::Kind::Open)
      stack.push_back(next);
  }
  flush();
  return result;
}

auto encode_body(const bot::ConversationRef &target,
                 const bot::MessageBody &body,
                 const std::optional<bot::MessageRef> &reply,
                 const std::vector<std::optional<std::string>> &uploads)
    -> std::string {
  target.validate();
  if (target.installation.platform != bot::Platform::Satori || body.empty() ||
      body.size() > message_element_limits.nodes ||
      uploads.size() != body.size())
    invalid();
  std::vector<Element> elements;
  std::size_t bytes = 0;
  auto charge = [&](std::size_t size) {
    if (elements.size() >= message_element_limits.nodes ||
        size > message_element_limits.bytes - bytes)
      invalid();
    bytes += size;
  };
  auto tag = [&](std::string name, std::string key, std::string_view value,
                 std::string_view filename = {}) {
    charge(value.size());
    charge(filename.size());
    Element e{Element::Kind::Empty,
              std::move(name),
              {},
              {{std::move(key), std::string(value)}}};
    if (!filename.empty())
      e.attributes.emplace("title", filename);
    elements.push_back(std::move(e));
  };
  if (reply) {
    reply->validate();
    if (reply->conversation != target)
      invalid();
    tag("quote", "id", std::get<bot::SatoriMessageId>(reply->id).id);
  }
  auto rich = [&](const bot::RichText &runs) {
    for (const auto &run : runs) {
      if (const auto *text = std::get_if<bot::Text>(&run)) {
        if (text->content.size() > message_element_limits.bytes - bytes)
          invalid();
        text->validate();
        for (const auto style : text->styles) {
          const auto tag_name = tag_for_text_style(style);
          charge(tag_name.size() + 2);
          elements.push_back(
              {Element::Kind::Open, std::string(tag_name), {}, {}});
        }
        // The portable contract has text but no separate break/link block.
        // Encode newlines as Satori breaks; link observations stay literal.
        std::string_view remaining = text->content;
        while (!remaining.empty()) {
          const auto newline = remaining.find('\n');
          const auto line = remaining.substr(0, newline);
          if (!line.empty()) {
            charge(line.size());
            elements.push_back(
                {Element::Kind::Text, {}, std::string(line), {}});
          }
          if (newline == remaining.npos)
            break;
          charge(1);
          elements.push_back({Element::Kind::Empty, "br", {}, {}});
          remaining.remove_prefix(newline + 1);
        }
        for (auto it = text->styles.rbegin(); it != text->styles.rend(); ++it) {
          const auto tag_name = tag_for_text_style(*it);
          charge(tag_name.size() + 3);
          elements.push_back(
              {Element::Kind::Close, std::string(tag_name), {}, {}});
        }
      } else {
        const auto &user = std::get<bot::Mention>(run).user;
        user.validate();
        if (user.installation != target.installation)
          invalid();
        tag("at", "id", std::get<bot::SatoriUserId>(user.id).id);
      }
    }
  };
  for (std::size_t i = 0; i < body.size(); ++i) {
    std::visit(
        [&](const auto &part) {
          using T = std::decay_t<decltype(part)>;
          if constexpr (std::is_same_v<T, bot::RichText>) {
            if (part.empty() || uploads[i])
              invalid();
            rich(part);
          } else {
            const auto &url = uploads[i];
            if (!url || !valid_asset_url(*url))
              invalid();
            if constexpr (std::is_same_v<T, bot::Image> ||
                          std::is_same_v<T, bot::Animation>)
              tag("img", "src", *url);
            else if constexpr (std::is_same_v<T, bot::Video>)
              tag("video", "src", *url);
            else if constexpr (std::is_same_v<T, bot::Audio>)
              tag("audio", "src", *url);
            else {
              bot::detail::validate_identifier(part.filename, "filename", 1024);
              tag("file", "src", *url, part.filename);
            }
            rich(part.caption);
          }
        },
        body[i]);
  }
  return serialize_elements(elements, message_element_limits);
}
} // namespace obcx::satori::adapter
