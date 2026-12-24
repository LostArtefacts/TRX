#include <trx/game/music/common.h>

#include <trx/av/audio.h>
#include <trx/av/audio_decoder.h>
#include <trx/config.h>
#include <trx/core/log.h>
#include <trx/core/memory.h>
#include <trx/core/strings.h>
#include <trx/core/subsystem.h>
#include <trx/core/vector.h>
#include <trx/core/vfs.h>
#include <trx/game/clock.h>
#include <trx/game/const.h>
#include <trx/game/game.h>
#include <trx/game/game_flow.h>
#include <trx/game/gym.h>
#include <trx/game/level.h>
#include <trx/game/locale/common.h>
#include <trx/game/music.h>
#include <trx/game/music/backend_cdaudio.h>
#include <trx/game/music/backend_cdaudio_wad.h>
#include <trx/game/music/backend_files.h>
#include <trx/game/rules.h>
#include <trx/game/shell/common.h>
#include <trx/version.h>

#include <math.h>
#include <string.h>

#define M_CROSSFADE_TIME 2.0
#define M_MUFFLE_CUTOFF 700.0f

typedef struct {
    int32_t audio_stream_id;
    MUSIC_SLOT track_id;
    MUSIC_PLAY_MODE mode;
    bool active;
} M_MUSIC_STREAM;

static bool m_Initialised = false;
static MUSIC_TRACK_STATE m_TrackStates[MAX_MUSIC_TRACKS] = {};
static MUSIC_SLOT m_TrackCurrent = MX_INACTIVE;
static MUSIC_SLOT m_TrackDelayed = MX_INACTIVE;
static MUSIC_SLOT m_TrackLooped = MX_INACTIVE;
// Remember the last played track, whether normal or looped, to prevent
// immediately restarting it if Lara remains on the same trigger.
static MUSIC_SLOT m_TrackLastPlayed = MX_INACTIVE;
static MUSIC_SLOT m_TrackLastLooped = MX_INACTIVE;
// Logic frames the current regular track has played, counted by Music_Tick.
static int32_t m_TrackFrames = 0;

// How long each track runs, in seconds, as its file says. Zero where nothing
// has asked yet, and a negative value where the answer was that nothing knows.
static double m_TrackDurations[MAX_MUSIC_TRACKS] = {};
static float m_MusicVolume = 0.0f;
static UNDERWATER_MUFFLE_MODE m_Muffle = UNDERWATER_MUFFLE_OFF;
static MUSIC_BACKEND *m_Backend = nullptr;
static M_MUSIC_STREAM m_MainStream = {
    .audio_stream_id = -1,
    .track_id = MX_INACTIVE,
    .mode = MPM_ONCE,
    .active = false,
};
static M_MUSIC_STREAM m_OverlayStreams[MUSIC_MAX_OVERLAY_TRACKS] = {};
// The ambience that a new one has taken over from, still fading out.
static M_MUSIC_STREAM m_FadingStream = {
    .audio_stream_id = -1,
    .track_id = MX_INACTIVE,
    .mode = MPM_ONCE,
    .active = false,
};

static char *M_FindCDAudio(const char *const path, void *const user_data)
{
    return Vfs_FindExt(path, nullptr);
}

static char *M_ResolveCDAudio(const char *const name)
{
    static const char *const folders[] = { "music/", "audio/" };
    for (size_t i = 0; i < ARRAY_SIZE(folders); i++) {
        char *const path = String_Format("%s%s", folders[i], name);
        char *const resolved =
            Locale_Find(LOCALE_ROLE_AUDIO, path, M_FindCDAudio, nullptr);
        Memory_Free(path);
        if (resolved != nullptr) {
            return resolved;
        }
    }
    return nullptr;
}

