// text.cpp -- see text.hpp.
#include "text.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>   // NormalizeString (normaliz)
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace crate {

namespace {

void put(unsigned cp, std::string& out) {
  if (cp < 0x80) {
    out += static_cast<char>(cp);
  } else if (cp < 0x800) {
    out += static_cast<char>(0xC0 | (cp >> 6));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    out += static_cast<char>(0xE0 | (cp >> 12));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (cp >> 18));
    out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  }
}

// a "word" character as Python's \w sees one, near enough: letters, digits,
// underscore, and any byte of a multi-byte UTF-8 character (accented letters)
bool word(unsigned char c) { return std::isalnum(c) || c == '_' || c >= 0x80; }

bool ieq(const std::string& s, size_t at, const char* w) {
  for (size_t k = 0; w[k]; ++k)
    if (at + k >= s.size() || std::tolower(static_cast<unsigned char>(s[at + k])) != w[k]) return false;
  return true;
}

}  // namespace

std::string latin1_to_utf8(const std::string& s) {
  std::string out;
  for (unsigned char c : s) put(c, out);
  return out;
}

std::string utf16_to_utf8(const std::string& s, bool big_endian) {
  size_t i = 0;
  if (s.size() >= 2) {
    const unsigned char a = static_cast<unsigned char>(s[0]), b = static_cast<unsigned char>(s[1]);
    if (a == 0xFF && b == 0xFE) big_endian = false, i = 2;
    else if (a == 0xFE && b == 0xFF) big_endian = true, i = 2;
  }
  std::string out;
  for (; i + 1 < s.size(); i += 2) {
    const unsigned a = static_cast<unsigned char>(s[i]), b = static_cast<unsigned char>(s[i + 1]);
    unsigned u = big_endian ? (a << 8 | b) : (b << 8 | a);
    if (u >= 0xD800 && u < 0xDC00 && i + 3 < s.size()) {
      const unsigned c = static_cast<unsigned char>(s[i + 2]), d = static_cast<unsigned char>(s[i + 3]);
      const unsigned lo = big_endian ? (c << 8 | d) : (d << 8 | c);
      if (lo >= 0xDC00 && lo < 0xE000) {
        u = 0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00);
        i += 2;
      }
    }
    put(u, out);
  }
  return out;
}

bool valid_utf8(const std::string& s) {
  for (size_t i = 0; i < s.size();) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    const int n = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
    if (n < 0 || i + static_cast<size_t>(n) >= s.size() + (n == 0 ? 1 : 0)) return false;
    for (int k = 1; k <= n; ++k)
      if ((static_cast<unsigned char>(s[i + static_cast<size_t>(k)]) >> 6) != 2) return false;
    i += static_cast<size_t>(n) + 1;
  }
  return true;
}

std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && (std::isspace(static_cast<unsigned char>(s[a])) || s[a] == '\0')) ++a;
  while (b > a && (std::isspace(static_cast<unsigned char>(s[b - 1])) || s[b - 1] == '\0')) --b;
  return s.substr(a, b - a);
}

std::string norm(const std::string& s) {
  std::string out;
  bool space = false;
  for (unsigned char c : s) {
    if (word(c)) {
      if (space && !out.empty()) out += ' ';
      space = false;
      out += static_cast<char>(c < 0x80 ? std::tolower(c) : c);
    } else {
      space = true;
    }
  }
  return out;
}

std::vector<std::string> split_artists(const std::string& s) {
  std::vector<std::string> parts;
  std::string cur;
  auto cut = [&] {
    const std::string t = trim(cur);
    if (!t.empty()) parts.push_back(t);
    cur.clear();
  };
  for (size_t i = 0; i < s.size();) {
    const char c = s[i];
    if (c == ';' || c == '/' || c == ',' || c == '&') {
      cut(), ++i;
      continue;
    }
    const bool boundary = i == 0 || !word(static_cast<unsigned char>(s[i - 1]));
    bool split = false;
    if (boundary) {
      for (const char* w : {"feat", "ft", "vs", "w"}) {
        if (!ieq(s, i, w)) continue;
        size_t j = i + std::char_traits<char>::length(w);
        if (j < s.size() && s[j] == '.') ++j;
        if (j == s.size() || !word(static_cast<unsigned char>(s[j]))) {
          cut(), i = j, split = true;
          break;
        }
      }
      if (!split && (c == 'x' || c == 'X') && (i + 1 == s.size() || !word(static_cast<unsigned char>(s[i + 1])))) {
        cut(), ++i, split = true;
      }
    }
    if (!split) cur += s[i++];
  }
  cut();
  return parts;
}

const char* const kMoods[5] = {"i", "ii", "iii", "iv", "v"};

bool is_mood(const std::string& s) {
  for (const char* m : kMoods)
    if (s == m) return true;
  return false;
}

bool is_known(const std::string& s) { return is_mood(s) || s == "vi"; }

