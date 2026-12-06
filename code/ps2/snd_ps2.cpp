/* The sounds on the SPU2's voices (s_ps2hw 1, the default), as quake3's
   code/ps2/snd_ps2.c does it.

   snd_dma.cpp keeps its channels (who plays what, how loud on each side, the
   looping sounds merged by sound) and S_PS2_Update takes them to mxsnd's
   channels once a frame, in place of the mixer's channels: a channel started
   since the last frame is played, the others get their volumes, a looping
   sound not asked for again is stopped. The mixer paints the raw samples only
   (the music, the cinematics' sound) into mxsnd's stream (ps2_sys.cpp).

   A sound is kept as SPU ADPCM in its sfx_t's pSoundData (its .adp from
   ps2snd.pk3, code/ps2/tools/mkps2snd.py; else made at its load, snd_mem.cpp:
   MP3s are unpacked first; a third and a half of its 16-bit
   samples, in the sound pool, freed by its LRU as before) and copied into
   SPU RAM when it first plays (a second time with the loop's flags when it
   first loops), by a thread beside the game: the IOP takes about 3 ms a
   4 KB. When SPU RAM is full the sound used longest ago leaves it. The lip
   synching reads a table made at the load (S_PreProcessLipSync). */

#include "client/snd_local.h"

extern "C" {
#include <mx/mx.h>
#include <mx/snd.h>
#include <mx/thread.h>
}
#include "ps2_pakmap.h"

static struct ps2_pak *adp_pak; /* ps2snd.pk3 (adp_map_open) */
static void adp_map_open(void);

int ps2_sndhw;

_Static_assert(sizeof(struct mx_snd_sample) == sizeof(((sfx_t *)0)->ps2Sample[0]), "sfx_t's ps2Sample");
#define SAMPLE(sfx, loop) ((struct mx_snd_sample *)(sfx)->ps2Sample[loop])

#define HW_SFX 4096
#define HW_PRELOAD (1408u << 10) /* of SPU RAM's 1.8 MiB: room left for the long ones */
#define HW_PRELOAD_ONE (48 << 10)
/* a sound of this size or more (the voices) keeps no copy in EE memory once
   its sample is in SPU RAM: when it leaves SPU RAM the engine loads it again
   at its next start (bInMemory) */
#define HW_DROP (64 << 10)
static sfx_t *hw_loaded[HW_SFX]; /* the sounds with a sample in SPU RAM */
static int hw_nloaded;
static unsigned hw_bytes, hw_encode_ms, hw_evicted, hw_spu_ms, hw_ups, hw_sounds, hw_adpcm_kb, hw_file_ms, hw_packed;

static struct {
	int chan;        /* mxsnd's channel, 0: none */
	sfx_t *sfx;      /* what it plays */
	int left, right; /* its volumes */
	int wait;        /* since when (ms) its sound waits for its copy into SPU RAM, 0: not */
} hw_ch[MAX_CHANNELS];
#define HW_LOOPS 32
static struct {
	sfx_t *sfx;
	int chan, left, right, seen;
} hw_loop[HW_LOOPS];

static int hw_rate(void) { return dma.speed; } /* the sounds are resampled to it at their load */

/* ---- the copies into SPU RAM ---------------------------------------------------------- */

/* the job of the thread beside the game: one copy at a time */
enum { JOB_IDLE, JOB_ASKED, JOB_OK, JOB_FAILED };
static struct {
	sfx_t *sfx; /* the sound being copied, NULL: none */
	int loop, tries;
	volatile int state;
	struct mx_snd_sample sample;
	int sema, thread;
	int t0;
	byte *copy; /* a looping sound's ADPCM from ps2snd.pk3's pages (read-only): a copy for its loop's flags */
	sfx_t *failed; /* the last one that found no room: the channels that wait for it give up */
} hw_job;
static unsigned char hw_stack[8192] MX_FAST_BSS MX_ALIGNED(16);
static unsigned hw_async_ups, hw_async_ms, hw_async_late;

