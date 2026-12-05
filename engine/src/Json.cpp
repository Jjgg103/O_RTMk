#include "ortmk/Json.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace ortmk::json {

Value Value::array() {
    Value v;
    v.type_ = Type::Array;
    return v;
}

Value Value::object() {
    Value v;
    v.type_ = Type::Object;
    return v;
}

bool Value::asBool() const {
    if (type_ != Type::Bool) throw std::runtime_error("JSON: se esperaba un booleano");
    return bool_;
}

double Value::asNumber() const {
    if (type_ != Type::Number) throw std::runtime_error("JSON: se esperaba un número");
    return number_;
}

const std::string& Value::asString() const {
    if (type_ != Type::String) throw std::runtime_error("JSON: se esperaba una cadena");
    return string_;
}

const std::vector<Value>& Value::items() const {
    if (type_ != Type::Array) throw std::runtime_error("JSON: se esperaba un arreglo");
    return array_;
}

const std::vector<std::pair<std::string, Value>>& Value::members() const {
    if (type_ != Type::Object) throw std::runtime_error("JSON: se esperaba un objeto");
    return object_;
}

const Value* Value::find(std::string_view key) const {
    if (type_ != Type::Object) return nullptr;
    for (const auto& [k, v] : object_)
        if (k == key) return &v;
    return nullptr;
}

Value& Value::operator[](std::string_view key) {
    if (type_ == Type::Null) type_ = Type::Object;
    if (type_ != Type::Object) throw std::runtime_error("JSON: no es un objeto");
    for (auto& [k, v] : object_)
        if (k == key) return v;
    object_.emplace_back(std::string(key), Value());
    return object_.back().second;
}

const Value& Value::at(std::string_view key) const {
    const Value* v = find(key);
    if (!v) throw std::runtime_error("JSON: falta la clave «" + std::string(key) + "»");
    return *v;
}

void Value::push(Value v) {
    if (type_ == Type::Null) type_ = Type::Array;
    if (type_ != Type::Array) throw std::runtime_error("JSON: no es un arreglo");
    array_.push_back(std::move(v));
}

std::size_t Value::size() const {
    if (type_ == Type::Array) return array_.size();
    if (type_ == Type::Object) return object_.size();
    return 0;
}

double Value::get(std::string_view key, double def) const {
    const Value* v = find(key);
    return (v && v->isNumber()) ? v->number_ : def;
}

int Value::getInt(std::string_view key, int def) const {
    const Value* v = find(key);
    return (v && v->isNumber()) ? static_cast<int>(std::lround(v->number_)) : def;
}

bool Value::getBool(std::string_view key, bool def) const {
    const Value* v = find(key);
    return (v && v->isBool()) ? v->bool_ : def;
}

std::string Value::getString(std::string_view key, const std::string& def) const {
    const Value* v = find(key);
    return (v && v->isString()) ? v->string_ : def;
}

// ---- análisis ------------------------------------------------------------------
namespace {

class Parser {
public:
    explicit Parser(std::string_view t) : t_(t) {}

    Value document() {
        Value v = value();
        ws();
        if (i_ != t_.size()) fail("texto sobrante");
        return v;
    }

private:
    std::string_view t_;
    std::size_t i_ = 0;

    [[noreturn]] void fail(const std::string& what) const {
        throw std::runtime_error("JSON: " + what + " (posición " + std::to_string(i_) + ")");
    }
    void ws() {
        while (i_ < t_.size() && (t_[i_] == ' ' || t_[i_] == '\n' || t_[i_] == '\r' || t_[i_] == '\t')) ++i_;
    }
    char peek() {
        ws();
        if (i_ >= t_.size()) fail("fin inesperado");
        return t_[i_];
    }
    void expect(char c) {
        if (peek() != c) fail(std::string("se esperaba '") + c + "'");
        ++i_;
    }
    bool literal(std::string_view w) {
        if (t_.substr(i_, w.size()) == w) {
            i_ += w.size();
            return true;
        }
        return false;
    }

    Value value() {
        const char c = peek();
        if (c == '{') return object();
        if (c == '[') return array();
        if (c == '"') return Value(string());
        if (literal("true")) return Value(true);
        if (literal("false")) return Value(false);
        if (literal("null")) return Value();
        return number();
    }

    Value object() {
        expect('{');
        Value o = Value::object();
        if (peek() == '}') {
            ++i_;
            return o;
        }
        while (true) {
            if (peek() != '"') fail("se esperaba una clave");
            std::string k = string();
            expect(':');
            o[k] = value();
            const char c = peek();
            ++i_;
            if (c == '}') break;
            if (c != ',') fail("se esperaba ',' o '}'");
        }
        return o;
    }

