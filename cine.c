/*
 *  Phantom Cine, the files of high-speed cameras by Vision Research - see sensor.h.
 *  C library only. The places of the fields are those that the demuxer of ffmpeg
 *  reads.
 */

#include <string.h>

#include "sensor.h"

static uint32_t u16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t u32(const uint8_t *p) { return u16(p) | u16(p + 2) << 16; }
static float f32(const uint8_t *p)
{
	const uint32_t v = u32(p);
	float f;
	memcpy(&f, &v, 4);
	return f;
}

enum { PLAIN = 0, PACKED10 = 0x100, PACKED12 = 0x400 }; /* biCompression */

int movie_open(Movie *m, const uint8_t *data, size_t size)
{
	const uint8_t *image, *setup;
	size_t at_image, at_setup;
	uint32_t kind, bits, pack, cfa, real, i;
	int32_t height;
	float rate, red, blue;
	Sensor *s = &m->sensor;

	memset(m, 0, sizeof(*m));
	if (size < 44 || memcmp(data, "CI", 2) || u16(data + 2) < 44)
		return MOVIE_ERR_BITSTREAM;
	kind = u16(data + 4);
	if (kind == 1 || kind > 2 || u16(data + 6) != 1) /* JPEG, by LEAD */
		return MOVIE_ERR_VARIANT;
	m->data = data;
	m->size = size;
	m->frames = u32(data + 20);
	at_image = u32(data + 24);
	at_setup = u32(data + 28);
	m->offsets = u32(data + 32);
	if (at_image > size || size - at_image < 40 || at_setup > size || size - at_setup < 900 || m->offsets > size)
		return MOVIE_ERR_BITSTREAM;
	if (m->frames > (size - m->offsets) / 8)
		m->frames = (unsigned int)((size - m->offsets) / 8);
	image = data + at_image;
	setup = data + at_setup;
	if (memcmp(setup + 140, "ST", 2))
		return MOVIE_ERR_BITSTREAM;

	s->width = (int)u32(image + 4);
	height = (int32_t)u32(image + 8);
	s->height = height < 0 && height > -MOVIE_MAX_SIDE - 1 ? -height : height;
	bits = u16(image + 14);
	pack = u32(image + 16);
	if (s->width < 4 || s->width > MOVIE_MAX_SIDE || s->height < 4 || s->height > MOVIE_MAX_SIDE)
		return MOVIE_ERR_BITSTREAM;
	if ((pack != PLAIN && pack != PACKED10 && pack != PACKED12) || (bits != 8 && bits != 16 && ((bits != 24 && bits != 48) || kind == 2 || pack)))
		return MOVIE_ERR_VARIANT;
	real = u32(setup + 896); /* the bits that the camera gave */

	s->red = s->blue = 1;
	m->bits = pack == PACKED10 ? 10 : pack == PACKED12 ? 12 : bits == 8 || bits == 24 ? 8 : 16;
	if (m->bits == 8)
		real = 8;
	else if (pack)
		real = (uint32_t)m->bits;
	else if (real < 9 || real > 16)
		real = 12;
	s->white = (double)((1u << real) - 1);
	s->curve = pack == PACKED10 ? CURVE_SQUARE : m->bits == 8 ? CURVE_NONE : CURVE_709;
	if (kind == 2)
	{
		s->kind = SENSOR_BAYER;
		cfa = u32(setup + 808) & 0xFFFFFF;
		if (cfa < 3 || cfa > 6)
			return MOVIE_ERR_VARIANT;
		/* 3: GB/RG, 4: RG/GB, 5: GR/BG, 6: BG/GR */
		s->red_x = cfa == 5 || cfa == 6;
		s->red_y = cfa == 3 || cfa == 6;
		/* with 8 bits the camera has already balanced them */
		red = f32(setup + 852);
		blue = f32(setup + 856);
		if (m->bits > 8 && red > 0.05f && red < 20 && blue > 0.05f && blue < 20)
		{
			s->red = red;
			s->blue = blue;
		}
	}
	else
		s->kind = bits >= 24 ? SENSOR_BGR : SENSOR_GREY;
	/* as other bitmaps of Windows, except for packed samples */
	m->bottom_up = (!u32(setup + 760)) ^ (pack != PLAIN);
	if (height < 0)
		m->bottom_up = 0;
	m->stride = ((size_t)s->width * (s->kind == SENSOR_BGR ? 3 : 1) * (size_t)m->bits + 7) / 8;

	/* the speed that it is to be played at: that of the camera would last an instant */
	m->rate = 25;
	m->scale = 1;
	if (u16(setup + 142) >= 6984 && size - at_setup >= 6984)
	{
		rate = f32(setup + 6976);
		if (rate >= 1 && rate <= 240)
		{
			m->rate = (unsigned int)(rate * 1000 + 0.5f);
			m->scale = 1000;
		}
	}
	/* frames that a file cut short does not have */
	for (i = 0; i < m->frames; i++)
		if (movie_frame(m, i, 0) != MOVIE_OK)
			break;
	m->frames = i;
	return m->frames ? MOVIE_OK : MOVIE_ERR_BITSTREAM;
}

int movie_frame(const Movie *m, unsigned int i, uint16_t *samples)
{
	const Sensor *s = &m->sensor;
	const uint8_t *p = m->data + m->offsets + (size_t)i * 8, *in;
	const size_t row = (size_t)s->width * (s->kind == SENSOR_BGR ? 3 : 1);
	size_t at = u32(p), notes, bytes, stride = m->stride, x;
	int y;

	if (u32(p + 4) || at > m->size || m->size - at < 8)
		return MOVIE_ERR_BITSTREAM;
	notes = u32(m->data + at);
	if (notes < 8 || notes > m->size - at)
		return MOVIE_ERR_BITSTREAM;
	bytes = u32(m->data + at + notes - 4);
	at += notes;
	if (bytes > m->size - at || bytes / (size_t)s->height < stride)
		return MOVIE_ERR_BITSTREAM;
	if (!samples)
		return MOVIE_OK;
	if (bytes % (size_t)s->height == 0 && bytes / (size_t)s->height < stride + 8)
		stride = bytes / (size_t)s->height; /* rows that end on a multiple of four */
	for (y = 0; y < s->height; y++, samples += row)
	{
		in = m->data + at + stride * (size_t)(m->bottom_up ? s->height - 1 - y : y);
		if (m->bits == 8)
			for (x = 0; x < row; x++)
				samples[x] = in[x];
		else if (m->bits == 16)
			for (x = 0; x < row; x++)
				samples[x] = (uint16_t)u16(in + 2 * x);
		else if (m->bits == 12)
			for (x = 0; x < row; x++)
			{
				const uint8_t *q = in + x / 2 * 3;
				samples[x] = (uint16_t)(x & 1 ? (q[1] & 15) << 8 | q[2] : q[0] << 4 | q[1] >> 4);
			}
		else
			for (x = 0; x < row; x++)
			{
				const uint8_t *q = in + x * 10 / 8;
				const int k = (int)(x & 3);
				samples[x] = (uint16_t)((q[0] << 8 | q[1]) >> (6 - 2 * k) & 1023);
			}
	}
	return MOVIE_OK;
}
