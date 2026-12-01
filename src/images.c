#include "glot.h"

#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_MAX_DIMENSIONS 32768
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

unsigned char *decode_image(const Buffer *data, int *width, int *height)
{
    int channels;
    if (data->len > INT32_MAX ||
        !stbi_info_from_memory(data->data, (int)data->len, width, height, &channels) ||
        *width <= 0 || *height <= 0 ||
        (size_t)*width * (size_t)*height > 32 * 1024 * 1024)
        return NULL;
    return stbi_load_from_memory(data->data, (int)data->len, width, height, &channels, 4);
}