static MUSIC_BACKEND *M_FindBackend(void)
{
    VECTOR *all_backends = Vector_Create(sizeof(MUSIC_BACKEND *));
    VECTOR *const music_listing = Vfs_List("music");
    const char *const music_dir = music_listing != nullptr ? "music" : nullptr;
    Vfs_FreeListing(music_listing);
    const char *const music_catalog_path = Vfs_Exists("catalog_music_files.csv")
        ? "catalog_music_files.csv"
        : nullptr;
    if (music_dir != nullptr || music_catalog_path != nullptr) {
        Vector_Add(
            all_backends,
            &(MUSIC_BACKEND *) {
                Music_Backend_Files_Factory(music_dir, music_catalog_path) });
    }

    if (g_TRVersion >= 2) {
        char *cdaudio_dat_path = M_ResolveCDAudio("cdaudio.dat");
        char *cdaudio_wav_path = M_ResolveCDAudio("cdaudio.wav");
        char *cdaudio_mp3_path = M_ResolveCDAudio("cdaudio.mp3");

        if (cdaudio_dat_path != nullptr && cdaudio_wav_path != nullptr) {
            Vector_Add(
                all_backends,
                &(MUSIC_BACKEND *) { Music_Backend_CDAudio_Factory(
                    cdaudio_wav_path, cdaudio_dat_path) });
        }
        if (cdaudio_dat_path != nullptr && cdaudio_mp3_path != nullptr) {
            Vector_Add(
                all_backends,
                &(MUSIC_BACKEND *) { Music_Backend_CDAudio_Factory(
                    cdaudio_mp3_path, cdaudio_dat_path) });
        }
        Memory_FreePointer(&cdaudio_mp3_path);
        Memory_FreePointer(&cdaudio_wav_path);
        Memory_FreePointer(&cdaudio_dat_path);
    }
    if (g_TRVersion >= 3) {
        char *cdaudio_wad_path = M_ResolveCDAudio("cdaudio.wad");
        if (cdaudio_wad_path != nullptr) {
            Vector_Add(
                all_backends,
                &(MUSIC_BACKEND *) {
                    Music_Backend_CDAudioWad_Factory(cdaudio_wad_path) });
        }
        Memory_FreePointer(&cdaudio_wad_path);
    }

    MUSIC_BACKEND *backend = nullptr;
    for (int32_t i = 0; i < all_backends->count; i++) {
        MUSIC_BACKEND *const tmp_backend =
            *(MUSIC_BACKEND **)Vector_Get(all_backends, i);
        if (tmp_backend->init(tmp_backend)) {
            backend = tmp_backend;
            break;
        }
    }

    for (int32_t i = 0; i < all_backends->count; i++) {
        MUSIC_BACKEND *const tmp_backend =
            *(MUSIC_BACKEND **)Vector_Get(all_backends, i);
        if (tmp_backend != backend) {
            tmp_backend->shutdown(tmp_backend);
        }
    }
    Vector_Free(all_backends);

    return backend;
}

static void M_StreamReset(M_MUSIC_STREAM *const stream)
{
    stream->audio_stream_id = -1;
    stream->track_id = MX_INACTIVE;
    stream->mode = MPM_ONCE;
    stream->active = false;
}

static void M_StreamClose(M_MUSIC_STREAM *const stream)
{
    if (!stream->active || stream->audio_stream_id < 0) {
        M_StreamReset(stream);
        return;
    }

    // We are only interested in calling M_StreamFinished if a stream
    // finished by itself. In cases where we end the streams early by hand,
    // we clear the finish callback in order to avoid resuming the BGM playback
    // just after we stop it.
    SHOULD(Audio_Stream_SetFinishCallback(
        stream->audio_stream_id, nullptr, nullptr));
    SHOULD(Audio_Stream_Close(stream->audio_stream_id));
    M_StreamReset(stream);
}

static void M_StopMainStream(void)
{
    M_StreamClose(&m_MainStream);
}

static void M_StopOverlayStreams(void)
{
    for (int32_t i = 0; i < MUSIC_MAX_OVERLAY_TRACKS; i++) {
        M_StreamClose(&m_OverlayStreams[i]);
    }
    M_StreamClose(&m_FadingStream);
}

static void M_ResetStreamState(void)
{
    M_StreamReset(&m_MainStream);
    M_StreamReset(&m_FadingStream);
    for (int32_t i = 0; i < MUSIC_MAX_OVERLAY_TRACKS; i++) {
        M_StreamReset(&m_OverlayStreams[i]);
    }
}

// Ends the current regular track and resumes the looped track, if any.
static void M_EndCurrentTrack(void)
{
    M_StopMainStream();
    m_TrackCurrent = MX_INACTIVE;
    if (m_TrackLooped >= 0) {
        Music_PlayBySlot(m_TrackLooped, MPM_LOOP);
    }
}

static void M_StreamFinished(const int32_t stream_id, void *const user_data)
{
    M_MUSIC_STREAM *const stream = user_data;
    if (stream == nullptr) {
        return;
    }
    if (!stream->active || stream->audio_stream_id != stream_id) {
        return;
    }

    if (stream == &m_MainStream) {
        // When the main stream finishes, play the remembered BGM.
        m_TrackCurrent = MX_INACTIVE;
        M_StreamReset(stream);
        if (m_TrackLooped >= 0) {
            Music_PlayBySlot(m_TrackLooped, MPM_LOOP);
        }
    } else {
        M_StreamReset(stream);
    }
}

