#include "json_reader.h"
#include <fstream>
#include <algorithm>
#include <stdexcept>
#include <unordered_set>

using nlohmann::json;

ProfileResult profile_json_file(const std::string& path, const std::string& filename) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("Could not open uploaded JSON file.");

    json data;
    try { in >> data; }
    catch (const std::exception&) { throw std::runtime_error("Invalid JSON file."); }

    if (!data.is_array()) {
        throw std::runtime_error("JSON input must be an array of objects, e.g. [{\"sku\":\"P1\"}].");
    }

    ProfileResult result;
    result.filename = filename;
    result.format = "JSON";
    result.rows = data.size();

    for (const auto& row : data) {
        if (!row.is_object()) throw std::runtime_error("Every JSON array item must be an object.");
        for (auto it = row.begin(); it != row.end(); ++it) {
            if (std::find(result.column_names.begin(), result.column_names.end(), it.key()) == result.column_names.end())
                result.column_names.push_back(it.key());
        }
    }

    result.columns = result.column_names.size();
    result.missing_by_column.assign(result.columns, 0);
    std::vector<std::size_t> non_empty(result.columns, 0);
    std::unordered_set<std::string> seen;

    for (const auto& row : data) {
        std::string key;
        for (std::size_t i = 0; i < result.columns; ++i) {
            const auto& name = result.column_names[i];
            auto it = row.find(name);
            if (it == row.end() || it->is_null() || (it->is_string() && it->get<std::string>().empty())) {
                ++result.missing_by_column[i];
            } else {
                ++non_empty[i];
            }
            key += name + "=" + (it == row.end() ? "<MISSING>" : it->dump()) + ";";
        }
        if (!seen.insert(key).second) ++result.duplicate_rows;
    }

    result.column_summary = json::array();
    for (std::size_t i = 0; i < result.columns; ++i) {
        result.column_summary.push_back({
            {"name", result.column_names[i]},
            {"missing", result.missing_by_column[i]},
            {"non_empty", non_empty[i]},
            {"missing_percent", result.rows == 0 ? 0.0 :
                (100.0 * result.missing_by_column[i] / result.rows)}
        });
    }
    return result;
}
