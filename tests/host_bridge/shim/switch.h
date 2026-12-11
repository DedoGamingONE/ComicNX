/* Host-test shim for the libnx <switch.h> types (tests/host_bridge only).
 * Plutonium headers include <switch.h> solely for the integer typedefs below
 * (pu_Include.hpp) and for the svcOutputDebugString() declaration behind the
 * TMP_LOG macro (sdl2_CustomTtf.h — never expanded by the files this harness
 * compiles). No other libnx functionality is referenced by the compiled
 * bridge chain; see tests/host_bridge/build_bridge.sh.
 */
#ifndef COMICNX_HOST_BRIDGE_SWITCH_H
#define COMICNX_HOST_BRIDGE_SWITCH_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t s8;
typedef int16_t s16;
typedef int32_t s32;
typedef int64_t s64;

#ifndef Result
typedef uint32_t Result;
#endif

static inline void svcOutputDebugString(const char* str, long length) {
    (void)str; (void)length;
}

/* Parse-time libnx declarations used by Plutonium headers/inline bodies
 * compiled on the host (values are never executed by the metric path): */
#define MAKERESULT(module,description) ((Result)(((uint64_t)(module) << 24) | ((uint64_t)(description) & 0xFF) | ((uint64_t)2 << 31)))

typedef enum PlSharedFontType {
    PlSharedFontType_Standard = 0,
    PlSharedFontType_JapaneseOfficial = 1,
    PlSharedFontType_ChineseSimple = 2,
    PlSharedFontType_ChineseTraditional = 3,
    PlSharedFontType_Korean = 4,
    PlSharedFontType_NintendoExt = 5,
    PlSharedFontType_Extended = 6,
    PlSharedFontType_TimeOffset = 7,
    PlSharedFontType_Total = 8,
    PlSharedFontType_Count = PlSharedFontType_Total
} PlSharedFontType;

typedef enum PlServiceType {
    PlServiceType_System = 0,
    PlServiceType_User = 1
} PlServiceType;

typedef struct PadState { uint64_t x; } PadState;
#define BITL(nr) (1ULL << (nr))

static inline void padUpdate(PadState* s) { (void)s; }
static inline uint64_t padGetButtons(const PadState* s) { (void)s; return 0; }
static inline uint64_t padGetButtonsDown(const PadState* s) { (void)s; return 0; }
static inline uint64_t padGetButtonsUp(const PadState* s) { (void)s; return 0; }

#endif /* COMICNX_HOST_BRIDGE_SWITCH_H */