    Value array() {
        expect('[');
        Value a = Value::array();
        if (peek() == ']') {
            ++i_;
            return a;
        }
        while (true) {
            a.push(value());
            const char c = peek();
            ++i_;
            if (c == ']') break;
            if (c != ',') fail("se esperaba ',' o ']'");
        }
        return a;
    }

    static void utf8(std::string& out, unsigned cp) {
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

    unsigned hex4() {
        if (i_ + 4 > t_.size()) fail("escape \\u incompleto");
        unsigned v = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = t_[i_++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<unsigned>(c - 'A' + 10);
            else fail("dígito hexadecimal no válido");
        }
        return v;
    }

    std::string string() {
        expect('"');
        std::string out;
        while (true) {
            if (i_ >= t_.size()) fail("cadena sin cerrar");
            const char c = t_[i_++];
            if (c == '"') break;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (i_ >= t_.size()) fail("escape incompleto");
            const char e = t_[i_++];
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
                    unsigned cp = hex4();
                    if (cp >= 0xD800 && cp < 0xDC00 && t_.substr(i_, 2) == "\\u") {
                        i_ += 2;
                        const unsigned lo = hex4();
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    utf8(out, cp);
                    break;
                }
                default: fail("escape no válido");
            }
        }
        return out;
    }

    Value number() {
        const std::size_t start = i_;
        if (i_ < t_.size() && (t_[i_] == '-' || t_[i_] == '+')) ++i_;
        while (i_ < t_.size() && (std::isdigit(static_cast<unsigned char>(t_[i_])) || t_[i_] == '.' ||
                                  t_[i_] == 'e' || t_[i_] == 'E' || t_[i_] == '-' || t_[i_] == '+'))
            ++i_;
        if (start == i_) fail("valor no válido");
        const std::string s(t_.substr(start, i_ - start));
        char* end = nullptr;
        const double x = std::strtod(s.c_str(), &end);
        if (end != s.c_str() + s.size()) fail("número no válido «" + s + "»");
        return Value(x);
    }
};

void escape(std::string& out, const std::string& s) {
    out += '"';
    for (const char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out += c;
                }
        }
    }
    out += '"';
}

void write(std::string& out, const Value& v, int indent, int level) {
    const auto newline = [&](int lvl) {
        if (indent <= 0) return;
        out += '\n';
        out.append(static_cast<std::size_t>(indent * lvl), ' ');
    };
    switch (v.type()) {
        case Value::Type::Null: out += "null"; break;
        case Value::Type::Bool: out += v.asBool() ? "true" : "false"; break;
        case Value::Type::Number: {
            const double x = v.asNumber();
            if (!std::isfinite(x)) {
                out += "null";
            } else {
                char buf[32];
                std::snprintf(buf, sizeof buf, "%.12g", x);
                out += buf;
            }
            break;
        }
        case Value::Type::String: escape(out, v.asString()); break;
        case Value::Type::Array: {
            const auto& a = v.items();
            if (a.empty()) {
                out += "[]";
                break;
            }
            // Arreglos de números: en una línea.
            bool flat = true;
            for (const auto& x : a) flat = flat && (x.isNumber() || x.isNull() || x.isBool());
            out += '[';
            for (std::size_t k = 0; k < a.size(); ++k) {
                if (k) out += flat ? ", " : ",";
                if (!flat) newline(level + 1);
                write(out, a[k], indent, level + 1);
            }
            if (!flat) newline(level);
            out += ']';
            break;
        }
        case Value::Type::Object: {
            const auto& o = v.members();
            if (o.empty()) {
                out += "{}";
                break;
            }
            out += '{';
            for (std::size_t k = 0; k < o.size(); ++k) {
                if (k) out += ',';
                newline(level + 1);
                escape(out, o[k].first);
                out += indent > 0 ? ": " : ":";
                write(out, o[k].second, indent, level + 1);
            }
            newline(level);
            out += '}';
            break;
        }
    }
}

}  // namespace

Value parse(std::string_view text) { return Parser(text).document(); }

Value parseFile(const std::string& path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("no se pudo abrir «" + path + "»");
    std::stringstream ss;
    ss << in.rdbuf();
    return parse(ss.str());
}

std::string dump(const Value& v, int indent) {
    std::string out;
    write(out, v, indent, 0);
    return out;
}

}  // namespace ortmk::json
