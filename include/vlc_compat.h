#ifndef VLC_COMPAT_H
#define VLC_COMPAT_H

typedef struct libvlc_instance_t libvlc_instance_t;
typedef struct libvlc_media_t libvlc_media_t;
typedef struct libvlc_media_player_t libvlc_media_player_t;

typedef enum libvlc_state_t {
    libvlc_NothingSpecial = 0,
    libvlc_Opening,
    libvlc_Buffering,
    libvlc_Playing,
    libvlc_Paused,
    libvlc_Stopped,
    libvlc_Ended,
    libvlc_Error
} libvlc_state_t;

typedef void *(*libvlc_video_lock_cb)(void *opaque, void **planes);
typedef void (*libvlc_video_unlock_cb)(void *opaque, void *picture, void *const *planes);
typedef void (*libvlc_video_display_cb)(void *opaque, void *picture);

libvlc_instance_t *libvlc_new(int argc, const char *const *argv);
void libvlc_release(libvlc_instance_t *instance);
libvlc_media_t *libvlc_media_new_path(libvlc_instance_t *instance, const char *path);
void libvlc_media_release(libvlc_media_t *media);
libvlc_media_player_t *libvlc_media_player_new_from_media(libvlc_media_t *media);
void libvlc_media_player_release(libvlc_media_player_t *player);
int libvlc_media_player_play(libvlc_media_player_t *player);
void libvlc_media_player_stop(libvlc_media_player_t *player);
libvlc_state_t libvlc_media_player_get_state(libvlc_media_player_t *player);
void libvlc_video_set_callbacks(libvlc_media_player_t *player, libvlc_video_lock_cb lock,
                                libvlc_video_unlock_cb unlock, libvlc_video_display_cb display,
                                void *opaque);
void libvlc_video_set_format(libvlc_media_player_t *player, const char *chroma, unsigned width,
                             unsigned height, unsigned pitch);

#endif
