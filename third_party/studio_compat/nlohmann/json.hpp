#pragma once

#include <cJSON.h>

#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace nlohmann {

class json;

namespace detail {
class json_ref;
}

class json {
public:
    enum class value_t {
        null,
        object,
        array,
        string,
        boolean,
        number_integer,
        number_unsigned,
        number_float,
        discarded
    };

    struct parse_error : public std::runtime_error {
        explicit parse_error(const char* msg) : std::runtime_error(msg) {}
        explicit parse_error(const std::string& msg) : std::runtime_error(msg) {}
    };

    using array_t = std::vector<json>;
    using object_t = std::map<std::string, json>;

    class iterator {
    public:
        iterator() = default;
        explicit iterator(object_t::iterator it) : obj_it_(it), valid_(true) {}
        json& operator*() const { return obj_it_->second; }
        json* operator->() const { return &obj_it_->second; }
        bool operator==(const iterator& other) const {
            if (!valid_ && !other.valid_) return true;
            if (valid_ != other.valid_) return false;
            return obj_it_ == other.obj_it_;
        }
        bool operator!=(const iterator& other) const { return !(*this == other); }
    private:
        object_t::iterator obj_it_{};
        bool valid_ = false;
    };

    class const_iterator {
    public:
        const_iterator() = default;
        explicit const_iterator(object_t::const_iterator it) : obj_it_(it), valid_(true) {}
        const json& operator*() const { return obj_it_->second; }
        const json* operator->() const { return &obj_it_->second; }
        bool operator==(const const_iterator& other) const {
            if (!valid_ && !other.valid_) return true;
            if (valid_ != other.valid_) return false;
            return obj_it_ == other.obj_it_;
        }
        bool operator!=(const const_iterator& other) const { return !(*this == other); }
    private:
        object_t::const_iterator obj_it_{};
        bool valid_ = false;
    };

    json() : type_(value_t::null) {}
    json(std::nullptr_t) : type_(value_t::null) {}
    json(value_t t) : type_(t) {}
    json(bool b) : type_(value_t::boolean), bool_val_(b) {}

    template <class Int,
              std::enable_if_t<std::is_integral_v<Int> && !std::is_same_v<Int, bool> &&
                                   std::is_signed_v<Int>,
                               int> = 0>
    json(Int v) : type_(value_t::number_integer), int_val_(static_cast<int64_t>(v)) {}

    template <class UInt,
              std::enable_if_t<std::is_integral_v<UInt> && !std::is_same_v<UInt, bool> &&
                                   std::is_unsigned_v<UInt>,
                               int> = 0>
    json(UInt v) : type_(value_t::number_unsigned), uint_val_(static_cast<uint64_t>(v)) {}

    template <class Float, std::enable_if_t<std::is_floating_point_v<Float>, int> = 0>
    json(Float v) : type_(value_t::number_float), float_val_(static_cast<double>(v)) {}

    json(const char* s)
        : type_(s ? value_t::string : value_t::null), str_val_(s ? s : "") {}
    json(const std::string& s) : type_(value_t::string), str_val_(s) {}
    json(std::string&& s) : type_(value_t::string), str_val_(std::move(s)) {}

    template <class T, size_t N>
    json(const std::array<T, N>& arr) : type_(value_t::array) {
        arr_val_.reserve(N);
        for (const auto& item : arr) {
            arr_val_.emplace_back(item);
        }
    }

    template <class T>
    json(const std::vector<T>& vec) : type_(value_t::array) {
        arr_val_.reserve(vec.size());
        for (const auto& item : vec) {
            arr_val_.emplace_back(item);
        }
    }

    template <class V>
    json(const std::map<std::string, V>& m) : type_(value_t::object) {
        for (const auto& kv : m) {
            obj_val_.emplace(kv.first, json(kv.second));
        }
    }

    json(std::initializer_list<detail::json_ref> init);

    static json array(std::initializer_list<detail::json_ref> init = {});
    static json object(std::initializer_list<detail::json_ref> init = {});

    bool is_null() const { return type_ == value_t::null; }
    bool is_boolean() const { return type_ == value_t::boolean; }
    bool is_number_integer() const {
        return type_ == value_t::number_integer || type_ == value_t::number_unsigned;
    }
    bool is_number_unsigned() const { return type_ == value_t::number_unsigned; }
    bool is_number_float() const { return type_ == value_t::number_float; }
    bool is_number() const { return is_number_integer() || is_number_float(); }
    bool is_string() const { return type_ == value_t::string; }
    bool is_array() const { return type_ == value_t::array; }
    bool is_object() const { return type_ == value_t::object; }
    bool is_discarded() const { return type_ == value_t::discarded; }

