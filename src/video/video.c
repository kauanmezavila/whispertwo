#include "video.h"
#include "raylib.h"
#include "vlc_compat.h"

#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>

#define VIDEO_WIDTH 1280
#define VIDEO_HEIGHT 720
#define VIDEO_BYTES_PER_PIXEL 4

typedef struct VideoFrameBuffer {
    pthread_mutex_t mutex;
    unsigned char *pixels;
    bool ready;
} VideoFrameBuffer;

static void *VideoLock(void *opaque, void **planes) {
    VideoFrameBuffer *frame = opaque;
    pthread_mutex_lock(&frame->mutex);
    planes[0] = frame->pixels;
    return frame;
}

static void VideoUnlock(void *opaque, void *picture, void *const *planes) {
    (void)picture;
    (void)planes;
    VideoFrameBuffer *frame = opaque;
    frame->ready = true;
    pthread_mutex_unlock(&frame->mutex);
}

static void VideoDisplay(void *opaque, void *picture) {
    (void)opaque;
    (void)picture;
}

static void UpdateVideoTexture(VideoFrameBuffer *frame, Texture2D texture) {
    pthread_mutex_lock(&frame->mutex);
    if (frame->ready) {
        UpdateTexture(texture, frame->pixels);
        frame->ready = false;
    }
    pthread_mutex_unlock(&frame->mutex);
}

static void RenderVideoVision(RenderTexture2D target, Texture2D source, Shader shader, float time,
                              int timeLocation, int intensityLocation, int wakeLocation) {
    float targetWidth = (float)target.texture.width;
    float targetHeight = (float)target.texture.height;
    float scale = fminf(targetWidth / (float)source.width, targetHeight / (float)source.height);
    float width = (float)source.width * scale;
    float height = (float)source.height * scale;
    Rectangle destination = {(targetWidth - width) * 0.5f, (targetHeight - height) * 0.5f, width,
                             height};
    float intensity = 1.0f;
    float wakeProgress = 1.0f;

    if (timeLocation >= 0)
        SetShaderValue(shader, timeLocation, &time, SHADER_UNIFORM_FLOAT);
    if (intensityLocation >= 0)
        SetShaderValue(shader, intensityLocation, &intensity, SHADER_UNIFORM_FLOAT);
    if (wakeLocation >= 0)
        SetShaderValue(shader, wakeLocation, &wakeProgress, SHADER_UNIFORM_FLOAT);

    BeginTextureMode(target);
    ClearBackground(BLACK);
    if (shader.id > 0)
        BeginShaderMode(shader);
    DrawTexturePro(source, (Rectangle){0, 0, (float)source.width, (float)source.height},
                   destination, (Vector2){0, 0}, 0.0f, WHITE);
    if (shader.id > 0)
        EndShaderMode();
    EndTextureMode();
}

static Texture2D ApplyPlainShader(Shader shader, RenderTexture2D target, Texture2D source,
                                  float time, int timeLocation, int progressLocation,
                                  int directionLocation) {
    if (shader.id <= 0 || !IsRenderTextureValid(target))
        return source;

    float progress = 0.07f;
    Vector2 direction = {1.0f, 0.0f};
    if (timeLocation >= 0)
        SetShaderValue(shader, timeLocation, &time, SHADER_UNIFORM_FLOAT);
    if (progressLocation >= 0)
        SetShaderValue(shader, progressLocation, &progress, SHADER_UNIFORM_FLOAT);
    if (directionLocation >= 0)
        SetShaderValue(shader, directionLocation, &direction, SHADER_UNIFORM_VEC2);

    BeginTextureMode(target);
    ClearBackground(BLACK);
    BeginShaderMode(shader);
    DrawTexturePro(source, (Rectangle){0, 0, (float)source.width, -(float)source.height},
                   (Rectangle){0, 0, (float)target.texture.width, (float)target.texture.height},
                   (Vector2){0, 0}, 0.0f, WHITE);
    EndShaderMode();
    EndTextureMode();
    return target.texture;
}

