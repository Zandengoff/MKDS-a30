#include "Main/System/thread_function_queue_run.h"
#include "Main/System/thread_function_queue.h"

#include "Main/Menu/cup_picture.h"
#include "Main/Menu/cup_picture_load.h"
#include "Main/Menu/menu_screen_callbacks.h"
#include "Main/Race/race_hud_keyboard_map_object_work.h"
#include "Main/Save/ghost_record_file.h"

// One flag per course id, read as [id * 2] by LoadCupPicture*: 0 = nitro picture folder, 1 = retro.
// The decomp had only the first entry, so every picture after it used the retro folder.
s32 gCupPictureNitroOrRetroTable[81] = {
    [2 * 0x01] = 1, [2 * 0x09] = 1, [2 * 0x0a] = 1, [2 * 0x0b] = 1, [2 * 0x0c] = 1, [2 * 0x0d] = 1,
    [2 * 0x0e] = 1, [2 * 0x0f] = 1, [2 * 0x10] = 1, [2 * 0x17] = 1, [2 * 0x23] = 1, [2 * 0x24] = 1,
    [2 * 0x25] = 1, [2 * 0x26] = 1, [2 * 0x27] = 1, [2 * 0x28] = 1,
};
s32 gCupPictureNumberTable[81] = {0, 1, 0x10, 2, 0, 2, 0,   2, 0,   2, 0,   2, 0,   2, 0,    2, 0,   1, 8, 1, 1,   1,
                                  2, 1, 7,    1, 3, 1, 4,   1, 9,   1, 6,   0, 0xa, 0, 4,    0, 0xc, 0, 1, 2, 0,   0,
                                  2, 1, 0xe,  0, 8, 0, 0xb, 0, 0xe, 0, 5,   0, 6,   0, 0x10, 0, 9,   0, 3, 0, 0xf, 0,
                                  7, 0, 0xd,  1, 5, 1, 0xa, 1, 0xb, 1, 0xc, 1, 0xd, 1, 0xf};

void RequestThreadFunctionQueueRun(void) {
    gThreadFunctionQueue->mRunRequested = 1;
}

#pragma thumb on
u32 TrySetCupPictureIndexAndQueueLoads(int cupPictureIndex) {
    u32 result;

    result = 1;
    if (gCupPictureNumberTable[cupPictureIndex * 2] == 0) {
        result = 0;
    } else if (IsCupPictureReady() != FALSE) {
        if (gCupPicture->mCupPictureIndex != cupPictureIndex) {
            gCupPicture->mCupPictureIndex = cupPictureIndex;
            QueueThreadFunction(LoadCupPictureNclr);
            QueueThreadFunction(LoadCupPictureNcgr);
            QueueThreadFunction(LoadCupPictureNscr);
            RequestThreadFunctionQueueRun();
        }
    } else {
        result = 0;
    }
    return result;
}
#pragma thumb off

u32 GetThreadFunctionQueueRunRequested(void) {
    return (gThreadFunctionQueue->mRunRequested);
}
