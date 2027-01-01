// SettingsForm: a form from a JSON Schema (SR-14, IF-08).
#include "SettingsForm.h"

#include "JsonSchema.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace srxr::frontend::editor {

namespace json = config::json;
using json::Type;
using json::Value;

namespace {

// A schema with its $ref followed. What stands beside a $ref counts first.
struct Node {
    const Value* schema = nullptr;
    const Value* start = nullptr;  // "default"
    std::string description;
};

Node resolved(const Value& root, const Value& schema)
{
    Node node{&schema, nullptr, {}};
    for (int i = 0; i < 16; ++i) {  // the schemas' own refs are one or two deep
        const Value* description = node.schema->find("description");
        if (description != nullptr && node.description.empty()) {
            node.description = description->text;
        }
        if (node.start == nullptr) {
            node.start = node.schema->find("default");
        }
        const Value* ref = node.schema->find("$ref");
        const Value* defs = root.find("$defs");
        const std::string prefix = "#/$defs/";
        if (ref == nullptr || defs == nullptr || ref->text.compare(0, prefix.size(), prefix) != 0) {
            break;
        }
        const Value* next = defs->find(ref->text.substr(prefix.size()));
        if (next == nullptr) {
            break;
        }
        node.schema = next;
    }
    return node;
}

bool hasType(const Value& schema, const char* name)
{
    const Value* type = schema.find("type");
    if (type == nullptr) {
        return false;
    }
    return type->text == name ||
           std::any_of(type->items.begin(), type->items.end(), [name](const Value& one) { return one.text == name; });
}

std::optional<double> numberIn(const Value& schema, const char* keyword)
{
    const Value* value = schema.find(keyword);
    return value != nullptr && value->type == Type::Number ? std::optional(value->number) : std::nullopt;
}

bool same(const Value& a, const Value& b)
{
    return a.type == b.type && a.boolean == b.boolean && a.number == b.number && (a.type == Type::Number || a.text == b.text);
}

// The members an object may and must have now: "required", and what "allOf" says with if and then.
struct Rules {
    std::vector<std::string> required;
    std::vector<std::string> forbidden;
    bool needs(const std::string& name) const { return std::find(required.begin(), required.end(), name) != required.end(); }
    bool forbids(const std::string& name) const { return std::find(forbidden.begin(), forbidden.end(), name) != forbidden.end(); }
};

bool holds(const Value& condition, const Value& object)
{
    if (const Value* properties = condition.find("properties")) {
        for (const auto& [name, rule] : properties->members) {
            const Value* value = object.find(name);
            const Value* wanted = rule.find("const");
            if (value == nullptr || wanted == nullptr || !same(*value, *wanted)) {
                return false;
            }
        }
    }
    return true;
}

Rules rulesFor(const Value& schema, const Value& object)
{
    Rules rules;
    const auto take = [&rules](const Value& part) {
        if (const Value* required = part.find("required")) {
            for (const Value& name : required->items) {
                rules.required.push_back(name.text);
            }
        }
    };
    take(schema);
    const Value* all = schema.find("allOf");
    if (all == nullptr) {
        return rules;
    }
    for (const Value& one : all->items) {
        const Value* condition = one.find("if");
        const Value* then = one.find("then");
        if (condition == nullptr || then == nullptr || !holds(*condition, object)) {
            continue;
        }
        take(*then);
        if (const Value* properties = then->find("properties")) {
            for (const auto& [name, rule] : properties->members) {
                if (rule.type == Type::Bool && !rule.boolean) {
                    rules.forbidden.push_back(name);
                }
            }
        }
    }
    return rules;
}

Value startValue(const Value& root, const Value& schema);

// Removes what isn't allowed now and adds what is missing.
void settle(const Value& root, const Value& schema, Value& object)
{
    const Value* properties = schema.find("properties");
    if (properties == nullptr || object.type != Type::Object) {
        return;
    }
    // Twice: a member added in the first round (a mask's shape) can decide about others.
    for (int round = 0; round < 2; ++round) {
        const Rules rules = rulesFor(schema, object);
        auto& members = object.members;
        members.erase(std::remove_if(members.begin(), members.end(), [&rules](const auto& m) { return rules.forbids(m.first); }), members.end());
        for (const auto& [name, rule] : properties->members) {
            if (rules.needs(name) && !rules.forbids(name) && object.find(name) == nullptr) {
                object.add(name, startValue(root, rule));
            }
        }
    }
}

Value startValue(const Value& root, const Value& schema)
{
    const Node node = resolved(root, schema);
    const Value& s = *node.schema;
    if (node.start != nullptr) {
        return *node.start;
    }
    if (const Value* only = s.find("const")) {
        return *only;
    }
    if (const Value* choices = s.find("enum"); choices != nullptr && !choices->items.empty()) {
        return choices->items.front();
    }
    if (hasType(s, "null")) {
        return Value::makeNull();
    }
    if (hasType(s, "object")) {
        Value object = Value::makeObject();
        settle(root, s, object);
        return object;
    }
    if (hasType(s, "array")) {
        Value array = Value::makeArray();
        const Value* items = s.find("items");
        for (int i = 0; items != nullptr && i < static_cast<int>(numberIn(s, "minItems").value_or(0.0)); ++i) {
            array.push(startValue(root, *items));
        }
        return array;
    }
    if (hasType(s, "boolean")) {
        return Value::makeBool(false);
    }
    if (hasType(s, "string")) {
        return Value::makeString(s.find("pattern") != nullptr || s.find("minLength") != nullptr ? "new" : "");
    }
    const std::optional<double> above = numberIn(s, "exclusiveMinimum"), least = numberIn(s, "minimum"), most = numberIn(s, "maximum");
    if (hasType(s, "integer")) {
        return Value::makeInteger(static_cast<long long>(above ? *above + 1.0 : least.value_or(std::min(0.0, most.value_or(0.0)))));
    }
    return Value::makeNumber(above ? *above + (most ? (*most - *above) * 0.02 : 1.0) : least.value_or(std::min(0.0, most.value_or(0.0))));
}

std::vector<std::string> steps(const std::string& pointer)
{
    std::vector<std::string> out;
    for (std::size_t at = 0; at < pointer.size();) {
        const std::size_t end = std::min(pointer.find('/', at + 1), pointer.size());
        std::string step;
        for (std::size_t i = at + 1; i < end; ++i) {
            if (pointer[i] == '~' && i + 1 < end) {
                step += pointer[++i] == '1' ? '/' : '~';
            } else {
                step += pointer[i];
            }
        }
        out.push_back(std::move(step));
        at = end;
    }
    return out;
}

std::optional<std::size_t> indexOf(const std::string& step, std::size_t size)
{
    if (step.empty() || step.size() > 6 || step.find_first_not_of("0123456789") != std::string::npos) {
        return std::nullopt;
    }
    const std::size_t index = static_cast<std::size_t>(std::strtoul(step.c_str(), nullptr, 10));
    return index < size ? std::optional(index) : std::nullopt;
}

// A place in the document: its value, if it is there, with its schema and those of its parent.
struct Place {
    Value* value = nullptr;
    const Value* schema = nullptr;  // resolved; nullptr: the schema has no such field
    Value* parent = nullptr;
    const Value* parentSchema = nullptr;
    std::string last;
};

Place placeOf(const Value& root, Value& document, const std::string& pointer)
{
    Place place{&document, resolved(root, root).schema, nullptr, nullptr, {}};
    for (const std::string& step : steps(pointer)) {
        if (place.value == nullptr || place.schema == nullptr) {
            return {};
        }
        Value* const parent = place.value;
        const Value* const parentSchema = place.schema;
        const Value* schema = nullptr;
        Value* value = nullptr;
        if (const Value* properties = parentSchema->find("properties"); properties != nullptr && parent->type == Type::Object) {
            schema = properties->find(step);
            for (auto& [name, member] : parent->members) {
                value = name == step ? &member : value;
            }
        } else if (parent->type == Type::Array) {
            schema = parentSchema->find("items");
            if (const std::optional<std::size_t> index = indexOf(step, parent->items.size())) {
                value = &parent->items[*index];
            }
        }
        place = {value, schema != nullptr ? resolved(root, *schema).schema : nullptr, parent, parentSchema, step};
    }
    return place;
}

// What an entry of a list is called: its name, else its id.
std::string entryName(const Value& entry, std::size_t index)
{
    for (const char* member : {"name", "id"}) {
        if (const Value* value = entry.find(member); value != nullptr && value->type == Type::String && !value->text.empty()) {
            return value->text;
        }
    }
    return std::to_string(index + 1);
}

class Walk {
public:
    Walk(const Value& root, std::vector<Field>& out) : root_(root), out_(out) {}

