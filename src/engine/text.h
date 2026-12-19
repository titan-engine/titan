#ifndef TITAN_ENGINE_TEXT_H
#define TITAN_ENGINE_TEXT_H

#include "src/text.h"

typedef struct TextBuffer TextBuffer;

// The window's context must be current from creation through destruction.
TextBuffer *text_buffer_create(void);
TextBatch text_batch(TextBuffer *buffer);
void text_buffer_destroy(TextBuffer *buffer);

#endif
