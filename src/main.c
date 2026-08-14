#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <assert.h>
#include <stdbool.h>

typedef struct {
    char* buffer;
    size_t offset;
} slice_t;

slice_t slice_wrap(char* buffer) {
    return (slice_t) {
        .buffer = buffer,
        .offset = 0,
    };
}

char slice_shift(slice_t* slice) {
    return slice->buffer[slice->offset++];
}

char slice_peek(slice_t* slice) {
    return slice->buffer[slice->offset];
}

// A function descriptor
// ---
// It's funny, I had to call it "fnd" because "fd" would just be
// read as a file descriptor by any reasonable person.
typedef struct {
    size_t arity;
    size_t address;
} fnd_t;

// A working stack
// ---
// TOOD: I see reasons not to make this one growing.
typedef struct {
    uint8_t* buffer;
    size_t capacity;
    size_t length;
} wstack_t;

bool wstack_init(wstack_t* wstack) {
    uint8_t* buffer = calloc(1024, 1);
    if (buffer) {
        wstack->buffer = buffer;
        wstack->capacity = 1024;
        wstack->length = 0;
        return true;
    }
    return false;
}

bool wstack_push(wstack_t* stack, uint8_t byte) {
    if (stack->length >= stack->capacity) {
        uint8_t* buffer = realloc(stack->buffer, stack->capacity << 1);
        if (!buffer) {
            fprintf(stderr, "Could not allocate a working stack buffer");
            return false;
        }
        stack->buffer = buffer;
        stack->capacity <<= 2;
    }
    stack->buffer[stack->length++] = byte;
    return true;
}

uint8_t wstack_pop(wstack_t* stack) {
    return stack->buffer[--stack->length];
}

// A single function frame
// ---
typedef struct frame_t {
    wstack_t* wstack;
    uint8_t*  memory;
    size_t    origin;
} frame_t;

// TOOD: I see reasons not to make this one growing too.
typedef struct {
    frame_t* buffer;
    size_t capacity;
    size_t length;
} fstack_t;

bool fstack_init(fstack_t* stack) {
    frame_t* buffer = calloc(256, sizeof(frame_t));
    if (buffer) {
        stack->buffer = buffer;
        stack->capacity = 256;
        stack->length = 0;
        return true;
    }
    return false;
}

bool fstack_push(fstack_t* stack, frame_t frame) {
    if (stack->length >= stack->capacity) {
        frame_t* buffer = realloc(stack->buffer, stack->capacity << 1 * sizeof(frame_t));
        if (!buffer) {
            fprintf(stderr, "Could not allocate a working stack buffer");
            return false;
        }
        stack->buffer = buffer;
        stack->capacity <<= 1;
    }
    stack->buffer[stack->length++] = frame;
    return true;
}

frame_t fstack_pop(fstack_t* stack) {
    return stack->buffer[--stack->length];
}

frame_t fstack_peek(fstack_t* stack) {
    return stack->buffer[stack->length - 1];
}

typedef enum {
    HALT = 0,
    PUSH,
    DUP,
    STORE,
    LOAD,
    JUMP,
    BRANCH,
    CALL,
    RET,
    ADD,
    SUB,
    EQUALS,
    MATCH,
    // (debug)
    PRINT
} OP;