    size_t size() const {
        if (type_ == value_t::array) return arr_val_.size();
        if (type_ == value_t::object) return obj_val_.size();
        if (type_ == value_t::null) return 0;
        return 1;
    }

    bool empty() const {
        if (type_ == value_t::null) return true;
        if (type_ == value_t::array) return arr_val_.empty();
        if (type_ == value_t::object) return obj_val_.empty();
        return false;
    }

    bool contains(const std::string& key) const {
        return type_ == value_t::object && obj_val_.find(key) != obj_val_.end();
    }

    iterator find(const std::string& key) {
        if (type_ != value_t::object) return end();
        auto it = obj_val_.find(key);
        return (it == obj_val_.end()) ? end() : iterator(it);
    }

    const_iterator find(const std::string& key) const {
        if (type_ != value_t::object) return end();
        auto it = obj_val_.find(key);
        return (it == obj_val_.end()) ? end() : const_iterator(it);
    }

    iterator end() {
        return (type_ == value_t::object) ? iterator(obj_val_.end()) : iterator();
    }

    const_iterator end() const {
        return (type_ == value_t::object) ? const_iterator(obj_val_.end()) : const_iterator();
    }

    json& at(const std::string& key) {
        if (type_ != value_t::object) throw std::out_of_range("json::at called on non-object");
        auto it = obj_val_.find(key);
        if (it == obj_val_.end()) throw std::out_of_range("json::at missing key: " + key);
        return it->second;
    }

    const json& at(const std::string& key) const {
        if (type_ != value_t::object) throw std::out_of_range("json::at called on non-object");
        auto it = obj_val_.find(key);
        if (it == obj_val_.end()) throw std::out_of_range("json::at missing key: " + key);
        return it->second;
    }

    json& at(size_t idx) {
        if (type_ != value_t::array || idx >= arr_val_.size())
            throw std::out_of_range("json::at array index out of range");
        return arr_val_[idx];
    }

    const json& at(size_t idx) const {
        if (type_ != value_t::array || idx >= arr_val_.size())
            throw std::out_of_range("json::at array index out of range");
        return arr_val_[idx];
    }

    json& operator[](const std::string& key) {
        if (type_ == value_t::null) type_ = value_t::object;
        if (type_ != value_t::object) throw std::runtime_error("json::operator[] on non-object");
        return obj_val_[key];
    }

    const json& operator[](const std::string& key) const {
        static const json kNull{};
        if (type_ != value_t::object) return kNull;
        auto it = obj_val_.find(key);
        return (it == obj_val_.end()) ? kNull : it->second;
    }

    json& operator[](const char* key) { return (*this)[std::string(key ? key : "")]; }
    const json& operator[](const char* key) const { return (*this)[std::string(key ? key : "")]; }

    json& operator[](size_t idx) {
        if (type_ != value_t::array || idx >= arr_val_.size())
            throw std::out_of_range("json::operator[] index out of range");
        return arr_val_[idx];
    }

    const json& operator[](size_t idx) const {
        if (type_ != value_t::array || idx >= arr_val_.size())
            throw std::out_of_range("json::operator[] index out of range");
        return arr_val_[idx];
    }

    template <class Int, std::enable_if_t<std::is_integral_v<Int> && std::is_signed_v<Int>, int> = 0>
    json& operator[](Int idx) {
        return (*this)[static_cast<size_t>(idx)];
    }

    template <class Int, std::enable_if_t<std::is_integral_v<Int> && std::is_signed_v<Int>, int> = 0>
    const json& operator[](Int idx) const {
        return (*this)[static_cast<size_t>(idx)];
    }

    void push_back(const json& v) {
        if (type_ == value_t::null) type_ = value_t::array;
        if (type_ != value_t::array) throw std::runtime_error("push_back on non-array");
        arr_val_.push_back(v);
    }

    void push_back(json&& v) {
        if (type_ == value_t::null) type_ = value_t::array;
        if (type_ != value_t::array) throw std::runtime_error("push_back on non-array");
        arr_val_.push_back(std::move(v));
    }

