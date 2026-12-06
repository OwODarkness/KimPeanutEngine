#include "pipeline_validation.h"

#include <cstring>
#include <map>
#include <optional>
#include <unordered_map>
#include "data/shader.h"

namespace kpengine::graphics
{
    bool ValidateComputePipelineDesc(const ComputePipelineDesc &desc,
                                     const GraphicsCapabilities &caps, std::string *error)
    {
        const auto fail = [&](const char *message) { if (error) *error = message; return false; };
        if (!caps.compute || !desc.shader || desc.shader->stage != ShaderStage::SHADER_STAGE_COMPUTE ||
            desc.shader->api != GraphicsAPIType::GRAPHICS_API_VULKAN)
            return fail("compute pipeline unsupported or shader stage/API mismatch");
        const auto &code = desc.shader->byte_code;
        if (code.size() < 20 || code.size() % 4 != 0) return fail("invalid compute SPIR-V");
        std::vector<uint32_t> words(code.size() / 4);
        std::memcpy(words.data(), code.data(), code.size());
        if (words[0] != 0x07230203u) return fail("invalid SPIR-V magic");

        // Restricted reflection: fixed workgroups and scalar storage descriptors.
        struct Decoration { std::optional<uint32_t> set, binding; bool readonly = false, writeonly = false; };
        struct Variable { uint32_t type, storage; };
        std::unordered_map<uint32_t, Decoration> decorations;
        std::unordered_map<uint32_t, uint32_t> pointers;
        std::unordered_map<uint32_t, Variable> variables;
        std::map<uint32_t, std::vector<uint32_t>> structures;
        std::map<std::pair<uint32_t, uint32_t>, Decoration> members;
        std::array<uint32_t, 3> local{};
        uint32_t entry = 0;
        for (size_t i = 5; i < words.size();)
        {
            const auto count = words[i] >> 16, op = words[i] & 0xffffu;
            if (!count || count > words.size() - i) return fail("truncated SPIR-V instruction");
            const auto *w = words.data() + i;
            if (op == 15 && count >= 4 && w[1] == 5)
            {
                const auto *name = reinterpret_cast<const char *>(w + 3);
                const size_t bytes = (count - 3) * 4;
                const auto *end = static_cast<const char *>(std::memchr(name, 0, bytes));
                if (!end) return fail("unterminated SPIR-V entry");
                if (std::string_view(name, end - name) == desc.shader->entry) entry = w[2];
            }
            if (op == 16 && count == 6 && w[2] == 17 && w[1] == entry)
                local = {w[3], w[4], w[5]};
            if (op == 30 && count >= 2) structures[w[1]] = {w + 2, w + count};
            if (op == 32 && count == 4) pointers[w[1]] = w[3];
            if (op == 59 && count >= 4) variables[w[2]] = {w[1], w[3]};
            if (op == 71 && count >= 3)
            {
                auto &d = decorations[w[1]];
                if (w[2] == 24) d.readonly = true;
                if (w[2] == 25) d.writeonly = true;
                if (count == 4 && w[2] == 33) d.binding = w[3];
                if (count == 4 && w[2] == 34) d.set = w[3];
            }
            if (op == 72 && count >= 4)
            {
                auto &d = members[{w[1], w[2]}];
                if (w[3] == 24) d.readonly = true;
                if (w[3] == 25) d.writeonly = true;
            }
            i += count;
        }
        if (!entry) return fail("compute entry not found");
        uint64_t invocations = 1;
        for (size_t i = 0; i < 3; ++i)
        {
            if (!local[i] || local[i] > caps.max_compute_group_size[i]) return fail("unsupported compute local size");
            if (invocations > caps.max_compute_invocations / local[i]) return fail("compute invocation limit exceeded");
            invocations *= local[i];
        }
        if (invocations > caps.max_compute_invocations) return fail("compute invocation limit exceeded");

        std::map<std::pair<uint32_t, uint32_t>, StorageBindingAccess> reflected;
        for (const auto &[id, variable] : variables)
        {
            if (variable.storage == 4) return fail("workgroup memory is outside the initial compute contract");
            const auto &d = decorations[id];
            if (variable.storage == 0 || variable.storage == 2 || variable.storage == 9)
                return fail("compute uniform, image, and push-constant bindings are unsupported");
            if (variable.storage != 12 && !d.set && !d.binding) continue;
            if (!d.set || !d.binding || variable.storage != 12 || !pointers.contains(variable.type))
                return fail("compute supports scalar storage-buffer descriptors only");
            const auto type = pointers.at(variable.type);
            if (!structures.contains(type)) return fail("compute descriptor arrays are unsupported");
            bool readonly = d.readonly || decorations[type].readonly;
            bool writeonly = d.writeonly || decorations[type].writeonly;
            bool all_readonly = !structures[type].empty(), all_writeonly = all_readonly;
            for (uint32_t m = 0; m < structures[type].size(); ++m)
            { all_readonly &= members[{type, m}].readonly; all_writeonly &= members[{type, m}].writeonly; }
            readonly |= all_readonly; writeonly |= all_writeonly;
            if (readonly && writeonly) return fail("ambiguous storage access");
            if (!reflected.emplace(std::pair{*d.set, *d.binding}, readonly ? StorageBindingAccess::ReadOnly
                : writeonly ? StorageBindingAccess::WriteOnly : StorageBindingAccess::ReadWrite).second)
                return fail("duplicate reflected storage binding");
        }
        if (reflected.size() > caps.max_storage_buffers_per_stage) return fail("compute storage descriptor limit exceeded");
        size_t declared = 0;
        // One set is the current common recorder binding model.
        if (desc.descriptor_binding_descs.size() > 1) return fail("compute supports descriptor set zero only");
        for (uint32_t set = 0; set < desc.descriptor_binding_descs.size(); ++set)
        {
            std::unordered_map<uint32_t, bool> seen;
            for (const auto &binding : desc.descriptor_binding_descs[set])
            {
                const auto found = reflected.find({set, binding.binding});
                if (!seen.emplace(binding.binding, true).second || binding.descriptor_count != 1 ||
                    binding.descriptor_type != DescriptorType::DESCRIPTOR_TYPE_STORAGE_BUFFER ||
                    binding.stage_flag != ShaderStage::SHADER_STAGE_COMPUTE || found == reflected.end() ||
                    found->second != binding.storage_access) return fail("compute shader/layout access mismatch");
                ++declared;
            }
        }
        return declared == reflected.size() || fail("compute layout omits a shader binding");
    }
}
