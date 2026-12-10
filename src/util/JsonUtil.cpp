#include "util/JsonUtil.h"

#include <algorithm>
#include <cctype>

namespace funshi::mcp::util {

namespace {

std::string trim(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) {
        b++;
    }
    size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) {
        e--;
    }
    return s.substr(b, e - b);
}

bool findKeyPos(const std::string& json, const std::string& key, size_t& posAfterColon) {
    const std::string needle = "\"" + key + "\"";
    size_t p = json.find(needle);
    if (p == std::string::npos) {
        return false;
    }
    size_t q = p + needle.size();
    while (q < json.size() && std::isspace(static_cast<unsigned char>(json[q]))) {
        q++;
    }
    if (q >= json.size() || json[q] != ':') {
        return false;
    }
    q++;
    while (q < json.size() && std::isspace(static_cast<unsigned char>(json[q]))) {
        q++;
    }
    posAfterColon = q;
    return true;
}

} // namespace

std::string jsonEscape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
        case '\\': out += "\\\\"; break;
        case '"': out += "\\\""; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default: out += c; break;
        }
    }
    return out;
}

bool jsonHasKey(const std::string& json, const std::string& key) {
    size_t dummy = 0;
    return findKeyPos(json, key, dummy);
}

std::string jsonGetStringField(const std::string& json, const std::string& key) {
    size_t q = 0;
    if (!findKeyPos(json, key, q)) {
        return "";
    }
    if (q >= json.size() || json[q] != '"') {
        return "";
    }
    q++;
    std::string out;
    while (q < json.size()) {
        char c = json[q++];
        if (c == '\\') {
            if (q >= json.size()) {
                break;
            }
            char e = json[q++];
            switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            default: out += e; break;
            }
        } else if (c == '"') {
            return out;
        } else {
            out += c;
        }
    }
    return "";
}

bool jsonExtractObjectByKey(const std::string& json, const std::string& key, std::string& outObject) {
    size_t q = 0;
    if (!findKeyPos(json, key, q)) {
        return false;
    }
    if (q >= json.size() || json[q] != '{') {
        return false;
    }
    int depth = 0;
    bool inStr = false;
    for (size_t i = q; i < json.size(); ++i) {
        char c = json[i];
        if (inStr) {
            if (c == '\\') {
                i++;
                continue;
            }
            if (c == '"') {
                inStr = false;
            }
            continue;
        }
        if (c == '"') {
            inStr = true;
            continue;
        }
        if (c == '{') {
            depth++;
        } else if (c == '}') {
            depth--;
            if (depth == 0) {
                outObject = json.substr(q, i - q + 1);
                return true;
            }
        }
    }
    return false;
}

bool jsonExtractArrayByKey(const std::string& json, const std::string& key, std::string& outArray) {
    size_t q = 0;
    if (!findKeyPos(json, key, q)) {
        return false;
    }
    if (q >= json.size() || json[q] != '[') {
        return false;
    }
    int depth = 0;
    bool inStr = false;
    for (size_t i = q; i < json.size(); ++i) {
        char c = json[i];
        if (inStr) {
            if (c == '\\') {
                i++;
                continue;
            }
            if (c == '"') {
                inStr = false;
            }
            continue;
        }
        if (c == '"') {
            inStr = true;
            continue;
        }
        if (c == '[') {
            depth++;
        } else if (c == ']') {
            depth--;
            if (depth == 0) {
                outArray = json.substr(q, i - q + 1);
                return true;
            }
        }
    }
    return false;
}

} // namespace funshi::mcp::util