    template <class T>
    T get() const {
        if constexpr (std::is_same_v<T, bool>) {
            if (type_ != value_t::boolean) throw std::runtime_error("json::get<bool> type error");
            return bool_val_;
        } else if constexpr (std::is_same_v<T, std::string>) {
            if (type_ != value_t::string) throw std::runtime_error("json::get<string> type error");
            return str_val_;
        } else if constexpr (std::is_floating_point_v<T>) {
            if (type_ == value_t::number_float) return static_cast<T>(float_val_);
            if (type_ == value_t::number_integer) return static_cast<T>(int_val_);
            if (type_ == value_t::number_unsigned) return static_cast<T>(uint_val_);
            throw std::runtime_error("json::get<float> type error");
        } else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) {
            if (type_ == value_t::number_integer) return static_cast<T>(int_val_);
            if (type_ == value_t::number_unsigned) return static_cast<T>(uint_val_);
            if (type_ == value_t::number_float) return static_cast<T>(float_val_);
            throw std::runtime_error("json::get<int> type error");
        } else if constexpr (std::is_integral_v<T> && std::is_unsigned_v<T>) {
            if (type_ == value_t::number_unsigned) return static_cast<T>(uint_val_);
            if (type_ == value_t::number_integer) return static_cast<T>(int_val_);
            if (type_ == value_t::number_float) return static_cast<T>(float_val_);
            throw std::runtime_error("json::get<uint> type error");
        } else {
            static_assert(sizeof(T) == 0, "unsupported json::get<T>");
        }
    }

    template <class T>
    T value(const std::string& key, const T& default_value) const {
        if (type_ != value_t::object) return default_value;
        auto it = obj_val_.find(key);
        if (it == obj_val_.end() || it->second.is_null()) return default_value;
        try {
            return it->second.get<T>();
        } catch (const std::exception&) {
            return default_value;
        }
    }

    std::string dump() const {
        std::string out;
        dump_into(out);
        return out;
    }

    static json parse(const std::string& text,
                      void* callback = nullptr,
                      bool allow_exceptions = true) {
        (void)callback;
        size_t pos = 0;
        json out = parse_value(text, pos);
        skip_ws(text, pos);
        if (out.is_discarded() || pos != text.size()) {
            if (allow_exceptions) {
                throw parse_error("json parse error");
            }
            return json(value_t::discarded);
        }
        return out;
    }

    friend bool operator==(const json& lhs, const json& rhs) {
        if (lhs.type_ == rhs.type_) {
            switch (lhs.type_) {
                case value_t::null:
                case value_t::discarded:
                    return true;
                case value_t::boolean:
                    return lhs.bool_val_ == rhs.bool_val_;
                case value_t::string:
                    return lhs.str_val_ == rhs.str_val_;
                case value_t::number_integer:
                    return lhs.int_val_ == rhs.int_val_;
                case value_t::number_unsigned:
                    return lhs.uint_val_ == rhs.uint_val_;
                case value_t::number_float:
                    return lhs.float_val_ == rhs.float_val_;
                case value_t::array:
                    return lhs.arr_val_ == rhs.arr_val_;
                case value_t::object:
                    return lhs.obj_val_ == rhs.obj_val_;
            }
        }
        if (lhs.is_number() && rhs.is_number()) {
            return lhs.get<double>() == rhs.get<double>();
        }
        return false;
    }

    friend bool operator!=(const json& lhs, const json& rhs) { return !(lhs == rhs); }

    friend bool operator==(const json& lhs, const char* rhs) { return lhs == json(rhs); }
    friend bool operator!=(const json& lhs, const char* rhs) { return !(lhs == json(rhs)); }
    friend bool operator==(const char* lhs, const json& rhs) { return json(lhs) == rhs; }
    friend bool operator!=(const char* lhs, const json& rhs) { return !(json(lhs) == rhs); }

