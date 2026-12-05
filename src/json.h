// json.h - 极简 JSON 解析/序列化（对象、数组、字符串、数字、布尔）
#pragma once

#include <string>
#include <vector>
#include <utility>
#include <cstdint>

class Json {
public:
    enum class Type { Null, Bool, Int, Num, Str, Arr, Obj };

    Type type = Type::Null;
    bool b = false;
    int64_t i = 0;
    double num = 0;
    std::string str;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;

    Json() = default;

    static Json Parse(const std::string& text, std::string* err = nullptr);
    std::string Dump(bool pretty = false) const;

    static Json MakeObject();
    static Json MakeArray();
    static Json MakeString(const std::string& v);
    static Json MakeNumber(double v);
    static Json MakeInt(int64_t v);
    static Json MakeBool(bool v);

    bool IsNull() const { return type == Type::Null; }
    bool IsObj() const { return type == Type::Obj; }
    bool IsArr() const { return type == Type::Arr; }

    const Json* Find(const std::string& key) const;
    Json& operator[](const std::string& key);  // 对象：取或插入
    void Set(const std::string& key, Json value);
    void Push(Json value);

    std::string AsStr(const std::string& def = "") const;
    int64_t AsInt(int64_t def = 0) const;
    double AsNum(double def = 0) const;
    bool AsBool(bool def = false) const;

private:
    void DumpTo(std::string& out, bool pretty, int indent) const;
};
