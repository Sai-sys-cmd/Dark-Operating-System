#include "buffer.h"
#include "memory.h"
#include "string.h"

void buffer_append(struct buffer *buffer, const void *data, size_t length) {
    if (buffer->failed) {
        return;
    }

    if (buffer->length + length > buffer->capacity) {
        size_t capacity = buffer->capacity ? buffer->capacity * 2 : 256;
        while (capacity < buffer->length + length) {
            capacity *= 2;
        }

        char *bigger = kmalloc(capacity);
        if (!bigger) {
            buffer->failed = true;
            return;
        }

        memcpy(bigger, buffer->data, buffer->length);
        kfree(buffer->data);
        buffer->data = bigger;
        buffer->capacity = capacity;
    }

    memcpy(buffer->data + buffer->length, data, length);
    buffer->length += length;
}

void buffer_free(struct buffer *buffer) {
    kfree(buffer->data);
    *buffer = (struct buffer) { 0 };
}
