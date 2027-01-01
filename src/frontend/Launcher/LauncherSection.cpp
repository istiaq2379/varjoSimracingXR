// LauncherSection: the lookup of a launcher.json section (SR-14).
#include "LauncherSection.h"

#include "LauncherLogic.h"  // pathToUtf8
#include "SrxrCli.h"        // gameListSearchPaths

#include <locale>
#include <optional>
#include <sstream>

namespace srxr::frontend {

SectionLookup findLauncherSection(const std::string& section, const std::filesystem::path& dataRoot,
                                  const std::filesystem::path& exeDir, const IsFileFn& isFile, const ReadTextFn& readText,
                                  const TakeSectionFn& take)
{
    SectionLookup lookup;
    std::string looked;
    for (const std::filesystem::path& file : cli::gameListSearchPaths(dataRoot, exeDir)) {
        const std::string name = pathToUtf8(file);
        looked += (looked.empty() ? "" : ", ") + name;
        if (!isFile(file)) {
            continue;
        }
        const std::optional<std::string> text = readText(file);
        if (!text) {
            lookup.source = file;
            lookup.error = "can't read " + name;
            return lookup;
        }
        if (!take(*text)) {
            lookup.notes.push_back(name + " has no " + section + " section; looking further");
            continue;
        }
        lookup.found = true;
        lookup.source = file;
        return lookup;
    }
    lookup.error = "no launcher.json with a " + section + " section; looked for " + looked;
    return lookup;
}

namespace {

// "0.3", with a point whatever the locale.
std::string numberText(double number)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << number;
    return out.str();
}

}  // namespace

std::string jsonPlace(const config::json::Value& value)
{
    return " (line " + std::to_string(value.line) + " column " + std::to_string(value.column) + "): ";
}

std::optional<double> sectionNumber(const std::string& sectionName, const config::json::Value& section, const char* name, double min,
                                    double max, bool wholeNumber, std::vector<std::string>& problems)
{
    const config::json::Value* value = section.find(name);
    if (value == nullptr) {
        return std::nullopt;
    }
    std::string why;
    if (value->type != config::json::Type::Number) {
        why = std::string("must be a number, not ") + config::json::toString(value->type);
    } else if (wholeNumber && !value->integer) {
        why = "must be a whole number, not " + value->text;
    } else if (!(value->number >= min && value->number <= max)) {
        why = "must be from " + numberText(min) + " to " + numberText(max) + ", not " + value->text;
    } else {
        return value->number;
    }
    problems.push_back(sectionName + "." + name + jsonPlace(*value) + why + "; the default is used");
    return std::nullopt;
}

}  // namespace srxr::frontend
