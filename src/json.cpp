// json.cpp - 极简 JSON 实现
#include "json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

void AppendUtf8(std::string& out, unsigned cp) {
    if (cp < 0x80) {
        out += (char)cp;
    } else if (cp < 0x800) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    } else {
        out += (char)(0xF0 | (cp >> 18));
        out += (char)(0x80 | ((cp >> 12) & 0x3F));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
}

void AppendQuoted(std::string& out, const std::string& s) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += (char)c;
                }
        }
    }
    out += '"';
}

struct Parser {
    const std::string& s;
    size_t p = 0;
    std::string err;
    explicit Parser(const std::string& text) : s(text) {}

    void SkipWs() {
        while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r' || s[p] == '\n')) ++p;
    }

    bool Fail(const std::string& m) {
        if (err.empty()) err = m + "（位置 " + std::to_string(p) + "）";
        return false;
    }

    bool ParseValue(Json& out, int depth) {
        if (depth > 256) return Fail("嵌套过深");
        SkipWs();
        if (p >= s.size()) return Fail("内容不完整");
        char c = s[p];
        if (c == '{') return ParseObject(out, depth);
        if (c == '[') return ParseArray(out, depth);
        if (c == '"') {
            out.type = Json::Type::Str;
            return ParseString(out.str);
        }
        if (c == 't') return ParseLiteral("true", Json::MakeBool(true), out);
        if (c == 'f') return ParseLiteral("false", Json::MakeBool(false), out);
        if (c == 'n') return ParseLiteral("null", Json(), out);
        return ParseNumber(out);
    }

    bool ParseLiteral(const char* lit, Json value, Json& out) {
        size_t n = std::strlen(lit);
        if (s.compare(p, n, lit) != 0) return Fail("非法字面量");
        p += n;
        out = value;
        return true;
    }

    bool ParseString(std::string& out) {
        out.clear();
        if (s[p] != '"') return Fail("缺少引号");
        ++p;
        while (p < s.size()) {
            unsigned char c = (unsigned char)s[p++];
            if (c == '"') return true;
            if (c == '\\') {
                if (p >= s.size()) return Fail("转义不完整");
                char e = s[p++];
                switch (e) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u': {
                        if (p + 4 > s.size()) return Fail("\\u 不完整");
                        unsigned cp = 0;
                        for (int k = 0; k < 4; ++k) {
                            char h = s[p + k];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
                            else return Fail("\\u 非法十六进制");
                        }
                        p += 4;
                        if (cp >= 0xD800 && cp <= 0xDBFF && p + 6 <= s.size() && s[p] == '\\' &&
                            s[p + 1] == 'u') {
                            unsigned low = 0;
                            bool okLow = true;
                            for (int k = 0; k < 4; ++k) {
                                char h = s[p + 2 + k];
                                low <<= 4;
                                if (h >= '0' && h <= '9') low |= (unsigned)(h - '0');
                                else if (h >= 'a' && h <= 'f') low |= (unsigned)(h - 'a' + 10);
                                else if (h >= 'A' && h <= 'F') low |= (unsigned)(h - 'A' + 10);
                                else { okLow = false; break; }
                            }
                            if (okLow && low >= 0xDC00 && low <= 0xDFFF) {
                                p += 6;
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                            }
                        }
                        AppendUtf8(out, cp);
                        break;
                    }
                    default: return Fail("未知转义");
                }
                continue;
            }
            out += (char)c;
        }
        return Fail("字符串未结束");
    }

    bool ParseNumber(Json& out) {
        size_t start = p;
        if (p < s.size() && (s[p] == '-' || s[p] == '+')) ++p;
        bool isFloat = false;
        while (p < s.size()) {
            char c = s[p];
            if (c >= '0' && c <= '9') {
                ++p;
            } else if (c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-') {
                isFloat = true;
                ++p;
            } else {
                break;
            }
        }
        if (p == start) return Fail("非法数值");
        std::string token = s.substr(start, p - start);
        if (isFloat) {
            out.type = Json::Type::Num;
            out.num = std::strtod(token.c_str(), nullptr);
        } else {
            out.type = Json::Type::Int;
            out.i = std::strtoll(token.c_str(), nullptr, 10);
            out.num = (double)out.i;
        }
        return true;
    }

    bool ParseArray(Json& out, int depth) {
        out = Json::MakeArray();
        ++p;  // [
        SkipWs();
        if (p < s.size() && s[p] == ']') {
            ++p;
            return true;
        }
        for (;;) {
            Json item;
            if (!ParseValue(item, depth + 1)) return false;
            out.arr.push_back(std::move(item));
            SkipWs();
            if (p >= s.size()) return Fail("数组未结束");
            if (s[p] == ',') {
                ++p;
                continue;
            }
            if (s[p] == ']') {
                ++p;
                return true;
            }
            return Fail("数组分隔符错误");
        }
    }

    bool ParseObject(Json& out, int depth) {
        out = Json::MakeObject();
        ++p;  // {
        SkipWs();
        if (p < s.size() && s[p] == '}') {
            ++p;
            return true;
        }
        for (;;) {
            SkipWs();
            if (p >= s.size() || s[p] != '"') return Fail("对象键必须是字符串");
            std::string key;
            if (!ParseString(key)) return false;
            SkipWs();
            if (p >= s.size() || s[p] != ':') return Fail("缺少冒号");
            ++p;
            Json value;
            if (!ParseValue(value, depth + 1)) return false;
            out.obj.emplace_back(std::move(key), std::move(value));
            SkipWs();
            if (p >= s.size()) return Fail("对象未结束");
            if (s[p] == ',') {
                ++p;
                continue;
            }
            if (s[p] == '}') {
                ++p;
                return true;
            }
            return Fail("对象分隔符错误");
        }
    }
};

}  // namespace