/* the ADPCM with the loop's flags in its first and last blocks (on: the
   bytes they had into save), or back as it was */
static void hw_loop_flags(sfx_t *sfx, int on, byte *save) {
	byte *a = (byte *)sfx->pSoundData;
	if (on) {
		save[0] = a[1], save[1] = a[sfx->ps2Bytes - 15];
		a[1] = save[0] | 4, a[sfx->ps2Bytes - 15] = (save[1] & ~3) | 3;
	} else
		a[1] = save[0], a[sfx->ps2Bytes - 15] = save[1];
}

/* a looping sound's ADPCM with the loop's flags, in the zone (the caller
   frees it): for a sound in ps2snd.pk3's mapped pages, which are read-only */
static byte *hw_loop_copy(const sfx_t *sfx) {
	byte *c = (byte *)Z_Malloc(sfx->ps2Bytes, TAG_TEMP_WORKSPACE, qfalse);
	memcpy(c, sfx->pSoundData, sfx->ps2Bytes);
	c[1] |= 4, c[sfx->ps2Bytes - 15] = (c[sfx->ps2Bytes - 15] & ~3) | 3;
	return c;
}

static void hw_thread(void *arg) {
	(void)arg;
	for (;;) {
		mx_sema_wait(hw_job.sema);
		sfx_t *sfx = hw_job.sfx;
		byte save[2];
		const void *src = hw_job.copy ? hw_job.copy : (const void *)sfx->pSoundData;
		if (hw_job.loop && !hw_job.copy)
			hw_loop_flags(sfx, 1, save);
		int ok = mx_snd_load(&hw_job.sample, src, (u32)sfx->ps2Bytes, (u32)hw_rate()) == 0;
		if (hw_job.loop && !hw_job.copy)
			hw_loop_flags(sfx, 0, save);
		hw_job.state = ok ? JOB_OK : JOB_FAILED;
	}
}

static void hw_job_start(void) {
	if (hw_job.thread > 0)
		return;
	hw_job.sema = mx_sema_create(0, 1);
	hw_job.thread = mx_thread_start(hw_thread, NULL, hw_stack, sizeof hw_stack, mx_thread_prio(mx_thread_self()) - 1);
}

static unsigned hw_dropped_kb;
static void hw_loaded_add(sfx_t *sfx, int bytes) {
	if (bytes >= HW_DROP && sfx->pSoundData && !sfx->ps2Mapped && !SAMPLE(sfx, 1)->spu) {
		hw_dropped_kb += (unsigned)bytes >> 10;
		Z_Free(sfx->pSoundData);
		sfx->pSoundData = NULL;
	}
	hw_ups++;
	hw_bytes += (unsigned)bytes;
	int in = 0;
	for (int i = 0; i < hw_nloaded; i++)
		in |= hw_loaded[i] == sfx;
	if (!in && hw_nloaded < HW_SFX)
		hw_loaded[hw_nloaded++] = sfx;
}

/* its samples leave SPU RAM */
static void hw_unload(sfx_t *sfx) {
	for (int k = 0; k < 2; k++)
		if (SAMPLE(sfx, k)->spu) {
			hw_bytes -= SAMPLE(sfx, k)->size;
			mx_snd_free(SAMPLE(sfx, k));
		}
	memset(sfx->ps2Sample, 0, sizeof sfx->ps2Sample);
	if (!sfx->pSoundData && sfx->ps2Bytes)
		sfx->bInMemory = false; /* its copy was dropped (hw_loaded_add) */
	for (int i = 0; i < hw_nloaded; i++)
		if (hw_loaded[i] == sfx) {
			hw_loaded[i] = hw_loaded[--hw_nloaded];
			break;
		}
}

