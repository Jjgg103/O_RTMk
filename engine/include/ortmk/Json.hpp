// O_RTMk — JSON mínimo (sin dependencias) para configuración y salida del motor.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace ortmk::json {

class Value {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Value() = default;
    Value(std::nullptr_t) {}
    Value(bool b) : type_(Type::Bool), bool_(b) {}
    template <class T>
        requires(std::is_arithmetic_v<T> && !std::is_same_v<T, bool>)
    Value(T x) : type_(Type::Number), number_(static_cast<double>(x)) {}
    Value(const char* s) : type_(Type::String), string_(s) {}
    Value(std::string s) : type_(Type::String), string_(std::move(s)) {}
    Value(std::string_view s) : type_(Type::String), string_(s) {}

    static Value array();
    static Value object();
    template <class T>
    static Value array(const std::vector<T>& v) {
        Value a = array();
        for (const auto& x : v) a.push(Value(x));
        return a;
    }

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    bool asBool() const;
    double asNumber() const;
    const std::string& asString() const;
    const std::vector<Value>& items() const;
    const std::vector<std::pair<std::string, Value>>& members() const;

    // Objeto: busca una clave (nullptr si no existe).
    const Value* find(std::string_view key) const;
    // Objeto: devuelve la clave, creándola si no existe (convierte Null en objeto).
    Value& operator[](std::string_view key);
    // Objeto: acceso de solo lectura (lanza si falta la clave).
    const Value& at(std::string_view key) const;
    // Arreglo: añade un elemento (convierte Null en arreglo).
    void push(Value v);
    std::size_t size() const;

    // Lectura con valor por defecto.
    double get(std::string_view key, double def) const;
    int getInt(std::string_view key, int def) const;
    bool getBool(std::string_view key, bool def) const;
    std::string getString(std::string_view key, const std::string& def) const;

private:
    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0.0;
    std::string string_;
    std::vector<Value> array_;
    std::vector<std::pair<std::string, Value>> object_;
};

Value parse(std::string_view text);
Value parseFile(const std::string& path);
std::string dump(const Value& v, int indent = 2);

}  // namespace ortmk::json
