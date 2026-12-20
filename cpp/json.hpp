#pragma once
#include "common.hpp"

namespace json {
static std::string Escape(const std::string& in) {
    std::string o;
    o.reserve(in.size() + 16);
    for (unsigned char c : in) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (c < 0x20) { char b[8]; snprintf(b, 8, "\\u%04x", c); o += b; }
                else o.push_back((char)c);
        }
    }
    return o;
}

// Strict shape checks keep nested ids, tool messages and error bodies out of usage.
struct Value {
    char kind = 0;
    string text;
    std::map<string, Value> object;
    vector<Value> array;
    const Value& operator[](const string& k) const {
        static const Value missing;
        auto it = object.find(k);
        return it == object.end() ? missing : it->second;
    }
    Count count() const {
        if (!kind || kind == 'n') return -1;
        if (kind != '#' || text.find_first_not_of("0123456789") != string::npos || text.size() > 10)
            throw std::runtime_error("usage");
        return std::stoll(text);
    }
};

class Parser {
    const string& data;
    size_t pos = 0, nodes = 0;
    static void check(bool ok) {
        if (!ok) throw std::runtime_error("JSON");
    }
    void ws() { while (pos < data.size() && strchr(" \t\r\n", data[pos])) ++pos; }
    bool take(char c) {
        if (pos == data.size() || data[pos] != c) return false;
        ++pos;
        return true;
    }
    wchar_t hex() {
        unsigned out = 0;
        for (int i = 0; i < 4; ++i) {
            unsigned char c = data.at(pos++);
            check(isxdigit(c));
            out = (out << 4) + (isdigit(c) ? c - '0' : tolower(c) - 'a' + 10);
        }
        return (wchar_t)out;
    }
    string readString() {
        check(take('"'));
        string out;
        while (!take('"')) {
            unsigned char c = data.at(pos++);
            check(c >= 32);
            if (c != '\\') { out += c; continue; }
            char esc = data.at(pos++);
            if (esc == 'u') {
                wstring unit(1, hex());
                if (IS_HIGH_SURROGATE(unit[0])) {
                    check(take('\\') && take('u'));
                    unit += hex();
                    check(IS_LOW_SURROGATE(unit[1]));
                } else check(!IS_LOW_SURROGATE(unit[0]));
                out += U8(unit);
            } else {
                const string escapes = "\"\\/bfnrt";
                auto at = escapes.find(esc);
                check(at != string::npos);
                out += "\"\\/\b\f\n\r\t"[at];
            }
        }
        return out;
    }
    void digits() {
        size_t start = pos;
        while (pos < data.size() && data[pos] >= '0' && data[pos] <= '9') ++pos;
        check(pos > start);
    }
    Value parse(int depth) {
        check(depth <= 48 && ++nodes < 150000);
        ws();
        Value v;
        v.kind = data.at(pos);
        if (take('{')) {
            ws();
            if (!take('}')) {
                do {
                    ws();
                    string key = readString();
                    ws();
                    check(take(':'));
                    v.object[key] = parse(depth + 1);
                    ws();
                } while (take(','));
                check(take('}'));
            }
        } else if (take('[')) {
            ws();
            if (!take(']')) {
                do { v.array.push_back(parse(depth + 1)); ws(); } while (take(','));
                check(take(']'));
            }
        } else if (v.kind == '"') v.text = readString();
        else if (data.compare(pos, 4, "true") == 0 || data.compare(pos, 4, "null") == 0) pos += 4;
        else if (data.compare(pos, 5, "false") == 0) pos += 5;
        else {
            size_t start = pos;
            take('-');
            if (!take('0')) digits();
            if (take('.')) digits();
            if (take('e') || take('E')) { if (!take('+')) take('-'); digits(); }
            v.kind = '#';
            v.text = data.substr(start, pos - start);
        }
        return v;
    }
public:
    explicit Parser(const string& s) : data(s) {}
    Value read() {
        Value result = parse(0);
        ws();
        check(pos == data.size());
        return result;
    }
};
} // namespace json