static bool M_IsBrokenTrack(const MUSIC_SLOT track_id)
{
    if (track_id < 0) {
        return true;
    }
    if (g_TRVersion > 1) {
        return false;
    }
    const MUSIC_ID track = Music_SlotToID(track_id);
    return track == MX_UNUSED_0 || track == MX_UNUSED_1 || track == MX_UNUSED_2;
}

static bool M_IsAmbientTrack(const MUSIC_SLOT track_id)
{
    const GF_LEVEL *const level = GF_GetCurrentLevel();
    if (level != nullptr && level->music_track == track_id) {
        return true;
    }

    const GF_AMBIENT_DATA *const ambient_data = &g_GameFlow.ambient_tracks;
    if (ambient_data == nullptr) {
        return false;
    }
    for (int32_t i = 0; i < ambient_data->count; i++) {
        if (ambient_data->ids[i] == track_id) {
            return true;
        }
    }
    return false;
}

static void M_SyncVolume(const M_MUSIC_STREAM *const stream)
{
    if (stream == nullptr || !stream->active || stream->audio_stream_id < 0) {
        return;
    }
    const float volume = stream->mode == MPM_OVERLAY
        ? g_Config.audio.music_volume * g_Config.audio.master_volume
        : m_MusicVolume;
    SHOULD(Audio_Stream_SetVolume(stream->audio_stream_id, volume));
    const bool is_muffled = stream->mode != MPM_OVERLAY
        && (m_Muffle == UNDERWATER_MUFFLE_ALL
            || (m_Muffle == UNDERWATER_MUFFLE_AMBIENT
                && stream->mode == MPM_LOOP));
    SHOULD(Audio_Stream_SetLowPass(
        stream->audio_stream_id, is_muffled ? M_MUFFLE_CUTOFF : 0.0f));
}

static void M_SyncVolumes(void)
{
    M_SyncVolume(&m_MainStream);
    M_SyncVolume(&m_FadingStream);
    for (int32_t i = 0; i < MUSIC_MAX_OVERLAY_TRACKS; i++) {
        M_SyncVolume(&m_OverlayStreams[i]);
    }
}

// Hands the playing ambience over to the fading slot, which ends it once it has
// faded out, so that the next one can fade in over it.
static void M_FadeOutMainStream(void)
{
    M_StreamClose(&m_FadingStream);
    m_FadingStream = m_MainStream;
    M_StreamReset(&m_MainStream);
    SHOULD(Audio_Stream_SetFinishCallback(
        m_FadingStream.audio_stream_id, M_StreamFinished, &m_FadingStream));
    SHOULD(
        Audio_Stream_FadeOut(m_FadingStream.audio_stream_id, M_CROSSFADE_TIME));
}

static int32_t M_GetFreeOverlaySlot(void)
{
    for (int32_t i = 0; i < MUSIC_MAX_OVERLAY_TRACKS; i++) {
        if (!m_OverlayStreams[i].active) {
            return i;
        }
    }
    return -1;
}

// Returns the stream slot the overlay plays in - an overlay is slots 1.. - or
// -1 when it does not play.
static int32_t M_PlayOverlayTrack(
    const MUSIC_SLOT track_id, const double timestamp)
{
    if (Shell_GetArgs()->headless) {
        LOG_INFO("Not playing overlay track %d out loud", track_id);
        return -1;
    }
    if (m_Backend == nullptr) {
        LOG_WARNING(
            "Not playing overlay track %d because no backend is available",
            track_id);
        return -1;
    }

    const int32_t slot = M_GetFreeOverlaySlot();
    if (slot < 0) {
        LOG_WARNING(
            "Not playing overlay track %d because all %d overlay slots are in "
            "use",
            track_id, MUSIC_MAX_OVERLAY_TRACKS);
        return -1;
    }

    const int32_t stream_id = m_Backend->play(m_Backend, track_id);
    if (stream_id < 0) {
        LOG_ERROR("Failed to create overlay stream for track %d", track_id);
        return -1;
    }

    m_OverlayStreams[slot].audio_stream_id = stream_id;
    m_OverlayStreams[slot].track_id = track_id;
    m_OverlayStreams[slot].mode = MPM_OVERLAY;
    m_OverlayStreams[slot].active = true;
    M_SyncVolume(&m_OverlayStreams[slot]);
    SHOULD(Audio_Stream_SetIsLooped(stream_id, false));
    SHOULD(Audio_Stream_SetFinishCallback(
        stream_id, M_StreamFinished, &m_OverlayStreams[slot]));
    if (timestamp > 0.0) {
        SHOULD(Audio_Stream_SeekTimestamp(stream_id, timestamp));
    }
    SHOULD(Audio_Stream_Unpause(stream_id));
    return slot + 1;
}

