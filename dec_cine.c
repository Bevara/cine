/*
 *			GPAC - Multimedia Framework C SDK
 *
 *  This file is part of GPAC / Phantom Cine reader filter. cine.c reads the file and
 *  sensor.c develops its pictures; here is only what GPAC sees.
 */

#include <gpac/filters.h>
#include <gpac/constants.h>
#include <string.h>

#include "sensor.h"

typedef struct
{
	GF_FilterPid *ipid, *opid;
	Bool opened;
	Movie movie;
	u32 next;
	u16 *samples;
} GF_CineDecCtx;

static GF_Err cinedec_configure_pid(GF_Filter *filter, GF_FilterPid *pid, Bool is_remove)
{
	GF_CineDecCtx *ctx = gf_filter_get_udta(filter);

	if (is_remove)
	{
		if (ctx->opid)
			gf_filter_pid_remove(ctx->opid);
		ctx->opid = ctx->ipid = NULL;
		return GF_OK;
	}
	if (!gf_filter_pid_check_caps(pid))
		return GF_NOT_SUPPORTED;

	ctx->ipid = pid;
	gf_filter_pid_set_framing_mode(pid, GF_TRUE);
	if (!ctx->opid)
		ctx->opid = gf_filter_pid_new(filter);
	if (!ctx->opid)
		return GF_OUT_OF_MEM;

	/* the graph is resolved before any data flows; the size comes with it */
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_STREAM_TYPE, &PROP_UINT(GF_STREAM_VISUAL));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_CODECID, &PROP_UINT(GF_CODECID_RAW));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_PIXFMT, &PROP_UINT(GF_PIXEL_YUV));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_TIMESCALE, &PROP_UINT(25));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_COLR_PRIMARIES, &PROP_UINT(1));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_COLR_TRANSFER, &PROP_UINT(1));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_COLR_MX, &PROP_UINT(1));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_COLR_RANGE, &PROP_BOOL(GF_FALSE));
	return GF_OK;
}

static Bool cinedec_process_event(GF_Filter *filter, const GF_FilterEvent *evt)
{
	return GF_FALSE;
}

static GF_Err cinedec_open(GF_CineDecCtx *ctx, const u8 *data, u32 size)
{
	const int err = movie_open(&ctx->movie, data, size);
	const Sensor *s = &ctx->movie.sensor;
	GF_Fraction fps;

	if (err != MOVIE_OK)
	{
		GF_LOG(GF_LOG_ERROR, GF_LOG_CODEC, ("[CineDec] %s\n", err == MOVIE_ERR_VARIANT ? "This kind of Phantom Cine file is not read" : "Not a Phantom Cine file, or a damaged one"));
		return err == MOVIE_ERR_VARIANT ? GF_NOT_SUPPORTED : GF_NON_COMPLIANT_BITSTREAM;
	}
	ctx->samples = gf_malloc((size_t)s->width * s->height * (s->kind >= SENSOR_RGB ? 3 : 1) * sizeof(u16));
	if (!ctx->samples)
		return GF_OUT_OF_MEM;
	ctx->opened = GF_TRUE;
	ctx->next = 0;
	fps.num = ctx->movie.rate;
	fps.den = ctx->movie.scale;
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_TIMESCALE, &PROP_UINT(ctx->movie.rate));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_FPS, &PROP_FRAC(fps));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_NB_FRAMES, &PROP_UINT(ctx->movie.frames));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_WIDTH, &PROP_UINT(s->width & ~1));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_HEIGHT, &PROP_UINT(s->height & ~1));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_STRIDE, &PROP_UINT(s->width & ~1));
	gf_filter_pid_set_property(ctx->opid, GF_PROP_PID_STRIDE_UV, &PROP_UINT(s->width / 2));
	return GF_OK;
}

static void cinedec_close(GF_CineDecCtx *ctx)
{
	if (ctx->samples)
		gf_free(ctx->samples);
	ctx->samples = NULL;
	ctx->opened = GF_FALSE;
}

