#include "voice_manager.h"
#include <alsa/asoundlib.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "sherpa-onnx/c-api/c-api.h"

#define RATE 16000
#define CHUNK 1600

enum key { KEY_NONE, KEY_PRESS, KEY_RELEASE, KEY_LOST };

static const SherpaOnnxOnlineRecognizer *rec;
static snd_pcm_t *pcm;
static int kbd = -1;
static float gain = 4.0f;

static void fix_keywords(char *text) {
    if (!text) return;
    
    // Add your keyword correction rules here
    // Example: replacing variations of "iris" with "IRUS"
    // (You can also handle case-insensitive checks or multiple words)
    char *p;
    while ((p = strstr(text, "iris")) != NULL) {
        memcpy(p, "IRUS", 4);
    }
    while ((p = strstr(text, "Iris")) != NULL) {
        memcpy(p, "IRUS", 4);
    }
}

static enum key next_key(void) {
    struct input_event ev;
    ssize_t n;
    while ((n = read(kbd, &ev, sizeof ev)) == sizeof ev) {
        if (ev.type != EV_KEY || ev.code != KEY_RIGHTCTRL)
            continue;
        if (ev.value == 1)
            return KEY_PRESS;
        if (ev.value == 0)
            return KEY_RELEASE;
    }
    return n < 0 && errno == EAGAIN ? KEY_NONE : KEY_LOST;
}

static snd_pcm_sframes_t feed(const SherpaOnnxOnlineStream *s, snd_pcm_uframes_t want) {
    short in[CHUNK];
    float out[CHUNK];
    snd_pcm_sframes_t n = snd_pcm_readi(pcm, in, want);
    if (n < 0) {
        if (snd_pcm_recover(pcm, n, 1) < 0)
            return -1;
        snd_pcm_start(pcm);
        return 0;
    }
    for (int i = 0; i < n; i++) {
        float x = in[i] / 32768.0f * gain;
        out[i] = x > 1.0f ? 1.0f : x < -1.0f ? -1.0f : x;
    }
    SherpaOnnxOnlineStreamAcceptWaveform(s, RATE, out, n);
    return n;
}

/* Keeps the live text on a single terminal row. */
static void show_live(const char *text) {
    struct winsize w;
    int cols = 80;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &w) == 0 && w.ws_col > 10)
        cols = w.ws_col;
    size_t len = strlen(text), room = cols - 6;
    if (len > room)
        printf("\r\033[K...%s", text + len - room);
    else
        printf("\r\033[K%s", text);
    fflush(stdout);
}

static char *decode(const SherpaOnnxOnlineStream *s) {
    while (SherpaOnnxIsOnlineStreamReady(rec, s))
        SherpaOnnxDecodeOnlineStream(rec, s);
    const SherpaOnnxOnlineRecognizerResult *r = SherpaOnnxGetOnlineStreamResult(rec, s);
    char *text = strdup(r->text);
    SherpaOnnxDestroyOnlineRecognizerResult(r);
    return text;
}

int voice_init(const char *kbd_path, const char *model_dir, float g) {
    char enc[512], dec[512], join[512], tok[512];
    snprintf(enc, sizeof enc, "%s/encoder.int8.onnx", model_dir);
    snprintf(dec, sizeof dec, "%s/decoder.int8.onnx", model_dir);
    snprintf(join, sizeof join, "%s/joiner.int8.onnx", model_dir);
    snprintf(tok, sizeof tok, "%s/tokens.txt", model_dir);
    gain = g;

    kbd = open(kbd_path, O_RDONLY | O_NONBLOCK);
    if (kbd < 0) {
        perror("voice: keyboard");
        return -1;
    }

    SherpaOnnxOnlineRecognizerConfig c = {0};
    c.feat_config.sample_rate = RATE;
    c.feat_config.feature_dim = 80;
    c.model_config.transducer.encoder = enc;
    c.model_config.transducer.decoder = dec;
    c.model_config.transducer.joiner = join;
    c.model_config.tokens = tok;
    c.model_config.num_threads = 4;
    c.model_config.provider = "cpu";
    c.decoding_method = "greedy_search";

    rec = SherpaOnnxCreateOnlineRecognizer(&c);
    if (!rec ||
        snd_pcm_open(&pcm, "default", SND_PCM_STREAM_CAPTURE, 0) < 0 ||
        snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED,
                           1, RATE, 1, 1000000) < 0) {
        fprintf(stderr, "voice: cannot load model or open mic\n");
        voice_close();
        return -1;
    }
    return 0;
}

char *voice_listen(void) {
    struct pollfd p = { .fd = kbd, .events = POLLIN };
    enum key k;

    /* drop key presses made while we were not listening */
    while ((k = next_key()) == KEY_PRESS || k == KEY_RELEASE);
    if (k == KEY_LOST)
        return NULL;

    do {
        if (poll(&p, 1, -1) < 0)
            return NULL;
        k = next_key();
        if (k == KEY_LOST)
            return NULL;
    } while (k != KEY_PRESS);

    const SherpaOnnxOnlineStream *s = SherpaOnnxCreateOnlineStream(rec);
    snd_pcm_prepare(pcm);
    snd_pcm_start(pcm);

    int held = 1;
    while (held) {
        if (feed(s, CHUNK) < 0)
            break;
        char *partial = decode(s);
        if (partial)
            show_live(partial);
        free(partial);
        while ((k = next_key()) != KEY_NONE) {
            if (k == KEY_RELEASE || k == KEY_LOST)
                held = 0;
            if (k == KEY_LOST)
                break;
        }
    }

    snd_pcm_sframes_t left = snd_pcm_avail(pcm);
    while (left > 0) {
        snd_pcm_sframes_t n = feed(s, left > CHUNK ? CHUNK : left);
        if (n <= 0)
            break;
        left -= n;
    }
    snd_pcm_drop(pcm);

    static const float tail[RATE * 8 / 10];
    SherpaOnnxOnlineStreamAcceptWaveform(s, RATE, tail, RATE * 8 / 10);
    SherpaOnnxOnlineStreamInputFinished(s);
    char *text = decode(s);
    SherpaOnnxDestroyOnlineStream(s);

    fix_keywords(text);

    printf("\r\033[K%s\n", text ? text : "");
    return text;
}

void voice_close(void) {
    if (pcm)
        snd_pcm_close(pcm);
    if (rec)
        SherpaOnnxDestroyOnlineRecognizer(rec);
    if (kbd >= 0)
        close(kbd);
    pcm = NULL;
    rec = NULL;
    kbd = -1;
}
