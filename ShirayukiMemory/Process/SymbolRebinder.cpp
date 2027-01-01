#include "Process/SymbolRebinder.hpp"
#include "Access/Memory.hpp"
#include <cstring>
#include <mach-o/loader.h>
#include <mach-o/nlist.h>

namespace Shirayuki {

namespace {

// What is needed to name the entries of an image's import tables.
struct ImportInfo {
    const nlist_64 *symbols = nullptr;
    const char *strings = nullptr;
    const uint32_t *indirect = nullptr;
    uint32_t symbolCount = 0;
    uint32_t stringSize = 0;
    uint32_t indirectCount = 0;
    std::vector<section_64> tables;
};

bool isImportTable(const section_64 &section) {
    const uint32_t type = section.flags & SECTION_TYPE;
    return type == S_LAZY_SYMBOL_POINTERS || type == S_NON_LAZY_SYMBOL_POINTERS;
}

bool readImportInfo(const ImageInfo &image, ImportInfo &out) {
    const auto *header = reinterpret_cast<const mach_header_64 *>(image.base);
    if (!image.isValid() || header->magic != MH_MAGIC_64)
        return false;

    const segment_command_64 *linkedit = nullptr;
    const symtab_command *symtab = nullptr;
    const dysymtab_command *dysymtab = nullptr;
    const auto *command = reinterpret_cast<const load_command *>(header + 1);
    for (uint32_t i = 0; i < header->ncmds; i++) {
        if (command->cmd == LC_SEGMENT_64) {
            const auto *segment = reinterpret_cast<const segment_command_64 *>(command);
            if (strncmp(segment->segname, SEG_LINKEDIT, sizeof(segment->segname)) == 0)
                linkedit = segment;
            const auto *sections = reinterpret_cast<const section_64 *>(segment + 1);
            for (uint32_t s = 0; s < segment->nsects; s++) {
                if (isImportTable(sections[s]))
                    out.tables.push_back(sections[s]);
            }
        } else if (command->cmd == LC_SYMTAB) {
            symtab = reinterpret_cast<const symtab_command *>(command);
        } else if (command->cmd == LC_DYSYMTAB) {
            dysymtab = reinterpret_cast<const dysymtab_command *>(command);
        }
        command = reinterpret_cast<const load_command *>(
            reinterpret_cast<const uint8_t *>(command) + command->cmdsize);
    }
    if (!linkedit || !symtab || !dysymtab || out.tables.empty())
        return false;

    const uintptr_t fileBase =
        static_cast<uintptr_t>(linkedit->vmaddr) + image.slide - linkedit->fileoff;
    out.symbols = reinterpret_cast<const nlist_64 *>(fileBase + symtab->symoff);
    out.symbolCount = symtab->nsyms;
    out.strings = reinterpret_cast<const char *>(fileBase + symtab->stroff);
    out.stringSize = symtab->strsize;
    out.indirect = reinterpret_cast<const uint32_t *>(fileBase + dysymtab->indirectsymoff);
    out.indirectCount = dysymtab->nindirectsyms;
    return true;
}

// The imported symbol behind entry `index` of the indirect table, or null.
const char *importName(const ImportInfo &info, uint64_t index) {
    if (index >= info.indirectCount)
        return nullptr;
    const uint32_t symbol = info.indirect[index];
    if (symbol & (INDIRECT_SYMBOL_ABS | INDIRECT_SYMBOL_LOCAL) || symbol >= info.symbolCount)
        return nullptr;
    const uint32_t name = info.symbols[symbol].n_un.n_strx;
    // C symbols start with an underscore in the table.
    return name < info.stringSize && info.strings[name] == '_' ? info.strings + name + 1 : nullptr;
}

} // namespace

size_t SymbolRebinder::rebind(const ImageInfo &image, const std::vector<Binding> &bindings) {
    ImportInfo info;
    if (!readImportInfo(image, info))
        return 0;

    size_t bound = 0;
    for (const section_64 &table : info.tables) {
        const uintptr_t start = static_cast<uintptr_t>(table.addr) + image.slide;
        for (uint64_t i = 0; i < table.size / sizeof(void *); i++) {
            const char *name = importName(info, table.reserved1 + i);
            if (!name)
                continue;
            for (const Binding &binding : bindings) {
                if (!binding.target || strcmp(name, binding.symbol) != 0)
                    continue;
                const uintptr_t slot = start + i * sizeof(void *);
                // Written only when needed: these pages are usually read-only.
                uintptr_t current = 0;
                const auto wanted = reinterpret_cast<uintptr_t>(binding.target);
                if ((Memory::readValue(slot, current) == Status::Success && current == wanted) ||
                    Memory::writeValue(slot, wanted) == Status::Success)
                    bound++;
                break;
            }
        }
    }
    return bound;
}

} // namespace Shirayuki
