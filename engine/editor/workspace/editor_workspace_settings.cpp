#include "editor_workspace_settings.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <system_error>

#include <nlohmann/json.hpp>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace kpengine::editor
{
    namespace
    {
        using Json = nlohmann::json;

        void AddDiagnostic(std::string *diagnostic, const std::string &message)
        {
            if (diagnostic == nullptr) return;
            if (!diagnostic->empty()) *diagnostic += "; ";
            *diagnostic += message;
        }

        Json ToJson(const WorkspaceLayoutState &state, const std::string_view workspace_id)
        {
            Json splits = Json::object();
            for (const auto &[id, fraction] : state.split_fractions)
                splits[id] = fraction;

            Json panels = Json::array();
            for (const WorkspacePanelLayoutState &panel : state.panels)
            {
                Json item{{"id", panel.id}, {"open", panel.open},
                          {"locked", panel.locked},
                          {"bounds", {panel.floating_bounds.x, panel.floating_bounds.y,
                                       panel.floating_bounds.width, panel.floating_bounds.height}}};
                item["region"] = panel.region ? Json(*panel.region) : Json(nullptr);
                panels.push_back(std::move(item));
            }

            Json active = Json::object();
            for (const auto &[region, panel] : state.active_tabs) active[region] = panel;
            Json locked_regions = Json::object();
            for (const auto &[region, locked] : state.locked_regions)
                locked_regions[region] = locked;
            return {{"version", state.version}, {"workspace", workspace_id},
                    {"splits", std::move(splits)}, {"panels", std::move(panels)},
                    {"active_tabs", std::move(active)},
                    {"locked_regions", std::move(locked_regions)}};
        }

        WorkspaceLayoutState FromJson(const Json &json, const std::string_view workspace_id)
        {
            if (!json.is_object() || json.value("version", 0) != 1 ||
                json.value("workspace", std::string{}) != workspace_id)
                throw std::runtime_error("unsupported version or workspace identity mismatch");

            WorkspaceLayoutState state;
            if (const auto found = json.find("splits"); found != json.end() && found->is_object())
                for (auto it = found->begin(); it != found->end(); ++it)
                    if (it.value().is_number())
                        state.split_fractions.emplace_back(it.key(), it.value().get<float>());

            if (const auto found = json.find("panels"); found != json.end() && found->is_array())
                for (const Json &item : *found)
                {
                    if (!item.is_object() || !item.contains("id") || !item["id"].is_string()) continue;
                    WorkspacePanelLayoutState panel;
                    panel.id = item["id"].get<std::string>();
                    panel.open = item.value("open", true);
                    panel.locked = item.value("locked", false);
                    if (item.contains("region") && item["region"].is_string())
                        panel.region = item["region"].get<std::string>();
                    if (item.contains("bounds") && item["bounds"].is_array() &&
                        item["bounds"].size() == 4 &&
                        std::all_of(item["bounds"].begin(), item["bounds"].end(),
                                    [](const Json &value) { return value.is_number(); }))
                    {
                        panel.floating_bounds = {item["bounds"][0].get<float>(),
                            item["bounds"][1].get<float>(), item["bounds"][2].get<float>(),
                            item["bounds"][3].get<float>()};
                    }
                    state.panels.push_back(std::move(panel));
                }

            if (const auto found = json.find("active_tabs"); found != json.end() && found->is_object())
                for (auto it = found->begin(); it != found->end(); ++it)
                    if (it.value().is_string())
                        state.active_tabs.emplace_back(it.key(), it.value().get<std::string>());
            if (const auto found = json.find("locked_regions");
                found != json.end() && found->is_object())
                for (auto it = found->begin(); it != found->end(); ++it)
                    if (it.value().is_boolean())
                        state.locked_regions.emplace_back(it.key(), it.value().get<bool>());
            return state;
        }

        void ReplaceFile(const std::filesystem::path &temporary,
                         const std::filesystem::path &destination)
        {
#ifdef _WIN32
            if (!MoveFileExW(temporary.c_str(), destination.c_str(),
                             MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            {
                const std::error_code error(static_cast<int>(GetLastError()),
                                            std::system_category());
                throw std::runtime_error("could not replace " + destination.string() +
                                         ": " + error.message());
            }
#else
            std::error_code error;
            std::filesystem::rename(temporary, destination, error);
            if (error) throw std::runtime_error("could not replace " + destination.string() +
                                                ": " + error.message());
#endif
        }
    }

    WorkspaceLayoutState ReadWorkspaceLayoutState(const std::string &path,
        const std::string_view workspace_id, std::string *diagnostic)
    {
        if (diagnostic != nullptr) diagnostic->clear();
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
        {
            if (std::filesystem::exists(path))
                AddDiagnostic(diagnostic, "could not open workspace layout " + path);
            return {};
        }
        try
        {
            Json json = Json::parse(file);
            return FromJson(json, workspace_id);
        }
        catch (const std::exception &error)
        {
            AddDiagnostic(diagnostic, "invalid workspace layout " + path + ": " + error.what());
            return {};
        }
    }

    void WriteWorkspaceLayoutState(const std::string &path, const std::string_view workspace_id,
                                   const WorkspaceLayoutState &state)
    {
        const std::filesystem::path destination(path);
        const std::filesystem::path parent = destination.parent_path();
        if (!parent.empty())
        {
            std::error_code error;
            std::filesystem::create_directories(parent, error);
            if (error) throw std::runtime_error("workspace layout: " + error.message());
        }
        const std::filesystem::path temporary = destination.string() + ".tmp." +
            std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        try
        {
            {
                std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
                if (!file) throw std::runtime_error("could not open " + temporary.string());
                file << ToJson(state, workspace_id).dump(2) << '\n';
                if (!file.good()) throw std::runtime_error("write failed for " + temporary.string());
            }
            ReplaceFile(temporary, destination);
        }
        catch (...)
        {
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            throw;
        }
    }
}