/* the sound used longest ago leaves SPU RAM; qfalse: none is left but keep */
static qboolean hw_evict(const sfx_t *keep) {
	int best = -1;
	for (int i = 0; i < hw_nloaded; i++)
		if (hw_loaded[i] != keep && (best < 0 || hw_loaded[i]->iLastTimeUsed < hw_loaded[best]->iLastTimeUsed))
			best = i;
	if (best < 0)
		return qfalse;
	sfx_t *sfx = hw_loaded[best];
	/* not one a channel plays */
	for (int i = 0; i < MAX_CHANNELS; i++)
		if (hw_ch[i].chan && hw_ch[i].sfx == sfx) {
			mx_snd_ch_stop(hw_ch[i].chan);
			hw_ch[i].chan = 0;
		}
	for (int k = 0; k < HW_LOOPS; k++)
		if (hw_loop[k].sfx == sfx) {
			if (hw_loop[k].chan)
				mx_snd_ch_stop(hw_loop[k].chan);
			hw_loop[k].sfx = NULL, hw_loop[k].chan = 0;
		}
	hw_unload(sfx);
	hw_evicted++;
	return qtrue;
}

/* the thread's copy that is done: the sound has its sample; one that found
   no room: the sound used longest ago leaves SPU RAM and the copy is tried
   again */
static void hw_job_take(void) {
	if (!hw_job.sfx || hw_job.state == JOB_ASKED)
		return;
	sfx_t *sfx = hw_job.sfx;
	if (hw_job.state == JOB_OK) {
		*SAMPLE(sfx, hw_job.loop) = hw_job.sample;
		hw_loaded_add(sfx, sfx->ps2Bytes);
		hw_async_ups++, hw_async_ms += (unsigned)(Sys_Milliseconds() - hw_job.t0);
	} else if (hw_job.tries++ < 16 && hw_evict(sfx)) {
		hw_job.state = JOB_ASKED;
		mx_sema_signal(hw_job.sema);
		return;
	} else
		hw_job.failed = sfx;
	if (hw_job.copy)
		Z_Free(hw_job.copy);
	hw_job.copy = NULL;
	hw_job.sfx = NULL, hw_job.state = JOB_IDLE;
}

/* until no copy is being made (before SPU RAM's map is changed here) */
static void hw_job_wait(void) {
	while (hw_job.sfx) {
		if (hw_job.state == JOB_ASKED)
			mx_sleep_us(500);
		hw_job_take();
	}
}

/* sfx's sample in SPU RAM now (while a level loads), or NULL */
static struct mx_snd_sample *hw_sample(sfx_t *sfx, int loop) {
	struct mx_snd_sample *s = SAMPLE(sfx, loop);
	hw_job_wait();
	if (s->spu && !mx_snd_lost(s))
		return s;
	if (s->spu)
		hw_unload(sfx);
	if (!sfx->pSoundData || sfx->ps2Bytes < 16)
		return NULL;
	int t0 = Sys_Milliseconds();
	byte save[2];
	byte *copy = loop && sfx->ps2Mapped ? hw_loop_copy(sfx) : NULL;
	if (loop && !copy)
		hw_loop_flags(sfx, 1, save);
	int ok;
	while (!(ok = mx_snd_load(s, copy ? copy : (const void *)sfx->pSoundData, (u32)sfx->ps2Bytes, (u32)hw_rate()) == 0) && hw_evict(sfx))
		;
	if (copy)
		Z_Free(copy);
	else if (loop)
		hw_loop_flags(sfx, 0, save);
	hw_spu_ms += (unsigned)(Sys_Milliseconds() - t0);
	if (!ok) {
		memset(s, 0, sizeof *s);
		return NULL;
	}
	hw_loaded_add(sfx, sfx->ps2Bytes);
	return s;
}

/* the same while the game plays: a sample not in SPU RAM is copied there by
   the thread, and until it is there this gives NULL with *pending 1 */
static struct mx_snd_sample *hw_sample_play(sfx_t *sfx, int loop, int *pending) {
	struct mx_snd_sample *s = SAMPLE(sfx, loop);
	*pending = 0;
	if (s->spu && !mx_snd_lost(s))
		return s;
	if (s->spu) {
		if (hw_job.sfx) {
			*pending = 1;
			return NULL;
		}
		hw_unload(sfx);
	}
	if (!sfx->pSoundData || sfx->ps2Bytes < 16)
		return NULL;
	if (hw_job.failed == sfx) {
		hw_job.failed = NULL;
		return NULL;
	}
	if (!hw_job.sfx) {
		hw_job.copy = loop && sfx->ps2Mapped ? hw_loop_copy(sfx) : NULL;
		hw_job.sfx = sfx, hw_job.loop = loop, hw_job.tries = 0, hw_job.t0 = Sys_Milliseconds();
		hw_job.state = JOB_ASKED;
		mx_sema_signal(hw_job.sema);
	}
	*pending = 1;
	return NULL;
}

