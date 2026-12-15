
#include "csv_reader.h"
#include "json_reader.h"
#include "cleaner.h"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <string>
#include <system_error>

namespace fs = std::filesystem;
using nlohmann::json;

static std::string lower(std::string value) {
    std::transform(
        value.begin(),
        value.end(),
        value.begin(),
        [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        }
    );
    return value;
}

int main() {
    const fs::path upload_dir =
        fs::current_path() / "datasets" / "uploads";

    fs::create_directories(upload_dir);

    httplib::Server server;

    // Health check
    server.Get(
        "/api/health",
        [](const httplib::Request&, httplib::Response& res) {
            res.set_content(
                R"({"status":"ok","application":"DQRA","version":"0.1.0"})",
                "application/json"
            );
        }
    );

    // Serve frontend
    server.Get(
        "/",
        [](const httplib::Request&, httplib::Response& res) {
            std::ifstream page(
                fs::current_path() / "frontend" / "index.html"
            );

            if (!page) {
                res.status = 404;
                res.set_content(
                    "frontend/index.html not found",
                    "text/plain"
                );
                return;
            }

            std::stringstream buffer;
            buffer << page.rdbuf();

            res.set_content(buffer.str(), "text/html");
        }
    );

    // Streaming CSV / JSON upload
    server.Post(
        "/api/upload",
        [upload_dir](
            const httplib::Request& req,
            httplib::Response& res,
            const httplib::ContentReader& content_reader
        ) {
            fs::path saved;

            try {
                constexpr unsigned long long MAX_UPLOAD_SIZE =
                    1000ULL * 1024ULL * 1024ULL;

                const std::string filename =
                    req.get_param_value("filename");

                if (filename.empty()) {
                    throw std::runtime_error(
                        "Missing filename query parameter."
                    );
                }

                const std::string ext =
                    lower(fs::path(filename).extension().string());

                if (ext != ".csv" && ext != ".json") {
                    throw std::runtime_error(
                        "Supported formats: CSV and JSON."
                    );
                }

                const std::string safe_name =
                    fs::path(filename).filename().string();

                if (safe_name.empty()) {
                    throw std::runtime_error("Invalid filename.");
                }

                const auto timestamp =
                    std::chrono::duration_cast<
                        std::chrono::milliseconds
                    >(
                        std::chrono::system_clock::now()
                            .time_since_epoch()
                    ).count();

                const std::string stored_name =
                    std::to_string(timestamp) + "_" + safe_name;

                saved = upload_dir / stored_name;

                std::ofstream out(saved, std::ios::binary);

                if (!out) {
                    throw std::runtime_error(
                        "Could not save uploaded file."
                    );
                }

                unsigned long long received = 0;
                bool too_large = false;
                bool write_failed = false;

                const bool read_ok = content_reader(
                    [&](const char* data, size_t data_len) {
                        if (data_len > MAX_UPLOAD_SIZE - received) {
                            too_large = true;
                            return false;
                        }

                        out.write(
                            data,
                            static_cast<std::streamsize>(data_len)
                        );

                        if (!out) {
                            write_failed = true;
                            return false;
                        }

                        received += data_len;
                        return true;
                    }
                );

                out.close();

                if (too_large) {
                    throw std::runtime_error(
                        "File exceeds the 1000 MB upload limit."
                    );
                }

                if (write_failed || !out) {
                    throw std::runtime_error(
                        "Could not write uploaded file to disk."
                    );
                }

                if (!read_ok) {
                    throw std::runtime_error(
                        "Upload was interrupted or could not be read."
                    );
                }

                if (received == 0) {
                    throw std::runtime_error(
                        "Uploaded file is empty."
                    );
                }

                // Profile uploaded file using existing project functions
                ProfileResult profile =
                    ext == ".csv"
                    ? profile_csv_file(saved.string(), safe_name)
                    : profile_json_file(saved.string(), safe_name);

                json output = {
                    {"success", true},
                    {"filename", profile.filename},
                    {"format", profile.format},
                    {"rows", profile.rows},
                    {"columns", profile.columns},
                    {"duplicate_rows", profile.duplicate_rows},

                    {"column_summary", profile.column_summary},

                    {"quality_scores", {
                        {"completeness", profile.completeness_score},
                        {"uniqueness", profile.uniqueness_score},
                        {"validity", profile.validity_score},
                        {"overall", profile.overall_quality_score}
                    }},

                    {"validation_issues", profile.validation_issues},
                    {"stored_filename", stored_name},

                    {"message",
                     "Profiling and initial warehouse validation completed."}
                };

                res.set_content(
                    output.dump(2),
                    "application/json"
                );
            }
            catch (const std::exception& e) {
                if (!saved.empty()) {
                    std::error_code ec;
                    fs::remove(saved, ec);
                }

                res.status = 400;

                res.set_content(
                    json({
                        {"success", false},
                        {"error", e.what()}
                    }).dump(2),
                    "application/json"
                );
            }
        }
    );

    // Download uploaded file
    server.Get(
        "/api/download",
        [upload_dir](
            const httplib::Request& req,
            httplib::Response& res
        ) {
            const std::string filename =
                req.get_param_value("filename");

            if (filename.empty()) {
                res.status = 404;
                res.set_content("File not found", "text/plain");
                return;
            }

            const fs::path path =
                upload_dir / fs::path(filename).filename();

            if (!fs::exists(path)) {
                res.status = 404;
                res.set_content("File not found", "text/plain");
                return;
            }

            std::ifstream in(path, std::ios::binary);

            if (!in) {
                res.status = 500;
                res.set_content(
                    "Could not open file",
                    "text/plain"
                );
                return;
            }

            std::stringstream buffer;
            buffer << in.rdbuf();

            res.set_header(
                "Content-Disposition",
                "attachment; filename=\"" +
                path.filename().string() + "\""
            );

            res.set_content(buffer.str(), "text/csv");
        }
    );

    // Maximum request payload: 1000 MB
    server.set_payload_max_length(
        1000ULL * 1024ULL * 1024ULL
    );

    std::cout << "DQRA running at http://localhost:8081\n";

    server.listen("0.0.0.0", 8081);

    return 0;
}
