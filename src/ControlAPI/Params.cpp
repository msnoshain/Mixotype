#include "Params.h"

namespace
{
    // Numeric types are accepted as any JSON number kind; Int/Int64 additionally
    // accept integral doubles (JSON "1.0" parses as a double).
    bool typeMatches(const juce::var& v, ParamSchema::Type type)
    {
        switch (type)
        {
            case ParamSchema::Type::Int:
            case ParamSchema::Type::Int64:
                if (v.isInt() || v.isInt64())
                    return true;
                return v.isDouble() && static_cast<double>(v) == std::floor(static_cast<double>(v));

            case ParamSchema::Type::Double:
                return v.isInt() || v.isInt64() || v.isDouble();

            case ParamSchema::Type::Bool:
                return v.isBool();

            case ParamSchema::Type::String:
                return v.isString();
        }
        return false;
    }

    const char* typeName(ParamSchema::Type type)
    {
        switch (type)
        {
            case ParamSchema::Type::Int:    return "an integer";
            case ParamSchema::Type::Int64:  return "an integer";
            case ParamSchema::Type::Double: return "a number";
            case ParamSchema::Type::Bool:   return "a boolean";
            case ParamSchema::Type::String: return "a string";
        }
        return "a value";
    }
}

Params::Params(const juce::var& raw)
{
    if (!raw.isObject())
        throw RpcError(RpcErrorCode::invalidParams, "params must be an object");

    juce::DynamicObject::Ptr obj = raw.getDynamicObject();
    for (int i = 0; i < obj->getProperties().size(); ++i)
        data.set(obj->getProperties().getName(i), obj->getProperties().getValueAt(i));
}

bool Params::has(const juce::String& key) const
{
    return data.contains(juce::Identifier(key));
}

const juce::var* Params::find(const juce::String& key) const
{
    return data.getVarPointer(juce::Identifier(key));
}

int Params::getInt(const juce::String& key, int defaultValue) const
{
    const juce::var* v = find(key);
    if (v == nullptr)
        return defaultValue;
    if (v->isInt() || v->isInt64())
        return static_cast<int>(*v);
    // Integral double (schema-validated); truncation is safe.
    return static_cast<int>(static_cast<double>(*v));
}

juce::int64 Params::getInt64(const juce::String& key, juce::int64 defaultValue) const
{
    const juce::var* v = find(key);
    if (v == nullptr)
        return defaultValue;
    if (v->isInt64() || v->isInt())
        return static_cast<juce::int64>(*v);
    return static_cast<juce::int64>(static_cast<double>(*v));
}

double Params::getDouble(const juce::String& key, double defaultValue) const
{
    const juce::var* v = find(key);
    if (v == nullptr)
        return defaultValue;
    return static_cast<double>(*v);
}

bool Params::getBool(const juce::String& key, bool defaultValue) const
{
    const juce::var* v = find(key);
    return v == nullptr ? defaultValue : (static_cast<bool>(*v));
}

juce::String Params::getString(const juce::String& key, const juce::String& defaultValue) const
{
    const juce::var* v = find(key);
    return v == nullptr ? defaultValue : v->toString();
}

bool Params::typeMatches(const juce::String& key, ParamSchema::Type type) const
{
    const juce::var* v = find(key);
    return v != nullptr && ::typeMatches(*v, type);
}

void validateParams(const std::vector<ParamSchema>& schema, const Params& params)
{
    for (const auto& spec : schema)
    {
        const juce::String name(spec.name);
        if (spec.required && !params.has(name))
            throw RpcError(RpcErrorCode::invalidParams, "Missing required parameter: " + name);

        if (params.has(name) && !params.typeMatches(name, spec.type))
            throw RpcError(RpcErrorCode::invalidParams,
                           "Parameter '" + name + "' must be " + typeName(spec.type));
    }
}