/* ---- the engine's side ---------------------------------------------------------------- */

void S_PS2_Init(void) {
	ps2_sndhw = Cvar_Get("s_ps2hw", "1", CVAR_ARCHIVE | CVAR_LATCH)->integer != 0;
	memset(hw_ch, 0, sizeof hw_ch);
	memset(hw_loop, 0, sizeof hw_loop);
	if (ps2_sndhw) {
		hw_job_start();
		if (!adp_pak)
			adp_map_open();
		Com_Printf("ps2: the sounds on the SPU2's voices (s_ps2hw 1)\n");
	}
}

/* sfx's 16-bit samples (pSoundData, from ResampleSfx) to ADPCM in their
   place, its lip synching table first (S_PreProcessLipSync) */
void S_PS2_Encode(sfx_t *sfx) {
	if (!ps2_sndhw || !sfx->pSoundData || sfx->iSoundLengthInSamples <= 0)
		return;
	int t0 = Sys_Milliseconds();
	int n = sfx->iSoundLengthInSamples;
	if (Q_stristr(sfx->sSoundName, "chars") && !sfx->lipSyncData) {
		sfx->lipSyncData = (char *)Z_Malloc(n / 1000 + 1, TAG_SND_RAWDATA, qfalse);
		S_PreProcessLipSync(sfx);
	}
	short *pcm = sfx->pSoundData;
	byte *a = SND_malloc((int)MX_SND_ADPCM_SIZE((u32)n), sfx);
	sfx->ps2Bytes = (int)mx_snd_encode(pcm, (u32)n, a, 0);
	Z_Free(pcm);
	sfx->pSoundData = (short *)a;
	memset(sfx->ps2Sample, 0, sizeof sfx->ps2Sample);
	hw_encode_ms += (unsigned)(Sys_Milliseconds() - t0);
	hw_sounds++, hw_adpcm_kb += (unsigned)sfx->ps2Bytes >> 10;
	/* into SPU RAM now, while the level loads: the short ones (played often
	   and at once), as long as they leave room for the long ones */
	if (sfx->ps2Bytes <= HW_PRELOAD_ONE && hw_bytes + (unsigned)sfx->ps2Bytes <= HW_PRELOAD)
		hw_sample(sfx, 0);
}

/* the ADPCM's samples (for the lip synching): blocks of 28 from 16 bytes */
static void adpcm_decode(const byte *a, int n, short *pcm) {
	static const int filt[5][2] = {{0, 0}, {60, 0}, {115, -52}, {98, -55}, {122, -60}};
	int s1 = 0, s2 = 0;
	for (int k = 0; k * 28 < n; k++, a += 16) {
		int f = a[0] >> 4, sh = a[0] & 15;
		if (f > 4)
			f = 0;
		for (int i = 0; i < 28 && k * 28 + i < n; i++) {
			int q = (a[2 + (i >> 1)] >> (i & 1 ? 4 : 0)) & 15;
			q = q >= 8 ? q - 16 : q;
			int d = q * (1 << (12 - sh)) + ((s1 * filt[f][0] + s2 * filt[f][1] + 32) >> 6);
			d = d < -32768 ? -32768 : d > 32767 ? 32767 : d;
			s2 = s1, s1 = d;
			pcm[k * 28 + i] = (short)d;
		}
	}
}

/* The sound's <name>.adp of ps2snd.pk3 (code/ps2/tools/mkps2snd.py: "ADP1",
   the rate, the samples, then the blocks), made at the engine's rate: its
   ADPCM as it is. qfalse: none (the sound is loaded and encoded here). */
