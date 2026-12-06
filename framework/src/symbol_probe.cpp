// Stage 1 diagnostic #2 (see symbol_probe.hpp for why this exists):
// parses the ELF symbol tables of the device's own system libraries
// as plain files and logs the InputConsumer / initializeMotionEvent
// symbols it finds. Hand-rolled ELF64 parsing, no dependencies; every
// offset taken from the file is bounds-checked against the file size
// before it is dereferenced, so a malformed or unexpected file can
// produce log lines but never a crash in the host process.

#include "symbol_probe.hpp"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <elf.h>
#include <string>
#include <vector>

#include "noctis/logger.hpp"

namespace noctis {
namespace {

constexpr const char* kProbePaths[] = {
    "/system/lib64/libinput.so",
    "/system/lib64/libandroid_runtime.so",
};

// True if [off, off+len) lies fully inside a file of file_size bytes.
bool in_bounds(size_t file_size, uint64_t off, uint64_t len) {
    return off <= file_size && len <= file_size - static_cast<size_t>(off);
}

// The symbol name at st_name in the string table, or an empty string
// if the offset is out of range or the string is not NUL-terminated
// inside the table.
std::string symbol_name(const unsigned char* strtab, size_t strtab_size,
                        uint32_t st_name) {
    if (st_name >= strtab_size) return {};
    const char* begin = reinterpret_cast<const char*>(strtab + st_name);
    const size_t max = strtab_size - st_name;
    size_t len = 0;
    while (len < max && begin[len] != '\0') ++len;
    if (len == max) return {};
    return std::string(begin, len);
}

// Logs every matching symbol in one SHT_DYNSYM / SHT_SYMTAB section.
// Returns the number of matches logged.
size_t scan_symbol_table(const char* path, const char* table_name,
                         const unsigned char* base, size_t file_size,
                         const Elf64_Shdr& sym_shdr,
                         const Elf64_Shdr& str_shdr) {
    if (sym_shdr.sh_entsize != sizeof(Elf64_Sym)) {
        log::warn("probe: %s [%s]: unexpected sh_entsize=%llu, table skipped",
                  path, table_name,
                  static_cast<unsigned long long>(sym_shdr.sh_entsize));
        return 0;
    }
    if (!in_bounds(file_size, sym_shdr.sh_offset, sym_shdr.sh_size) ||
        !in_bounds(file_size, str_shdr.sh_offset, str_shdr.sh_size)) {
        log::warn("probe: %s [%s]: section offsets out of file bounds, table skipped",
                  path, table_name);
        return 0;
    }
    const auto* syms = reinterpret_cast<const Elf64_Sym*>(base + sym_shdr.sh_offset);
    const unsigned char* strtab = base + str_shdr.sh_offset;
    const size_t count = static_cast<size_t>(sym_shdr.sh_size / sym_shdr.sh_entsize);
    size_t matches = 0;
    for (size_t i = 0; i < count; ++i) {
        const std::string name =
            symbol_name(strtab, static_cast<size_t>(str_shdr.sh_size), syms[i].st_name);
        if (name.empty()) continue;
        if (name.find("InputConsumer") == std::string::npos &&
            name.find("initializeMotionEvent") == std::string::npos) {
            continue;
        }
        ++matches;
        log::info("probe: %s [%s] %s value=0x%llx name=%s", path, table_name,
                  syms[i].st_shndx == SHN_UNDEF ? "undefined" : "defined",
                  static_cast<unsigned long long>(syms[i].st_value), name.c_str());
    }
    return matches;
}

void probe_one_file(const char* path) {
    FILE* f = std::fopen(path, "rb");
    if (f == nullptr) {
        const int e = errno;
        log::error("probe: %s: cannot open: errno=%d (%s)", path, e, std::strerror(e));
        return;
    }
    std::vector<unsigned char> buf;
    if (std::fseek(f, 0, SEEK_END) == 0) {
        const long size = std::ftell(f);
        if (size > 0 && std::fseek(f, 0, SEEK_SET) == 0) {
            buf.resize(static_cast<size_t>(size));
            if (std::fread(buf.data(), 1, buf.size(), f) != buf.size()) {
                buf.clear();
            }
        }
    }
    std::fclose(f);
    if (buf.empty()) {
        log::error("probe: %s: cannot read file contents", path);
        return;
    }

    const size_t file_size = buf.size();
    const unsigned char* base = buf.data();
    if (file_size < sizeof(Elf64_Ehdr) ||
        std::memcmp(base, ELFMAG, SELFMAG) != 0 || base[EI_CLASS] != ELFCLASS64 ||
        base[EI_DATA] != ELFDATA2LSB) {
        log::error("probe: %s: not an ELF64 little-endian file (%zu bytes)", path,
                   file_size);
        return;
    }
    const auto* ehdr = reinterpret_cast<const Elf64_Ehdr*>(base);
    if (ehdr->e_shoff == 0 || ehdr->e_shentsize != sizeof(Elf64_Shdr) ||
        !in_bounds(file_size, ehdr->e_shoff, sizeof(Elf64_Shdr))) {
        log::error("probe: %s: no usable section header table", path);
        return;
    }
    const auto* shdrs = reinterpret_cast<const Elf64_Shdr*>(base + ehdr->e_shoff);
    uint64_t shnum = ehdr->e_shnum;
    if (shnum == 0) {
        // Extended section numbering: the real count is in sh_size of
        // section header 0.
        shnum = shdrs[0].sh_size;
    }
    // Each section header occupies sizeof(Elf64_Shdr) bytes in the
    // file, so a count larger than file_size / sizeof(Elf64_Shdr) is
    // impossible for a well-formed file; rejecting it here also keeps
    // the byte-count multiplication below from overflowing.
    if (shnum > file_size / sizeof(Elf64_Shdr) ||
        !in_bounds(file_size, ehdr->e_shoff, shnum * sizeof(Elf64_Shdr))) {
        log::error("probe: %s: section header table out of file bounds", path);
        return;
    }

    const Elf64_Shdr* dynsym = nullptr;
    const Elf64_Shdr* symtab = nullptr;
    for (uint64_t i = 0; i < shnum; ++i) {
        if (shdrs[i].sh_type == SHT_DYNSYM && dynsym == nullptr) dynsym = &shdrs[i];
        if (shdrs[i].sh_type == SHT_SYMTAB && symtab == nullptr) symtab = &shdrs[i];
    }
    const auto table_count = [](const Elf64_Shdr* s) -> unsigned long long {
        if (s == nullptr || s->sh_entsize == 0) return 0;
        return static_cast<unsigned long long>(s->sh_size / s->sh_entsize);
    };
    log::info("probe: %s: dynsym=%llu symtab=%llu", path, table_count(dynsym),
              table_count(symtab));

    size_t matches = 0;
    const struct {
        const Elf64_Shdr* shdr;
        const char* name;
    } tables[] = {{dynsym, "dynsym"}, {symtab, "symtab"}};
    for (const auto& t : tables) {
        if (t.shdr == nullptr) continue;
        if (t.shdr->sh_link >= shnum) {
            log::warn("probe: %s [%s]: sh_link out of range, table skipped", path,
                      t.name);
            continue;
        }
        matches += scan_symbol_table(path, t.name, base, file_size, *t.shdr,
                                     shdrs[t.shdr->sh_link]);
    }
    log::info("probe: %s: %zu matching symbol(s)", path, matches);
}

}  // namespace

void probe_input_symbols() {
    for (const char* path : kProbePaths) {
        probe_one_file(path);
    }
}

}  // namespace noctis