private:
    static void skip_ws(const std::string& s, size_t& pos) {
        while (pos < s.size()) {
            const char c = s[pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos;
            } else {
                break;
            }
        }
    }

    static json parse_string_token(const std::string& s, size_t& pos) {
        const size_t start = pos;
        ++pos;  // skip opening '"'
        while (pos < s.size()) {
            const unsigned char c = static_cast<unsigned char>(s[pos]);
            if (c < 0x20u) return json(value_t::discarded);
            if (c == '\\') {
                pos += 2;
                if (pos > s.size()) return json(value_t::discarded);
                continue;
            }
            if (c == '"') {
                ++pos;
                const std::string slice = s.substr(start, pos - start);
                const char* parse_end = nullptr;
                cJSON* parsed = cJSON_ParseWithLengthOpts(slice.c_str(), slice.size() + 1, &parse_end, 1);
                if (!parsed || !cJSON_IsString(parsed) || parsed->valuestring == nullptr) {
                    if (parsed) cJSON_Delete(parsed);
                    return json(value_t::discarded);
                }
                std::string decoded(parsed->valuestring);
                cJSON_Delete(parsed);
                return json(std::move(decoded));
            }
            ++pos;
        }
        return json(value_t::discarded);
    }

    static json parse_number_token(const std::string& s, size_t& pos) {
        const size_t start = pos;
        bool negative = false;
        if (pos < s.size() && s[pos] == '-') {
            negative = true;
            ++pos;
        }
        if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos]))) {
            return json(value_t::discarded);
        }
        if (s[pos] == '0') {
            ++pos;
            if (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) {
                return json(value_t::discarded);
            }
        } else {
            while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) {
                ++pos;
            }
        }
        bool is_float = false;
        if (pos < s.size() && s[pos] == '.') {
            is_float = true;
            ++pos;
            if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos]))) {
                return json(value_t::discarded);
            }
            while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) {
                ++pos;
            }
        }
        if (pos < s.size() && (s[pos] == 'e' || s[pos] == 'E')) {
            is_float = true;
            ++pos;
            if (pos < s.size() && (s[pos] == '+' || s[pos] == '-')) ++pos;
            if (pos >= s.size() || !std::isdigit(static_cast<unsigned char>(s[pos]))) {
                return json(value_t::discarded);
            }
            while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos]))) {
                ++pos;
            }
        }
        const std::string token = s.substr(start, pos - start);
        if (!is_float) {
            errno = 0;
            if (negative) {
                char* endp = nullptr;
                const long long v = std::strtoll(token.c_str(), &endp, 10);
                if (errno == 0 && endp == token.c_str() + token.size()) {
                    return json(static_cast<int64_t>(v));
                }
            } else {
                char* endp = nullptr;
                const unsigned long long u = std::strtoull(token.c_str(), &endp, 10);
                if (errno == 0 && endp == token.c_str() + token.size()) {
                    if (u <= static_cast<unsigned long long>(std::numeric_limits<int64_t>::max())) {
                        return json(static_cast<int64_t>(u));
                    }
                    return json(static_cast<uint64_t>(u));
                }
            }
        }
        errno = 0;
        char* endp = nullptr;
        const double d = std::strtod(token.c_str(), &endp);
        if (errno != 0 || endp != token.c_str() + token.size() || !std::isfinite(d)) {
            return json(value_t::discarded);
        }
        return json(d);
    }

    static json parse_value(const std::string& s, size_t& pos, int depth = 0) {
        if (depth > 64) return json(value_t::discarded);
        skip_ws(s, pos);
        if (pos >= s.size()) return json(value_t::discarded);
        const char c = s[pos];
        if (c == 'n') {
            if (s.compare(pos, 4, "null") == 0) {
                pos += 4;
                return json(nullptr);
            }
            return json(value_t::discarded);
        }
        if (c == 't') {
            if (s.compare(pos, 4, "true") == 0) {
                pos += 4;
                return json(true);
            }
            return json(value_t::discarded);
        }
        if (c == 'f') {
            if (s.compare(pos, 5, "false") == 0) {
                pos += 5;
                return json(false);
            }
            return json(value_t::discarded);
        }
        if (c == '"') {
            return parse_string_token(s, pos);
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            return parse_number_token(s, pos);
        }
        if (c == '[') {
            ++pos;
            json arr(value_t::array);
            skip_ws(s, pos);
            if (pos < s.size() && s[pos] == ']') {
                ++pos;
                return arr;
            }
            for (;;) {
                json elem = parse_value(s, pos, depth + 1);
                if (elem.is_discarded()) return json(value_t::discarded);
                arr.arr_val_.push_back(std::move(elem));
                skip_ws(s, pos);
                if (pos >= s.size()) return json(value_t::discarded);
                if (s[pos] == ']') {
                    ++pos;
                    return arr;
                }
                if (s[pos] != ',') return json(value_t::discarded);
                ++pos;
            }
        }
        if (c == '{') {
            ++pos;
            json obj(value_t::object);
            skip_ws(s, pos);
            if (pos < s.size() && s[pos] == '}') {
                ++pos;
                return obj;
            }
            for (;;) {
                skip_ws(s, pos);
                if (pos >= s.size() || s[pos] != '"') return json(value_t::discarded);
                json key = parse_string_token(s, pos);
                if (key.is_discarded()) return json(value_t::discarded);
                skip_ws(s, pos);
                if (pos >= s.size() || s[pos] != ':') return json(value_t::discarded);
                ++pos;
                json val = parse_value(s, pos, depth + 1);
                if (val.is_discarded()) return json(value_t::discarded);
                obj.obj_val_[key.str_val_] = std::move(val);
                skip_ws(s, pos);
                if (pos >= s.size()) return json(value_t::discarded);
                if (s[pos] == '}') {
                    ++pos;
                    return obj;
                }
                if (s[pos] != ',') return json(value_t::discarded);
                ++pos;
            }
        }
        return json(value_t::discarded);
    }

    void dump_into(std::string& out) const {
        switch (type_) {
            case value_t::null:
            case value_t::discarded:
                out += "null";
                return;
            case value_t::boolean:
                out += (bool_val_ ? "true" : "false");
                return;
            case value_t::number_integer:
                out += std::to_string(int_val_);
                return;
            case value_t::number_unsigned:
                out += std::to_string(uint_val_);
                return;
            case value_t::number_float: {
                cJSON* num = cJSON_CreateNumber(float_val_);
                char* printed = num ? cJSON_PrintUnformatted(num) : nullptr;
                if (printed) {
                    out += printed;
                    cJSON_free(printed);
                } else {
                    out += "null";
                }
                if (num) cJSON_Delete(num);
                return;
            }
            case value_t::string: {
                cJSON* str = cJSON_CreateString(str_val_.c_str());
                char* printed = str ? cJSON_PrintUnformatted(str) : nullptr;
                if (printed) {
                    out += printed;
                    cJSON_free(printed);
                } else {
                    out += "\"\"";
                }
                if (str) cJSON_Delete(str);
                return;
            }
            case value_t::array: {
                out.push_back('[');
                for (size_t i = 0; i < arr_val_.size(); ++i) {
                    if (i > 0) out.push_back(',');
                    arr_val_[i].dump_into(out);
                }
                out.push_back(']');
                return;
            }
            case value_t::object: {
                out.push_back('{');
                bool first = true;
                for (const auto& kv : obj_val_) {
                    if (!first) out.push_back(',');
                    first = false;
                    json(kv.first).dump_into(out);
                    out.push_back(':');
                    kv.second.dump_into(out);
                }
                out.push_back('}');
                return;
            }
        }
    }

    value_t type_ = value_t::null;
    bool bool_val_ = false;
    int64_t int_val_ = 0;
    uint64_t uint_val_ = 0;
    double float_val_ = 0.0;
    std::string str_val_;
    array_t arr_val_;
    object_t obj_val_;
};