#define ADP_HEAD 12

/* ps2snd.pk3 (its files stored, not packed) mapped into VM
   (ps2_pakmap.c): a sound's .adp is used where it lies in the file's pages,
   not copied into the zone. Never written, those pages are dropped when
   memory is needed (no swap file), and the sounds take nothing of the sound
   pool (s_soundpoolmegs), so no sound is freed for another while the game
   plays. */

static void adp_map_open(void) {
	char path[MAX_OSPATH];
	const char *base = Cvar_VariableString("fs_basepath");
	while (*base == '/')
		base++;
	Com_sprintf(path, sizeof path, "%s%sbase/ps2snd.pk3", base, *base ? "/" : "");
	adp_pak = ps2_pak_map(path);
	Com_Printf("ps2: ps2snd.pk3 %s: %u sounds\n", adp_pak ? "mapped" : "not there", ps2_pak_count(adp_pak));
}

qboolean S_PS2_LoadAdp(sfx_t *sfx, const char *name) {
	if (!ps2_sndhw)
		return qfalse;
	char n[MAX_QPATH];
	COM_StripExtension(name, n, sizeof n);
	Q_strcat(n, sizeof n, ".adp");
	for (char *q = n; *q; q++)
		if (*q == '\\')
			*q = '/';
	void *file = NULL;
	int len;
	const byte *f = (const byte *)ps2_pak_find(adp_pak, n, &len);
	if (!f) {
		len = (int)FS_ReadFile(n, &file);
		if (!file)
			return qfalse;
		f = (const byte *)file;
	}
	int rate, samples;
	memcpy(&rate, f + 4, 4), memcpy(&samples, f + 8, 4);
	if (len < ADP_HEAD + 16 || memcmp(f, "ADP1", 4) || ((len - ADP_HEAD) & 15) || rate != dma.speed ||
	    samples <= 0 || (samples + 27) / 28 * 16 != len - ADP_HEAD) {
		if (file)
			FS_FreeFile(file);
		return qfalse;
	}
	int t0 = Sys_Milliseconds();
	SND_TouchSFX(sfx);
	int bytes = len - ADP_HEAD;
	byte *a;
	if (file) {
		a = SND_malloc(bytes, sfx);
		memcpy(a, f + ADP_HEAD, bytes);
		FS_FreeFile(file);
		sfx->ps2Mapped = 0;
	} else {
		a = (byte *)(f + ADP_HEAD);
		sfx->ps2Mapped = 1;
	}
	sfx->eSoundCompressionMethod = ct_16;
	sfx->iSoundLengthInSamples = samples;
	sfx->pSoundData = (short *)a;
	sfx->ps2Bytes = bytes;
	memset(sfx->ps2Sample, 0, sizeof sfx->ps2Sample);
	sfx->fVolRange = 0;
	if (Q_stristr(sfx->sSoundName, "chars") && !sfx->lipSyncData) {
		/* the lip synching's table from the samples */
		short *pcm = (short *)Z_Malloc(samples * 2, TAG_TEMP_WORKSPACE, qfalse);
		adpcm_decode(a, samples, pcm);
		for (int i = 0; i < samples; i++) {
			int v = pcm[i] < 0 ? -pcm[i] : pcm[i];
			if (sfx->fVolRange < (v >> 8))
				sfx->fVolRange = v >> 8;
		}
		sfx->lipSyncData = (char *)Z_Malloc(samples / 1000 + 1, TAG_SND_RAWDATA, qfalse);
		sfx->pSoundData = pcm;
		S_PreProcessLipSync(sfx);
		sfx->pSoundData = (short *)a;
		Z_Free(pcm);
	}
	hw_file_ms += (unsigned)(Sys_Milliseconds() - t0);
	hw_sounds++, hw_adpcm_kb += (unsigned)bytes >> 10, hw_packed++;
	if (bytes <= HW_PRELOAD_ONE && hw_bytes + (unsigned)bytes <= HW_PRELOAD)
		hw_sample(sfx, 0);
	return qtrue;
}

