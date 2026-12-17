// The start menu's pictures and handwritten font (v0.2.0), made from the
// player's design by tools/make-menu-art.ps1 and put into the NRO as they are
// - so an update through the start menu brings them along. Without them
// (built without the design images) the menu draws plain boxes.

#include <cstdint>
#include <cstring>

#if __has_include("basara2_menu_art_path.inc")
#include "basara2_menu_art_path.inc"  // (tools/build-basara.sh: BASARA2_MENU_ART_FILE)
__asm__(".pushsection .rodata.basara2_menu_art, \"a\"\n"
        ".balign 8\n"
        ".global basara2_menu_art_begin\n"
        "basara2_menu_art_begin:\n"
        ".incbin \"" BASARA2_MENU_ART_FILE "\"\n"
        ".global basara2_menu_art_end\n"
        "basara2_menu_art_end:\n"
        ".popsection\n");
extern "C" const uint8_t basara2_menu_art_begin[] __attribute__((visibility("hidden")));
extern "C" const uint8_t basara2_menu_art_end[] __attribute__((visibility("hidden")));
#define BASARA2_HAVE_ART 1
#endif

namespace basara2_art {
namespace {
uint32_t le32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
}  // namespace
}  // namespace basara2_art

// an entry of the pack: its data, width and height (a font: cell height and
// glyph count), or null
extern "C" const uint8_t* Basara2MenuArt(const char* name, uint32_t* width, uint32_t* height) {
    using namespace basara2_art;
#if defined(BASARA2_HAVE_ART)
    const uint8_t* pack = basara2_menu_art_begin;
    const size_t size = static_cast<size_t>(basara2_menu_art_end - basara2_menu_art_begin);
    if (size < 8 || std::memcmp(pack, "B2A1", 4) != 0) {
        return nullptr;
    }
    const uint32_t count = le32(pack + 4);
    for (uint32_t i = 0; i < count && 8 + (i + 1) * 28 <= size; ++i) {
        const uint8_t* e = pack + 8 + i * 28;
        if (std::strncmp(reinterpret_cast<const char*>(e), name, 12) == 0) {
            const uint32_t offset = le32(e + 20), length = le32(e + 24);
            if (offset > size || length > size - offset) {
                return nullptr;
            }
            *width = le32(e + 12);
            *height = le32(e + 16);
            return pack + offset;
        }
    }
#else
    (void)name;
    (void)width;
    (void)height;
#endif
    return nullptr;
}
