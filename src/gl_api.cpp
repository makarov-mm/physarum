#include "gl_api.hpp"

#include <bit>

namespace gl {

const char* load(void* (*getProcAddress)(const char* name)) {
#define GL_API_LOAD(type, name, ...)                                    \
    name = std::bit_cast<decltype(name)>(getProcAddress(#name));        \
    if (!name)                                                          \
        return #name;
    GL_API_FUNCTIONS(GL_API_LOAD)
#undef GL_API_LOAD
    return nullptr;
}

}  // namespace gl
