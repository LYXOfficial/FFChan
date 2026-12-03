/* Static-link export shim for the vendored miniz 3.0.2 sources.
 *
 * Upstream generates this header with CMake's generate_export_header(). We
 * compile miniz as plain C objects inside the static `ffchan_core` library,
 * so no visibility/import annotations are required; the definitions below
 * match the amalgamated build that upstream ships.
 */
#pragma once

#ifndef MINIZ_EXPORT
#define MINIZ_EXPORT
#endif
#ifndef MINIZ_NO_EXPORT
#define MINIZ_NO_EXPORT
#endif
#ifndef MINIZ_DEPRECATED
#define MINIZ_DEPRECATED
#endif