void mood_code(const std::string& comment, std::string& mood, std::string& maybe) {
  mood.clear(), maybe.clear();
  std::vector<std::string> tokens;
  std::string n = norm(comment), t;
  for (size_t i = 0; i <= n.size(); ++i) {
    if (i == n.size() || n[i] == ' ') {
      if (!t.empty()) tokens.push_back(t);
      t.clear();
    } else {
      t += n[i];
    }
  }
  if (tokens.empty()) return;
  const std::set<std::string> distinct(tokens.begin(), tokens.end());
  if (distinct.size() == 1 && is_known(tokens[0])) {
    if (is_mood(tokens[0])) mood = tokens[0];
    return;
  }
  for (const std::string& k : tokens)
    if (is_known(k)) {
      maybe = k;
      return;
    }
}

namespace {

// "25-01" or "2025-01" -> "2025-01"; "" for anything else
std::string month_of(const std::string& p) {
  const size_t dash = p.find('-');
  if (dash == std::string::npos || p.size() - dash != 3) return "";
  const std::string y = p.substr(0, dash), m = p.substr(dash + 1);
  for (char c : y + m)
    if (!std::isdigit(static_cast<unsigned char>(c))) return "";
  if (!(y.size() == 2 || (y.size() == 4 && (y.compare(0, 2, "19") == 0 || y.compare(0, 2, "20") == 0)))) return "";
  const int mm = std::stoi(m);
  if (mm < 1 || mm > 12) return "";
  return (y.size() == 2 ? "20" + y : y) + "-" + m;
}

bool year_of(const std::string& p) {
  if (p.size() != 4) return false;
  for (char c : p)
    if (!std::isdigit(static_cast<unsigned char>(c))) return false;
  return true;
}

}  // namespace

FolderFacts folder_facts(const std::string& rel) {
  std::vector<std::string> parts;
  std::string cur;
  for (char c : rel) {
    if (c == '/' || c == '\\') {
      parts.push_back(cur);
      cur.clear();
    } else {
      cur += c;
    }
  }  // the file's own name (cur) is not a folder
  FolderFacts f;
  for (auto it = parts.rbegin(); it != parts.rend() && f.mood.empty(); ++it) {
    std::string low;
    for (unsigned char c : *it) low += static_cast<char>(std::tolower(c));
    if (is_known(low)) f.mood = low;
  }
  for (const std::string& p : parts)
    if (f.month.empty()) f.month = month_of(p);
  // the shelf: a folder right above a year or a month ("A - House/2025/...")
  for (size_t i = 0; i + 1 < parts.size() && f.shelf.empty(); ++i)
    if ((year_of(parts[i + 1]) || !month_of(parts[i + 1]).empty()) && !year_of(parts[i]) && month_of(parts[i]).empty())
      f.shelf = parts[i];
  return f;
}

std::string nfc(const std::string& s) {
  if (std::all_of(s.begin(), s.end(), [](unsigned char c) { return c < 0x80; })) return s;
#ifdef _WIN32
  const int wn = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0);
  if (wn <= 0) return s;
  std::wstring w(static_cast<size_t>(wn), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), wn);
  int n = NormalizeString(NormalizationC, w.data(), wn, nullptr, 0);   // an estimate
  for (int tries = 0; n > 0 && tries < 4; ++tries) {
    std::wstring out(static_cast<size_t>(n), L'\0');
    const int got = NormalizeString(NormalizationC, w.data(), wn, out.data(), n);
    if (got > 0) {
      out.resize(static_cast<size_t>(got));
      const int k = WideCharToMultiByte(CP_UTF8, 0, out.data(), got, nullptr, 0, nullptr, nullptr);
      std::string r(static_cast<size_t>(k > 0 ? k : 0), '\0');
      if (k > 0) WideCharToMultiByte(CP_UTF8, 0, out.data(), got, r.data(), k, nullptr, nullptr);
      return k > 0 ? r : s;
    }
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) return s;
    n = -got;   // the size it wants
  }
  return s;
#elif defined(__APPLE__)
  CFStringRef in = CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8*>(s.data()),
                                           static_cast<CFIndex>(s.size()), kCFStringEncodingUTF8, false);
  if (!in) return s;
  CFMutableStringRef m = CFStringCreateMutableCopy(nullptr, 0, in);
  CFRelease(in);
  if (!m) return s;
  CFStringNormalize(m, kCFStringNormalizationFormC);
  const CFIndex len = CFStringGetLength(m);
  std::vector<char> buf(static_cast<size_t>(CFStringGetMaximumSizeForEncoding(len, kCFStringEncodingUTF8)) + 1);
  const bool ok = CFStringGetCString(m, buf.data(), static_cast<CFIndex>(buf.size()), kCFStringEncodingUTF8);
  CFRelease(m);
  return ok ? std::string(buf.data()) : s;
#else
  return s;
#endif
}

}  // namespace crate
