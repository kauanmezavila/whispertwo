#include "ascension.h"
#include "dialogue.h"
#include "enemy.h"
#include "player.h"
#include "raylib.h"
#include "raymath.h"
#include "video.h"
#include "weapon.h"
#include "world.h"

#include <math.h>
#include <stdbool.h>
#include <stddef.h>

#define VIDEO_VISION_TRANSITION_DURATION 1.15f
#define INTRO_WAKE_FADE_DURATION 1.6f
#define SECOND_KILL_VIDEO_DELAY 5.0
#define AUDIO_CACHE_CAPACITY 16

typedef struct AudioCacheEntry {
    const char *path;
    Sound sound;
} AudioCacheEntry;

static AudioCacheEntry audioCache[AUDIO_CACHE_CAPACITY];
static int audioCacheCount = 0;

static Sound *FindAudio(const char *path) {
    if (path == NULL)
        return NULL;

    for (int i = 0; i < audioCacheCount; i++)
        if (TextIsEqual(audioCache[i].path, path))
            return &audioCache[i].sound;
    return NULL;
}

static bool PlayAudio(const char *path) {
    if (path == NULL || path[0] == '\0')
        return false;

    Sound *sound = FindAudio(path);
    if (sound == NULL) {
        if (audioCacheCount >= AUDIO_CACHE_CAPACITY) {
            TraceLog(LOG_ERROR, "Audio cache is full; could not load: %s", path);
            return false;
        }

        Sound loaded = LoadSound(path);
        if (!IsSoundValid(loaded)) {
            TraceLog(LOG_ERROR, "Could not load audio: %s", path);
            return false;
        }

        audioCache[audioCacheCount] = (AudioCacheEntry){path, loaded};
        sound = &audioCache[audioCacheCount].sound;
        audioCacheCount++;
    }

    PlaySound(*sound);
    return true;
}

static bool IsAudioPlaying(const char *path) {
    Sound *sound = FindAudio(path);
    return sound != NULL && IsSoundPlaying(*sound);
}

static void StopAudio(const char *path) {
    Sound *sound = FindAudio(path);
    if (sound != NULL)
        StopSound(*sound);
}

static void StopAllAudio(void) {
    for (int i = 0; i < audioCacheCount; i++)
        if (IsSoundPlaying(audioCache[i].sound))
            StopSound(audioCache[i].sound);
}

static void UnloadAudioCache(void) {
    for (int i = 0; i < audioCacheCount; i++)
        if (IsSoundValid(audioCache[i].sound))
            UnloadSound(audioCache[i].sound);
    audioCacheCount = 0;
}

typedef enum VideoSequencePhase {
    VIDEO_SEQUENCE_IDLE = 0,
    VIDEO_SEQUENCE_DARKENING,
    VIDEO_SEQUENCE_RECOVERING
} VideoSequencePhase;

static void DrawVisionFrame(RenderTexture2D target, Texture2D texture, Shader shader,
                            int timeLocation, int intensityLocation, int wakeLocation, float time,
                            float intensity, float wakeProgress, bool preserveAspect,
                            bool flipVertically) {
    float screenWidth = (float)target.texture.width;
    float screenHeight = (float)target.texture.height;
    Rectangle destination = {0, 0, screenWidth, screenHeight};
    if (preserveAspect) {
        float scale =
            fminf(screenWidth / (float)texture.width, screenHeight / (float)texture.height);
        float width = (float)texture.width * scale;
        float height = (float)texture.height * scale;
        destination = (Rectangle){(screenWidth - width) * 0.5f, (screenHeight - height) * 0.5f,
                                  width, height};
    }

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
    DrawTexturePro(texture,
                   (Rectangle){0, 0, (float)texture.width,
                               flipVertically ? -(float)texture.height : (float)texture.height},
                   destination, (Vector2){0, 0}, 0.0f, WHITE);
    if (shader.id > 0)
        EndShaderMode();
    EndTextureMode();
}

#define GAME_TICK_RATE 60.0f
#define HAZE_PRELUDE_FALLBACK_DURATION 8.0
#define HAZE_FRENZY_FALLBACK_DURATION 30.0
#define HAZE_FRENZY_MAX_DURATION 137.0
#define HAZE_COOLDOWN_DURATION 30.0
#define HAZE_CALM_DURATION 5.0

typedef enum HazePhase {
    HAZE_PHASE_WAITING = 0,
    HAZE_PHASE_PRELUDE,
    HAZE_PHASE_FRENZY,
    HAZE_PHASE_CALM,
    HAZE_PHASE_ASCENSION
} HazePhase;

typedef struct {
    int time;
    int cameraPosition;
    int cameraForward;
    int cameraRight;
    int cameraUp;
    int cameraFov;
    int aspectRatio;
    int cloudBaseY;
    int cloudTopY;
    int sunDirection;
    int sunAngularRadius;
} CloudUniforms;

static void DrawSky(Shader shader, CloudUniforms uniforms, RenderTexture2D target,
                    Texture2D whiteTexture, Camera3D camera, Vector3 sunPosition) {
    Vector3 forward = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    Vector3 right = Vector3Normalize(Vector3CrossProduct(forward, camera.up));
    Vector3 up = Vector3Normalize(Vector3CrossProduct(right, forward));
    float time = (float)GetTime();
    float aspectRatio = (float)target.texture.width / target.texture.height;
    float cloudBaseY = 30.0f;
    float cloudTopY = 90.0f;
    Vector3 sunDirection = Vector3Normalize(Vector3Subtract(sunPosition, camera.position));
    float sunDistance = Vector3Distance(sunPosition, camera.position);
    float sunAngularRadius = atanf(9.0f / fmaxf(sunDistance, 0.01f));

    SetShaderValue(shader, uniforms.time, &time, SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader, uniforms.cameraPosition, &camera.position, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader, uniforms.cameraForward, &forward, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader, uniforms.cameraRight, &right, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader, uniforms.cameraUp, &up, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader, uniforms.cameraFov, &camera.fovy, SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader, uniforms.aspectRatio, &aspectRatio, SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader, uniforms.cloudBaseY, &cloudBaseY, SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader, uniforms.cloudTopY, &cloudTopY, SHADER_UNIFORM_FLOAT);
    SetShaderValue(shader, uniforms.sunDirection, &sunDirection, SHADER_UNIFORM_VEC3);
    SetShaderValue(shader, uniforms.sunAngularRadius, &sunAngularRadius, SHADER_UNIFORM_FLOAT);

    BeginTextureMode(target);
    ClearBackground(BLACK);
    BeginShaderMode(shader);
    DrawTexturePro(whiteTexture, (Rectangle){0, 0, 1, 1},
                   (Rectangle){0, 0, (float)target.texture.width, (float)target.texture.height},
                   (Vector2){0, 0}, 0.0f, WHITE);
    EndShaderMode();
    EndTextureMode();
}

static Texture2D ApplyPlainShader(Shader shader, RenderTexture2D target, Texture2D source,
                                  int timeLocation, int progressLocation, int directionLocation) {
    if (shader.id <= 0 || !IsRenderTextureValid(target))
        return source;

    float time = (float)GetTime();
    float progress = 0.07f;
    Vector2 direction = {1.0f, 0.0f};
    if (timeLocation >= 0)
        SetShaderValue(shader, timeLocation, &time, SHADER_UNIFORM_FLOAT);
    if (progressLocation >= 0)
        SetShaderValue(shader, progressLocation, &progress, SHADER_UNIFORM_FLOAT);
    if (directionLocation >= 0)
        SetShaderValue(shader, directionLocation, &direction, SHADER_UNIFORM_VEC2);

    Rectangle sourceRect = {0, 0, (float)source.width, -(float)source.height};
    BeginTextureMode(target);
    ClearBackground(BLACK);
    BeginShaderMode(shader);
    DrawTexturePro(source, sourceRect,
                   (Rectangle){0, 0, (float)target.texture.width, (float)target.texture.height},
                   (Vector2){0, 0}, 0.0f, WHITE);
    EndShaderMode();
    EndTextureMode();
    return target.texture;
}