// What every call that speaks to the music answers for first.
static RESULT M_CheckMainStream(void)
{
    FAIL_IF(
        !m_MainStream.active || m_MainStream.audio_stream_id < 0,
        "no music is playing");
    return OK;
}

static bool M_GetMainTrackState(MUSIC_STREAM_STATE *const state)
{
    if (!m_MainStream.active || state == nullptr) {
        return false;
    }

    state->track_id = MX_INACTIVE;
    state->mode = MPM_ONCE;
    state->timestamp = Audio_Stream_GetTimestamp(m_MainStream.audio_stream_id);

    if (m_TrackCurrent != MX_INACTIVE) {
        state->track_id = m_TrackCurrent;
        if (Music_GetTrackDuration(m_TrackCurrent) > 0.0) {
            state->timestamp = (double)m_TrackFrames / LOGIC_FPS;
        }
        return true;
    }
    if (m_TrackLooped != MX_INACTIVE) {
        state->track_id = m_TrackLooped;
        state->mode = MPM_LOOP;
        return true;
    }
    return false;
}

static void M_SeekMainStream(const double timestamp)
{
    if (timestamp > 0.0) {
        SHOULD(Music_SeekTimestamp(timestamp));
    }
}

// Slot 0 is the main stream; slots 1.. are the overlays.
static M_MUSIC_STREAM *M_GetStreamBySlot(const int32_t slot)
{
    if (slot == 0) {
        return &m_MainStream;
    }
    if (slot >= 1 && slot <= MUSIC_MAX_OVERLAY_TRACKS) {
        return &m_OverlayStreams[slot - 1];
    }
    return nullptr;
}

static bool M_IsSpeechTrack(const MUSIC_SLOT track_id)
{
    switch (Music_SlotToID(track_id)) {
    case MX_BALDY_SPEECH:
    case MX_COWBOY_SPEECH:
    case MX_LARSON_SPEECH:
    case MX_NATLA_SPEECH:
    case MX_PIERRE_SPEECH:
    case MX_SKATEKID_SPEECH:
        return true;
    default:
        return false;
    }
}

static void M_Shutdown(void)
{
    m_Initialised = false;
    memset(m_TrackDurations, 0, sizeof(m_TrackDurations));
    M_StopMainStream();
    M_StopOverlayStreams();
    M_ResetStreamState();
    if (m_Backend != nullptr) {
        m_Backend->shutdown(m_Backend);
        m_Backend = nullptr;
    }
    IGNORE(Audio_Shutdown());
}

static void M_ApplyConfig(void)
{
    SHOULD(Music_Init());
    Music_SetVolume(g_Config.audio.music_volume);
}

// Returns the stream slot the track plays in - the main stream is slot 0, the
// overlays are slots 1.. - or -1 when the track does not play, which includes a
// track marked for later (delay) or a deferred ambient.
static int32_t M_Play(
    const MUSIC_SLOT track_id, const MUSIC_PLAY_MODE mode,
    const double timestamp)
{
    if (!m_Initialised) {
        return -1;
    }

    if (M_IsBrokenTrack(track_id)) {
        return -1;
    }

    if (mode == MPM_OVERLAY) {
        LOG_INFO("Playing overlay track %d", track_id);
        return M_PlayOverlayTrack(track_id, timestamp);
    }

    // Already on the main stream, so slot 0 carries it.
    if (track_id == m_TrackCurrent) {
        M_SeekMainStream(timestamp);
        if (timestamp > 0.0) {
            m_TrackFrames = (int32_t)lround(timestamp * LOGIC_FPS);
        }
        return 0;
    }

    if (mode == MPM_NO_REPEAT && track_id == m_TrackLastPlayed) {
        return -1;
    }

    const bool is_looped = mode == MPM_LOOP || M_IsAmbientTrack(track_id);
    if (is_looped && track_id == m_TrackLastLooped && m_MainStream.active) {
        M_SeekMainStream(timestamp);
        return 0;
    }

    if (mode == MPM_DELAY) {
        m_TrackDelayed = track_id;
        return -1;
    }

    if (is_looped && m_TrackCurrent != MX_INACTIVE) {
        // OG TR3 behaviour: do not interrupt a regular track when the ambient
        // changes; remember the new ambient and restore it when the track ends.
        m_TrackDelayed = MX_INACTIVE;
        m_TrackLooped = track_id;
        m_TrackLastLooped = track_id;
        return -1;
    }

    bool played = false;
    const bool crossfade = is_looped && g_Config.audio.enable_ambient_crossfade
        && m_MainStream.active && m_MainStream.mode == MPM_LOOP;
    if (crossfade) {
        M_FadeOutMainStream();
    } else {
        M_StopMainStream();
    }
    if (Shell_GetArgs()->headless) {
        LOG_INFO("Not playing track %d out loud", track_id);
    } else if (m_Backend == nullptr) {
        LOG_WARNING(
            "Not playing track %d because no backend is available", track_id);
    } else {
        LOG_INFO("Playing track %d, mode: %d", track_id, mode);
        const int32_t stream_id = m_Backend->play(m_Backend, track_id);
        if (stream_id < 0) {
            LOG_ERROR("Failed to create music stream for track %d", track_id);
        } else {
            m_MainStream.audio_stream_id = stream_id;
            m_MainStream.track_id = track_id;
            m_MainStream.mode = is_looped ? MPM_LOOP : MPM_ONCE;
            m_MainStream.active = true;
            M_SyncVolume(&m_MainStream);
            SHOULD(Audio_Stream_SetIsLooped(stream_id, is_looped));
            SHOULD(Audio_Stream_SetFinishCallback(
                stream_id, M_StreamFinished, &m_MainStream));
            if (timestamp > 0.0) {
                SHOULD(Audio_Stream_SeekTimestamp(stream_id, timestamp));
            }
            if (crossfade) {
                SHOULD(Audio_Stream_FadeIn(stream_id, M_CROSSFADE_TIME));
            }
            SHOULD(Audio_Stream_Unpause(stream_id));
            played = true;
        }
    }

    m_TrackDelayed = MX_INACTIVE;
    if (is_looped) {
        // Reset the regular track outside of M_StreamFinished so that
        // Music_GetCurrentPlayingTrack returns the looped track; otherwise, the
        // stopped track could be stored in the savegame despite being inactive.
        m_TrackCurrent = MX_INACTIVE;
        m_TrackLooped = track_id;
        m_TrackLastLooped = track_id;
    } else {
        m_TrackCurrent = track_id;
        m_TrackLastPlayed = track_id;
        m_TrackFrames =
            timestamp > 0.0 ? (int32_t)lround(timestamp * LOGIC_FPS) : 0;
        // Reads the duration here, on the game thread, so that the first
        // Music_Tick finds it cached.
        Music_GetTrackDuration(track_id);
    }
    return played ? 0 : -1;
}

