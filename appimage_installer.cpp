#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <filesystem>
#include <cstdlib>
#include <algorithm>
#include <set>
#include <cctype>

namespace fs = std::filesystem;

// Helper: Convert string to lowercase
std::string to_lower(const std::string& str) {
    std::string lower = str;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c){ return std::tolower(c); });
    return lower;
}

// Helper: Split string by delimiters (., -, _) and filter out numbers/common junk
std::vector<std::string> tokenize_filename(const std::string& filename) {
    std::vector<std::string> tokens;
    std::string current;
    std::string junk[] = {"appimage", "x64", "amd64", "i386", "linux", "release"};

    auto is_delimiter = [](char c) { return c == '.' || c == '-' || c == '_' || c == ' '; };

    for (char c : filename) {
        if (is_delimiter(c)) {
            if (!current.empty()) {
                std::string lower_current = to_lower(current);
                // Filter out pure numbers and common architecture suffixes
                bool is_number = std::all_of(lower_current.begin(), lower_current.end(), ::isdigit);
                bool is_junk = false;
                for (const auto& j : junk) if (lower_current == j) is_junk = true;

                if (!is_number && !is_junk && lower_current.length() > 2) {
                    tokens.push_back(lower_current);
                }
                current.clear();
            }
        } else {
            current += c;
        }
    }
    // Push last token
    if (!current.empty()) {
        std::string lower_current = to_lower(current);
        bool is_number = std::all_of(lower_current.begin(), lower_current.end(), ::isdigit);
        if (!is_number && lower_current != "appimage" && lower_current.length() > 2) {
            tokens.push_back(lower_current);
        }
    }
    return tokens;
}

// Helper: Get user home directory
fs::path get_home_dir() {
    const char* home = std::getenv("HOME");
    if (home == nullptr) throw std::runtime_error("Could not get HOME environment variable");
    return fs::path(home);
}

// Helper: Find .desktop file
fs::path find_desktop_file(const fs::path& root) {
    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        if (entry.path().extension() == ".desktop") return entry.path();
    }
    return "";
}