/* its memory is freed (SND_FreeSFXMem) */
void S_PS2_FreeSfx(sfx_t *sfx) {
	if (!ps2_sndhw)
		return;
	hw_job_wait();
	for (int i = 0; i < MAX_CHANNELS; i++)
		if (hw_ch[i].sfx == sfx) {
			if (hw_ch[i].chan)
				mx_snd_ch_stop(hw_ch[i].chan);
			hw_ch[i].chan = 0, hw_ch[i].sfx = NULL;
		}
	for (int k = 0; k < HW_LOOPS; k++)
		if (hw_loop[k].sfx == sfx) {
			if (hw_loop[k].chan)
				mx_snd_ch_stop(hw_loop[k].chan);
			hw_loop[k].sfx = NULL, hw_loop[k].chan = 0;
		}
	hw_unload(sfx);
	sfx->ps2Bytes = 0;
}

static int hw_vol(int v, float scale) {
	int r = (int)((float)v * scale);
	return r < 0 ? 0 : r > MX_SND_VOL_MAX ? MX_SND_VOL_MAX : r;
}

static int is_voice(const channel_t *ch) {
	return ch->entchannel == CHAN_VOICE || ch->entchannel == CHAN_VOICE_ATTEN || ch->entchannel == CHAN_VOICE_GLOBAL;
}

static void hw_report(void) {
	static unsigned told, frames;
	if (++frames % 256 || hw_ups + hw_sounds == told)
		return;
	told = hw_ups + hw_sounds;
	mx_printf("ps2: sounds: %u (%u KB ADPCM; %u from ps2snd.pk3 in %u ms, encoding %u ms); SPU RAM: %d in %u KB, %u copies in %u ms, %u dropped, %u KB EE copies freed; "
	          "%u copies beside the game in %u ms, %u given up\n",
	          hw_sounds, hw_adpcm_kb, hw_packed, hw_file_ms, hw_encode_ms, hw_nloaded, hw_bytes >> 10, hw_ups, hw_spu_ms, hw_evicted, hw_dropped_kb,
	          hw_async_ups, hw_async_ms, hw_async_late);
}