RESULT Music_Init(void)
{
    m_Initialised = true;
    memset(m_TrackDurations, 0, sizeof(m_TrackDurations));
    if (m_Backend != nullptr) {
        m_Backend->shutdown(m_Backend);
        m_Backend = nullptr;
    }
    m_Backend = M_FindBackend();
    if (m_Backend == nullptr) {
        LOG_ERROR("No music backend is available");
        goto finish;
    }

    LOG_INFO("Chosen music backend: %s", m_Backend->describe(m_Backend));
    Music_SetVolume(g_Config.audio.music_volume);

    // Give every track the backend carries an identity, so that a save or an
    // injection naming one finds it whether or not the catalog names it.
    const int32_t track_limit = Music_GetTrackLimit();
    for (MUSIC_SLOT slot = 0; slot < track_limit; slot++) {
        if (!Music_IsTrackAvailableBySlot(slot)) {
            continue;
        }
        CATALOG_ID id = NO_CATALOG_ID;
        SHOULD(Catalog_CreateSlot(CATALOG_MUSIC, slot, &id));
    }

finish:
    m_TrackCurrent = MX_INACTIVE;
    m_TrackLastPlayed = MX_INACTIVE;
    m_TrackDelayed = MX_INACTIVE;
    m_TrackLooped = MX_INACTIVE;
    m_TrackLastLooped = MX_INACTIVE;
    M_ResetStreamState();
    // A run that draws nothing comes up with a backend all the same, so the
    // game still knows which track is playing and what a track resolves to.
    // What such a run has no use for is the audio device.
    if (Shell_GetArgs()->headless) {
        return OK;
    }
    return Audio_Init();
}

int32_t Music_PlayBySlot(const MUSIC_SLOT track_id, const MUSIC_PLAY_MODE mode)
{
    return M_Play(track_id, mode, -1.0);
}

int32_t Music_PlayAtBySlot(
    const MUSIC_SLOT track_id, const MUSIC_PLAY_MODE mode,
    const double timestamp)
{
    return M_Play(track_id, mode, timestamp);
}

int32_t Music_Play(const MUSIC_ID track, const MUSIC_PLAY_MODE mode)
{
    return Music_PlayBySlot(Music_IDToSlot(track), mode);
}

bool Music_IsTrackAvailableBySlot(const MUSIC_SLOT track)
{
    if (!m_Initialised || m_Backend == nullptr
        || m_Backend->is_track_available == nullptr) {
        return false;
    }
    return m_Backend->is_track_available(m_Backend, track);
}