bool PlayVideo(const char *path) {
    if (path == NULL || path[0] == '\0')
        return false;

    int screenWidth = GetScreenWidth();
    int screenHeight = GetScreenHeight();
    VideoFrameBuffer frame = {0};
    frame.pixels = calloc((size_t)VIDEO_WIDTH * VIDEO_HEIGHT, VIDEO_BYTES_PER_PIXEL);
    if (frame.pixels == NULL || pthread_mutex_init(&frame.mutex, NULL) != 0) {
        free(frame.pixels);
        TraceLog(LOG_ERROR, "Could not allocate video frame buffer.");
        return false;
    }

    Image initialImage = GenImageColor(VIDEO_WIDTH, VIDEO_HEIGHT, BLACK);
    Texture2D videoTexture = LoadTextureFromImage(initialImage);
    UnloadImage(initialImage);
    RenderTexture2D visionTarget = LoadRenderTexture(screenWidth, screenHeight);
    RenderTexture2D outputTarget = LoadRenderTexture(screenWidth, screenHeight);
    Shader visionShader = LoadShader(0, "assets/shaders/video_vision.fs");
    Shader plainShader = LoadShader(0, "assets/shaders/plain.fs");

    libvlc_instance_t *instance = libvlc_new(0, NULL);
    libvlc_media_t *media = instance != NULL ? libvlc_media_new_path(instance, path) : NULL;
    libvlc_media_player_t *player =
        media != NULL ? libvlc_media_player_new_from_media(media) : NULL;

    bool resourcesReady = IsTextureValid(videoTexture) && IsRenderTextureValid(visionTarget) &&
                          IsRenderTextureValid(outputTarget) && instance != NULL && media != NULL &&
                          player != NULL;
    bool played = false;
    if (resourcesReady) {
        libvlc_video_set_format(player, "RGBA", VIDEO_WIDTH, VIDEO_HEIGHT,
                                VIDEO_WIDTH * VIDEO_BYTES_PER_PIXEL);
        libvlc_video_set_callbacks(player, VideoLock, VideoUnlock, VideoDisplay, &frame);
        played = libvlc_media_player_play(player) == 0;
    }

    if (!played)
        TraceLog(LOG_ERROR, "Could not play video: %s", path);

    int visionTimeLocation = visionShader.id > 0 ? GetShaderLocation(visionShader, "uTime") : -1;
    int visionIntensityLocation =
        visionShader.id > 0 ? GetShaderLocation(visionShader, "uIntensity") : -1;
    int visionWakeLocation =
        visionShader.id > 0 ? GetShaderLocation(visionShader, "uWakeProgress") : -1;
    int plainTimeLocation = plainShader.id > 0 ? GetShaderLocation(plainShader, "time") : -1;
    int plainProgressLocation =
        plainShader.id > 0 ? GetShaderLocation(plainShader, "dashProgress") : -1;
    int plainDirectionLocation =
        plainShader.id > 0 ? GetShaderLocation(plainShader, "dashDirection") : -1;

    if (played) {
        while (!WindowShouldClose()) {
            UpdateVideoTexture(&frame, videoTexture);
            libvlc_state_t state = libvlc_media_player_get_state(player);
            float time = (float)GetTime();

            BeginDrawing();
            RenderVideoVision(visionTarget, videoTexture, visionShader, time, visionTimeLocation,
                              visionIntensityLocation, visionWakeLocation);
            Texture2D output =
                ApplyPlainShader(plainShader, outputTarget, visionTarget.texture, time,
                                 plainTimeLocation, plainProgressLocation, plainDirectionLocation);
            ClearBackground(BLACK);
            DrawTexturePro(output, (Rectangle){0, 0, (float)output.width, -(float)output.height},
                           (Rectangle){0, 0, (float)GetScreenWidth(), (float)GetScreenHeight()},
                           (Vector2){0, 0}, 0.0f, WHITE);
            EndDrawing();

            if (state == libvlc_Ended || state == libvlc_Error)
                break;
        }
    }

    if (player != NULL) {
        libvlc_media_player_stop(player);
        libvlc_media_player_release(player);
    }
    if (media != NULL)
        libvlc_media_release(media);
    if (instance != NULL)
        libvlc_release(instance);
    if (visionShader.id > 0)
        UnloadShader(visionShader);
    if (plainShader.id > 0)
        UnloadShader(plainShader);
    if (IsTextureValid(videoTexture))
        UnloadTexture(videoTexture);
    if (IsRenderTextureValid(visionTarget))
        UnloadRenderTexture(visionTarget);
    if (IsRenderTextureValid(outputTarget))
        UnloadRenderTexture(outputTarget);
    pthread_mutex_destroy(&frame.mutex);
    free(frame.pixels);

    return played;
}
