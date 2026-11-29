
#define DR_MP3_IMPLEMENTATION
#include "dr_mp3.h"

#include <3ds.h>
#include <citro2d.h>
#include <stdio.h>
#include <string.h>
#include "animation_t3x.h"

#define FRAMES_PER_BUFFER 4096
#define FRAME_DELAY 50
#define FRAME_COUNT 16

static bool queueBuffer(
    drmp3* mp3,
    ndspWaveBuf* wave,
    s16* audio,
    u32 channels,
    bool* reachedEnd
) {
    if (*reachedEnd)
        return false;

    drmp3_uint64 frames = drmp3_read_pcm_frames_s16(
        mp3, FRAMES_PER_BUFFER, audio
    );

    if (frames == 0) {
        *reachedEnd = true;
        return false;
    }

    DSP_FlushDataCache(
        audio,
        (u32)(frames * channels * sizeof(s16))
    );

    wave->data_pcm16 = audio;
    wave->nsamples = (u32)frames;
    wave->looping = false;

    ndspChnWaveBufAdd(0, wave);

    if (frames < FRAMES_PER_BUFFER)
        *reachedEnd = true;

    return true;
}

int main(int argc, char* argv[])
{
    gfxInitDefault();
    consoleInit(GFX_BOTTOM, NULL);

    printf("FURRY SPIN 3DS!!\n\n");
    printf("Preparing the spin...\n");

    bool romfsReady = false;
    bool ndspReady = false;
    bool mp3Ready = false;
    bool c3dReady = false;
    bool c2dReady = false;

    drmp3 mp3;
    s16* audio[2] = { NULL, NULL };
    ndspWaveBuf wave[2] = { 0 };

    C2D_SpriteSheet sheet = NULL;
    C3D_RenderTarget* top = NULL;
    C3D_RenderTarget* bottom = NULL;

    if (R_FAILED(romfsInit())) {
        printf("\nCould not open RomFS!");
        goto cleanup;
    }
    romfsReady = true;

    /*
       INITIALIZE GRAPHICS FIRST
    */

    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    c3dReady = true;

    if (!C2D_Init(C2D_DEFAULT_MAX_OBJECTS)) {
        printf("\nCould not initialize Citro2D!");
        goto cleanup;
    }
    c2dReady = true;

    C2D_Prepare();

    /*
       INITIALIZE AUDIO
    */

    if (R_FAILED(ndspInit())) {
        printf("\nCould not initialize audio!");
        goto cleanup;
    }
    ndspReady = true;

    if (!drmp3_init_file(&mp3, "romfs:/music.mp3", NULL)) {
        printf("\nCould not open music.mp3!");
        goto cleanup;
    }
    mp3Ready = true;

    u32 channels = mp3.channels;

    if (channels != 1 && channels != 2) {
        printf("\nUnsupported audio channels!");
        goto cleanup;
    }

    audio[0] = linearAlloc(
        FRAMES_PER_BUFFER * channels * sizeof(s16)
    );

    audio[1] = linearAlloc(
        FRAMES_PER_BUFFER * channels * sizeof(s16)
    );

    if (!audio[0] || !audio[1]) {
        printf("\nNot enough audio memory!");
        goto cleanup;
    }

    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
    ndspChnSetRate(0, (float)mp3.sampleRate);

    ndspChnSetFormat(
        0,
        channels == 1
            ? NDSP_FORMAT_MONO_PCM16
            : NDSP_FORMAT_STEREO_PCM16
    );

    float mix[12] = { 0 };
    mix[0] = 1.0f;
    mix[1] = 1.0f;
    ndspChnSetMix(0, mix);

    bool reachedEnd = false;

    bool first = queueBuffer(
        &mp3, &wave[0], audio[0], channels, &reachedEnd
    );

    bool second = queueBuffer(
        &mp3, &wave[1], audio[1], channels, &reachedEnd
    );

    if (!first && !second) {
        printf("\nThe music could not be decoded!");
        goto cleanup;
    }

    /*
       LOAD ANIMATION AFTER GRAPHICS INITIALIZATION
    */

    sheet = C2D_SpriteSheetLoadFromMem(
        animation_t3x,
        animation_t3x_size
    );

    if (!sheet) {
        printf("\nCould not load the animation!");
        goto cleanup;
    }

    if (C2D_SpriteSheetCount(sheet) < FRAME_COUNT) {
        printf("\nNot all 16 frames were loaded!");
        goto cleanup;
    }

    /*
       CREATE BOTH SCREEN TARGETS
    */

    top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);

    if (!top || !bottom) {
        printf("\nCould not create screen targets!");
        goto cleanup;
    }

    printf("\nSpin loaded!");
    svcSleepThread(1500000000LL);

    /*
       ANIMATION SETTINGS
    */

    u32 frameIndex = 0;
    u64 lastFrameTime = osGetTime();

    C2D_Image frame = C2D_SpriteSheetGetImage(sheet, 0);

    float scale = 480.0f / frame.subtex->height;
    float imageWidth = frame.subtex->width * scale;

    float topX = (400.0f - imageWidth) / 2.0f;
    float bottomX = (320.0f - imageWidth) / 2.0f;

    /*
       MUSIC LOOP SETTINGS
    */

    bool waiting = false;
    u64 waitStart = 0;

    /*
       MAIN LOOP
    */

    while (aptMainLoop()) {
        hidScanInput();

        u32 kDown = hidKeysDown();

        if (kDown & KEY_START)
            break;

        u64 now = osGetTime();

        while (now - lastFrameTime >= FRAME_DELAY) {
            frameIndex = (frameIndex + 1) % FRAME_COUNT;
            lastFrameTime += FRAME_DELAY;
        }

        /*
           KEEP MUSIC PLAYING
        */

        for (int i = 0; i < 2; i++) {
            if (wave[i].status == NDSP_WBUF_DONE && !reachedEnd) {
                queueBuffer(
                    &mp3, &wave[i], audio[i],
                    channels, &reachedEnd
                );
            }
        }

        bool finished = true;

        for (int i = 0; i < 2; i++) {
            if (wave[i].status == NDSP_WBUF_QUEUED ||
                wave[i].status == NDSP_WBUF_PLAYING) {
                finished = false;
            }
        }

        if (reachedEnd && finished) {
            if (!waiting) {
                waiting = true;
                waitStart = now;
            }

            if (now - waitStart >= 3000) {
                if (!drmp3_seek_to_pcm_frame(&mp3, 0))
                    break;

                ndspChnWaveBufClear(0);
                memset(wave, 0, sizeof(wave));

                reachedEnd = false;
                waiting = false;

                queueBuffer(
                    &mp3, &wave[0], audio[0],
                    channels, &reachedEnd
                );

                queueBuffer(
                    &mp3, &wave[1], audio[1],
                    channels, &reachedEnd
                );
            }
        }

        /*
           DRAW THE CURRENT ANIMATION FRAME
        */

        frame = C2D_SpriteSheetGetImage(sheet, frameIndex);

        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);

        C2D_TargetClear(
            top,
            C2D_Color32(255, 255, 255, 255)
        );

        C2D_SceneBegin(top);

        C2D_DrawImageAt(
            frame, topX, 0, 0.5f,
            NULL, scale, scale
        );

        C2D_TargetClear(
            bottom,
            C2D_Color32(255, 255, 255, 255)
        );

        C2D_SceneBegin(bottom);

        C2D_DrawImageAt(
            frame, bottomX, -240, 0.5f,
            NULL, scale, scale
        );

        C3D_FrameEnd(0);
    }

cleanup:

    if (ndspReady)
        ndspChnWaveBufClear(0);

    if (audio[0])
        linearFree(audio[0]);

    if (audio[1])
        linearFree(audio[1]);

    if (sheet)
        C2D_SpriteSheetFree(sheet);

    if (c2dReady)
        C2D_Fini();

    if (c3dReady)
        C3D_Fini();

    if (mp3Ready)
        drmp3_uninit(&mp3);

    if (ndspReady)
        ndspExit();

    if (romfsReady)
        romfsExit();

    gfxExit();

    return 0;
}