int32_t Music_GetTrackLimit(void)
{
    if (!m_Initialised || m_Backend == nullptr
        || m_Backend->get_track_limit == nullptr) {
        return 0;
    }
    return m_Backend->get_track_limit(m_Backend);
}

char *Music_GetTrackPath(const MUSIC_SLOT track)
{
    if (!m_Initialised || m_Backend == nullptr
        || m_Backend->get_track_path == nullptr) {
        return nullptr;
    }
    return m_Backend->get_track_path(m_Backend, track);
}

double Music_GetTrackDuration(const MUSIC_SLOT track)
{
    if (track < 0 || track >= MAX_MUSIC_TRACKS) {
        return -1.0;
    }
    if (m_TrackDurations[track] != 0.0) {
        return m_TrackDurations[track];
    }

    double duration = -1.0;
    char *const path = Music_GetTrackPath(track);
    if (path != nullptr) {
        AUDIO_DECODER *decoder = nullptr;
        if (SHOULD(AudioDecoder_CreateFromFile(path, 2, &decoder))) {
            duration = AudioDecoder_GetDuration(decoder);
            AudioDecoder_Free(&decoder);
        }
        Memory_Free(path);
    }

    m_TrackDurations[track] = duration > 0.0 ? duration : -1.0;
    return m_TrackDurations[track];
}

void Music_Stop(void)
{
    m_Muffle = UNDERWATER_MUFFLE_OFF;
    m_TrackCurrent = MX_INACTIVE;
    m_TrackLastPlayed = MX_INACTIVE;
    m_TrackDelayed = MX_INACTIVE;
    m_TrackLooped = MX_INACTIVE;
    m_TrackLastLooped = MX_INACTIVE;
    M_StopMainStream();
    M_StopOverlayStreams();
    M_ResetStreamState();
}

void Music_StopTrackBySlot(const MUSIC_SLOT track)
{
    if (track != m_TrackCurrent || M_IsBrokenTrack(track)) {
        return;
    }

    M_EndCurrentTrack();
}

void Music_Tick(void)
{
    if (m_TrackCurrent == MX_INACTIVE) {
        return;
    }

    const double duration = Music_GetTrackDuration(m_TrackCurrent);
    if (duration > 0.0) {
        m_TrackFrames++;
        if (m_TrackFrames >= (int32_t)lround(duration * LOGIC_FPS)) {
            M_EndCurrentTrack();
        }
        return;
    }

    if (!m_MainStream.active) {
        M_EndCurrentTrack();
    }
}

void Music_Pause(void)
{
    if (m_MainStream.active && m_MainStream.audio_stream_id >= 0) {
        SHOULD(Audio_Stream_Pause(m_MainStream.audio_stream_id));
    }
    if (m_FadingStream.active && m_FadingStream.audio_stream_id >= 0) {
        SHOULD(Audio_Stream_Pause(m_FadingStream.audio_stream_id));
    }
    for (int32_t i = 0; i < MUSIC_MAX_OVERLAY_TRACKS; i++) {
        if (m_OverlayStreams[i].active
            && m_OverlayStreams[i].audio_stream_id >= 0) {
            SHOULD(Audio_Stream_Pause(m_OverlayStreams[i].audio_stream_id));
        }
    }
}

void Music_Unpause(void)
{
    if (m_MainStream.active && m_MainStream.audio_stream_id >= 0) {
        SHOULD(Audio_Stream_Unpause(m_MainStream.audio_stream_id));
    }
    if (m_FadingStream.active && m_FadingStream.audio_stream_id >= 0) {
        SHOULD(Audio_Stream_Unpause(m_FadingStream.audio_stream_id));
    }
    for (int32_t i = 0; i < MUSIC_MAX_OVERLAY_TRACKS; i++) {
        if (m_OverlayStreams[i].active
            && m_OverlayStreams[i].audio_stream_id >= 0) {
            SHOULD(Audio_Stream_Unpause(m_OverlayStreams[i].audio_stream_id));
        }
    }
}

double Music_GetTimestamp(void)
{
    if (!m_MainStream.active || m_MainStream.audio_stream_id < 0) {
        return -1.0;
    }
    return Audio_Stream_GetTimestamp(m_MainStream.audio_stream_id);
}

RESULT Music_SeekTimestamp(const double timestamp)
{
    MUST(M_CheckMainStream());
    return Audio_Stream_SeekTimestamp(m_MainStream.audio_stream_id, timestamp);
}

RESULT Music_SetSpeed(const double speed)
{
    MUST(M_CheckMainStream());
    return Audio_Stream_SetSpeed(m_MainStream.audio_stream_id, speed);
}

