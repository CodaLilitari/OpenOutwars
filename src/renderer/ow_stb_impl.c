/* Third-party stb implementation compilation unit (built only when system
 * libpng or libvorbisfile is unavailable, e.g. self-contained Win32 builds). */

#if defined(_MSC_VER)
#  pragma warning(push, 0)
#endif

#if defined(OW_HAVE_STB_IMAGE) && OW_HAVE_STB_IMAGE
#  define STB_IMAGE_IMPLEMENTATION
#  define STBI_ONLY_PNG
#  define STBI_NO_FAILURE_STRINGS
#  include "stb_image.h"

#  define STB_IMAGE_WRITE_IMPLEMENTATION
#  include "stb_image_write.h"
#endif

#if defined(OW_HAVE_STB_VORBIS) && OW_HAVE_STB_VORBIS
#  include "stb_vorbis.c"
#endif

#if defined(_MSC_VER)
#  pragma warning(pop)
#endif

/* Keep translation unit non-empty if neither macro is set. */
typedef int ow_stb_impl_dummy_t;