bool eval(slice_t* source, fnd_t* descriptors, fstack_t* fstack) {
    frame_t frame = fstack_peek(fstack);
    uint8_t opcode = slice_shift(source);
    if (opcode == HALT)
        return false;
    if (opcode == DUP) {
        uint8_t type = wstack_pop(frame.wstack);
        if (type == 0x00) {
            uint8_t value = wstack_pop(frame.wstack);
            for (int i = 0; i < 2; i++) {
                wstack_push(frame.wstack, value);
                wstack_push(frame.wstack, 0x00);
            }
            return true;
        }
        return false;
    }
    if (opcode == STORE) {
        uint8_t offset = slice_shift(source);
        uint8_t type   = wstack_pop(frame.wstack);
        if (type == 0x00) {
            frame.memory[offset]   = type;
            frame.memory[offset+1] = wstack_pop(frame.wstack);
            return true;
        }
        return false;
    }
    if (opcode == LOAD) {
        uint8_t offset = slice_shift(source);
        uint8_t type   = frame.memory[offset];
        if (type == 0x00) {
            wstack_push(frame.wstack, frame.memory[offset+1]);
            wstack_push(frame.wstack, 0x00);
            return true;
        }
        return false;
    }
    if (opcode == JUMP) {
        source->offset = slice_shift(source);
        return true;
    }
    if (opcode == BRANCH) {
        uint8_t offset = slice_shift(source);
        uint8_t type   = wstack_pop(frame.wstack);
        if (type == 0x00) {
            uint8_t cond = wstack_pop(frame.wstack);
            if (cond)
                source->offset = offset;
            return true;
        }
        fprintf(stderr, "Unknown type '%d'\n", type);
        return false;
    }
    if (opcode == CALL) {
        size_t index     = slice_shift(source) | (slice_shift(source) << 8);
        fnd_t descriptor = descriptors[index];
        uint8_t* memory  = calloc(1024, sizeof(uint8_t));
        if (memory) {
            wstack_t* child = malloc(sizeof(wstack_t));
            if (child && wstack_init(child)) {
                for (size_t i = 0; i < descriptor.arity; i++) {
                    uint8_t type = wstack_pop(frame.wstack);
                    if (type == 0x00) {
                        wstack_push(child, wstack_pop(frame.wstack));
                        wstack_push(child, 0x00);
                        continue;
                    }
                    fprintf(stderr, "Unknown type '%d'\n", type);
                    return false;
                }
                fstack_push(fstack, (frame_t) {
                    .origin = source->offset,
                    .wstack = child,
                    .memory = memory
                });
                source->offset = descriptor.address;
                return true;
            }
            fprintf(stderr, "Could not allocate a function frame\n");
            return false;
        }
        fprintf(stderr, "Could not allocate a function frame\n");
        return false;
    }
    if (opcode == RET) {
        fstack_pop(fstack);
        frame_t parent = fstack_peek(fstack);
        uint8_t type   = wstack_pop(frame.wstack);
        if (type == 0x00) {
            wstack_push(parent.wstack, wstack_pop(frame.wstack));
            wstack_push(parent.wstack, 0x00);
            source->offset = frame.origin;
            free(frame.memory);
            free(frame.wstack);
            return true;
        }
        fprintf(stderr, "Unknown type '%d'\n", type);
        return false;
    }
    if (opcode == PUSH) {
        uint8_t type = slice_shift(source);
        if (type == 0x00) {
            wstack_push(frame.wstack, slice_shift(source));
            wstack_push(frame.wstack, 0x00);
            return true;
        }
        fprintf(stderr, "Unknown type '%d'\n", type);
        return false;
    }
    if (opcode == ADD) {
        uint8_t type = wstack_pop(frame.wstack);
        if (type == 0x00) {
            uint8_t left = wstack_pop(frame.wstack);
            uint8_t type = wstack_pop(frame.wstack);
            if (type == 0x00) {
                uint8_t right = wstack_pop(frame.wstack);
                wstack_push(frame.wstack, left + right);
                wstack_push(frame.wstack, 0x00);
                return true;
            }
            fprintf(stderr, "Unknown type '%d'\n", type);
            return false;
        }
        fprintf(stderr, "Unknown type '%d'\n", type);
        return false;
    }
    if (opcode == SUB) {
        uint8_t type = wstack_pop(frame.wstack);
        if (type == 0x00) {
            uint8_t left = wstack_pop(frame.wstack);
            uint8_t type = wstack_pop(frame.wstack);
            if (type == 0x00) {
                uint8_t right = wstack_pop(frame.wstack);
                wstack_push(frame.wstack, left - right);
                wstack_push(frame.wstack, 0x00);
                return true;
            }
            fprintf(stderr, "Unknown type '%d'\n", type);
            return false;
        }
        fprintf(stderr, "Unknown type '%d'\n", type);
        return false;
    }
    if (opcode == EQUALS) {
        uint8_t type = wstack_pop(frame.wstack);
        if (type == 0x00) {
            uint8_t left = wstack_pop(frame.wstack);
            uint8_t type = wstack_pop(frame.wstack);
            if (type == 0x00) {
                uint8_t right = wstack_pop(frame.wstack);
                wstack_push(frame.wstack, left == right);
                wstack_push(frame.wstack, 0x00);
                return true;
            }
            fprintf(stderr, "Unknown type '%d'\n", type);
            return false;
        }
        fprintf(stderr, "Unknown type '%d'\n", type);
        return false;
    }
    if (opcode == PRINT) {
        uint8_t type = wstack_pop(frame.wstack);
        if (type == 0x00) {
            uint8_t value = wstack_pop(frame.wstack);
            printf("%d\n", value);
            return true;
        }
        fprintf(stderr, "Unknown type '%d'\n", type);
        return false;
    }
    fprintf(stderr, "Unknown opcode '%d'\n", opcode);
    return false;
}

int main(void) {
    char source[] = {
        // (0) main:
        PUSH,   0x00, 0,
        STORE,  0x00,

        LOAD,   0x00,
        PUSH,   0x00, 0x0A,
        EQUALS,
        BRANCH, 29,

        LOAD,   0x00,
        DUP,
        PRINT,
        PUSH,   0x00, 0x01,
        CALL,   0x00, 0x00,
        STORE,  0x00,

        JUMP,   0x05,

        // (27) add:
        ADD,
        RET,

        HALT,
    };
    slice_t slice = slice_wrap(source);
    fnd_t descriptors[] = {
        (fnd_t) {
            .address = 27,
            .arity = 2
        }
    };
    fstack_t fstack;
    if (fstack_init(&fstack)) {
        wstack_t wstack;
        if (wstack_init(&wstack)) {
            uint8_t memory[1024];
            fstack_push(&fstack, (frame_t) {
                .wstack = &wstack,
                .memory = memory,
                .origin = 0
            });
            while (eval(&slice, descriptors, &fstack))
                ;
            return 0;
        }
        return 1;
    }
    return 1;
}
