#define DR_MP3_IMPLEMENTATION
#include "dr_mp3.h"

#include <3ds.h>
#include <citro2d.h>
#include <stdio.h>
#include <string.h>
#include "animation_t3x.h"

#define FRAMES_PER_BUFFER 4096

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

    if (R_FAILED(romfsInit())) {
        printf("\nCould not open RomFS!");
        goto exit_app;
    }

    if (R_FAILED(ndspInit())) {
        printf("\nCould not initialize audio!");
        romfsExit();
        goto exit_app;
    }

    drmp3 mp3;

    if (!drmp3_init_file(&mp3, "romfs:/music.mp3", NULL)) {
        printf("\nCould not open music.mp3!");
        ndspExit();
        romfsExit();
        goto exit_app;
    }

    u32 channels = mp3.channels;

    if (channels != 1 && channels != 2) {
        printf("\nUnsupported audio channels!");
        drmp3_uninit(&mp3);
        ndspExit();
        romfsExit();
        goto exit_app;
    }

    s16* audio[2];

    audio[0] = linearAlloc(
        FRAMES_PER_BUFFER * channels * sizeof(s16)
    );

    audio[1] = linearAlloc(
        FRAMES_PER_BUFFER * channels * sizeof(s16)
    );

    if (!audio[0] || !audio[1]) {
        printf("\nNot enough audio memory!");

        if (audio[0]) linearFree(audio[0]);
        if (audio[1]) linearFree(audio[1]);

        drmp3_uninit(&mp3);
        ndspExit();
        romfsExit();
        goto exit_app;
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

    float mix[12] = {0};
    mix[0] = 1.0f;
    mix[1] = 1.0f;
    ndspChnSetMix(0, mix);

    ndspWaveBuf wave[2];
    memset(wave, 0, sizeof(wave));

    bool reachedEnd = false;

    bool first = queueBuffer(
        &mp3, &wave[0], audio[0], channels, &reachedEnd
    );

    bool second = queueBuffer(
        &mp3, &wave[1], audio[1], channels, &reachedEnd
    );

    if (!first && !second) {
        printf("\nThe music could not be decoded!");
        goto cleanup_audio;
    }

    printf("\nSpin loaded!");
    printf("\nPlaying music...");

    bool waiting = false;
    u64 waitStart = 0;

    while (aptMainLoop()) {
        hidScanInput();

        u32 kDown = hidKeysDown();

        if (kDown & KEY_START)
            break;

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
                waitStart = osGetTime();
            }

            if (osGetTime() - waitStart >= 3000) {
                if (!drmp3_seek_to_pcm_frame(&mp3, 0))
                    break;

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

        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }

cleanup_audio:
    ndspChnWaveBufClear(0);
    linearFree(audio[0]);
    linearFree(audio[1]);
    drmp3_uninit(&mp3);
    ndspExit();
    romfsExit();

exit_app:
    gfxExit();
    return 0;
}
