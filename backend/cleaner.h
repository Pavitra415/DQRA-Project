#pragma once
#include <string>
#include <nlohmann/json.hpp>

nlohmann::json clean_csv_file(
    const std::string& input_path,
    const std::string& output_path,
    const nlohmann::json& options
);