namespace detail {

class json_ref {
public:
    json_ref(json&& v) : value_(std::move(v)), is_pair_init_(false) {}
    json_ref(const json& v) : value_(v), is_pair_init_(false) {}

    json_ref(std::initializer_list<json_ref> init)
        : value_(init),
          is_pair_init_(init.size() == 2 && init.begin()->value_.is_string()) {}

    template <class T,
              std::enable_if_t<!std::is_same_v<std::decay_t<T>, json_ref> &&
                                   !std::is_same_v<std::decay_t<T>, json> &&
                                   std::is_constructible_v<json, T>,
                               int> = 0>
    json_ref(T&& v) : value_(std::forward<T>(v)), is_pair_init_(false) {}

    const json& value() const { return value_; }
    bool is_pair_init() const { return is_pair_init_; }

private:
    json value_;
    bool is_pair_init_ = false;
};

}  // namespace detail

inline json::json(std::initializer_list<detail::json_ref> init) {
    if (init.size() == 0) {
        type_ = value_t::null;
        return;
    }
    bool is_obj = true;
    for (const auto& elem : init) {
        if (!elem.is_pair_init()) {
            is_obj = false;
            break;
        }
    }
    if (is_obj) {
        type_ = value_t::object;
        for (const auto& elem : init) {
            const auto& pair_arr = elem.value();
            obj_val_[pair_arr[static_cast<size_t>(0)].get<std::string>()] = pair_arr[static_cast<size_t>(1)];
        }
    } else {
        type_ = value_t::array;
        arr_val_.reserve(init.size());
        for (const auto& elem : init) {
            arr_val_.push_back(elem.value());
        }
    }
}

inline json json::array(std::initializer_list<detail::json_ref> init) {
    json arr(value_t::array);
    arr.arr_val_.reserve(init.size());
    for (const auto& elem : init) {
        arr.arr_val_.push_back(elem.value());
    }
    return arr;
}

inline json json::object(std::initializer_list<detail::json_ref> init) {
    json obj(value_t::object);
    for (const auto& elem : init) {
        if (!elem.is_pair_init()) {
            throw std::runtime_error("json::object requires key/value pairs");
        }
        const auto& pair_arr = elem.value();
        obj.obj_val_[pair_arr[static_cast<size_t>(0)].get<std::string>()] = pair_arr[static_cast<size_t>(1)];
    }
    return obj;
}

}  // namespace nlohmann
