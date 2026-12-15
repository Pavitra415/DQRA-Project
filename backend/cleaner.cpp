#include "cleaner.h"
#include "csv_reader.h"
#include <fstream>
#include <sstream>
#include <vector>
#include <unordered_set>
#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <limits>

static std::string trim_copy(const std::string& s) {
    const auto a=s.find_first_not_of(" \t\r\n");
    if(a==std::string::npos) return "";
    const auto b=s.find_last_not_of(" \t\r\n");
    return s.substr(a,b-a+1);
}
static std::string csv_escape(const std::string& s) {
    if(s.find_first_of(",\"\r\n")==std::string::npos) return s;
    std::string out="\"";
    for(char c:s){ if(c=='"') out+="\"\""; else out+=c; }
    return out+"\"";
}
static bool missing(const std::string& s) {
    const auto t=trim_copy(s);
    return t.empty() || t=="NULL" || t=="null" || t=="NA";
}
nlohmann::json clean_csv_file(const std::string& input_path,
                              const std::string& output_path,
                              const nlohmann::json& options) {
    std::ifstream in(input_path);
    if(!in) throw std::runtime_error("Cannot open source CSV.");
    std::string line;
    if(!std::getline(in,line)) throw std::runtime_error("CSV is empty.");
    auto headers=parse_csv_line(line);
    std::vector<std::vector<std::string>> rows;
    while(std::getline(in,line)){
        auto r=parse_csv_line(line);
        r.resize(headers.size());
        if(r.size()>headers.size()) r.resize(headers.size());
        rows.push_back(std::move(r));
    }

    const bool trim=options.value("trim_whitespace",true);
    const bool drop_duplicates=options.value("remove_duplicates",false);
    const bool fill_missing=options.value("fill_missing_text",false);
    const std::string replacement=options.value("missing_text_value",std::string("Unknown"));
    std::size_t trimmed=0, filled=0, removed=0;
    for(auto& row:rows) for(auto& cell:row) {
        if(trim){ auto t=trim_copy(cell); if(t!=cell){cell=t;++trimmed;} }
        if(fill_missing && missing(cell)){cell=replacement;++filled;}
    }

    if(drop_duplicates){
        std::unordered_set<std::string> seen;
        std::vector<std::vector<std::string>> unique;
        for(auto& row:rows){
            std::string key;
            for(const auto& c:row) key+=std::to_string(c.size())+":"+c+"|";
            if(seen.insert(key).second) unique.push_back(std::move(row));
            else ++removed;
        }
        rows=std::move(unique);
    }

    std::ofstream out(output_path,std::ios::binary);
    if(!out) throw std::runtime_error("Cannot create cleaned output.");
    for(std::size_t i=0;i<headers.size();++i){if(i)out<<',';out<<csv_escape(headers[i]);}
    out<<"\n";
    for(const auto& row:rows){
        for(std::size_t i=0;i<headers.size();++i){if(i)out<<',';out<<csv_escape(row[i]);}
        out<<"\n";
    }
    return {
        {"success",true},
        {"input_rows",rows.size()+removed},
        {"output_rows",rows.size()},
        {"trimmed_cells",trimmed},
        {"filled_missing_cells",filled},
        {"removed_duplicate_rows",removed},
        {"cleaned_file",output_path}
    };
}
