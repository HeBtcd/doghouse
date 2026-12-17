#include <stddef.h>
#include "dog/capi.h"

#define EXPECT(test) do { if (!(test)) return __LINE__; } while (0)

int main(void) {
    dog_arena_data_t rules = dog_default_data();
    dog_arena_cmd_t channel = {3, 0.0, 0.0, 0};
    dog_timeline_t* a = dog_timeline_create(&rules, 2);
    dog_arena_state_t x = {0}, y = {0};
    EXPECT(a && dog_timeline_tick(NULL) == -1);
    EXPECT(!dog_timeline_step(a, NULL, 1) && dog_timeline_tick(a) == 0);
    EXPECT(dog_timeline_step(a, &channel, 1));
    EXPECT(dog_timeline_step(a, NULL, 0));
    EXPECT(!dog_timeline_seek(a, 3, &x) && x.tick == 0);
    EXPECT(!dog_timeline_fork(a, 3) && !dog_timeline_rewind(a, 3));
    const uint64_t far = (UINT64_C(1) << 32) + 1;
    EXPECT(!dog_timeline_seek(a, far, &x) && !dog_timeline_fork(a, far));
    EXPECT(!dog_timeline_rewind(a, far) && dog_timeline_tick(a) == 2);
    dog_timeline_t* b = dog_timeline_fork(a, 2);
    EXPECT(b && dog_timeline_step(a, &channel, 1) && dog_timeline_step(b, NULL, 0));
    EXPECT(dog_timeline_head(a, &x) && dog_timeline_head(b, &y));
    EXPECT(x.buf_channel_expire == 6 && y.buf_channel_expire == -1);
    EXPECT(x.checksum != y.checksum);
    for (int i = 0; i < 3; ++i) {
        EXPECT(dog_timeline_step(a, NULL, 0) && dog_timeline_step(b, NULL, 0));
    }
    EXPECT(dog_timeline_head(a, &x) && dog_timeline_head(b, &y));
    EXPECT(x.tick == 6 && y.tick == 6 && x.channel_active && !y.channel_active);
    dog_timeline_destroy(b);
    dog_timeline_destroy(a);
    return 0;
}