// Core Logic: Find icon candidates based on filename tokens
std::vector<fs::path> find_icon_candidates(const fs::path& root, const std::string& app_filename, const std::string& desktop_icon_name) {
    std::vector<fs::path> candidates;
    std::set<std::string> seen_paths; // To avoid duplicates
    
    auto app_tokens = tokenize_filename(app_filename);
    
    // Extensions we care about
    std::vector<std::string> valid_exts = {".png", ".svg", ".xpm", ".ico"};

    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        if (!entry.is_regular_file()) continue;

        fs::path path = entry.path();
        std::string ext = path.extension().string();
        std::string fname = path.stem().string(); // filename without extension
        std::string fname_lower = to_lower(fname);

        // Check if extension is valid
        bool is_image = false;
        for (const auto& ve : valid_exts) {
            if (to_lower(ext) == ve) is_image = true;
        }
        // Special case for AppImage standard icon
        if (fname == ".DirIcon") is_image = true;

        if (!is_image) continue;

        bool match = false;

        // 1. Priority: Match the Icon= field from .desktop file
        if (!desktop_icon_name.empty() && (fname == desktop_icon_name || fname_lower == to_lower(desktop_icon_name))) {
            match = true;
        }
        // 2. Special: .DirIcon
        else if (fname == ".DirIcon") {
            match = true;
        }
        // 3. Fuzzy Match: Check against AppImage name tokens
        else {
            for (const auto& token : app_tokens) {
                // If image name contains the token (e.g. "clash" in "clash-logo.png")
                // Or token contains image name (e.g. "logo" in "app-logo-v1")
                if (fname_lower.find(token) != std::string::npos) {
                    match = true;
                    break;
                }
            }
        }

        if (match) {
            if (seen_paths.find(path.string()) == seen_paths.end()) {
                candidates.push_back(path);
                seen_paths.insert(path.string());
            }
        }
    }
    return candidates;
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: " << argv[0] << " <path_to_appimage>" << std::endl;
        return 1;
    }

    fs::path appimage_path = fs::absolute(argv[1]);
    if (!fs::exists(appimage_path)) {
        std::cerr << "❌ Error: File not found: " << appimage_path << std::endl;
        return 1;
    }

    std::string app_filename = appimage_path.filename().string();
    std::string app_name = appimage_path.stem().string();
    
    try {
        fs::path home = get_home_dir();
        fs::path install_root = home / "Applications";
        fs::path target_dir = install_root / app_name;
        
        std::cout << "📦 Processing: " << app_filename << std::endl;

        // 1. Prepare Temp Directory
        fs::create_directories(install_root);
        fs::path temp_dir = install_root / ("temp_" + app_name);
        if (fs::exists(temp_dir)) fs::remove_all(temp_dir);
        fs::create_directory(temp_dir);

        // 2. Extract
        std::cout << "➡️  Extracting AppImage..." << std::endl;
        fs::permissions(appimage_path, fs::perms::owner_exec, fs::perm_options::add);
        
        std::string cmd = "cd \"" + temp_dir.string() + "\" && \"" + appimage_path.string() + "\" --appimage-extract > /dev/null 2>&1";
        
        int ret = std::system(cmd.c_str());
        if (ret != 0) {
            std::cerr << "❌ Extraction failed. Return code: " << ret << std::endl;
            fs::remove_all(temp_dir);
            return 1;
        }

        fs::path extracted_root = temp_dir / "squashfs-root";
        if (!fs::exists(extracted_root)) {
            std::cerr << "❌ Error: squashfs-root not found." << std::endl;
            fs::remove_all(temp_dir);
            return 1;
        }

        // 3. Move to Target Directory
        std::cout << "➡️  Installing to: " << target_dir << std::endl;
        if (fs::exists(target_dir)) fs::remove_all(target_dir);
        fs::rename(extracted_root, target_dir);
        fs::remove_all(temp_dir);

        // 4. Handle .desktop File
        fs::path internal_desktop = find_desktop_file(target_dir);
        if (internal_desktop.empty()) {
            std::cout << "⚠️  Warning: No internal .desktop file found. Skipping registration." << std::endl;
            return 0;
        }

        // Read desktop file to find default Icon name
        std::ifstream infile(internal_desktop);
        std::vector<std::string> lines;
        std::string line;
        std::string desktop_icon_param;
        
        while (std::getline(infile, line)) {
            if (line.rfind("Icon=", 0) == 0) {
                desktop_icon_param = line.substr(5);
            }
            lines.push_back(line);
        }
        infile.close();

        // 5. Advanced Icon Search & Selection
        std::cout << "🔍 Searching for icons..." << std::endl;
        std::vector<fs::path> icon_candidates = find_icon_candidates(target_dir, app_filename, desktop_icon_param);
        fs::path selected_icon;

        if (icon_candidates.empty()) {
            std::cout << "⚠️  Warning: No suitable icons found matching the name logic." << std::endl;
        } else if (icon_candidates.size() == 1) {
            selected_icon = icon_candidates[0];
            std::cout << "✅ Found icon: " << selected_icon.filename() << std::endl;
        } else {
            std::cout << "🖼️  Multiple icons found. Please select one:\n";
            for (size_t i = 0; i < icon_candidates.size(); ++i) {
                // Calculate relative path for cleaner display
                std::string display_path = icon_candidates[i].string().substr(target_dir.string().length());
                std::cout << " [" << (i + 1) << "] " << display_path << "\n";
            }
            
            size_t choice = 0;
            while (true) {
                std::cout << "Enter number (1-" << icon_candidates.size() << "): ";
                if (std::cin >> choice && choice >= 1 && choice <= icon_candidates.size()) {
                    selected_icon = icon_candidates[choice - 1];
                    break;
                } else {
                    std::cout << "Invalid input. Please try again.\n";
                    std::cin.clear();
                    std::cin.ignore(10000, '\n');
                }
            }
        }

        // 6. Write new .desktop file
        std::cout << "📝 Configuring desktop shortcut..." << std::endl;
        fs::path user_apps_dir = home / ".local/share/applications";
        fs::create_directories(user_apps_dir);
        
        fs::path final_desktop_path = user_apps_dir / (app_name + ".desktop");
        std::ofstream outfile(final_desktop_path);

        fs::path app_run_path = target_dir / "AppRun";

        for (const auto& l : lines) {
            if (l.rfind("Exec=", 0) == 0) {
                outfile << "Exec=\"" << app_run_path.string() << "\" %F" << std::endl;
            } else if (l.rfind("TryExec=", 0) == 0) {
                outfile << "TryExec=\"" << app_run_path.string() << "\"" << std::endl;
            } else if (l.rfind("Icon=", 0) == 0) {
                if (!selected_icon.empty()) {
                    outfile << "Icon=" << selected_icon.string() << std::endl;
                } else {
                    // Keep original if we failed to find a file, though it might be broken
                    outfile << l << std::endl; 
                }
            } else {
                outfile << l << std::endl;
            }
        }
        outfile.close();
        
        fs::permissions(final_desktop_path, fs::perms::owner_exec, fs::perm_options::add);

        std::cout << "✅ Installation Complete!" << std::endl;
        std::cout << "📂 Location: " << target_dir << std::endl;
        std::cout << "📄 Menu Item: " << final_desktop_path << std::endl;

    } catch (const std::exception& e) {
        std::cerr << "❌ Exception: " << e.what() << std::endl;
        return 1;
    }

    return 0;
}