    // The members of an object, or entries of a list, that belong to this part.
    void inside(const Value& schema, const Value& value, const std::string& pointer, const std::string& part, int depth)
    {
        const Value* properties = schema.find("properties");
        if (properties == nullptr || value.type != Type::Object) {
            return;
        }
        const Rules rules = rulesFor(schema, value);
        for (const auto& [name, rule] : properties->members) {
            const Value* member = value.find(name);
            if (member == nullptr && rules.forbids(name)) {
                continue;
            }
            Field field;
            field.pointer = json::appendPointer(pointer, name);
            field.name = name;
            field.part = part;
            field.partPointer = pointer;
            field.depth = depth;
            field.removable = member != nullptr && !rules.needs(name);
            add(std::move(field), rule, member);
        }
    }

private:
    void add(Field field, const Value& rule, const Value* value)
    {
        const Node node = resolved(root_, rule);
        const Value& s = *node.schema;
        field.description = node.description;
        field.present = value != nullptr;
        field.addable = value == nullptr;
        field.nullable = hasType(s, "null");
        if (const Value* only = s.find("const")) {
            field.kind = FieldKind::Choice;
            field.fixed = true;
            field.choices.push_back(only->type == Type::Number ? json::formatNumber(only->number) : only->text);
        } else if (const Value* choices = s.find("enum")) {
            field.kind = FieldKind::Choice;
            for (const Value& choice : choices->items) {
                field.choices.push_back(choice.text);
            }
        } else if (hasType(s, "object")) {
            field.kind = FieldKind::Group;
        } else if (hasType(s, "array")) {
            field.kind = FieldKind::List;
        } else if (hasType(s, "boolean")) {
            field.kind = FieldKind::Toggle;
        } else if (hasType(s, "integer") || hasType(s, "number")) {
            field.kind = hasType(s, "integer") ? FieldKind::Whole : FieldKind::Number;
            field.min = numberIn(s, "minimum");
            field.max = numberIn(s, "maximum");
            if (const std::optional<double> above = numberIn(s, "exclusiveMinimum")) {
                field.min = above;
                field.aboveMin = true;
            }
            if (const std::optional<double> below = numberIn(s, "exclusiveMaximum")) {
                field.max = below;
                field.belowMax = true;
            }
        }
        const Field self = field;
        if (value != nullptr && self.kind == FieldKind::List) {
            field.addable = static_cast<double>(value->items.size()) < numberIn(s, "maxItems").value_or(1.0e9);
        } else if (value != nullptr && self.kind != FieldKind::Group) {
            field.value = *value;
        }
        out_.push_back(std::move(field));
        if (value == nullptr) {
            return;
        }
        if (self.kind == FieldKind::Group) {
            inside(s, *value, self.pointer, joined(self.part, self.name), self.depth + 1);
        } else if (self.kind == FieldKind::List && s.find("items") != nullptr) {
            const bool mayGo = static_cast<double>(value->items.size()) > numberIn(s, "minItems").value_or(0.0);
            for (std::size_t i = 0; i < value->items.size(); ++i) {
                const Value& entry = value->items[i];
                Field item;
                item.pointer = json::appendPointer(self.pointer, i);
                item.name = entry.type == Type::Object ? entryName(entry, i) : self.name + " " + std::to_string(i + 1);
                item.part = self.part;
                item.partPointer = self.partPointer;
                item.depth = self.depth + 1;
                item.removable = mayGo;
                add(std::move(item), *s.find("items"), &entry);
            }
        }
    }