/* One picture at each call: the file stays in its packet until the last one. */
static GF_Err cinedec_process(GF_Filter *filter)
{
	GF_CineDecCtx *ctx = gf_filter_get_udta(filter);
	GF_FilterPacket *pck, *dst;
	const u8 *data;
	u32 size;
	u8 *out;
	GF_Err e = GF_OK;

	if (!ctx->ipid)
		return GF_OK;
	pck = gf_filter_pid_get_packet(ctx->ipid);
	if (!pck)
	{
		if (gf_filter_pid_is_eos(ctx->ipid))
		{
			gf_filter_pid_set_eos(ctx->opid);
			return GF_EOS;
		}
		return GF_OK;
	}
	if (!ctx->opened)
	{
		data = gf_filter_pck_get_data(pck, &size);
		e = data ? cinedec_open(ctx, data, size) : GF_IO_ERR;
	}
	if (e == GF_OK)
	{
		const Sensor *s = &ctx->movie.sensor;
		dst = gf_filter_pck_new_alloc(ctx->opid, (s->width & ~1) * (s->height & ~1) * 3 / 2, &out);
		if (!dst)
			e = GF_OUT_OF_MEM;
		else if (movie_frame(&ctx->movie, ctx->next, ctx->samples) != MOVIE_OK || sensor_develop(s, ctx->samples, out) != MOVIE_OK)
		{
			gf_filter_pck_discard(dst);
			e = GF_NON_COMPLIANT_BITSTREAM;
		}
		else
		{
			gf_filter_pck_set_cts(dst, (u64)ctx->next * ctx->movie.scale);
			gf_filter_pck_set_duration(dst, ctx->movie.scale);
			gf_filter_pck_set_sap(dst, GF_FILTER_SAP_1);
			gf_filter_pck_send(dst);
			if (++ctx->next < ctx->movie.frames)
			{
				gf_filter_post_process_task(filter);
				return GF_OK;
			}
		}
	}
	cinedec_close(ctx);
	gf_filter_pid_drop_packet(ctx->ipid);
	if (e)
		return e;
	gf_filter_pid_set_eos(ctx->opid);
	return GF_EOS;
}

static void cinedec_finalize(GF_Filter *filter)
{
	cinedec_close(gf_filter_get_udta(filter));
}

/* No MIME type here: web servers have none for these files. */
static const GF_FilterCapability CineDecCaps[] = {
	CAP_UINT(GF_CAPS_INPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_FILE),
	CAP_STRING(GF_CAPS_INPUT, GF_PROP_PID_FILE_EXT, "cine"),
	CAP_UINT(GF_CAPS_OUTPUT, GF_PROP_PID_STREAM_TYPE, GF_STREAM_VISUAL),
	CAP_UINT(GF_CAPS_OUTPUT, GF_PROP_PID_CODECID, GF_CODECID_RAW),
};

GF_FilterRegister CineDecRegister = {
	.name = "cinedec",
	GF_FS_SET_DESCRIPTION("Phantom Cine reader")
	GF_FS_SET_HELP("This filter reads the Cine files of Phantom high-speed cameras and develops their pictures: white balance, interpolation of the colours and curve of BT.709, in YUV 4:2:0, 8 bits.")
	.private_size = sizeof(GF_CineDecCtx),
	SETCAPS(CineDecCaps),
	.configure_pid = cinedec_configure_pid,
	.process = cinedec_process,
	.process_event = cinedec_process_event,
	.finalize = cinedec_finalize,
};

const GF_FilterRegister *EMSCRIPTEN_KEEPALIVE cinedec_register(GF_FilterSession *session)
{
	return &CineDecRegister;
}

#include "filter_register.h"
__attribute__((constructor))
void register_cinedec(void)
{
	gf_filter_auto_register("cinedec", cinedec_register);
}