RESULT Music_SyncTimestamp(const double timestamp)
{
    MUST(M_CheckMainStream());
    // Do not seek while frames run as fast as possible. The track cannot keep
    // up, so syncing it would seek every few frames.
    if (!Clock_IsRealTime()) {
        return OK;
    }
    return Audio_Stream_SyncTimestamp(m_MainStream.audio_stream_id, timestamp);
}

int32_t Music_GetStreamCount(void)
{
    int32_t count = 0;
    if (m_MainStream.active) {
        count++;
    }
    for (int32_t i = 0; i < MUSIC_MAX_OVERLAY_TRACKS; i++) {
        if (m_OverlayStreams[i].active) {
            count++;
        }
    }
    return count;
}

bool Music_GetStreamState(
    const int32_t index, MUSIC_STREAM_STATE *const out_state)
{
    if (index < 0 || out_state == nullptr) {
        return false;
    }

    int32_t stream_index = 0;
    if (m_MainStream.active) {
        if (stream_index == index) {
            return M_GetMainTrackState(out_state);
        }
        stream_index++;
    }

    for (int32_t i = 0; i < MUSIC_MAX_OVERLAY_TRACKS; i++) {
        if (!m_OverlayStreams[i].active) {
            continue;
        }

        if (stream_index == index) {
            out_state->track_id = m_OverlayStreams[i].track_id;
            out_state->mode = m_OverlayStreams[i].mode;
            out_state->timestamp =
                Audio_Stream_GetTimestamp(m_OverlayStreams[i].audio_stream_id);
            return true;
        }
        stream_index++;
    }

    return false;
}

int32_t Music_GetStreamSlotCount(void)
{
    return 1 + MUSIC_MAX_OVERLAY_TRACKS;
}

bool Music_GetStreamSlotState(
    const int32_t slot, MUSIC_STREAM_STATE *const out_state)
{
    if (out_state == nullptr) {
        return false;
    }
    if (slot == 0) {
        return M_GetMainTrackState(out_state);
    }
    const M_MUSIC_STREAM *const stream = M_GetStreamBySlot(slot);
    if (stream == nullptr || !stream->active) {
        return false;
    }
    out_state->track_id = stream->track_id;
    out_state->mode = stream->mode;
    out_state->timestamp = Audio_Stream_GetTimestamp(stream->audio_stream_id);
    return true;
}

void Music_StopStream(const int32_t slot)
{
    if (slot == 0) {
        // Stopping the main one-shot lets the deferred ambient loop resume;
        // when the ambient loop is what plays, there is nothing to resume, so
        // it ends.
        if (m_TrackCurrent != MX_INACTIVE) {
            M_EndCurrentTrack();
        } else {
            M_StopMainStream();
            m_TrackLooped = MX_INACTIVE;
        }
        return;
    }
    M_MUSIC_STREAM *const stream = M_GetStreamBySlot(slot);
    if (stream != nullptr) {
        M_StreamClose(stream);
    }
}

void Music_PauseStream(const int32_t slot)
{
    const M_MUSIC_STREAM *const stream = M_GetStreamBySlot(slot);
    if (stream != nullptr && stream->active && stream->audio_stream_id >= 0) {
        SHOULD(Audio_Stream_Pause(stream->audio_stream_id));
    }
}

void Music_UnpauseStream(const int32_t slot)
{
    const M_MUSIC_STREAM *const stream = M_GetStreamBySlot(slot);
    if (stream != nullptr && stream->active && stream->audio_stream_id >= 0) {
        SHOULD(Audio_Stream_Unpause(stream->audio_stream_id));
    }
}

RESULT Music_SeekStream(const int32_t slot, const double timestamp)
{
    const M_MUSIC_STREAM *const stream = M_GetStreamBySlot(slot);
    FAIL_IF(
        stream == nullptr || !stream->active || stream->audio_stream_id < 0,
        "slot %d holds no music", slot);
    return Audio_Stream_SeekTimestamp(stream->audio_stream_id, timestamp);
}

RESULT Music_SeekTrackTimestamp(
    const MUSIC_SLOT track_id, const MUSIC_PLAY_MODE mode,
    const double timestamp)
{
    if (mode == MPM_OVERLAY) {
        for (int32_t i = MUSIC_MAX_OVERLAY_TRACKS - 1; i >= 0; i--) {
            if (!m_OverlayStreams[i].active
                || m_OverlayStreams[i].track_id != track_id) {
                continue;
            }
            return Audio_Stream_SeekTimestamp(
                m_OverlayStreams[i].audio_stream_id, timestamp);
        }
        return FAIL("track %d is not playing as an overlay", track_id);
    }

    MUSIC_STREAM_STATE state = {};
    FAIL_IF(!M_GetMainTrackState(&state), "no music is playing");
    FAIL_IF(
        state.track_id != track_id || state.mode != mode,
        "track %d is not what the music is playing", track_id);
    return Audio_Stream_SeekTimestamp(m_MainStream.audio_stream_id, timestamp);
}