    static std::string joined(const std::string& part, const std::string& name) { return part.empty() ? name : part + ", " + name; }

    const Value& root_;
    std::vector<Field>& out_;
};

// 0.0123 gives 0.01, 0.034 gives 0.02, 7 gives 5.
double roundStep(double about)
{
    const double ten = std::pow(10.0, std::floor(std::log10(about)));
    const double times = about / ten;
    return ten * (times >= 5.0 ? 5.0 : times >= 2.0 ? 2.0 : 1.0);
}

bool isMetres(std::string name)
{
    name = name.substr(0, name.find(' '));  // "size_m 2"
    const auto ends = [&name](const std::string& end) {
        return name.size() > end.size() && name.compare(name.size() - end.size(), end.size(), end) == 0;
    };
    return ends("_m") || ends("Meters") || ends("SizeM") || ends("CenterM");
}

}  // namespace

std::vector<Field> formFields(const Value& schema, const Value& document)
{
    std::vector<Field> fields;
    Walk(schema, fields).inside(*resolved(schema, schema).schema, document, "", "", 0);
    return fields;
}

const Value* valueAt(const Value& document, const std::string& pointer)
{
    const Value* value = &document;
    for (const std::string& step : steps(pointer)) {
        if (value->type == Type::Array) {
            const std::optional<std::size_t> index = indexOf(step, value->items.size());
            value = index ? &value->items[*index] : nullptr;
        } else {
            value = value->find(step);
        }
        if (value == nullptr) {
            return nullptr;
        }
    }
    return value;
}