static void TurnCameraToward(Camera3D *camera, Vector3 target, float deltaTime) {
    Vector3 currentForward = Vector3Normalize(Vector3Subtract(camera->target, camera->position));
    Vector3 desiredForward = Vector3Normalize(Vector3Subtract(target, camera->position));
    float focusDistance = fmaxf(1.0f, Vector3Distance(camera->position, camera->target));
    float blend = 1.0f - expf(-0.8f * deltaTime);
    Vector3 forward = Vector3Normalize(Vector3Lerp(currentForward, desiredForward, blend));
    camera->target = Vector3Add(camera->position, Vector3Scale(forward, focusDistance));
}

static void DrawAscensionEnding(const Ascension *ascension, int viewportWidth, int viewportHeight) {
    static const char *lines[] = {"The end.", "Wait...", "Just kidding, is really the end.",
                                  "Or no?"};
    static const float cutTimes[] = {0.0f, 2.5f, 5.0f, 10.0f};
    float elapsed = ascension->endingElapsed;
    int lineIndex = 0;
    for (int i = 1; i < 4; i++)
        if (elapsed >= cutTimes[i])
            lineIndex = i;

    if (elapsed < cutTimes[0])
        return;

    int fontSize = (lineIndex == 3) ? 52 : 28;
    const char *line = lines[lineIndex];
    int x = (viewportWidth - MeasureText(line, fontSize)) / 2;
    int y = (viewportHeight - fontSize) / 2;
    Color color = (lineIndex == 3) ? (Color){235, 35, 45, 255} : (Color){238, 231, 206, 255};
    DrawText(line, x, y, fontSize, color);
}

static void DrawDashIndicator(int screenWidth, int screenHeight) {
    float scale = fmaxf(0.75f, fminf((float)screenWidth / 1280.0f, (float)screenHeight / 720.0f));
    float x = 80.0f * scale;
    float y = (float)screenHeight - 82.0f * scale;
    float triangleWidth = 25.0f * scale;
    float triangleHeight = 36.0f * scale;

    Color fastColor = RAYWHITE;
    DrawTriangle((Vector2){x, y}, (Vector2){x, y + triangleHeight},
                 (Vector2){x + triangleWidth, y + triangleHeight * 0.5f}, fastColor);
    DrawTriangle((Vector2){x + triangleWidth * 0.78f, y},
                 (Vector2){x + triangleWidth * 0.78f, y + triangleHeight},
                 (Vector2){x + triangleWidth * 1.78f, y + triangleHeight * 0.5f}, fastColor);

    DrawText("2x", (int)(x + triangleWidth * 2.5f), (int)(y + 4.0f * scale), (int)(28.0f * scale),
             RAYWHITE);
}

static void DrawCalmGlow(Vector3 sunPosition, Camera3D camera, float progress) {
    Vector2 sunScreenPosition = GetWorldToScreen(sunPosition, camera);
    float radius = 75.0f + 115.0f * progress;
    unsigned char alpha = (unsigned char)(18.0f + 54.0f * progress);
    Color glow = (Color){255, 236, 190, alpha};
    DrawCircleGradient(sunScreenPosition, radius, glow, (Color){255, 236, 190, 0});
}

static void SwitchMusic(Music **currentMusic, Music *nextMusic) {
    if (currentMusic == NULL || nextMusic == NULL || *currentMusic == nextMusic)
        return;

    if (*currentMusic != NULL) {
        StopMusicStream(**currentMusic);
        SeekMusicStream(**currentMusic, 0.0f);
    }

    *currentMusic = nextMusic;
    PlayMusicStream(**currentMusic);
}