/* once a frame, before S_ScanChannelStarts (it takes the channels' starts) */
void S_PS2_Update(void) {
	if (!ps2_sndhw)
		return;
	hw_report();
	hw_job_take();
	/* the mixer's full scale: 255 times s_volume (s_volumeVoice for voices) */
	float scale = s_volume->value * (float)MX_SND_VOL_MAX / 255.0f;
	float vscale = s_volumeVoice->value * (float)MX_SND_VOL_MAX / 255.0f;

	/* the looping sounds asked for this frame (S_AddLoopSounds: channels with loopSound) */
	for (int k = 0; k < HW_LOOPS; k++)
		hw_loop[k].seen = 0;

	channel_t *ch = s_channels;
	for (int i = 0; i < MAX_CHANNELS; i++, ch++) {
		sfx_t *sfx = ch->thesfx;
		float sc = is_voice(ch) ? vscale : scale;
		if (sfx && ch->loopSound) {
			/* a looping sound: by its sound, not by the channel */
			if (hw_ch[i].chan)
				mx_snd_ch_stop(hw_ch[i].chan);
			hw_ch[i].chan = 0, hw_ch[i].sfx = NULL;
			if (sfx->bDefaultSound || !sfx->bInMemory)
				continue;
			int left = hw_vol(ch->leftvol, sc), right = hw_vol(ch->rightvol, sc);
			int at = -1, room = -1;
			for (int k = 0; k < HW_LOOPS && at < 0; k++) {
				if (hw_loop[k].sfx == sfx && !hw_loop[k].seen)
					at = k;
				else if (!hw_loop[k].sfx && room < 0)
					room = k;
			}
			if (at < 0 && room < 0)
				continue;
			int pending;
			const struct mx_snd_sample *sm = hw_sample_play(sfx, 1, &pending);
			if (!sm)
				continue;
			SND_TouchSFX(sfx);
			if (at >= 0 && mx_snd_ch_playing(hw_loop[at].chan)) {
				if (left != hw_loop[at].left || right != hw_loop[at].right)
					mx_snd_ch_set(hw_loop[at].chan, (u32)hw_rate(), left, right);
			} else {
				if (at < 0)
					at = room;
				hw_loop[at].sfx = sfx;
				hw_loop[at].chan = mx_snd_ch_play(sm, (u32)hw_rate(), left, right, 64);
			}
			hw_loop[at].left = left, hw_loop[at].right = right;
			hw_loop[at].seen = 1;
			continue;
		}
		/* the channel's sound ended or was taken away */
		if (hw_ch[i].sfx && (sfx != hw_ch[i].sfx || ch->startSample == START_SAMPLE_IMMEDIATE)) {
			if (hw_ch[i].chan)
				mx_snd_ch_stop(hw_ch[i].chan);
			hw_ch[i].chan = 0, hw_ch[i].sfx = NULL, hw_ch[i].wait = 0;
		}
		if (!sfx || sfx->bDefaultSound)
			continue;
		int left = hw_vol(ch->leftvol, sc), right = hw_vol(ch->rightvol, sc);
		if (ch->startSample == START_SAMPLE_IMMEDIATE || hw_ch[i].wait) {
			/* started since the last frame, or waiting for its copy */
			int pending = 0;
			const struct mx_snd_sample *sm = sfx->ps2Bytes ? hw_sample_play(sfx, 0, &pending) : NULL;
			if (!sm && pending) {
				/* its copy is on its way: started when it is there, within a third
				   of a second (later the sound's moment is over) */
				int now = Sys_Milliseconds();
				if (!hw_ch[i].wait)
					hw_ch[i].wait = now ? now : 1, hw_ch[i].sfx = sfx;
				if (now - hw_ch[i].wait < 333)
					continue;
				hw_async_late++;
			}
			hw_ch[i].wait = 0;
			hw_ch[i].sfx = sfx;
			hw_ch[i].chan = sm ? mx_snd_ch_play(sm, (u32)hw_rate(), left, right, is_voice(ch) ? 200 : 128) : 0;
			hw_ch[i].left = left, hw_ch[i].right = right;
			continue;
		}
		if (hw_ch[i].chan && (left != hw_ch[i].left || right != hw_ch[i].right)) {
			if (mx_snd_ch_set(hw_ch[i].chan, (u32)hw_rate(), left, right) < 0)
				hw_ch[i].chan = 0;
			hw_ch[i].left = left, hw_ch[i].right = right;
		}
	}
	for (int k = 0; k < HW_LOOPS; k++)
		if (hw_loop[k].sfx && !hw_loop[k].seen) {
			if (hw_loop[k].chan)
				mx_snd_ch_stop(hw_loop[k].chan);
			hw_loop[k].sfx = NULL, hw_loop[k].chan = 0;
		}
	mx_snd_commit();
}

/* a channel's lip synching (S_CheckAmplitude): from the sound's table, a
   value every 1000 samples */
int S_PS2_Amplitude(const channel_t *ch, int s_oldpaintedtime) {
	const sfx_t *sfx = ch->thesfx;
	if (!sfx->lipSyncData)
		return 0;
	int at = (s_oldpaintedtime - ch->startSample) / 1000;
	if (at < 0)
		at = 0;
	if (at > sfx->iSoundLengthInSamples / 1000)
		return 0;
	return sfx->lipSyncData[at];
}

void S_PS2_StopAll(void) {
	if (!ps2_sndhw)
		return;
	for (int i = 0; i < MAX_CHANNELS; i++)
		if (hw_ch[i].chan)
			mx_snd_ch_stop(hw_ch[i].chan);
	for (int k = 0; k < HW_LOOPS; k++)
		if (hw_loop[k].chan)
			mx_snd_ch_stop(hw_loop[k].chan);
	memset(hw_ch, 0, sizeof hw_ch);
	memset(hw_loop, 0, sizeof hw_loop);
	mx_snd_commit();
}