Json Json::Parse(const std::string& text, std::string* err) {
    Parser p(text);
    Json root;
    if (!p.ParseValue(root, 0)) {
        if (err) *err = p.err;
        return Json();
    }
    p.SkipWs();
    if (p.p != text.size()) {
        if (err) *err = "末尾存在多余内容";
        return Json();
    }
    return root;
}

Json Json::MakeObject() {
    Json j;
    j.type = Type::Obj;
    return j;
}

Json Json::MakeArray() {
    Json j;
    j.type = Type::Arr;
    return j;
}

Json Json::MakeString(const std::string& v) {
    Json j;
    j.type = Type::Str;
    j.str = v;
    return j;
}

Json Json::MakeNumber(double v) {
    Json j;
    j.type = Type::Num;
    j.num = v;
    return j;
}

Json Json::MakeInt(int64_t v) {
    Json j;
    j.type = Type::Int;
    j.i = v;
    j.num = (double)v;
    return j;
}

Json Json::MakeBool(bool v) {
    Json j;
    j.type = Type::Bool;
    j.b = v;
    return j;
}

const Json* Json::Find(const std::string& key) const {
    if (type != Type::Obj) return nullptr;
    for (const auto& kv : obj) {
        if (kv.first == key) return &kv.second;
    }
    return nullptr;
}

Json& Json::operator[](const std::string& key) {
    if (type != Type::Obj) *this = MakeObject();
    for (auto& kv : obj) {
        if (kv.first == key) return kv.second;
    }
    obj.emplace_back(key, Json());
    return obj.back().second;
}

void Json::Set(const std::string& key, Json value) { (*this)[key] = std::move(value); }

void Json::Push(Json value) {
    if (type != Type::Arr) *this = MakeArray();
    arr.push_back(std::move(value));
}

std::string Json::AsStr(const std::string& def) const { return type == Type::Str ? str : def; }

int64_t Json::AsInt(int64_t def) const {
    if (type == Type::Int) return i;
    if (type == Type::Num) return (int64_t)num;
    return def;
}

double Json::AsNum(double def) const {
    if (type == Type::Num) return num;
    if (type == Type::Int) return (double)i;
    return def;
}

bool Json::AsBool(bool def) const {
    if (type == Type::Bool) return b;
    return def;
}

std::string Json::Dump(bool pretty) const {
    std::string out;
    DumpTo(out, pretty, 0);
    return out;
}

void Json::DumpTo(std::string& out, bool pretty, int indent) const {
    switch (type) {
        case Type::Null:
            out += "null";
            break;
        case Type::Bool:
            out += b ? "true" : "false";
            break;
        case Type::Int:
            out += std::to_string(i);
            break;
        case Type::Num: {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.15g", num);
            std::string t = buf;
            if (t.find_first_of(".eE") == std::string::npos) t += ".0";
            out += t;
            break;
        }
        case Type::Str:
            AppendQuoted(out, str);
            break;
        case Type::Arr: {
            out += '[';
            for (size_t k = 0; k < arr.size(); ++k) {
                if (k) out += ',';
                if (pretty) {
                    out += '\n';
                    out.append((size_t)indent + 2, ' ');
                }
                arr[k].DumpTo(out, pretty, indent + 2);
            }
            if (pretty && !arr.empty()) {
                out += '\n';
                out.append((size_t)indent, ' ');
            }
            out += ']';
            break;
        }
        case Type::Obj: {
            out += '{';
            for (size_t k = 0; k < obj.size(); ++k) {
                if (k) out += ',';
                if (pretty) {
                    out += '\n';
                    out.append((size_t)indent + 2, ' ');
                }
                AppendQuoted(out, obj[k].first);
                out += pretty ? ": " : ":";
                obj[k].second.DumpTo(out, pretty, indent + 2);
            }
            if (pretty && !obj.empty()) {
                out += '\n';
                out.append((size_t)indent, ' ');
            }
            out += '}';
            break;
        }
    }
}