int main(void) {
    InitWindow(1280, 720, "Whispers 2");
    ChangeDirectory(GetApplicationDirectory());
    SetTargetFPS(60);

    Shader cloudShader = LoadShader("assets/shaders/cloud.vs", "assets/shaders/cloud.fs");
    Shader deathShader = {0};
    Shader hazeShader = LoadShader(0, "assets/shaders/haze.fs");
    Shader videoVisionShader = LoadShader(0, "assets/shaders/video_vision.fs");
    Shader dashShader = LoadShader(0, "assets/shaders/dash.fs");
    Shader plainShader = LoadShader(0, "assets/shaders/plain.fs");
    Shader freezeShader = LoadShader(0, "assets/shaders/freeze.fs");

    Ascension ascension;
    InitAscension(&ascension);
    int deathTimeLocation = -1;
    int hazeTimeLocation = -1;
    int hazeIntensityLocation = -1;
    int hazePulseLocation = -1;
    int videoVisionTimeLocation = -1;
    int videoVisionIntensityLocation = -1;
    int videoVisionWakeLocation = -1;
    int dashTimeLocation = -1;
    int dashProgressLocation = -1;
    int dashDirectionLocation = -1;
    int plainTimeLocation = -1;
    int plainProgressLocation = -1;
    int plainDirectionLocation = -1;
    int freezeLocation = -1;
    int freezeTimeLocation = -1;

    if (hazeShader.id > 0) {
        hazeTimeLocation = GetShaderLocation(hazeShader, "uTime");
        hazeIntensityLocation = GetShaderLocation(hazeShader, "uIntensity");
        hazePulseLocation = GetShaderLocation(hazeShader, "uPulse");
    }
    if (videoVisionShader.id > 0) {
        videoVisionTimeLocation = GetShaderLocation(videoVisionShader, "uTime");
        videoVisionIntensityLocation = GetShaderLocation(videoVisionShader, "uIntensity");
        videoVisionWakeLocation = GetShaderLocation(videoVisionShader, "uWakeProgress");
    } else {
        TraceLog(
            LOG_WARNING,
            "Video vision shader failed to load; the video will play without its visual filter.");
    }
    if (dashShader.id > 0) {
        dashTimeLocation = GetShaderLocation(dashShader, "time");
        dashProgressLocation = GetShaderLocation(dashShader, "dashProgress");
        dashDirectionLocation = GetShaderLocation(dashShader, "dashDirection");
    } else {
        TraceLog(LOG_WARNING,
                 "Dash shader failed to load; dash will work without its visual effect.");
    }
    if (plainShader.id > 0) {
        plainTimeLocation = GetShaderLocation(plainShader, "time");
        plainProgressLocation = GetShaderLocation(plainShader, "dashProgress");
        plainDirectionLocation = GetShaderLocation(plainShader, "dashDirection");
    } else {
        TraceLog(LOG_WARNING, "Plain camera shader failed to load.");
    }
    if (freezeShader.id > 0) {
        freezeLocation = GetShaderLocation(freezeShader, "freezeAmount");
        freezeTimeLocation = GetShaderLocation(freezeShader, "time");
    } else {
        TraceLog(LOG_WARNING, "Freeza shader failed to load.");
    }
    CloudUniforms uniforms = {GetShaderLocation(cloudShader, "time"),
                              GetShaderLocation(cloudShader, "cameraPosition"),
                              GetShaderLocation(cloudShader, "cameraForward"),
                              GetShaderLocation(cloudShader, "cameraRight"),
                              GetShaderLocation(cloudShader, "cameraUp"),
                              GetShaderLocation(cloudShader, "cameraFov"),
                              GetShaderLocation(cloudShader, "aspectRatio"),
                              GetShaderLocation(cloudShader, "cloudBaseY"),
                              GetShaderLocation(cloudShader, "cloudTopY"),
                              GetShaderLocation(cloudShader, "sunDirection"),
                              GetShaderLocation(cloudShader, "sunAngularRadius")};

    Image whiteImage = GenImageColor(1, 1, WHITE);
    Texture2D whiteTexture = LoadTextureFromImage(whiteImage);
    UnloadImage(whiteImage);
    RenderTexture2D skyTarget = LoadRenderTexture(GetScreenWidth() / 4, GetScreenHeight() / 4);
    SetTextureFilter(skyTarget.texture, TEXTURE_FILTER_BILINEAR);
    RenderTexture2D gameTarget = LoadRenderTexture(GetScreenWidth(), GetScreenHeight());
    RenderTexture2D cameraTarget = LoadRenderTexture(GetScreenWidth(), GetScreenHeight());
    RenderTexture2D freezeTarget = LoadRenderTexture(GetScreenWidth() / 2, GetScreenHeight() / 2);
    SetTextureFilter(freezeTarget.texture, TEXTURE_FILTER_BILINEAR);
    RenderTexture2D videoSceneSnapshot = LoadRenderTexture(GetScreenWidth(), GetScreenHeight());

    Player player;
    PlayerInit(&player);
    WorldInit();
    float menuGround = WorldGetHeight(0.0f, 0.0f);
    player.camera.position = (Vector3){0.0f, menuGround + 23.0f, 42.0f};
    player.camera.target = (Vector3){0.0f, menuGround + 3.0f, 0.0f};
    Weapon weapon = {0};
    EnemySystem enemies = {0};
    bool systemsReady = false;

    InitAudioDevice();
    Music musicAmbient = LoadMusicStream("assets/audio/ambient.mp3");
    Music musicDeath = LoadMusicStream("assets/audio/death.mp3");
    Music musicHazePrelude = LoadMusicStream("assets/audio/hazeOne.mp3");
    Music musicHaze = LoadMusicStream("assets/audio/hazeTwo.mp3");
    Music *currentMusic = &musicAmbient;
    PlayMusicStream(musicAmbient);
    EnableCursor();

    bool playerDead = false;
    int playerDeathCounter = 0;
    double playerDeathTime = 0.0;
    bool showMenu = true;
    bool running = true;
    bool introNarrationActive = false;
    bool introWakeFadeActive = false;
    double introNarrationStartTime = 0.0;
    double introWakeFadeStartTime = 0.0;
    VideoSequencePhase postKillVideoPhase = VIDEO_SEQUENCE_IDLE;
    double postKillVideoPhaseStartTime = 0.0;
    bool postKillSnapshotCaptured = false;
    bool secondKillVideoPending = false;
    double secondKillVideoStartTime = 0.0;
    bool narrationVoice2Played = false;

    int enemyCounter = 0;
    int enemyCounterSec = 0;
    int enemyCounterCache = 0;
    static const char *enemyCounterDialogues[] = {
        "[You was not suposed to see this]",
        "Wait, where is that machine gun that i was holding?!?",
        "What was that? I remenber those days... And its cold...",
        "Damn, those voices keeping in my head...",
        "Wait the sun is different...? Like, now it IS a sun...",
        "Like, before here, it was after the clouds, not before. And he 'ate' me...",
        "Well, if i am right, i need to kill more 14 of those things",
        "What is the purpose of this place? Maybe a purgatory?",
        "I mean, i heard the strange voice talking to me that i was my own enemy...",
        "Actually this place looks like a kid drawn...",
        "The hills, the sky... looks like that kid make that",
        "And those creatures, wait i remenber... oh no",
        "In my last mission, that family had a kid with room full of drawns with creatures",
        "Those creatures just look like the ones on the kid's drawn...",
        "The kid want a revenge because i killed her family?... Makes sense...",
        "I mean, besides i was a mercenary, i only got bad people...",
        "Bad people that, like, was chased by goverments...",
        "But, that kid, that now i remenber being a girl haved some like 'witchs' in her family...",
        "Man, i am starting to think some strange things...",
        "HU? What is that voice??",
        "Here we go- wait, i can't see anything!?"};
    HazePhase hazePhase = HAZE_PHASE_WAITING;
    double hazePhaseStartTime = 0.0;
    float hazeCooldownProgress = 0.0f;
    Music *hazePreludeTrack = &musicHazePrelude;
    Music *hazeFrenzyTrack = &musicHaze;
    double hazePreludeDuration = HAZE_PRELUDE_FALLBACK_DURATION;
    double hazeFrenzyDuration = HAZE_FRENZY_FALLBACK_DURATION;

    int tick = 0;
    float tickAccumulator = 0.0f;

    int second = 0;
    double startTime = GetTime();

    int progress = 0;

    int progressBonus = 0;
    bool bonusOneApplied = false;

    int fillHeat = 0;

    bool specialTrigger = false;

    int screenH = gameTarget.texture.height;

    int barW = 30;
    int barH = 300;
    int barX = 20;
    int barY = 0;
    int fillH = 0;

    int progressBef = 0;
    int progressAft = 0;

    Color progressColor = RED;
    while (running && !WindowShouldClose()) {
        if (IsKeyPressed(KEY_F11))
            ToggleFullscreen();

        if (IsKeyPressedRepeat(KEY_E))
            fillHeat += 1;

        if (fillHeat >= 20) {
            progress += 10;
            fillHeat = 0;
            player.eyeHeight = 0.8f;
        }

        if (IsKeyReleased(KEY_E)) {
            fillHeat = 0;
            player.eyeHeight = 1.4f;
        }

        // Debug, remenber to remove
        if (IsKeyPressed(KEY_Y))
            enemyCounter += 67;

        if (IsKeyPressed(KEY_U))
            progress -= 30;

        if (IsKeyPressed(KEY_H) && !showMenu && !playerDead && !introNarrationActive &&
            postKillVideoPhase == VIDEO_SEQUENCE_IDLE && hazePhase == HAZE_PHASE_WAITING) {
            hazePreludeTrack = &musicHazePrelude;
            hazeFrenzyTrack = &musicHaze;
            hazePreludeDuration = GetMusicTimeLength(*hazePreludeTrack);
            hazeFrenzyDuration = GetMusicTimeLength(*hazeFrenzyTrack);
            if (hazePreludeDuration <= 0.0)
                hazePreludeDuration = HAZE_PRELUDE_FALLBACK_DURATION;
            if (hazeFrenzyDuration <= 0.0)
                hazeFrenzyDuration = HAZE_FRENZY_FALLBACK_DURATION;
            hazeFrenzyDuration = fmin(hazeFrenzyDuration, HAZE_FRENZY_MAX_DURATION);
            hazePhase = HAZE_PHASE_PRELUDE;
            hazePhaseStartTime = GetTime();
            SwitchMusic(&currentMusic, hazePreludeTrack);
            say("Oh, no......");
        }

        if (IsKeyPressed(KEY_J) && !showMenu && !playerDead && !introNarrationActive &&
            postKillVideoPhase == VIDEO_SEQUENCE_IDLE &&
            (hazePhase == HAZE_PHASE_PRELUDE || hazePhase == HAZE_PHASE_FRENZY)) {
            double finalSegment = fmin(10.0, hazeFrenzyDuration);
            double frenzyElapsed = fmax(0.0, hazeFrenzyDuration - finalSegment);
            hazePhase = HAZE_PHASE_FRENZY;
            hazePhaseStartTime = GetTime() - frenzyElapsed;
            hazeCooldownProgress = 0.0f;
            WeaponActivateMachineGun(&weapon);
            SwitchMusic(&currentMusic, hazeFrenzyTrack);
            SeekMusicStream(*currentMusic, (float)frenzyElapsed);
            SetMusicVolume(*hazeFrenzyTrack, 1.0f);
            EnemySystemSetFrenzy(&enemies, true);
        }

        UpdateMusicStream(*currentMusic);

        if (showMenu) {
            WorldUpdate(player.camera.position);
            Vector2 mouse = GetMousePosition();
            mouse.x *= (float)gameTarget.texture.width / GetScreenWidth();
            mouse.y *= (float)gameTarget.texture.height / GetScreenHeight();
            float buttonWidth = 280.0f;
            float buttonHeight = 66.0f;
            float buttonX = (gameTarget.texture.width - buttonWidth) * 0.5f;
            float firstButtonY = gameTarget.texture.height * 0.52f;
            Rectangle playButton = {buttonX, firstButtonY, buttonWidth, buttonHeight};
            Rectangle quitButton = {buttonX, firstButtonY + 84.0f, buttonWidth, buttonHeight};

            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) &&
                CheckCollisionPointRec(mouse, quitButton)) {
                running = false;
                break;
            }
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) &&
                CheckCollisionPointRec(mouse, playButton)) {
                StopAllAudio();
                showMenu = false;
                narrationVoice2Played = false;
                player.eyeHeight = 1.4f;
                tick = 0;
                second = 0;
                tickAccumulator = 0.0f;
                progressBonus = 0;
                hazePhase = HAZE_PHASE_WAITING;
                hazePhaseStartTime = 0.0;
                enemyCounterCache = 0;
                enemyCounterSec = 0;
                progress = 360;
                ClearSayQueue();
                DisableCursor();
                Vector3 forward =
                    Vector3Normalize(Vector3Subtract(player.camera.target, player.camera.position));
                float spawnX = 0.0f;
                float spawnZ = 6.0f;
                player.camera.position =
                    (Vector3){spawnX, WorldGetHeight(spawnX, spawnZ) + player.eyeHeight, spawnZ};
                player.camera.target =
                    Vector3Add(player.camera.position, Vector3Scale(forward, 4.0f));
                player.velocity = (Vector2){0};
                player.verticalVelocity = 0.0f;
                player.grounded = true;
                WeaponInit(&weapon, player.camera);
                EnemySystemInit(&enemies, player.camera.position);
                systemsReady = true;
                WorldUpdate(player.camera.position);
                introNarrationActive = true;
                introNarrationStartTime = GetTime();
                introWakeFadeActive = false;
                PauseMusicStream(*currentMusic);
                PlayAudio("assets/audio/narration-voice.mp3");
            }
        }

        if (introNarrationActive) {
            bool narrationPlaying = IsAudioPlaying("assets/audio/narration-voice.mp3");
            float visionIntensity = 1.0f;
            float wakeProgress = 0.08f;
            if (!narrationPlaying) {
                if (!introWakeFadeActive) {
                    introWakeFadeActive = true;
                    introWakeFadeStartTime = GetTime();
                }
                float progress =
                    (float)((GetTime() - introWakeFadeStartTime) / INTRO_WAKE_FADE_DURATION);
                progress = fmaxf(0.0f, fminf(1.0f, progress));
                visionIntensity = 1.0f - progress * progress * (3.0f - 2.0f * progress);
                wakeProgress = 0.5f + 0.5f * progress;
            } else {
                float narrationProgress = (float)((GetTime() - introNarrationStartTime) / 6.0);
                narrationProgress = fmaxf(0.0f, fminf(1.0f, narrationProgress));
                wakeProgress += narrationProgress * 0.42f;
            }

            Vector3 introSunPosition = {player.camera.position.x + 72.0f,
                                        player.camera.position.y + 48.0f,
                                        player.camera.position.z - 120.0f};
            BeginDrawing();
            DrawSky(cloudShader, uniforms, skyTarget, whiteTexture, player.camera,
                    introSunPosition);
            BeginTextureMode(gameTarget);
            ClearBackground(BLACK);
            DrawTexturePro(
                skyTarget.texture,
                (Rectangle){0, 0, (float)skyTarget.texture.width, -(float)skyTarget.texture.height},
                (Rectangle){0, 0, (float)gameTarget.texture.width,
                            (float)gameTarget.texture.height},
                (Vector2){0, 0}, 0.0f, WHITE);
            BeginMode3D(player.camera);
            WorldSetSnowstormFog(player.camera.position, false);
            WorldDraw();
            EnemySystemDraw(&enemies, player.camera.position, false);
            EndMode3D();
            WeaponDrawHUD(&weapon, gameTarget.texture.width, gameTarget.texture.height);
            EndTextureMode();

            DrawVisionFrame(cameraTarget, gameTarget.texture, videoVisionShader,
                            videoVisionTimeLocation, videoVisionIntensityLocation,
                            videoVisionWakeLocation, (float)GetTime(), visionIntensity,
                            wakeProgress, false, true);
            Texture2D wakeTexture =
                ApplyPlainShader(plainShader, gameTarget, cameraTarget.texture, plainTimeLocation,
                                 plainProgressLocation, plainDirectionLocation);
            DrawTexturePro(wakeTexture,
                           (Rectangle){0, 0, (float)wakeTexture.width, -(float)wakeTexture.height},
                           (Rectangle){0, 0, (float)GetScreenWidth(), (float)GetScreenHeight()},
                           (Vector2){0, 0}, 0.0f, WHITE);

            if (!narrationPlaying && visionIntensity <= 0.0f) {
                introNarrationActive = false;
                introWakeFadeActive = false;
                StopMusicStream(*currentMusic);
                SeekMusicStream(*currentMusic, 0.0f);
                PlayMusicStream(*currentMusic);
            }
            EndDrawing();
            continue;
        }

        if (secondKillVideoPending && GetTime() >= secondKillVideoStartTime) {
            secondKillVideoPending = false;
            postKillVideoPhase = VIDEO_SEQUENCE_DARKENING;
            postKillVideoPhaseStartTime = GetTime();
            postKillSnapshotCaptured = false;
        }

        if (postKillVideoPhase != VIDEO_SEQUENCE_IDLE) {
            BeginDrawing();
            float intensity = 1.0f;
            bool preserveAspect = false;
            bool flipVertically = true;
            bool playVideoNow = false;
            if (postKillVideoPhase == VIDEO_SEQUENCE_DARKENING && !postKillSnapshotCaptured) {
                BeginTextureMode(videoSceneSnapshot);
                ClearBackground(BLACK);
                DrawTexturePro(gameTarget.texture,
                               (Rectangle){0, 0, (float)gameTarget.texture.width,
                                           -(float)gameTarget.texture.height},
                               (Rectangle){0, 0, (float)videoSceneSnapshot.texture.width,
                                           (float)videoSceneSnapshot.texture.height},
                               (Vector2){0, 0}, 0.0f, WHITE);
                EndTextureMode();
                postKillSnapshotCaptured = true;
            }
            Texture2D sequenceTexture = videoSceneSnapshot.texture;

            if (postKillVideoPhase == VIDEO_SEQUENCE_DARKENING) {
                float progress = (float)((GetTime() - postKillVideoPhaseStartTime) /
                                         VIDEO_VISION_TRANSITION_DURATION);
                progress = fmaxf(0.0f, fminf(1.0f, progress));
                intensity = progress * progress * (3.0f - 2.0f * progress);
                if (progress >= 1.0f) {
                    playVideoNow = true;
                }
            } else if (postKillVideoPhase == VIDEO_SEQUENCE_RECOVERING) {
                float progress = (float)((GetTime() - postKillVideoPhaseStartTime) /
                                         VIDEO_VISION_TRANSITION_DURATION);
                progress = fmaxf(0.0f, fminf(1.0f, progress));
                intensity = 1.0f - progress * progress * (3.0f - 2.0f * progress);
                if (progress >= 1.0f) {
                    postKillVideoPhase = VIDEO_SEQUENCE_IDLE;
                    postKillSnapshotCaptured = false;
                    ResumeMusicStream(*currentMusic);
                    int dialogueIndex = 2;
                    if (dialogueIndex <
                        (int)(sizeof(enemyCounterDialogues) / sizeof(enemyCounterDialogues[0])))
                        say(enemyCounterDialogues[dialogueIndex]);
                }
            }

            DrawVisionFrame(cameraTarget, sequenceTexture, videoVisionShader,
                            videoVisionTimeLocation, videoVisionIntensityLocation,
                            videoVisionWakeLocation, (float)GetTime(), intensity, 1.0f,
                            preserveAspect, flipVertically);
            Texture2D sequenceOutput =
                ApplyPlainShader(plainShader, gameTarget, cameraTarget.texture, plainTimeLocation,
                                 plainProgressLocation, plainDirectionLocation);
            DrawTexturePro(
                sequenceOutput,
                (Rectangle){0, 0, (float)sequenceOutput.width, -(float)sequenceOutput.height},
                (Rectangle){0, 0, (float)GetScreenWidth(), (float)GetScreenHeight()},
                (Vector2){0, 0}, 0.0f, WHITE);
            EndDrawing();
            if (playVideoNow) {
                PlayAudio("assets/audio/voices.wav");
                PlayAudio("assets/audio/1-audio.mp3");
                PlayVideo("assets/videos/1.mp4");
                postKillVideoPhase = VIDEO_SEQUENCE_RECOVERING;
                postKillVideoPhaseStartTime = GetTime();
            }
            continue;
        }

        if (!showMenu && !playerDead && !ascension.active && !ascension.completed) {
            tickAccumulator += GetFrameTime();
            const float tickInterval = 1.0f / GAME_TICK_RATE;
            while (tickAccumulator >= tickInterval) {
                tickAccumulator -= tickInterval;
                tick++;
            }
            PlayerUpdate(&player);
            WorldUpdate(player.camera.position);
            if (hazePhase != HAZE_PHASE_CALM)
                WeaponUpdate(&weapon, player.camera);
            else {
                weapon.shotThisFrame = false;
            }
            EnemySystemUpdate(&enemies, &player, weapon.shotThisFrame);

            if (tick == 1) {
                say("What just happened? Why is snowing? Who was that?");
            }

            if (tick == 9999999999) {
                say("Why i am so much time here? I need to come back to my life");
            }

            if (player.sprinting && !bonusOneApplied) {
                progressBonus = 4;
                bonusOneApplied = true;
            }

            if (!player.sprinting && bonusOneApplied) {
                progressBonus = 0;
                bonusOneApplied = false;
            }

            if (GetTime() - startTime >= 1.0) {
                second++;
                startTime += 1.0;

                progress -= 4 + progressBonus;
            }

            if (enemyCounterSec < enemyCounter) {
                progress += 30;
            }

            if (progress > 310) {
                progressColor = RED;
            } else if (progress > 250) {
                progressColor = ORANGE;
            } else if (progress > 200) {
                progressColor = YELLOW;
            } else if (progress > 150) {
                progressColor = BLUE;
            } else {
                progressColor = WHITE;
            }

            if (enemyCounter == 67)
                PlayAudio("assets/audio/easter.mp3");

            while (!secondKillVideoPending && enemyCounterCache < enemyCounter) {
                enemyCounterCache++;
                int dialogueIndex = enemyCounterCache;
                if (dialogueIndex == 2) {
                    secondKillVideoPending = true;
                    secondKillVideoStartTime = GetTime() + SECOND_KILL_VIDEO_DELAY;
                    break;
                }
                if (dialogueIndex >= 0 && dialogueIndex < (int)(sizeof(enemyCounterDialogues) /
                                                                sizeof(enemyCounterDialogues[0])))
                    say(enemyCounterDialogues[dialogueIndex]);
            }

            if (enemyCounter >= 200 && specialTrigger == false) {
                PlayVideo("assets/videos/special.mp4");
                specialTrigger = true;
            }

            if (weapon.shotThisFrame) {
                for (int i = 0; i < EnemySystemCapacity(); i++) {
                    Vector3 hitPoint;
                    if (WeaponHitsBox(&weapon, EnemyGetBounds(&enemies, i), &hitPoint))
                        EnemyApplyDamage(&enemies, i, WeaponGetDamage(&weapon));
                }
                if (!weapon.automaticFire)
                    PlayAudio("assets/audio/gun-shot.mp3");
            }

            if (weapon.reloadTrigger) {
                PlayAudio(weapon.automaticFire ? "assets/audio/machine-reload.mp3"
                                               : "assets/audio/gun-reload.mp3");
                if (HAZE_PHASE_FRENZY) {
                    say("WHAT A TIME TO RAN OUT OF AMMO.");
                } else if (ENEMY_EVENT_SPOTTED_PLAYER) {
                    say("HUH?");
                } else {
                    say("This gun used to have a bigger magazine.");
                }

                weapon.reloadTrigger = false;
            }

            enemyCounterSec = enemyCounter;
            for (int i = 0; i < EnemySystemCapacity(); i++) {
                unsigned int events = EnemyConsumeEvents(&enemies, i);
                if (events & ENEMY_EVENT_DIED) {
                    enemyCounter++;
                    TraceLog(LOG_INFO, "Enemie %d died.", i);
                }

                if (events & ENEMY_EVENT_ATTACK_READY) {
                    if (!EnemyIsActive(&enemies, i))
                        continue;
                    playerDead = true;
                    playerDeathCounter++;
                    playerDeathTime = GetTime();
                    SwitchMusic(&currentMusic, &musicDeath);
                    if (playerDeathCounter == 1)
                        say("[WHISPERING VOICE]: Try press SHIFT next time. Just like the other "
                            "time");
                    if (playerDeathCounter == 2)
                        say("[WHISPERING VOICE]: Kill monsters and not froze. Is not just like the "
                            "other "
                            "time");
                    if (playerDeathCounter == 3)
                        say("[WHISPERING VOICE]: You know that you have a gun, right? How you "
                            "maked it the other time?");
                    if (playerDeathCounter == 4)
                        say("[WHISPERING VOICE]: Don't run backwards, only forwards. You know");
                    if (playerDeathCounter == 5)
                        say("[WHISPERING VOICE]: I will be quiet now, give your best.");
                    if (playerDeathCounter == 6)
                        say("[WHISPERING VOICE]: Or press E to not froze, works too.");
                    if (playerDeathCounter == 12)
                        say("[WHISPERING VOICE]: Are you okay?");
                    if (playerDeathCounter == 50)
                        say("[WHISPERING VOICE]: what...?");
                    if (playerDeathCounter == 67)
                        say("[WHISPERING VOICE]: 67?! Is proposital??");
                    if (playerDeathCounter == 1000)
                        say("[WHISPERING VOICE]: I don't know HOW you achieve that, but, thanks "
                            "for playing that much :).");
                    deathShader = LoadShader(0, "assets/shaders/death.fs");
                    if (deathShader.id == 0)
                        TraceLog(
                            LOG_WARNING,
                            "Death shader failed to load; showing the scene without its filter.");
                    else
                        deathTimeLocation = GetShaderLocation(deathShader, "time");
                    break;
                }
            }

            if (!playerDead && progress <= 0) {
                playerDead = true;
                playerDeathCounter++;
                playerDeathTime = GetTime();
                SwitchMusic(&currentMusic, &musicDeath);
                if (playerDeathCounter == 1)
                    say("[WHISPERING VOICE]: Try press SHIFT next time. Just like the other "
                        "time");
                if (playerDeathCounter == 2)
                    say("[WHISPERING VOICE]: Kill monsters and not froze. Is not just like the "
                        "other "
                        "time");
                if (playerDeathCounter == 3)
                    say("[WHISPERING VOICE]: You know that you have a gun, right? How you "
                        "maked it the other time?");
                if (playerDeathCounter == 4)
                    say("[WHISPERING VOICE]: Don't run backwards, only forwards. You know");
                if (playerDeathCounter == 5)
                    say("[WHISPERING VOICE]: I will be quiet now, give your best.");
                if (playerDeathCounter == 6)
                    say("[WHISPERING VOICE]: Or press E to not froze, works too.");
                if (playerDeathCounter == 12)
                    say("[WHISPERING VOICE]: Are you okay?");
                if (playerDeathCounter == 50)
                    say("[WHISPERING VOICE]: what...?");
                if (playerDeathCounter == 67)
                    say("[WHISPERING VOICE]: 67?! Is proposital??");
                if (playerDeathCounter == 100)
                    say("[WHISPERING VOICE]: I don't know HOW you achieve that, but, thanks "
                        "for playing that much :).");
                deathShader = LoadShader(0, "assets/shaders/death.fs");
                if (deathShader.id == 0)
                    TraceLog(LOG_WARNING,
                             "Death shader failed to load; showing the scene without its filter.");
                else
                    deathTimeLocation = GetShaderLocation(deathShader, "time");
            }

            if (!playerDead && enemyCounter >= 19 && !narrationVoice2Played) {
                narrationVoice2Played = true;
                PlayAudio("assets/audio/narration-voice-2.mp3");
            }

            if (!playerDead && hazePhase == HAZE_PHASE_WAITING && enemyCounter >= 20) {
                hazePreludeTrack = &musicHazePrelude;
                hazeFrenzyTrack = &musicHaze;
                hazePreludeDuration = GetMusicTimeLength(*hazePreludeTrack);
                hazeFrenzyDuration = GetMusicTimeLength(*hazeFrenzyTrack);
                if (hazePreludeDuration <= 0.0)
                    hazePreludeDuration = HAZE_PRELUDE_FALLBACK_DURATION;
                if (hazeFrenzyDuration <= 0.0)
                    hazeFrenzyDuration = HAZE_FRENZY_FALLBACK_DURATION;
                hazeFrenzyDuration = fmin(hazeFrenzyDuration, HAZE_FRENZY_MAX_DURATION);

                hazePhase = HAZE_PHASE_PRELUDE;
                hazePhaseStartTime = GetTime();
                SwitchMusic(&currentMusic, hazePreludeTrack);
                say("Oh, no......");
            }
        }

        if (!showMenu && !playerDead && hazePhase == HAZE_PHASE_PRELUDE) {
            float preludeProgress = (float)((GetTime() - hazePhaseStartTime) / hazePreludeDuration);
            preludeProgress = fmaxf(0.0f, fminf(1.0f, preludeProgress));
            EnemySystemSetFrenzyIntensity(&enemies, preludeProgress);

            if (preludeProgress >= 1.0f) {
                hazePhase = HAZE_PHASE_FRENZY;
                hazePhaseStartTime = GetTime();
                hazeCooldownProgress = 0.0f;
                WeaponActivateMachineGun(&weapon);
                SwitchMusic(&currentMusic, hazeFrenzyTrack);
                SetMusicVolume(*hazeFrenzyTrack, 1.0f);
                EnemySystemSetFrenzy(&enemies, true);
                PlayAudio("assets/audio/narration-voice-3.mp3");
                say("Haha here are you.");
                progressBonus += 4;
            }
        }

        if (!showMenu && !playerDead && hazePhase == HAZE_PHASE_FRENZY) {
            double frenzyElapsed = GetTime() - hazePhaseStartTime;
            double cooldownStart = fmax(0.0, hazeFrenzyDuration - HAZE_COOLDOWN_DURATION);
            hazeCooldownProgress =
                (float)((frenzyElapsed - cooldownStart) / HAZE_COOLDOWN_DURATION);
            hazeCooldownProgress = fmaxf(0.0f, fminf(1.0f, hazeCooldownProgress));
            EnemySystemSetFrenzyIntensity(&enemies, 1.0f - hazeCooldownProgress);
            SetMusicVolume(*hazeFrenzyTrack, 1.0f - 0.75f * hazeCooldownProgress);
        }

        if (!showMenu && !playerDead && hazePhase == HAZE_PHASE_FRENZY &&
            GetTime() - hazePhaseStartTime >= hazeFrenzyDuration) {
            hazePhase = HAZE_PHASE_CALM;
            hazePhaseStartTime = GetTime();
            SwitchMusic(&currentMusic, &musicAmbient);
            EnemySystemSetFrenzy(&enemies, false);
            PlayAudio("assets/audio/narration-voice-4.mp3");
            say("Finally...");
        }

        if (!showMenu && !playerDead && hazePhase == HAZE_PHASE_CALM &&
            GetTime() - hazePhaseStartTime >= HAZE_CALM_DURATION) {
            Vector3 ascensionSunPosition = {player.camera.position.x + 72.0f,
                                            player.camera.position.y + 48.0f,
                                            player.camera.position.z - 120.0f};
            hazePhase = HAZE_PHASE_ASCENSION;
            StartAscension(&ascension, player.camera.position, ascensionSunPosition);
        }

        if (ascension.active || ascension.completed)
            UpdateAscension(&ascension, GetFrameTime());

        bool machineGunTriggerHeld = !showMenu && !playerDead && hazePhase != HAZE_PHASE_CALM &&
                                     hazePhase != HAZE_PHASE_ASCENSION && weapon.automaticFire &&
                                     !weapon.reloading && weapon.ammoInMagazine > 0 &&
                                     IsMouseButtonDown(MOUSE_BUTTON_LEFT);
        if (machineGunTriggerHeld) {
            if (!IsAudioPlaying("assets/audio/machine-shot.mp3"))
                PlayAudio("assets/audio/machine-shot.mp3");
        } else if (IsAudioPlaying("assets/audio/machine-shot.mp3")) {
            StopAudio("assets/audio/machine-shot.mp3");
        }

        bool returnToMenu = (playerDead && GetTime() - playerDeathTime >= 5.0) ||
                            (ascension.completed && ascension.endingElapsed >= 12.5f);
        if (returnToMenu) {
            StopAllAudio();
            if (systemsReady) {
                WeaponUnload(&weapon);
                EnemySystemUnload(&enemies);
                systemsReady = false;
            }

            if (deathShader.id > 0) {
                UnloadShader(deathShader);
                deathShader = (Shader){0};
                deathTimeLocation = -1;
            }

            SwitchMusic(&currentMusic, &musicAmbient);
            playerDead = false;
            playerDeathTime = 0.0;
            showMenu = true;
            enemyCounter = 0;
            narrationVoice2Played = false;
            enemyCounterCache = 0;
            ClearSayQueue();
            hazePhase = HAZE_PHASE_WAITING;
            hazePhaseStartTime = 0.0;
            tick = 0;
            tickAccumulator = 0.0f;

            ascension.active = false;
            ascension.completed = false;
            ascension.elapsed = 0.0f;
            ascension.endingElapsed = 0.0f;
            ascension.flightStart = (Vector3){0};
            ascension.flightDestination = (Vector3){0};
            ascension.sunPosition = (Vector3){0};

            PlayerInit(&player);
            menuGround = WorldGetHeight(0.0f, 0.0f);
            player.camera.position = (Vector3){0.0f, menuGround + 23.0f, 42.0f};
            player.camera.target = (Vector3){0.0f, menuGround + 3.0f, 0.0f};
            WorldUpdate(player.camera.position);
            EnableCursor();
        }

        if (ascension.active || ascension.completed) {
            float progress = ascension.elapsed / ASCENSION_DURATION;
            float easedProgress = progress * progress * (3.0f - 2.0f * progress);
            Vector3 oldPosition = player.camera.position;
            player.camera.position =
                Vector3Lerp(ascension.flightStart, ascension.flightDestination, easedProgress);
            player.camera.target = Vector3Add(player.camera.target,
                                              Vector3Subtract(player.camera.position, oldPosition));
            if (ascension.active)
                WorldUpdate(player.camera.position);
        }

        Vector3 sunPosition =
            (ascension.active || ascension.completed) ? ascension.sunPosition
            : showMenu
                ? (Vector3){player.camera.position.x + 24.0f, player.camera.position.y + 8.0f,
                            player.camera.position.z - 48.0f}
                : (Vector3){player.camera.position.x + 72.0f, player.camera.position.y + 48.0f,
                            player.camera.position.z - 120.0f};
        if (!playerDead &&
            (ascension.active || ascension.completed || hazePhase == HAZE_PHASE_CALM))
            TurnCameraToward(&player.camera, sunPosition, GetFrameTime());

        if (ascension.completed) {
            BeginDrawing();
            BeginTextureMode(gameTarget);
            ClearBackground(BLACK);
            DrawAscensionEnding(&ascension, gameTarget.texture.width, gameTarget.texture.height);
            EndTextureMode();

            Texture2D endingTexture =
                ApplyPlainShader(plainShader, cameraTarget, gameTarget.texture, plainTimeLocation,
                                 plainProgressLocation, plainDirectionLocation);
            ClearBackground(BLACK);
            DrawTexturePro(
                endingTexture,
                (Rectangle){0, 0, (float)endingTexture.width, -(float)endingTexture.height},
                (Rectangle){0, 0, (float)GetScreenWidth(), (float)GetScreenHeight()},
                (Vector2){0, 0}, 0.0f, WHITE);
            DrawSay();
            EndDrawing();
            continue;
        }

        bool snowstormFog = !showMenu && !playerDead &&
                            (hazePhase == HAZE_PHASE_PRELUDE || hazePhase == HAZE_PHASE_FRENZY);
        BeginDrawing();
        if (!snowstormFog)
            DrawSky(cloudShader, uniforms, skyTarget, whiteTexture, player.camera, sunPosition);

        BeginTextureMode(gameTarget);
        ClearBackground(snowstormFog ? (Color){214, 227, 237, 255} : BLACK);
        if (!snowstormFog)
            DrawTexturePro(
                skyTarget.texture,
                (Rectangle){0, 0, (float)skyTarget.texture.width, -(float)skyTarget.texture.height},
                (Rectangle){0, 0, (float)gameTarget.texture.width,
                            (float)gameTarget.texture.height},
                (Vector2){0, 0}, 0.0f, WHITE);

        BeginMode3D(player.camera);
        WorldSetSnowstormFog(player.camera.position, snowstormFog);
        WorldDraw();
        if (!showMenu) {
            EnemySystemDraw(&enemies, player.camera.position, snowstormFog);
        }
        EndMode3D();

        if (showMenu) {
            Vector2 mouse = GetMousePosition();
            mouse.x *= (float)gameTarget.texture.width / GetScreenWidth();
            mouse.y *= (float)gameTarget.texture.height / GetScreenHeight();
            float buttonWidth = 280.0f;
            float buttonHeight = 66.0f;
            float buttonX = (gameTarget.texture.width - buttonWidth) * 0.5f;
            float firstButtonY = gameTarget.texture.height * 0.52f;
            Rectangle playButton = {buttonX, firstButtonY, buttonWidth, buttonHeight};
            Rectangle quitButton = {buttonX, firstButtonY + 84.0f, buttonWidth, buttonHeight};
            int titleSize = 76;
            const char *title = "Whispers 2";
            DrawText(title, (gameTarget.texture.width - MeasureText(title, titleSize)) / 2,
                     (int)(gameTarget.texture.height * 0.25f), titleSize,
                     (Color){245, 239, 220, 255});

            bool playHovered = CheckCollisionPointRec(mouse, playButton);
            DrawRectangleRounded(playButton, 0.24f, 10,
                                 playHovered ? (Color){221, 194, 132, 240}
                                             : (Color){27, 34, 34, 220});
            const char *playLabel = "Play";
            DrawText(playLabel, (gameTarget.texture.width - MeasureText(playLabel, 28)) / 2,
                     (int)(playButton.y + 17.0f), 28,
                     playHovered ? (Color){20, 25, 24, 255} : RAYWHITE);

            bool quitHovered = CheckCollisionPointRec(mouse, quitButton);
            DrawRectangleRounded(quitButton, 0.24f, 10,
                                 quitHovered ? (Color){221, 194, 132, 240}
                                             : (Color){27, 34, 34, 220});
            const char *quitLabel = "Quit";
            DrawText(quitLabel, (gameTarget.texture.width - MeasureText(quitLabel, 28)) / 2,
                     (int)(quitButton.y + 17.0f), 28,
                     quitHovered ? (Color){20, 25, 24, 255} : RAYWHITE);
        } else {
            WeaponDrawHUD(&weapon, gameTarget.texture.width, gameTarget.texture.height);
            DrawRectangleRounded((Rectangle){16, 16, 110, 31}, 0.25f, 8, (Color){25, 38, 42, 175});
            DrawText(TextFormat("%03i / 20", enemyCounter), 27, 23, 20,
                     (Color){238, 231, 206, 255});
            DrawFPS(gameTarget.texture.width - 82, 20);
            DrawCircle(gameTarget.texture.width / 2, gameTarget.texture.height / 2, 2.0f,
                       (Color){245, 242, 224, 190});

            barY = screenH - barH - 20;

            if (progress > 360) {
                progress = 360;
            }

            fillH = (int)(barH * progress / 360);

            progressBef = progress / 10;
            progressAft = progress % 10;

            DrawRectangle(barX - 4, barY - 4, barW + 8, barH + 8, (Color){0, 0, 0, 160});

            DrawRectangle(barX, barY, barW, barH, (Color){255, 255, 255, 60});

            DrawRectangle(barX, barY + barH - fillH, barW, fillH, progressColor);

            DrawText(TextFormat("%d.%d C°", progressBef, progressAft), barX - 5, barY - 28, 20,
                     RAYWHITE);

            if (!playerDead && player.sprinting)
                DrawDashIndicator(gameTarget.texture.width, gameTarget.texture.height);
        }
        EndTextureMode();

        float freezeAmount = (!showMenu && !playerDead) ? 1.0f - ((float)progress / 360.0f) : 0.0f;
        freezeAmount = fmaxf(0.0f, fminf(1.0f, freezeAmount));
        Texture2D postProcessSource = gameTarget.texture;
        if (!showMenu && !playerDead && freezeShader.id > 0 && freezeAmount > 0.001f) {
            float freezeTime = (float)GetTime();
            if (freezeLocation >= 0)
                SetShaderValue(freezeShader, freezeLocation, &freezeAmount, SHADER_UNIFORM_FLOAT);
            if (freezeTimeLocation >= 0)
                SetShaderValue(freezeShader, freezeTimeLocation, &freezeTime, SHADER_UNIFORM_FLOAT);

            BeginTextureMode(freezeTarget);
            BeginShaderMode(freezeShader);
            DrawTexturePro(gameTarget.texture,
                           (Rectangle){0, 0, (float)gameTarget.texture.width,
                                       -(float)gameTarget.texture.height},
                           (Rectangle){0, 0, (float)freezeTarget.texture.width,
                                       (float)freezeTarget.texture.height},
                           (Vector2){0, 0}, 0.0f, WHITE);
            EndShaderMode();
            EndTextureMode();
            postProcessSource = freezeTarget.texture;
        }

        Texture2D cameraTexture =
            ApplyPlainShader(plainShader, cameraTarget, postProcessSource, plainTimeLocation,
                             plainProgressLocation, plainDirectionLocation);

        ClearBackground(BLACK);
        Rectangle cameraSource = {0, 0, (float)cameraTexture.width, -(float)cameraTexture.height};
        if (playerDead && deathShader.id > 0) {
            float deathElapsed = (float)(GetTime() - playerDeathTime);
            if (deathTimeLocation >= 0)
                SetShaderValue(deathShader, deathTimeLocation, &deathElapsed, SHADER_UNIFORM_FLOAT);
            BeginShaderMode(deathShader);
            DrawTexturePro(cameraTexture, cameraSource,
                           (Rectangle){0, 0, (float)GetScreenWidth(), (float)GetScreenHeight()},
                           (Vector2){0, 0}, 0.0f, WHITE);
            EndShaderMode();
        } else if (!playerDead && ascension.active) {
            DrawAscension(&ascension, cameraTexture,
                          (Rectangle){0, 0, (float)GetScreenWidth(), (float)GetScreenHeight()});
        } else if (!playerDead &&
                   (hazePhase == HAZE_PHASE_PRELUDE || hazePhase == HAZE_PHASE_FRENZY) &&
                   hazeShader.id > 0) {
            float hazeTime = (float)GetTime();
            float hazeIntensity = 1.45f - 1.37f * hazeCooldownProgress;
            if (hazePhase == HAZE_PHASE_PRELUDE) {
                float preludeProgress =
                    (float)((GetTime() - hazePhaseStartTime) / hazePreludeDuration);
                preludeProgress = fmaxf(0.0f, fminf(1.0f, preludeProgress));
                hazeIntensity = 0.08f + 0.82f * preludeProgress;
            }
            float hazePulse =
                hazePhase == HAZE_PHASE_FRENZY
                    ? (0.85f + 0.45f * sinf(hazeTime * 2.7f)) * (1.0f - 0.4f * hazeCooldownProgress)
                    : 0.72f + 0.28f * sinf(hazeTime * 2.7f);
            if (hazeTimeLocation >= 0)
                SetShaderValue(hazeShader, hazeTimeLocation, &hazeTime, SHADER_UNIFORM_FLOAT);
            if (hazeIntensityLocation >= 0)
                SetShaderValue(hazeShader, hazeIntensityLocation, &hazeIntensity,
                               SHADER_UNIFORM_FLOAT);
            if (hazePulseLocation >= 0)
                SetShaderValue(hazeShader, hazePulseLocation, &hazePulse, SHADER_UNIFORM_FLOAT);
            BeginShaderMode(hazeShader);
            DrawTexturePro(cameraTexture, cameraSource,
                           (Rectangle){0, 0, (float)GetScreenWidth(), (float)GetScreenHeight()},
                           (Vector2){0, 0}, 0.0f, WHITE);
            EndShaderMode();
        } else if (!playerDead && player.sprinting && dashShader.id > 0) {
            Vector3 forward =
                Vector3Normalize(Vector3Subtract(player.camera.target, player.camera.position));
            Vector3 right = Vector3Normalize(Vector3CrossProduct(forward, player.camera.up));
            Vector3 screenUp = Vector3Normalize(Vector3CrossProduct(right, forward));
            Vector3 dashWorld = {player.velocity.x, 0.0f, player.velocity.y};
            Vector2 dashDirection = {Vector3DotProduct(dashWorld, right),
                                     -Vector3DotProduct(dashWorld, screenUp)};
            dashDirection = Vector2Normalize(dashDirection);
            float dashTime = (float)GetTime();
            float dashProgress = 0.5f + 0.25f * sinf(dashTime * 8.0f);
            SetShaderValue(dashShader, dashTimeLocation, &dashTime, SHADER_UNIFORM_FLOAT);
            SetShaderValue(dashShader, dashProgressLocation, &dashProgress, SHADER_UNIFORM_FLOAT);
            SetShaderValue(dashShader, dashDirectionLocation, &dashDirection, SHADER_UNIFORM_VEC2);
            BeginShaderMode(dashShader);
            DrawTexturePro(cameraTexture, cameraSource,
                           (Rectangle){0, 0, (float)GetScreenWidth(), (float)GetScreenHeight()},
                           (Vector2){0, 0}, 0.0f, WHITE);
            EndShaderMode();
        } else {
            DrawTexturePro(cameraTexture, cameraSource,
                           (Rectangle){0, 0, (float)GetScreenWidth(), (float)GetScreenHeight()},
                           (Vector2){0, 0}, 0.0f, WHITE);
        }
        if (!playerDead && (hazePhase == HAZE_PHASE_PRELUDE || hazePhase == HAZE_PHASE_FRENZY)) {
            double phaseElapsed = GetTime() - hazePhaseStartTime;
            double remaining = hazePhase == HAZE_PHASE_PRELUDE
                                   ? hazePreludeDuration + hazeFrenzyDuration - phaseElapsed
                                   : hazeFrenzyDuration - phaseElapsed;
            int remainingSeconds = (int)ceil(fmax(0.0, remaining));
            const char *timer = TextFormat("SURVIVE (AGAIN) %02d:%02d", remainingSeconds / 60,
                                           remainingSeconds % 60);
            int timerFontSize = 30;
            int timerX = (GetScreenWidth() - MeasureText(timer, timerFontSize)) / 2;
            DrawText(timer, timerX + 2, 22, timerFontSize, (Color){0, 0, 0, 190});
            DrawText(timer, timerX, 20, timerFontSize, (Color){235, 38, 48, 255});
        }
        if (!playerDead && hazePhase == HAZE_PHASE_CALM) {
            float calmProgress = (float)((GetTime() - hazePhaseStartTime) / HAZE_CALM_DURATION);
            calmProgress = fmaxf(0.0f, fminf(1.0f, calmProgress));
            DrawCalmGlow(sunPosition, player.camera, calmProgress);
        }
        DrawSay();
        EndDrawing();
    }

    EnableCursor();
    UnloadTexture(whiteTexture);
    UnloadRenderTexture(skyTarget);
    UnloadRenderTexture(gameTarget);
    UnloadRenderTexture(cameraTarget);
    UnloadRenderTexture(freezeTarget);
    UnloadRenderTexture(videoSceneSnapshot);
    if (deathShader.id > 0)
        UnloadShader(deathShader);
    if (hazeShader.id > 0)
        UnloadShader(hazeShader);
    if (videoVisionShader.id > 0)
        UnloadShader(videoVisionShader);
    if (dashShader.id > 0)
        UnloadShader(dashShader);
    if (plainShader.id > 0)
        UnloadShader(plainShader);
    if (cloudShader.id > 0)
        UnloadShader(cloudShader);
    if (freezeShader.id > 0)
        UnloadShader(freezeShader);
    UnloadAscension(&ascension);
    UnloadAudioCache();
    UnloadMusicStream(musicAmbient);
    UnloadMusicStream(musicDeath);
    UnloadMusicStream(musicHazePrelude);
    UnloadMusicStream(musicHaze);
    CloseAudioDevice();
    if (systemsReady) {
        WeaponUnload(&weapon);
        EnemySystemUnload(&enemies);
    }
    ClearSayQueue();
    WorldUnload();
    CloseWindow();
    return 0;
}
