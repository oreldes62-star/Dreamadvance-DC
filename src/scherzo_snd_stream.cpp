/* Sound output for Super Famicast / snes-dc.

   This used to be a private copy of the KallistiOS 1.2 stream driver
   (with its own AICA command structures), which no longer matches the
   AICA firmware shipped with KOS 2.x. It is now a thin wrapper over the
   KOS snd_stream API, keeping the old scherzo_snd_stream_* names so the
   rest of the frontend does not change.

   Callback contract (unchanged): the callback is asked for a number of
   BYTES of 16-bit PCM (interleaved when stereo) and returns a pointer
   to the data plus the number of bytes it produced.
*/

#include <string.h>
#include <stdlib.h>

#include "dc_kos.h"
#include <dc/sound/sound.h>
#include <dc/sound/stream.h>

#include "scherzo_snd_stream.h"

/* Per-channel buffer in AICA RAM. KOS refills it by halves, so the
   latency is about half of it. It is sized for ~50 ms of sound at the
   chosen rate; a fixed 16 KB meant 0.75 s at
   11 kHz, heard as sound lagging behind the picture. */
#define SFC_STREAM_BUFSIZE_MAX (16 * 1024)
static int stream_bufsize = SFC_STREAM_BUFSIZE_MAX;

static int bufsize_for_rate(uint32 freq)
{
	/* 50 ms of 16-bit samples per channel. The emulation-driven ring in
	   main.cpp holds ~2 video frames ahead of it. */
	int bytes = (int) (freq / 20) * 2;
	bytes = (bytes + 1023) & ~1023;
	if (bytes < 2048)
		bytes = 2048;
	if (bytes > SFC_STREAM_BUFSIZE_MAX)
		bytes = SFC_STREAM_BUFSIZE_MAX;
	return bytes;
}

static snd_stream_hnd_t stream_hnd = SND_STREAM_INVALID;
static void *(*user_callback)(int, int *) = NULL;
static int stream_running = 0;
static int stream_lib_ready = 0;

static void *stream_trampoline(snd_stream_hnd_t hnd, int bytes_req, int *bytes_recv)
{
	(void) hnd;
	if (!user_callback) {
		*bytes_recv = 0;
		return NULL;
	}
	return user_callback(bytes_req, bytes_recv);
}

void scherzo_snd_stream_set_callback(void *(*func)(int, int *))
{
	user_callback = func;
}

int scherzo_snd_stream_init(void *(*callback)(int, int *))
{
	user_callback = callback;

	if (!stream_lib_ready) {
		if (snd_stream_init() < 0) {
			dbglog(DBG_ERROR, "snd-dc: snd_stream_init() failed\n");
			return -1;
		}
		stream_lib_ready = 1;
	}

	if (stream_hnd == SND_STREAM_INVALID) {
		stream_hnd = snd_stream_alloc(stream_trampoline, stream_bufsize);
		if (stream_hnd == SND_STREAM_INVALID) {
			dbglog(DBG_ERROR, "snd-dc: snd_stream_alloc() failed\n");
			return -1;
		}
	} else {
		snd_stream_reinit(stream_hnd, stream_trampoline);
	}

	return 0;
}

void scherzo_snd_stream_shutdown()
{
	if (stream_hnd != SND_STREAM_INVALID) {
		if (stream_running)
			snd_stream_stop(stream_hnd);
		snd_stream_destroy(stream_hnd);
		stream_hnd = SND_STREAM_INVALID;
	}
	stream_running = 0;
	user_callback = NULL;
}

void scherzo_snd_stream_start(uint32 freq, int st)
{
	if (stream_hnd == SND_STREAM_INVALID)
		return;
	int wanted = bufsize_for_rate(freq);
	if (wanted != stream_bufsize)
	{
		/* re-create the stream with a buffer that fits this rate */
		snd_stream_destroy(stream_hnd);
		stream_bufsize = wanted;
		stream_hnd = snd_stream_alloc(stream_trampoline, stream_bufsize);
		if (stream_hnd == SND_STREAM_INVALID)
			return;
	}
	snd_stream_start(stream_hnd, freq, st);
	stream_running = 1;
}

void scherzo_snd_stream_stop()
{
	if (stream_hnd == SND_STREAM_INVALID || !stream_running)
		return;
	snd_stream_stop(stream_hnd);
	stream_running = 0;
}

int scherzo_snd_stream_poll()
{
	if (stream_hnd == SND_STREAM_INVALID || !stream_running)
		return 0;
	return snd_stream_poll(stream_hnd);
}

void scherzo_snd_stream_volume(int vol)
{
	if (stream_hnd != SND_STREAM_INVALID)
		snd_stream_volume(stream_hnd, vol);
}

void scherzo_snd_stream_queue_enable()
{
	if (stream_hnd != SND_STREAM_INVALID)
		snd_stream_queue_enable(stream_hnd);
}

void scherzo_snd_stream_queue_disable()
{
	if (stream_hnd != SND_STREAM_INVALID)
		snd_stream_queue_disable(stream_hnd);
}

void scherzo_snd_stream_queue_go()
{
	if (stream_hnd != SND_STREAM_INVALID)
		snd_stream_queue_go(stream_hnd);
}

void scherzo_snd_stream_prefill()
{
	/* KOS 2.x prefills on start; kept for API compatibility. */
}

void scherzo_snd_stream_filter_add(snd_stream_filter_t filtfunc, void *obj)
{
	if (stream_hnd != SND_STREAM_INVALID)
		snd_stream_filter_add(stream_hnd, filtfunc, obj);
}

void scherzo_snd_stream_filter_remove(snd_stream_filter_t filtfunc, void *obj)
{
	if (stream_hnd != SND_STREAM_INVALID)
		snd_stream_filter_remove(stream_hnd, filtfunc, obj);
}