MUSIC_SLOT Music_GetDelayedTrack(void)
{
    return m_TrackDelayed;
}

MUSIC_SLOT Music_GetCurrentPlayingTrack(void)
{
    return m_TrackCurrent == MX_INACTIVE ? m_TrackLooped : m_TrackCurrent;
}

MUSIC_SLOT Music_GetCurrentLoopedTrack(void)
{
    return m_TrackLooped;
}

void Music_SetVolume(float volume)
{
    volume *= g_Config.audio.master_volume;
    if (volume != m_MusicVolume) {
        m_MusicVolume = volume;
        M_SyncVolumes();
    }
}

void Music_SetMuffle(const UNDERWATER_MUFFLE_MODE mode)
{
    if (mode != m_Muffle) {
        m_Muffle = mode;
        M_SyncVolumes();
    }
}

void Music_ResetTrackStates(void)
{
    for (int32_t i = 0; i < MAX_MUSIC_TRACKS; i++) {
        m_TrackStates[i] = (MUSIC_TRACK_STATE) {};
    }
}

MUSIC_TRACK_STATE *Music_GetTrackState(const MUSIC_SLOT track_id)
{
    return &m_TrackStates[track_id];
}

void Music_Trigger(MUSIC_SLOT track_id, const MUSIC_TRIGGER *const trigger)
{
    // An antitrigger aimed at track 0 silences the track that is playing.
    if (track_id == (MUSIC_SLOT)0 && trigger->kind == MUSIC_TRIGGER_ANTI) {
        Music_Stop();
        return;
    }

    if (track_id <= Music_IDToSlot(MX_UNUSED_1) || track_id >= MAX_MUSIC_TRACKS
        || (Game_IsInGym() && !Gym_CanPlayMusicTrack(&track_id))) {
        return;
    }

    if (M_IsAmbientTrack(track_id)) {
        Music_PlayBySlot(track_id, MPM_LOOP);
        return;
    }

    MUSIC_PLAY_MODE play_mode = MPM_NO_REPEAT;
    if (g_Config.audio.fix_speeches_killing_music
        && M_IsSpeechTrack(track_id)) {
        play_mode = MPM_OVERLAY;
    }

    MUSIC_TRACK_STATE *const track = &m_TrackStates[track_id];

    if (g_TRVersion == 1) {
        if (track->is_one_shot) {
            return;
        }

        if (trigger->kind == MUSIC_TRIGGER_SWITCH) {
            track->mask ^= trigger->mask;
        } else if (trigger->kind == MUSIC_TRIGGER_ANTI) {
            track->mask &= ~trigger->mask;
        } else {
            track->mask |= trigger->mask;
        }

        if (track->mask == TRIGGER_MASK_ALL) {
            if (trigger->one_shot) {
                track->is_one_shot = true;
            }
            Music_PlayBySlot(track_id, play_mode);
        } else {
            Music_StopTrackBySlot(track_id);
        }
        return;
    }

    if (g_TRVersion == 2) {
        if ((track->mask & trigger->mask) != 0) {
            return;
        }

        if (trigger->one_shot) {
            track->mask |= trigger->mask;
        }

        if (trigger->timer == 0) {
            Music_PlayBySlot(track_id, play_mode);
            return;
        }

        if (track_id != Music_GetDelayedTrack()) {
            Music_PlayBySlot(track_id, MPM_DELAY);
            track->delay = LOGIC_FPS * trigger->timer;
            return;
        }

        if (track->delay == 0) {
            return;
        }

        track->delay--;
        if (track->delay == 0) {
            Music_PlayBySlot(track_id, play_mode);
        }

        return;
    }

    {
        // TR3+ used one-shot as an extra bit together with the other five
        // usual trigger bits. This is used to allow triggering the same
        // track multiple times in a level, but keeping one-shot to mean per
        // unique trigger setup.
        uint8_t trigger_mask = trigger->mask;
        if (trigger->one_shot) {
            trigger_mask |= 1 << 6;
        }

        uint8_t track_mask = track->mask;
        if (track->is_one_shot) {
            track_mask |= 1 << 6;
        }

        if ((track_mask & trigger_mask) == trigger_mask) {
            return;
        }

        track->mask |= trigger->mask;
        track->is_one_shot |= trigger->one_shot;

        Music_PlayBySlot(track_id, play_mode);
    }
}

REGISTER_SUBSYSTEM(.apply_config = M_ApplyConfig, .shutdown = M_Shutdown)