bool setField(const Value& schema, Value& document, const std::string& pointer, Value value)
{
    const Place place = placeOf(schema, document, pointer);
    if (place.value == nullptr || place.schema == nullptr || place.parent == nullptr) {
        return false;
    }
    *place.value = std::move(value);
    if (place.parentSchema->find("allOf") != nullptr) {
        settle(schema, *place.parentSchema, *place.parent);
    }
    return true;
}

bool addField(const Value& schema, Value& document, const std::string& pointer)
{
    const Place place = placeOf(schema, document, pointer);
    if (place.schema == nullptr || place.parent == nullptr) {
        return false;
    }
    if (place.value == nullptr) {
        if (place.parent->type != Type::Object) {
            return false;
        }
        place.parent->add(place.last, startValue(schema, *place.parentSchema->find("properties")->find(place.last)));
        return true;
    }
    const Value* items = place.schema->find("items");
    if (place.value->type != Type::Array || items == nullptr) {
        return false;
    }
    Value entry = startValue(schema, *items);
    // No two entries of a list have one id.
    for (auto& [name, member] : entry.members) {
        if (name != "id") {
            continue;
        }
        const std::string base = member.text;
        const auto taken = [&](const std::string& id) {
            return std::any_of(place.value->items.begin(), place.value->items.end(), [&id](const Value& other) {
                const Value* otherId = other.find("id");
                return otherId != nullptr && otherId->text == id;
            });
        };
        for (int n = 2; taken(member.text); ++n) {
            member.text = base + "_" + std::to_string(n);
        }
    }
    place.value->push(std::move(entry));
    return true;
}

bool removeField(const Value& schema, Value& document, const std::string& pointer)
{
    const Place place = placeOf(schema, document, pointer);
    if (place.value == nullptr || place.parent == nullptr) {
        return false;
    }
    if (place.parent->type == Type::Array) {
        place.parent->items.erase(place.parent->items.begin() + static_cast<std::ptrdiff_t>(*indexOf(place.last, place.parent->items.size())));
        return true;
    }
    auto& members = place.parent->members;
    members.erase(std::remove_if(members.begin(), members.end(), [&place](const auto& m) { return m.first == place.last; }), members.end());
    return true;
}

std::string valueText(const Field& field)
{
    switch (field.value.type) {
    case Type::Bool: return field.value.boolean ? "On" : "Off";
    case Type::Number: return json::formatNumber(field.value.number);
    case Type::String: return field.value.text;
    default: return field.present ? "none" : "";
    }
}

std::optional<Value> steppedValue(const Field& field, int step, double metresStep)
{
    if (!field.present || field.fixed || step == 0) {
        return std::nullopt;
    }
    const int way = step > 0 ? 1 : -1;
    if (field.kind == FieldKind::Toggle) {
        return field.value.boolean == (way > 0) ? std::nullopt : std::optional(Value::makeBool(way > 0));
    }
    if (field.kind == FieldKind::Choice) {
        const auto now = std::find(field.choices.begin(), field.choices.end(), field.value.text);
        const std::size_t count = field.choices.size();
        if (count < 2) {
            return std::nullopt;
        }
        const std::size_t at = now == field.choices.end() ? 0 : static_cast<std::size_t>(now - field.choices.begin());
        return Value::makeString(field.choices[(at + (way > 0 ? 1 : count - 1)) % count]);
    }
    if (field.value.type != Type::Number || (field.kind != FieldKind::Whole && field.kind != FieldKind::Number)) {
        return std::nullopt;
    }
    const bool whole = field.kind == FieldKind::Whole;
    const double size = whole                     ? 1.0
                        : isMetres(field.name)    ? metresStep
                        : field.min && field.max  ? roundStep((*field.max - *field.min) / 100.0)
                                                  : 1.0;
    double next = std::round((field.value.number + way * size) * 1.0e6) / 1.0e6;
    if ((field.aboveMin && next <= *field.min) || (field.belowMax && next >= *field.max)) {
        return std::nullopt;
    }
    next = std::max(next, field.min.value_or(next));
    next = std::min(next, field.max.value_or(next));
    if (next == field.value.number) {
        return std::nullopt;
    }
    return whole ? Value::makeInteger(static_cast<long long>(next)) : Value::makeNumber(next);
}

}  // namespace srxr::frontend::editor
