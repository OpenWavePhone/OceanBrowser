/* check-audio.c: whether a phone played both test tones, 440 and 880 Hz. It reads the WAV file of QEMU's -audiodev wav.
   cc -o check-audio check-audio.c -lm */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t number(const uint8_t *at, int bytes)
{
    uint32_t value = 0;
    while (bytes--) value = value << 8 | at[bytes];
    return value;
}

static int fail(const char *text)
{
    fprintf(stderr, "check-audio: %s\n", text);
    return 1;
}

/* How much of the sound is this tone, from 0 to 1 */
static double share(const double *sound, uint32_t count, double energy, double turn)
{
    double real = 0, imaginary = 0;
    for (uint32_t i = 0; i < count; i++) {
        real += sound[i] * cos(turn * i);
        imaginary += sound[i] * sin(turn * i);
    }
    return 2 * (real * real + imaginary * imaginary) / ((double)count * count * energy);
}

int main(int argc, char **argv)
{
    static const int tones[] = {440, 880};
    int heard[2] = {0, 0};
    uint8_t head[12], format[16], part[8];
    uint32_t left = 0, rate = 0, channels = 0;
    if (argc != 2) {
        fprintf(stderr, "usage: check-audio RECORDING.wav\n");
        return 2;
    }
    FILE *file = fopen(argv[1], "rb");
    if (!file) return fail("can't open the recording");
    if (fread(head, sizeof(head), 1, file) != 1 || memcmp(head, "RIFF", 4) || memcmp(head + 8, "WAVE", 4)) return fail("this isn't a WAV file");
    for (;;) {
        if (fread(part, sizeof(part), 1, file) != 1) return fail("the recording has no sound in it");
        left = number(part + 4, 4);
        if (!memcmp(part, "data", 4)) break;
        if (!memcmp(part, "fmt ", 4)) {
            if (left < sizeof(format) || fread(format, sizeof(format), 1, file) != 1) return fail("this isn't a WAV file");
            left -= sizeof(format);
            channels = number(format + 2, 2);
            rate = number(format + 4, 4);
            if (number(format, 2) != 1 || number(format + 14, 2) != 16) return fail("the recording must have 16-bit samples");
        }
        if (fseek(file, (long)left + (left & 1), SEEK_CUR)) return fail("this isn't a WAV file");
    }
    if (!channels || channels > 64 || rate < 4000 || rate > 768000) return fail("this isn't a WAV file");

    /* A quarter of a second at a time, and only the first channel */
    uint32_t count = rate / 4, size = 2 * channels;
    uint8_t *frames = malloc((size_t)count * size);
    double *sound = malloc(count * sizeof(*sound));
    if (!frames || !sound) return fail("not enough memory");
    while (left / size >= count && fread(frames, size, count, file) == count) {
        double energy = 0;
        left -= count * size;
        for (uint32_t i = 0; i < count; i++) {
            sound[i] = (int16_t)number(frames + (size_t)i * size, 2);
            energy += sound[i] * sound[i] / count;
        }
        if (energy < 10000) continue;
        for (int i = 0; i < 2; i++)
            if (!heard[i]) heard[i] = share(sound, count, energy, 2 * M_PI * tones[i] / rate) > 0.7;
    }
    free(sound);
    free(frames);
    fclose(file);
    for (int i = 0; i < 2; i++)
        if (!heard[i]) fprintf(stderr, "check-audio: the %d Hz tone is missing\n", tones[i]);
    if (!heard[0] || !heard[1]) return 1;
    puts("The sound of the page (440 Hz) and of the Opus stream (880 Hz) both reached QEMU's sound device.");
    return 0;
}
