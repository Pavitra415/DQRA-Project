#include "csv_reader.h"
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <unordered_set>
#include <unordered_map>
#include <limits>

static std::string trim(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return "";
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}
static std::string lower_copy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c){ return static_cast<char>(std::tolower(c)); });
    return s;
}
static bool missing_value(const std::string& v) {
    const auto x = lower_copy(trim(v));
    return x.empty() || x == "null" || x == "na" || x == "n/a" || x == "nan";
}
static bool number_value(const std::string& s, double& value) {
    try { std::size_t used = 0; value = std::stod(trim(s), &used); return used == trim(s).size(); }
    catch (...) { return false; }
}

std::vector<std::string> parse_csv_line(const std::string& line) {
    std::vector<std::string> fields; std::string field; bool quoted = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (c == '"') {
            if (quoted && i + 1 < line.size() && line[i + 1] == '"') { field.push_back('"'); ++i; }
            else quoted = !quoted;
        } else if (c == ',' && !quoted) { fields.push_back(field); field.clear(); }
        else field.push_back(c);
    }
    fields.push_back(field); return fields;
}

ProfileResult profile_csv_file(const std::string& path, const std::string& filename) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("Could not open uploaded CSV file.");
    ProfileResult r; r.filename = filename; r.format = "CSV";
    std::string line;
    if (!std::getline(in, line)) throw std::runtime_error("The CSV file is empty.");
    if (!line.empty() && line.back() == '\r') line.pop_back();
    r.column_names = parse_csv_line(line); r.columns = r.column_names.size();
    if (!r.columns) throw std::runtime_error("No columns were found.");
    r.missing_by_column.assign(r.columns, 0);
    std::vector<std::size_t> nonempty(r.columns, 0), numeric_count(r.columns, 0), invalid_numeric(r.columns, 0);
    std::vector<double> sums(r.columns, 0.0), mins(r.columns, std::numeric_limits<double>::max()), maxs(r.columns, std::numeric_limits<double>::lowest());
    std::unordered_set<std::string> seen;
    std::unordered_map<std::string, std::size_t> name_to_col;
    for (std::size_t i=0;i<r.columns;++i) name_to_col[lower_copy(r.column_names[i])] = i;
    auto find_col = [&](std::initializer_list<const char*> names)->int { for (auto n:names) { auto it=name_to_col.find(n); if(it!=name_to_col.end()) return static_cast<int>(it->second); } return -1; };
    const int quantity = find_col({"quantity","stock_quantity","available_quantity","qty"});
    const int reorder = find_col({"reorder_level","reorder_point","minimum_stock"});
    const int price = find_col({"unit_price","price","unit_cost","cost"});
    const int sku = find_col({"sku","product_id","item_id","product_code"});
    std::size_t valid_cells=0, checked_cells=0, sku_duplicates=0;
    std::unordered_set<std::string> seen_skus;
    r.validation_issues = nlohmann::json::array();
    while (std::getline(in,line)) {
        if (!line.empty() && line.back()=='\r') line.pop_back();
        auto f=parse_csv_line(line); f.resize(r.columns);
        std::ostringstream key;
        for(std::size_t i=0;i<r.columns;++i) {
            const std::string v=trim(f[i]); key<<v.size()<<':'<<v<<'|';
            if(missing_value(v)) { ++r.missing_by_column[i]; continue; }
            ++nonempty[i];
            double d=0;
            if(number_value(v,d)) { ++numeric_count[i]; sums[i]+=d; mins[i]=std::min(mins[i],d); maxs[i]=std::max(maxs[i],d); }
        }
        if(!seen.insert(key.str()).second) ++r.duplicate_rows;
        auto check_nonnegative = [&](int col,const char* field) {
            if(col<0) return;
            ++checked_cells; double d=0;
            if(!number_value(f[static_cast<std::size_t>(col)],d) || d<0) {
                r.validation_issues.push_back({{"row",r.rows+2},{"column",field},{"value",f[static_cast<std::size_t>(col)]},{"issue","Expected a non-negative numeric value"}});
            } else ++valid_cells;
        };
        check_nonnegative(quantity,"quantity"); check_nonnegative(reorder,"reorder_level"); check_nonnegative(price,"unit_price");
        if(sku>=0 && !missing_value(f[static_cast<std::size_t>(sku)])) if(!seen_skus.insert(trim(f[static_cast<std::size_t>(sku)])).second) ++sku_duplicates;
        ++r.rows;
    }
    std::size_t missing_total=0; for(auto n:r.missing_by_column) missing_total+=n;
    const double total_cells=static_cast<double>(r.rows)*static_cast<double>(r.columns);
    r.completeness_score = total_cells ? 100.0*(total_cells-missing_total)/total_cells : 100.0;
    r.uniqueness_score = r.rows ? 100.0*(static_cast<double>(r.rows-r.duplicate_rows)/r.rows) : 100.0;
    r.validity_score = checked_cells ? 100.0*valid_cells/checked_cells : 100.0;
    r.overall_quality_score=(r.completeness_score+r.uniqueness_score+r.validity_score)/3.0;
    r.column_summary=nlohmann::json::array();
    for(std::size_t i=0;i<r.columns;++i) {
        nlohmann::json c={{"name",r.column_names[i]},{"missing",r.missing_by_column[i]},{"non_empty",nonempty[i]},{"missing_percent",r.rows?100.0*r.missing_by_column[i]/r.rows:0.0},{"inferred_type",numeric_count[i]==nonempty[i]&&nonempty[i]>0?"numeric":"text"}};
        if(numeric_count[i]) c["numeric_stats"]={{"count",numeric_count[i]},{"mean",sums[i]/numeric_count[i]},{"min",mins[i]},{"max",maxs[i]}};
        r.column_summary.push_back(c);
    }
    if(sku_duplicates) r.validation_issues.push_back({{"column","SKU/Product ID"},{"count",sku_duplicates},{"issue","Duplicate inventory identifiers"}});
    return r;
}
