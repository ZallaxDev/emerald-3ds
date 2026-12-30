/* Plain draws told by indices (src/video/draw_indexed.h): the same corners in
 * the same order, a strip's second triangle wound as the GPU winds it, and
 * nothing answered that the table does not hold. */
#include <assert.h>
#include <stdio.h>
#include "draw_indexed.h"

static uint16_t table[DRAW_INDEXED_COUNT];

int main(void)
{
    uint32_t at;
    int count;

    DrawIndexed_Fill(table);
    for (int first = 0; first < 65536; first += 97)
        for (int size = 3; size <= 9216 && first + size <= 65536; size = size * 3)
        {
            assert(DrawIndexed_Find(true, false, first, size, &at, &count) && count == size);
            assert(at + (uint32_t)count <= DRAW_INDEXED_PLAIN);
            for (int i = 0; i < size; ++i)
                assert(table[at + (uint32_t)i] == first + i);
        }
    assert(DrawIndexed_Find(true, false, 65533, 3, &at, &count) && table[at + 2] == 65535);
    for (int quad = 0; quad < (int)DRAW_INDEXED_QUADS; ++quad)
    {
        /* a strip's triangles: 0 1 2, then 2 1 3 */
        static const int corner[6] = {0, 1, 2, 2, 1, 3};

        assert(DrawIndexed_Find(false, true, quad * 4, 4, &at, &count) && count == 6);
        assert(at + 6u <= DRAW_INDEXED_COUNT);
        for (int i = 0; i < 6; ++i)
            assert(table[at + (uint32_t)i] == quad * 4 + corner[i]);
    }
    assert(!DrawIndexed_Find(true, false, 65534, 3, &at, &count));
    assert(!DrawIndexed_Find(true, false, -1, 3, &at, &count));
    assert(!DrawIndexed_Find(true, false, 0, 0, &at, &count));
    assert(!DrawIndexed_Find(false, true, 0, 5, &at, &count));
    assert(!DrawIndexed_Find(false, true, 2, 4, &at, &count));
    assert(!DrawIndexed_Find(false, true, (int)DRAW_INDEXED_QUADS * 4, 4, &at, &count));
    assert(!DrawIndexed_Find(false, false, 0, 4, &at, &count));
    puts("PASS plain draws told by indices");
    return 0;
}
