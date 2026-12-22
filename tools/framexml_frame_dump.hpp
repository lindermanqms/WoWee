#pragma once

// Writes the frame ImGui would hand the GPU - geometry, draw calls, and every
// texture they sample - so a page can draw it with WebGL. Nothing is
// re-implemented on the way: these are the client's own vertices and glyphs.
//
//   frame.json   screen size, draw calls, textures, named widget rectangles
//   frame.vtx    ImDrawVert[], 20 bytes each: float2 pos, float2 uv, RGBA8
//   frame.idx    uint32 indices, already offset into frame.vtx
//   tex-N.rgba   tightly packed RGBA8

#include "ui/widget_tree.hpp"

#include <imgui.h>

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace framedump {

struct Texture {
    std::string path;
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;
};

/// Texture ids are 1-based positions here, standing in for GPU handles.
inline std::vector<Texture>& textures() {
    static std::vector<Texture> all;
    return all;
}

inline ImTextureID upload(const std::string& path, const uint8_t* rgba, int w, int h) {
    textures().push_back({path, w, h, {rgba, rgba + static_cast<size_t>(w) * h * 4}});
    return static_cast<ImTextureID>(textures().size());
}

/// What a renderer backend does for the glyph atlas, which grows as sizes are used.
inline void serveAtlas(ImDrawData* data) {
    if (!data->Textures) return;
    for (ImTextureData* tex : *data->Textures) {
        if (tex->Status == ImTextureStatus_WantCreate) {
            tex->SetTexID(upload("font atlas", static_cast<const uint8_t*>(tex->GetPixels()), tex->Width, tex->Height));
        } else if (tex->Status == ImTextureStatus_WantUpdates) {
            auto& known = textures()[static_cast<size_t>(tex->GetTexID()) - 1];
            const auto* pixels = static_cast<const uint8_t*>(tex->GetPixels());
            known.pixels.assign(pixels, pixels + tex->GetSizeInBytes());
        } else if (tex->Status == ImTextureStatus_WantDestroy) {
            tex->SetTexID(ImTextureID_Invalid);
            tex->SetStatus(ImTextureStatus_Destroyed);
            continue;
        }
        tex->SetStatus(ImTextureStatus_OK);
    }
}

inline std::string quoted(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (static_cast<unsigned char>(c) < 0x20) { out += ' '; }
        else out += c;
    }
    return out + '"';
}

inline bool write(const std::string& dir, ImDrawData* data, const wowee::ui::WidgetTree& tree) {
    serveAtlas(data);
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::ofstream vtx(dir + "/frame.vtx", std::ios::binary);
    std::ofstream idx(dir + "/frame.idx", std::ios::binary);
    std::ofstream json(dir + "/frame.json");
    if (!vtx || !idx || !json) return false;

    json << "{\"w\":" << data->DisplaySize.x << ",\"h\":" << data->DisplaySize.y << ",\"cmds\":[";
    std::map<ImTextureID, bool> used;
    uint32_t vtxBase = 0, idxBase = 0;
    bool first = true;
    for (const ImDrawList* list : data->CmdLists) {
        vtx.write(reinterpret_cast<const char*>(list->VtxBuffer.Data), list->VtxBuffer.size_in_bytes());
        for (const ImDrawCmd& cmd : list->CmdBuffer) {
            if (cmd.UserCallback || cmd.ElemCount == 0) continue;
            for (unsigned i = 0; i < cmd.ElemCount; ++i) {
                const uint32_t index = vtxBase + cmd.VtxOffset + list->IdxBuffer[static_cast<int>(cmd.IdxOffset + i)];
                idx.write(reinterpret_cast<const char*>(&index), sizeof index);
            }
            const ImTextureID tex = cmd.GetTexID();
            used[tex] = true;
            json << (first ? "" : ",") << "{\"tex\":" << static_cast<uint64_t>(tex)
                 << ",\"clip\":[" << cmd.ClipRect.x << ',' << cmd.ClipRect.y << ',' << cmd.ClipRect.z << ','
                 << cmd.ClipRect.w << "],\"first\":" << idxBase << ",\"count\":" << cmd.ElemCount << '}';
            first = false;
            idxBase += cmd.ElemCount;
        }
        vtxBase += static_cast<uint32_t>(list->VtxBuffer.Size);
    }

    json << "],\"textures\":[";
    first = true;
    for (const auto& [id, _] : used) {
        if (id == ImTextureID_Invalid || static_cast<size_t>(id) > textures().size()) continue;
        const Texture& tex = textures()[static_cast<size_t>(id) - 1];
        std::ofstream out(dir + "/tex-" + std::to_string(id) + ".rgba", std::ios::binary);
        out.write(reinterpret_cast<const char*>(tex.pixels.data()), static_cast<std::streamsize>(tex.pixels.size()));
        json << (first ? "" : ",") << "{\"id\":" << static_cast<uint64_t>(id) << ",\"w\":" << tex.width
             << ",\"h\":" << tex.height << ",\"path\":" << quoted(tex.path) << '}';
        first = false;
    }

    // Top-left pixels, like the geometry; the tree itself counts up from the bottom.
    json << "],\"widgets\":[";
    first = true;
    const float scale = tree.uiScale();
    for (uint32_t id = 1; id < tree.size(); ++id) {
        const auto* w = tree.get(id);
        if (!w || w->id == 0 || !w->visible || w->name.empty() || w->rectW <= 0.0f || w->rectH <= 0.0f) continue;
        json << (first ? "" : ",") << "[" << quoted(w->name) << ',' << w->left * scale << ','
             << data->DisplaySize.y - (w->bottom + w->rectH) * scale << ',' << w->rectW * scale << ','
             << w->rectH * scale << ']';
        first = false;
    }
    json << "]}";
    json.close();
    return vtx.good() && idx.good() && json.good();
}

} // namespace framedump
